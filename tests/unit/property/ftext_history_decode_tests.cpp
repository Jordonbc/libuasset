// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/advanced/property/values.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
unsigned Failures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++Failures;                                                                            \
        }                                                                                          \
    } while (false)

constexpr libuasset::Guid GEditor{0xe4b068edU, 0xf49442e9U, 0xa231da0bU, 0x2e46bb41U};

enum NameIndex : uint32_t {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_HOLDER,
    N_REF,
    N_TEXT_PROP
};

const char* const GNames[] = {"None", "/Script/CoreUObject", "Package", "Class", "Object", "Holder",
                              "Ref",  "TextProperty"};

void word(std::vector<uint8_t>& out, uint32_t value, bool swapped = false) {
    for (size_t i = 0; i < 4; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 3 - i : i) * 8)));
}

void u64(std::vector<uint8_t>& out, uint64_t value, bool swapped = false) {
    for (size_t i = 0; i < 8; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 7 - i : i) * 8)));
}

void name(std::vector<uint8_t>& out, uint32_t index, uint32_t number = 0, bool swapped = false) {
    word(out, index, swapped);
    word(out, number, swapped);
}

void fstring_ansi(std::vector<uint8_t>& out, const std::string& text, bool swapped = false) {
    word(out, static_cast<uint32_t>(text.size() + 1U), swapped);
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0);
}

void fstring_utf16(std::vector<uint8_t>& out, const std::u16string& text, bool swapped = false) {
    word(out, static_cast<uint32_t>(-static_cast<int32_t>(text.size() + 1U)), swapped);
    for (const char16_t unit : text) {
        const uint16_t value = static_cast<uint16_t>(unit);
        if (swapped) {
            out.push_back(static_cast<uint8_t>(value >> 8));
            out.push_back(static_cast<uint8_t>(value & 0xffU));
        } else {
            out.push_back(static_cast<uint8_t>(value & 0xffU));
            out.push_back(static_cast<uint8_t>(value >> 8));
        }
    }
    out.push_back(0);
    out.push_back(0);
}

Owner make_package(int32_t ue4, int32_t ue5, bool swapped, int32_t editor_version = -1) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p != nullptr);
    if (p == nullptr)
        return p;
    p->package.summary.versions.ue4 = ue4;
    p->package.summary.versions.ue5 = ue5;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    if (editor_version >= 0)
        p->package.summary.custom_versions.set(GEditor, editor_version);
    uint32_t index = 0;
    for (const char* text : GNames)
        CHECK(uasset_package_add_name(p.get(), text, &index, nullptr) == UASSET_OK);
    uasset_import_info imp{};
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    imp.class_name.index = N_CLASS;
    imp.outer_index = -1;
    imp.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    return p;
}

uasset_status decode_tagged(Owner& package, const std::vector<uint8_t>& value, bool swapped,
                            uasset_property_value** out, uasset_error* error = nullptr) {
    std::vector<uint8_t> stream{0x91};
    const size_t begin = stream.size();
    stream.push_back(0); /* class control */
    name(stream, N_REF, 0, swapped);
    name(stream, N_TEXT_PROP, 0, swapped);
    word(stream, 0, swapped); /* no complete-type children */
    word(stream, static_cast<uint32_t>(value.size()), swapped);
    stream.push_back(0); /* flags */
    stream.insert(stream.end(), value.begin(), value.end());
    name(stream, N_NONE, 0, swapped);
    const size_t end = stream.size();
    word(stream, 0, swapped); /* lazy annotation absent */
    stream.push_back(0x9f);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_HOLDER;
    entry.first_export_dependency = -1;
    if (package->package.summary.versions.ue5 >= 1010) {
        entry.script_serialization_start_offset = static_cast<int64_t>(begin);
        entry.script_serialization_end_offset = static_cast<int64_t>(end);
    }
    uint32_t index = 0;
    if (uasset_package_add_export(package.get(), &entry, stream.data(), stream.size(), &index,
                                  nullptr) != UASSET_OK)
        return UASSET_ERROR_INTERNAL;
    const uasset_tagged_stream_range range{begin, end - begin, index, 1};
    return uasset_package_decode_property_value(package.get(), &range, 0U, out, error);
}

uasset_ftext_decode_gates gates() {
    uasset_ftext_decode_gates value{};
    value.struct_size = sizeof(value);
    return value;
}

void text_base_bytes(std::vector<uint8_t>& out, const std::string& source, bool swapped,
                     const std::string& ns = "", const std::string& key = "") {
    word(out, 0U, swapped); /* flags */
    out.push_back(0U);      /* Base history */
    fstring_ansi(out, ns, swapped);
    fstring_ansi(out, key, swapped);
    fstring_ansi(out, source, swapped);
}

const char* child_name(const uasset_property_value* value, uint32_t index) {
    static thread_local std::string label;
    uasset_string text{};
    label.clear();
    if (uasset_property_value_get_property_name(value, index, &text, nullptr) != UASSET_OK)
        return "";
    label.assign(text.data, text.length);
    uasset_string_release(&text);
    return label.c_str();
}

std::string child_text(const uasset_property_value* value, uint32_t index) {
    uasset_string text{};
    if (uasset_property_value_get_property_name(value, index, &text, nullptr) != UASSET_OK)
        return {};
    std::string result(text.data, text.length);
    uasset_string_release(&text);
    return result;
}

bool find_node(const uasset_property_value* value, const std::string& name, uint32_t* out_index,
               uasset_value_node_info* out_info) {
    for (uint32_t index = 0; index < uasset_property_value_node_count(value); ++index) {
        uasset_value_node_info info{};
        if (uasset_property_value_get_node(value, index, &info, nullptr) != UASSET_OK)
            continue;
        if (child_text(value, index) == name) {
            if (out_index != nullptr)
                *out_index = index;
            if (out_info != nullptr)
                *out_info = info;
            return true;
        }
    }
    return false;
}

void test_legacy_ftext() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(367, 1018, swapped);
        if (!p)
            continue;
        std::vector<uint8_t> source_only;
        fstring_utf16(source_only, u"Hi\u03a9", swapped);
        uasset_property_value* decoded = nullptr;
        CHECK(decode_tagged(p, source_only, swapped, &decoded) == UASSET_OK && decoded != nullptr);
        if (decoded != nullptr) {
            uasset_value_node_info info{};
            CHECK(uasset_property_value_get_node(decoded, 0U, &info, nullptr) == UASSET_OK);
            CHECK(info.kind == UASSET_VALUE_TEXT && info.has_text_history == 0U &&
                  info.child_count == 1U);
            CHECK(std::string(child_name(decoded, 1U)) == "SourceStringToImplantIntoHistory");
            CHECK(uasset_property_value_get_node(decoded, 1U, &info, nullptr) == UASSET_OK);
            CHECK(info.kind == UASSET_VALUE_FSTRING &&
                  info.string_form == UASSET_VALUE_STRING_FORM_UTF16 && info.string_units == 3U);
            uasset_property_value_release(decoded);
            decoded = nullptr;
        }

        std::vector<uint8_t> with_keys;
        fstring_ansi(with_keys, "Source", swapped);
        fstring_ansi(with_keys, "NS", swapped);
        fstring_ansi(with_keys, "KEY", swapped);
        CHECK(decode_tagged(p, with_keys, swapped, &decoded) == UASSET_OK && decoded != nullptr);
        if (decoded != nullptr) {
            CHECK(uasset_property_value_node_count(decoded) == 4U);
            CHECK(std::string(child_name(decoded, 1U)) == "SourceStringToImplantIntoHistory");
            CHECK(std::string(child_name(decoded, 2U)) == "Namespace");
            CHECK(std::string(child_name(decoded, 3U)) == "Key");
            uasset_property_value_release(decoded);
            decoded = nullptr;
        }

        /* Standalone API requires explicit gate for pre-history packages. */
        uasset_property_value* standalone = nullptr;
        size_t consumed = 0;
        uasset_ftext_decode_gates explicit_gates = gates();
        CHECK(uasset_package_decode_ftext_value(p.get(), source_only.data(), source_only.size(),
                                                &explicit_gates, &standalone, &consumed,
                                                nullptr) == UASSET_ERROR_INVALID_ARGUMENT &&
              standalone == nullptr);
        explicit_gates.legacy_namespace_key = UASSET_FTEXT_GATE_ABSENT;
        CHECK(uasset_package_decode_ftext_value(p.get(), source_only.data(), source_only.size(),
                                                &explicit_gates, &standalone, &consumed,
                                                nullptr) == UASSET_OK &&
              standalone != nullptr && consumed == source_only.size());
        uasset_property_value_release(standalone);
        standalone = nullptr;
        explicit_gates.legacy_namespace_key = UASSET_FTEXT_GATE_PRESENT;
        CHECK(uasset_package_decode_ftext_value(p.get(), with_keys.data(), with_keys.size(),
                                                &explicit_gates, &standalone, &consumed,
                                                nullptr) == UASSET_OK &&
              standalone != nullptr && consumed == with_keys.size());
        if (standalone != nullptr) {
            CHECK(uasset_property_value_node_count(standalone) == 4U);
            uasset_property_value_release(standalone);
            standalone = nullptr;
        }
        explicit_gates.legacy_namespace_key = UASSET_FTEXT_GATE_ABSENT;
        CHECK(uasset_package_decode_ftext_value(p.get(), with_keys.data(), with_keys.size(),
                                                &explicit_gates, &standalone, &consumed,
                                                nullptr) == UASSET_OK &&
              standalone != nullptr && consumed < with_keys.size());
        uasset_property_value_release(standalone);

        /* Malformed trailing/truncated legacy layouts. */
        std::vector<uint8_t> trailing = source_only;
        trailing.insert(trailing.end(), {1, 2, 3});
        CHECK(decode_tagged(p, trailing, swapped, &decoded) == UASSET_ERROR_MALFORMED_PROPERTY &&
              decoded == nullptr);
        std::vector<uint8_t> truncated = source_only;
        truncated.pop_back();
        CHECK(decode_tagged(p, truncated, swapped, &decoded) == UASSET_ERROR_MALFORMED_PROPERTY &&
              decoded == nullptr);
    }
}

void test_format_argument_values() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(522, 1018, swapped);
        if (!p)
            continue;
        auto decode_value = [&](const std::vector<uint8_t>& bytes, uasset_property_value** out) {
            uasset_ftext_decode_gates g = gates();
            size_t consumed = 0;
            return uasset_package_decode_ftext_argument_value(p.get(), bytes.data(), bytes.size(),
                                                              &g, out, &consumed, nullptr);
        };

        std::vector<uint8_t> bytes{0U};
        u64(bytes, static_cast<uint64_t>(-5), swapped);
        uasset_property_value* value = nullptr;
        CHECK(decode_value(bytes, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info info{};
            CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK &&
                  info.kind == UASSET_VALUE_STRUCT && info.child_count == 2U);
            CHECK(uasset_property_value_get_node(value, 2U, &info, nullptr) == UASSET_OK &&
                  info.kind == UASSET_VALUE_INT64 && info.numeric.value.i64 == -5);
            uasset_property_value_release(value);
            value = nullptr;
        }

        bytes.clear();
        bytes.push_back(1U);
        u64(bytes, 0xffffffffffffffffULL, swapped);
        CHECK(decode_value(bytes, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info info{};
            CHECK(uasset_property_value_get_node(value, 2U, &info, nullptr) == UASSET_OK &&
                  info.kind == UASSET_VALUE_UINT64 &&
                  info.numeric.value.u64 == 0xffffffffffffffffULL);
            uasset_property_value_release(value);
            value = nullptr;
        }

        bytes.clear();
        bytes.push_back(2U);
        word(bytes, 0x3fc00000U, swapped); /* 1.5f */
        CHECK(decode_value(bytes, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info info{};
            CHECK(uasset_property_value_get_node(value, 2U, &info, nullptr) == UASSET_OK &&
                  info.kind == UASSET_VALUE_FLOAT);
            uasset_property_value_release(value);
            value = nullptr;
        }

        bytes.clear();
        bytes.push_back(3U);
        u64(bytes, 0x4004000000000000ULL, swapped); /* 2.5 */
        CHECK(decode_value(bytes, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info info{};
            CHECK(uasset_property_value_get_node(value, 2U, &info, nullptr) == UASSET_OK &&
                  info.kind == UASSET_VALUE_DOUBLE);
            uasset_property_value_release(value);
            value = nullptr;
        }

        bytes.clear();
        bytes.push_back(4U);
        text_base_bytes(bytes, "Nested", swapped, "NS", "K");
        CHECK(decode_value(bytes, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info info{};
            CHECK(uasset_property_value_get_node(value, 2U, &info, nullptr) == UASSET_OK &&
                  info.kind == UASSET_VALUE_TEXT && info.text_history == 0 &&
                  info.child_count == 3U);
            uasset_property_value_release(value);
            value = nullptr;
        }

        bytes.clear();
        bytes.push_back(5U);
        u64(bytes, 7U, swapped);
        CHECK(decode_value(bytes, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info info{};
            CHECK(uasset_property_value_get_node(value, 2U, &info, nullptr) == UASSET_OK &&
                  info.kind == UASSET_VALUE_UINT64 && info.numeric.value.u64 == 7U);
            uasset_property_value_release(value);
            value = nullptr;
        }

        bytes.clear();
        bytes.push_back(6U);
        CHECK(decode_value(bytes, &value) == UASSET_ERROR_MALFORMED_PROPERTY && value == nullptr);
        bytes.clear();
        bytes.push_back(3U);
        u64(bytes, 0U, swapped);
        bytes.pop_back();
        CHECK(decode_value(bytes, &value) == UASSET_ERROR_MALFORMED_PROPERTY && value == nullptr);
    }
}

void test_argument_data_gates() {
    Owner p = make_package(522, 1018, false);
    if (!p)
        return;
    auto decode_data = [&](const std::vector<uint8_t>& bytes, const uasset_ftext_decode_gates* g,
                           uasset_property_value** out, uasset_error* error = nullptr) {
        size_t consumed = 0;
        return uasset_package_decode_ftext_argument_data(p.get(), bytes.data(), bytes.size(), g,
                                                         out, &consumed, error);
    };

    /* Explicit gates select the FString name and absent Type layout. */
    std::vector<uint8_t> auto_bytes;
    fstring_ansi(auto_bytes, "Arg");
    text_base_bytes(auto_bytes, "Val", false);
    uasset_property_value* value = nullptr;
    uasset_ftext_decode_gates arg_text_gates = gates();
    arg_text_gates.argument_name_is_fstring = UASSET_FTEXT_GATE_PRESENT;
    arg_text_gates.argument_data_has_variant_type = UASSET_FTEXT_GATE_ABSENT;
    CHECK(decode_data(auto_bytes, &arg_text_gates, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info info{};
        CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK &&
              info.kind == UASSET_VALUE_STRUCT && info.child_count == 2U);
        CHECK(std::string(child_name(value, 1U)) == "ArgumentName");
        CHECK(std::string(child_name(value, 2U)) == "Value");
        CHECK(uasset_property_value_get_node(value, 2U, &info, nullptr) == UASSET_OK &&
              info.kind == UASSET_VALUE_TEXT);
        uasset_property_value_release(value);
        value = nullptr;
    }
    /* Explicit gates: FText name, explicit variant Type, 64-bit Int. */
    uasset_ftext_decode_gates explicit_gates = gates();
    explicit_gates.argument_name_is_fstring = UASSET_FTEXT_GATE_ABSENT;
    explicit_gates.argument_data_has_variant_type = UASSET_FTEXT_GATE_PRESENT;
    explicit_gates.argument_data_int64_support = UASSET_FTEXT_GATE_PRESENT;
    std::vector<uint8_t> bytes;
    text_base_bytes(bytes, "Name", false);
    bytes.push_back(0U); /* Int */
    u64(bytes, 42U);
    CHECK(decode_data(bytes, &explicit_gates, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info info{};
        CHECK(uasset_property_value_node_count(value) >= 6U);
        CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK &&
              info.kind == UASSET_VALUE_STRUCT);
        uasset_property_value_release(value);
        value = nullptr;
    }

    explicit_gates.argument_data_int64_support = UASSET_FTEXT_GATE_ABSENT;
    bytes.clear();
    text_base_bytes(bytes, "Name", false);
    bytes.push_back(0U);
    word(bytes, 42U);
    CHECK(decode_data(bytes, &explicit_gates, &value) == UASSET_OK && value != nullptr);
    uasset_property_value_release(value);
    value = nullptr;
    /* Auto 64-bit gate is unresolved for Int values. */
    uasset_ftext_decode_gates auto_int = gates();
    auto_int.argument_name_is_fstring = UASSET_FTEXT_GATE_ABSENT;
    auto_int.argument_data_has_variant_type = UASSET_FTEXT_GATE_PRESENT;
    bytes.clear();
    text_base_bytes(bytes, "Name", false);
    bytes.push_back(0U);
    u64(bytes, 1U);
    CHECK(decode_data(bytes, &auto_int, &value) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);
    /* UInt width omission is diagnosed, not guessed. */
    auto_int.argument_data_int64_support = UASSET_FTEXT_GATE_PRESENT;
    bytes.clear();
    text_base_bytes(bytes, "Name", false);
    bytes.push_back(1U);
    u64(bytes, 1U);
    CHECK(decode_data(bytes, &auto_int, &value) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);

    /* Stored editor present makes the variant gate unresolved in auto mode. */
    Owner with_editor = make_package(522, 1018, false, 40);
    if (with_editor) {
        uasset_ftext_decode_gates no_gates = gates();
        no_gates.argument_name_is_fstring = UASSET_FTEXT_GATE_PRESENT;
        size_t consumed = 0;
        CHECK(uasset_package_decode_ftext_argument_data(
                  with_editor.get(), auto_bytes.data(), auto_bytes.size(), &no_gates, &value,
                  &consumed, nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
              value == nullptr);
    }
    /* Malformed type and truncated tail. */
    uasset_ftext_decode_gates malformed_gates = gates();
    malformed_gates.argument_name_is_fstring = UASSET_FTEXT_GATE_PRESENT;
    malformed_gates.argument_data_has_variant_type = UASSET_FTEXT_GATE_PRESENT;
    malformed_gates.argument_data_int64_support = UASSET_FTEXT_GATE_PRESENT;
    bytes.clear();
    fstring_ansi(bytes, "Arg");
    bytes.push_back(6U);
    CHECK(decode_data(bytes, &malformed_gates, &value) == UASSET_ERROR_MALFORMED_PROPERTY &&
          value == nullptr);
    bytes.clear();
    fstring_ansi(bytes, "Arg");
    CHECK(decode_data(bytes, &malformed_gates, &value) != UASSET_OK && value == nullptr);
}

void test_argument_format_history() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(522, 1018, swapped);
        if (!p)
            continue;
        std::vector<uint8_t> value;
        word(value, 0U, swapped);
        value.push_back(3U); /* ArgumentFormat */
        text_base_bytes(value, "Fmt", swapped);
        word(value, 1U, swapped); /* one argument */
        fstring_ansi(value, "Arg", swapped);
        text_base_bytes(value, "Val", swapped);
        uasset_property_value* decoded = nullptr;
        uasset_error error{};
        uasset_ftext_decode_gates explicit_format_gates = gates();
        explicit_format_gates.argument_name_is_fstring = UASSET_FTEXT_GATE_PRESENT;
        explicit_format_gates.argument_data_has_variant_type = UASSET_FTEXT_GATE_ABSENT;
        size_t consumed = 0;
        const uasset_status status =
            uasset_package_decode_ftext_value(p.get(), value.data(), value.size(),
                                              &explicit_format_gates, &decoded, &consumed, &error);
        if (status != UASSET_OK)
            std::fprintf(stderr, "ArgumentFormat decode: %s\n", error.message);
        CHECK(status == UASSET_OK && decoded != nullptr && consumed == value.size());
        if (decoded != nullptr) {
            CHECK(child_text(decoded, 1U) == "FormatText");
            uint32_t args_index = 0;
            uasset_value_node_info args_info{};
            CHECK(find_node(decoded, "Arguments", &args_index, &args_info));
            CHECK(args_info.kind == UASSET_VALUE_ARRAY && args_info.element_count == 1U &&
                  args_info.child_count == 1U);
            uasset_property_value_release(decoded);
            decoded = nullptr;
        }
        /* Known count zero decodes to an empty argument array. */
        std::vector<uint8_t> empty;
        word(empty, 0U, swapped);
        empty.push_back(3U);
        text_base_bytes(empty, "Fmt", swapped);
        word(empty, 0U, swapped);
        CHECK(decode_tagged(p, empty, swapped, &decoded) == UASSET_OK && decoded != nullptr);
        if (decoded != nullptr) {
            uint32_t args_index = 0;
            uasset_value_node_info args_info{};
            CHECK(find_node(decoded, "Arguments", &args_index, &args_info));
            CHECK(args_info.kind == UASSET_VALUE_ARRAY && args_info.element_count == 0U);
            uasset_property_value_release(decoded);
            decoded = nullptr;
        }

        /* Negative count is malformed. */
        std::vector<uint8_t> negative;
        word(negative, 0U, swapped);
        negative.push_back(3U);
        text_base_bytes(negative, "Fmt", swapped);
        word(negative, 0xffffffffU, swapped);
        CHECK(decode_tagged(p, negative, swapped, &decoded) == UASSET_ERROR_MALFORMED_PROPERTY &&
              decoded == nullptr);
    }

    /* Stored editor version makes the variant gate unresolved in snapshot. */
    Owner with_editor = make_package(522, 1018, false, 40);
    if (with_editor) {
        std::vector<uint8_t> value;
        word(value, 0U);
        value.push_back(3U);
        text_base_bytes(value, "Fmt", false);
        word(value, 1U);
        fstring_ansi(value, "Arg", false);
        uasset_property_value* decoded = nullptr;
        uasset_error error{};
        CHECK(decode_tagged(with_editor, value, false, &decoded, &error) == UASSET_OK &&
              decoded != nullptr);
        if (decoded != nullptr) {
            uasset_value_node_info info{};
            CHECK(uasset_property_value_get_node(decoded, 0U, &info, nullptr) == UASSET_OK &&
                  info.kind == UASSET_VALUE_UNKNOWN);
            CHECK(uasset_property_value_diagnostic_count(decoded) > 0U);
            uasset_property_value_release(decoded);
        }
    }
}

void test_currency_and_options_gates() {
    Owner old = make_package(500, 1018, false);
    if (old) {
        std::vector<uint8_t> with_currency;
        word(with_currency, 0U);
        with_currency.push_back(6U); /* AsCurrency */
        fstring_ansi(with_currency, "USD");
        with_currency.push_back(0U); /* FormatArgumentValue Int */
        u64(with_currency, 42U);
        word(with_currency, 0U); /* no options */
        fstring_ansi(with_currency, "en-US");
        uasset_ftext_decode_gates gates_present = gates();
        gates_present.currency_code_present = UASSET_FTEXT_GATE_PRESENT;
        uasset_property_value* value = nullptr;
        size_t consumed = 0;
        CHECK(uasset_package_decode_ftext_value(old.get(), with_currency.data(),
                                                with_currency.size(), &gates_present, &value,
                                                &consumed, nullptr) == UASSET_OK &&
              value != nullptr);
        if (value != nullptr) {
            CHECK(std::string(child_name(value, 1U)) == "CurrencyCode");
            uasset_property_value_release(value);
            value = nullptr;
        }
        uasset_ftext_decode_gates gates_absent = gates();
        gates_absent.currency_code_present = UASSET_FTEXT_GATE_ABSENT;
        std::vector<uint8_t> without_currency;
        word(without_currency, 0U);
        without_currency.push_back(6U);
        without_currency.push_back(0U);
        u64(without_currency, 42U);
        word(without_currency, 0U);
        fstring_ansi(without_currency, "en-US");
        CHECK(uasset_package_decode_ftext_value(old.get(), without_currency.data(),
                                                without_currency.size(), &gates_absent, &value,
                                                &consumed, nullptr) == UASSET_OK &&
              value != nullptr);
        if (value != nullptr) {
            CHECK(std::string(child_name(value, 1U)) == "SourceValue");
            uasset_property_value_release(value);
            value = nullptr;
        }
        uasset_ftext_decode_gates auto_gates = gates();
        CHECK(uasset_package_decode_ftext_value(
                  old.get(), with_currency.data(), with_currency.size(), &auto_gates, &value,
                  &consumed, nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
              value == nullptr);
    }

    /* Number formatting options with explicit AlwaysSign gate. */
    Owner modern = make_package(522, 1018, false, 40);
    if (modern) {
        std::vector<uint8_t> bytes;
        word(bytes, 0U);
        bytes.push_back(4U); /* AsNumber */
        bytes.push_back(0U);
        u64(bytes, 5U);
        word(bytes, 1U);     /* HasFormatOptions */
        word(bytes, 1U);     /* AlwaysSign */
        word(bytes, 1U);     /* UseGrouping */
        bytes.push_back(3U); /* RoundingMode */
        word(bytes, 1U);
        word(bytes, 2U);
        word(bytes, 3U);
        word(bytes, 4U);
        fstring_ansi(bytes, "en");
        uasset_ftext_decode_gates gates_present = gates();
        gates_present.options_always_sign = UASSET_FTEXT_GATE_PRESENT;
        uasset_property_value* value = nullptr;
        size_t consumed = 0;
        CHECK(uasset_package_decode_ftext_value(modern.get(), bytes.data(), bytes.size(),
                                                &gates_present, &value, &consumed,
                                                nullptr) == UASSET_OK &&
              value != nullptr);
        if (value != nullptr) {
            bool found_sign = false;
            for (uint32_t index = 0; index < uasset_property_value_node_count(value); ++index) {
                if (std::string(child_name(value, index)) == "AlwaysSign")
                    found_sign = true;
            }
            CHECK(found_sign);
            uasset_property_value_release(value);
            value = nullptr;
        }

        /* Without explicit gate, stored Dev-Editor makes AlwaysSign unresolved. */
        std::vector<uint8_t> options_only;
        word(options_only, 0U);
        options_only.push_back(4U);
        options_only.push_back(0U);
        u64(options_only, 5U);
        word(options_only, 1U);
        word(options_only, 1U); /* UseGrouping (no AlwaysSign) */
        options_only.push_back(3U);
        word(options_only, 1U);
        word(options_only, 2U);
        word(options_only, 3U);
        word(options_only, 4U);
        fstring_ansi(options_only, "en");
        uasset_ftext_decode_gates absent_gate = gates();
        absent_gate.options_always_sign = UASSET_FTEXT_GATE_ABSENT;
        CHECK(uasset_package_decode_ftext_value(modern.get(), options_only.data(),
                                                options_only.size(), &absent_gate, &value,
                                                &consumed, nullptr) == UASSET_OK &&
              value != nullptr);
        uasset_property_value_release(value);
        value = nullptr;
        uasset_ftext_decode_gates auto_gate = gates();
        CHECK(uasset_package_decode_ftext_value(modern.get(), bytes.data(), bytes.size(),
                                                &auto_gate, &value, &consumed,
                                                nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
              value == nullptr);
    }
}

void test_malformed_and_unknown_histories() {
    Owner p = make_package(522, 1018, false);
    if (!p)
        return;
    auto decode_value = [&](const std::vector<uint8_t>& bytes, uasset_property_value** out,
                            uasset_error* error) {
        uasset_ftext_decode_gates g = gates();
        size_t consumed = 0;
        return uasset_package_decode_ftext_value(p.get(), bytes.data(), bytes.size(), &g, out,
                                                 &consumed, error);
    };
    std::vector<uint8_t> bytes;
    word(bytes, 0U);
    bytes.push_back(13U); /* unknown history */
    uasset_property_value* value = nullptr;
    uasset_error error{};
    CHECK(decode_value(bytes, &value, &error) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          value == nullptr);
    uasset_property_value* snapshot = nullptr;
    CHECK(decode_tagged(p, bytes, false, &snapshot, &error) == UASSET_OK && snapshot != nullptr);
    if (snapshot != nullptr) {
        uasset_value_node_info info{};
        CHECK(uasset_property_value_get_node(snapshot, 0U, &info, nullptr) == UASSET_OK &&
              info.kind == UASSET_VALUE_UNKNOWN);
        CHECK(uasset_property_value_diagnostic_count(snapshot) > 0U);
        uasset_property_value_release(snapshot);
    }

    bytes.clear();
    word(bytes, 0x20U); /* unknown flag bit */
    bytes.push_back(0U);
    CHECK(decode_value(bytes, &value, nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
          value == nullptr);
    snapshot = nullptr;
    CHECK(decode_tagged(p, bytes, false, &snapshot, nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
          snapshot == nullptr);

    bytes.clear();
    word(bytes, 0x02U); /* CultureInvariant flag on serialized history */
    bytes.push_back(0U);
    CHECK(decode_value(bytes, &value, nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
          value == nullptr);

    bytes.clear();
    bytes.push_back(0U); /* truncated flags */
    CHECK(decode_value(bytes, &value, nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
          value == nullptr);

    /* NamedFormat count zero decodes; a count with no key/value bytes is malformed. */
    bytes.clear();
    word(bytes, 0U);
    bytes.push_back(1U);
    text_base_bytes(bytes, "Fmt", false);
    word(bytes, 0U);
    CHECK(decode_value(bytes, &value, nullptr) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uint32_t args_index = 0;
        uasset_value_node_info args_info{};
        CHECK(find_node(value, "Arguments", &args_index, &args_info));
        uasset_property_value_release(value);
        value = nullptr;
    }
    std::vector<uint8_t> named_one;
    word(named_one, 0U);
    named_one.push_back(1U);
    text_base_bytes(named_one, "Fmt", false);
    word(named_one, 1U);
    CHECK(decode_value(named_one, &value, nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
          value == nullptr);
    std::vector<uint8_t> named_negative;
    word(named_negative, 0U);
    named_negative.push_back(1U);
    text_base_bytes(named_negative, "Fmt", false);
    word(named_negative, 0xffffffffU);
    CHECK(decode_value(named_negative, &value, nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
          value == nullptr);
}

void test_date_time_styles() {
    Owner old = make_package(421, 1018, false);
    if (old) {
        /* AsDate before the timezone gate: no TimeZone string. */
        std::vector<uint8_t> bytes;
        word(bytes, 0U);
        bytes.push_back(7U);
        u64(bytes, 1234U);
        bytes.push_back(1U); /* Short */
        fstring_ansi(bytes, "en");
        uasset_ftext_decode_gates g = gates();
        size_t consumed = 0;
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_ftext_value(old.get(), bytes.data(), bytes.size(), &g, &value,
                                                &consumed, nullptr) == UASSET_OK &&
              value != nullptr);
        if (value != nullptr) {
            CHECK(std::string(child_name(value, 1U)) == "SourceDateTime");
            CHECK(std::string(child_name(value, 2U)) == "DateStyle");
            CHECK(std::string(child_name(value, 3U)) == "CultureName");
            uasset_property_value_release(value);
            value = nullptr;
        }
    }
    Owner p = make_package(522, 1018, false);
    if (!p)
        return;
    auto decode_bytes = [&](const std::vector<uint8_t>& bytes, uasset_property_value** out) {
        uasset_ftext_decode_gates g = gates();
        size_t consumed = 0;
        return uasset_package_decode_ftext_value(p.get(), bytes.data(), bytes.size(), &g, out,
                                                 &consumed, nullptr);
    };
    std::vector<uint8_t> bytes;
    word(bytes, 0U);
    bytes.push_back(9U); /* AsDateTime */
    u64(bytes, 55U);
    bytes.push_back(5U); /* DateStyle Custom */
    bytes.push_back(4U); /* TimeStyle Full */
    fstring_ansi(bytes, "yyyy");
    fstring_ansi(bytes, "UTC");
    fstring_ansi(bytes, "en");
    uasset_property_value* value = nullptr;
    CHECK(decode_bytes(bytes, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        bool pattern = false;
        for (uint32_t index = 0; index < uasset_property_value_node_count(value); ++index) {
            if (std::string(child_name(value, index)) == "CustomPattern")
                pattern = true;
        }
        CHECK(pattern);
        uasset_property_value_release(value);
        value = nullptr;
    }
    /* Invalid style byte on AsTime. */
    bytes.clear();
    word(bytes, 0U);
    bytes.push_back(8U);
    u64(bytes, 1U);
    bytes.push_back(6U); /* outside 0..5 */
    fstring_ansi(bytes, "UTC");
    fstring_ansi(bytes, "en");
    CHECK(decode_bytes(bytes, &value) == UASSET_ERROR_MALFORMED_PROPERTY && value == nullptr);
}
} // namespace

int main() {
    test_legacy_ftext();
    test_format_argument_values();
    test_argument_data_gates();
    test_argument_format_history();
    test_currency_and_options_gates();
    test_malformed_and_unknown_histories();
    test_date_time_styles();
    return Failures == 0 ? 0 : 1;
}
