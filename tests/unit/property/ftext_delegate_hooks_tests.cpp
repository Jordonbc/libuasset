#include "api/common/c_api_internal.h"
#include <libuasset/advanced/property/delegates.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/advanced/property/values.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {
using Owner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
unsigned Failures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++Failures;                                                                            \
        }                                                                                          \
    } while (false)

constexpr libuasset::Guid GFortnite{0x601d1886U, 0xac644f84U, 0xaa16d3deU, 0x0deac7d6U};
enum NameIndex : uint32_t {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_HOLDER,
    N_REF,
    N_DELEGATE,
    N_FUNC,
    N_SUFFIX,
    N_TEXT_PROP
};
const char* const GNames[] = {"None",        "/Script/CoreUObject",
                              "Package",     "Class",
                              "Object",      "Holder",
                              "Ref",         "DelegateProperty",
                              "Func",        "Func[bHasPayload]",
                              "TextProperty"};

void word(std::vector<uint8_t>& out, uint32_t value, bool swapped = false) {
    for (size_t i = 0; i < 4; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 3 - i : i) * 8)));
}
void u64(std::vector<uint8_t>& out, uint64_t value, bool swapped = false) {
    for (size_t i = 0; i < 8; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 7 - i : i) * 8)));
}
void u16(std::vector<uint8_t>& out, uint16_t value, bool swapped = false) {
    out.push_back(static_cast<uint8_t>(value >> (swapped ? 8 : 0)));
    out.push_back(static_cast<uint8_t>(value >> (swapped ? 0 : 8)));
}
void name(std::vector<uint8_t>& out, uint32_t index, bool swapped = false) {
    word(out, index, swapped);
    word(out, 0, swapped);
}
void fstring(std::vector<uint8_t>& out, const std::string& text, bool swapped = false) {
    word(out, static_cast<uint32_t>(text.size() + 1U), swapped);
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0);
}
void base_text(std::vector<uint8_t>& out, const std::string& source, bool swapped = false) {
    word(out, 0U, swapped);
    out.push_back(0U);
    fstring(out, "", swapped);
    fstring(out, "", swapped);
    fstring(out, source, swapped);
}

Owner make_package(int32_t ue4 = 522, int32_t ue5 = 1018, bool swapped = false,
                   int32_t fortnite = 263) {
    Owner p(lu_package_create(nullptr), lu_package_release);
    CHECK(p != nullptr);
    if (p == nullptr)
        return p;
    p->package.summary.versions.ue4 = ue4;
    p->package.summary.versions.ue5 = ue5;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    if (fortnite >= 0)
        p->package.summary.custom_versions.set(GFortnite, fortnite);
    uint32_t index = 0;
    for (const char* text : GNames)
        CHECK(lu_package_add_name(p.get(), text, &index, nullptr) == LU_OK);
    lu_import_info imp{};
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    CHECK(lu_package_add_import(p.get(), &imp, &index, nullptr) == LU_OK);
    imp.class_name.index = N_CLASS;
    imp.outer_index = -1;
    imp.object_name.index = N_OBJECT;
    CHECK(lu_package_add_import(p.get(), &imp, &index, nullptr) == LU_OK);
    const uint8_t holder_payload[] = {0x11};
    lu_export_info e{};
    e.class_index = -2;
    e.object_name.index = N_HOLDER;
    e.first_export_dependency = -1;
    CHECK(lu_package_add_export(p.get(), &e, holder_payload, sizeof(holder_payload), &index,
                                nullptr) == LU_OK);
    return p;
}

lu_ftext_decode_gates gates() {
    lu_ftext_decode_gates g{};
    g.struct_size = sizeof(g);
    return g;
}

std::string get_string(const lu_property_value* value, uint32_t index) {
    lu_string text{};
    if (lu_property_value_get_string(value, index, &text, nullptr) != LU_OK)
        return {};
    std::string out(text.data, text.length);
    lu_string_release(&text);
    return out;
}

bool find_type(const lu_property_value* value, const std::string& type_name, uint32_t* out_index,
               lu_value_node_info* out_info) {
    for (uint32_t i = 0; i < lu_property_value_node_count(value); ++i) {
        lu_value_node_info info{};
        if (lu_property_value_get_node(value, i, &info, nullptr) != LU_OK)
            continue;
        lu_string type{};
        if (lu_property_value_get_type_name(value, i, &type, nullptr) != LU_OK)
            continue;
        const bool match = std::string(type.data, type.length) == type_name;
        lu_string_release(&type);
        if (match) {
            if (out_index != nullptr)
                *out_index = i;
            if (out_info != nullptr)
                *out_info = info;
            return true;
        }
    }
    return false;
}

bool find_named(const lu_property_value* value, const std::string& name, uint32_t* out_index) {
    for (uint32_t i = 0; i < lu_property_value_node_count(value); ++i) {
        lu_string label{};
        if (lu_property_value_get_property_name(value, i, &label, nullptr) != LU_OK)
            continue;
        const bool match = std::string(label.data, label.length) == name;
        lu_string_release(&label);
        if (match) {
            *out_index = i;
            return true;
        }
    }
    return false;
}

struct KeyState {
    int calls = 0;
    bool fail_on_second = false;
    bool oversize = false;
};

/** Custom synthetic key schema: 1-byte length + bytes. */
lu_status decode_custom_key(void* user_data, const uint8_t* data, size_t available,
                            size_t* consumed, lu_string* out_key_text, lu_error* error) {
    KeyState& state = *static_cast<KeyState*>(user_data);
    ++state.calls;
    if (state.fail_on_second && state.calls == 2) {
        if (error != nullptr) {
            error->code = LU_ERROR_MALFORMED_PROPERTY;
            std::strcpy(error->message, "custom key rejected");
        }
        return LU_ERROR_MALFORMED_PROPERTY;
    }
    if (data == nullptr || available < 1U)
        return LU_ERROR_MALFORMED_PROPERTY;
    const size_t length = data[0];
    if (state.oversize) {
        *consumed = available + 1U;
        return LU_OK;
    }
    if (length == 0U || length + 1U > available)
        return LU_ERROR_MALFORMED_PROPERTY;
    char* buffer = static_cast<char*>(std::malloc(length + 1U));
    if (buffer == nullptr)
        return LU_ERROR_INTERNAL;
    std::memcpy(buffer, data + 1U, length);
    buffer[length] = '\0';
    out_key_text->data = buffer;
    out_key_text->length = length;
    *consumed = length + 1U;
    return LU_OK;
}

void test_named_format_key_hook() {
    Owner p = make_package(522, 1018, false, -1);
    if (!p)
        return;
    for (const bool swapped : {false, true}) {
        p->package.summary.versions.ue4 = 522;
        p->package.summary.versions.ue5 = 1018;
        p->package.summary.byte_swapped = swapped;
        p->package.byte_swapped = swapped;
        std::vector<uint8_t> value;
        word(value, 0U, swapped);
        value.push_back(1U); /* NamedFormat */
        base_text(value, "Fmt", swapped);
        word(value, 2U, swapped);
        value.push_back(3U);
        value.insert(value.end(), {'k', 'e', 'y'});
        value.push_back(0U);
        u64(value, 42U, swapped);
        value.push_back(1U);
        value.push_back('A');
        value.push_back(4U);
        base_text(value, "Second", swapped);

        KeyState state;
        lu_ftext_named_format_hook hook{};
        hook.struct_size = sizeof(hook);
        hook.user_data = &state;
        hook.decode = decode_custom_key;
        lu_ftext_decode_gates g = gates();
        g.named_format_hook = &hook;
        lu_property_value* decoded = nullptr;
        size_t consumed = 0;
        lu_error error{};
        const lu_status status = lu_package_decode_ftext_value(p.get(), value.data(), value.size(),
                                                               &g, &decoded, &consumed, &error);
        if (status != LU_OK) {
            std::fprintf(stderr, "NamedFormat hook decode: %s\n", error.message);
        }
        CHECK(status == LU_OK && decoded != nullptr && consumed == value.size());
        CHECK(state.calls == 2);
        if (decoded != nullptr) {
            uint32_t args = 0;
            lu_value_node_info args_info{};
            CHECK(find_named(decoded, "Arguments", &args));
            CHECK(lu_property_value_get_node(decoded, args, &args_info, nullptr) == LU_OK &&
                  args_info.kind == LU_VALUE_ARRAY && args_info.element_count == 2U);
            uint32_t pair = 0;
            lu_value_node_info pair_info{};
            CHECK(find_type(decoded, "NamedFormatArgument", &pair, &pair_info));
            uint32_t key = 0;
            CHECK(find_type(decoded, "NamedFormatKey", &key, &pair_info));
            CHECK(pair_info.kind == LU_VALUE_UTF8_STRING);
            CHECK(get_string(decoded, key) == "key");
            CHECK(find_named(decoded, "Value", &key));
            CHECK(lu_property_value_get_node(decoded, key, &pair_info, nullptr) == LU_OK &&
                  pair_info.kind == LU_VALUE_STRUCT);
            lu_property_value_release(decoded);
            decoded = nullptr;
        }

        /* No hook: precise U-001 schema unresolved, output unchanged. */
        lu_ftext_decode_gates no_hook = gates();
        lu_property_value* sentinel = reinterpret_cast<lu_property_value*>(1);
        CHECK(lu_package_decode_ftext_value(p.get(), value.data(), value.size(), &no_hook,
                                            &sentinel, &consumed,
                                            nullptr) == LU_ERROR_SCHEMA_UNRESOLVED &&
              sentinel == reinterpret_cast<lu_property_value*>(1));

        /* Callback error propagates and releases any callback text. */
        KeyState failing;
        failing.fail_on_second = true;
        lu_ftext_named_format_hook fail_hook{};
        fail_hook.struct_size = sizeof(fail_hook);
        fail_hook.user_data = &failing;
        fail_hook.decode = decode_custom_key;
        lu_ftext_decode_gates fail_gates = gates();
        fail_gates.named_format_hook = &fail_hook;
        decoded = nullptr;
        CHECK(lu_package_decode_ftext_value(p.get(), value.data(), value.size(), &fail_gates,
                                            &decoded, &consumed,
                                            nullptr) == LU_ERROR_MALFORMED_PROPERTY &&
              decoded == nullptr);

        /* Oversize consumed is malformed. */
        KeyState oversize;
        oversize.oversize = true;
        lu_ftext_named_format_hook oversize_hook = hook;
        oversize_hook.user_data = &oversize;
        lu_ftext_decode_gates oversize_gates = gates();
        oversize_gates.named_format_hook = &oversize_hook;
        decoded = nullptr;
        CHECK(lu_package_decode_ftext_value(p.get(), value.data(), value.size(), &oversize_gates,
                                            &decoded, &consumed,
                                            nullptr) == LU_ERROR_MALFORMED_PROPERTY &&
              decoded == nullptr);

        /* Invalid hook descriptors are rejected. */
        lu_ftext_named_format_hook bad_hook = hook;
        bad_hook.struct_size = 1U;
        g.named_format_hook = &bad_hook;
        CHECK(lu_package_decode_ftext_value(p.get(), value.data(), value.size(), &g, &decoded,
                                            &consumed, nullptr) == LU_ERROR_INVALID_ARGUMENT);
        bad_hook.struct_size = sizeof(bad_hook);
        bad_hook.decode = nullptr;
        CHECK(lu_package_decode_ftext_value(p.get(), value.data(), value.size(), &g, &decoded,
                                            &consumed, nullptr) == LU_ERROR_INVALID_ARGUMENT);
    }
}

struct PayloadState {
    int calls = 0;
    bool reject = false;
};

/** Custom synthetic delegate payload: u32 magic, u64 scalar, u16 len, bytes. */
lu_status decode_custom_payload(void* user_data, const uint8_t* data, size_t available,
                                lu_delegate_payload_value* out_value, size_t* consumed,
                                lu_error* error) {
    PayloadState& state = *static_cast<PayloadState*>(user_data);
    ++state.calls;
    if (state.reject) {
        if (error != nullptr) {
            error->code = LU_ERROR_MALFORMED_PROPERTY;
            std::strcpy(error->message, "payload schema rejected");
        }
        return LU_ERROR_MALFORMED_PROPERTY;
    }
    if (data == nullptr || available < 14U)
        return LU_ERROR_MALFORMED_PROPERTY;
    auto read_u32 = [&](size_t at) {
        return static_cast<uint32_t>(data[at]) | (static_cast<uint32_t>(data[at + 1U]) << 8U) |
               (static_cast<uint32_t>(data[at + 2U]) << 16U) |
               (static_cast<uint32_t>(data[at + 3U]) << 24U);
    };
    if (read_u32(0) != 0xC0DE1234U)
        return LU_ERROR_MALFORMED_PROPERTY;
    uint64_t scalar = 0;
    for (size_t i = 0; i < 8; ++i)
        scalar |= static_cast<uint64_t>(data[4U + i]) << (8U * i);
    const uint16_t length = static_cast<uint16_t>(data[12]) | static_cast<uint16_t>(data[13] << 8U);
    if (14U + length > available)
        return LU_ERROR_MALFORMED_PROPERTY;
    std::string text(reinterpret_cast<const char*>(data + 14U), length);
    char* heap = static_cast<char*>(std::malloc(length + 1U));
    if (heap == nullptr)
        return LU_ERROR_INTERNAL;
    std::memcpy(heap, text.data(), length);
    heap[length] = '\0';
    out_value->schema_kind = 7U;
    out_value->scalar = scalar;
    out_value->text.data = heap;
    out_value->text.length = length;
    *consumed = 14U + length;
    return LU_OK;
}

std::vector<uint8_t> payload_bytes(uint64_t scalar, const std::string& text) {
    std::vector<uint8_t> out;
    word(out, 0xC0DE1234U);
    u64(out, scalar);
    u16(out, static_cast<uint16_t>(text.size()));
    out.insert(out.end(), text.begin(), text.end());
    return out;
}

void test_delegate_payload_hook() {
    Owner p = make_package(522, 1018, false, 262);
    if (!p)
        return;
    std::vector<uint8_t> record;
    word(record, 0U); /* object null */
    name(record, N_NONE);
    word(record, 1U); /* v262 bHasPayload */
    const std::vector<uint8_t> payload = payload_bytes(0x1122334455667788ULL, "Payload");
    record.insert(record.end(), payload.begin(), payload.end());

    PayloadState state;
    lu_delegate_payload_hook hook{};
    hook.struct_size = sizeof(hook);
    hook.user_data = &state;
    hook.decode = decode_custom_payload;
    lu_script_delegate_value out{};
    size_t consumed = 0;
    CHECK(lu_package_decode_script_delegate(p.get(), record.data(), record.size(), &hook, &out,
                                            &consumed, nullptr) == LU_OK &&
          consumed == record.size());
    CHECK(out.has_payload == 1U && out.payload_schema_kind == 7U &&
          out.payload_scalar == 0x1122334455667788ULL && out.payload_text.data != nullptr &&
          std::string(out.payload_text.data) == "Payload");
    lu_script_delegate_value_release(&out);

    /* No hook leaves the schema-dependent payload unresolved. */
    lu_script_delegate_value sentinel{};
    sentinel.struct_size = 77U;
    CHECK(lu_package_decode_script_delegate(p.get(), record.data(), record.size(), nullptr,
                                            &sentinel, &consumed,
                                            nullptr) == LU_ERROR_SCHEMA_UNRESOLVED &&
          sentinel.struct_size == 77U);

    /* Callback rejection propagates an error. */
    PayloadState reject;
    reject.reject = true;
    lu_delegate_payload_hook reject_hook = hook;
    reject_hook.user_data = &reject;
    lu_script_delegate_value untouched{};
    untouched.struct_size = 55U;
    CHECK(lu_package_decode_script_delegate(p.get(), record.data(), record.size(), &reject_hook,
                                            &untouched, &consumed,
                                            nullptr) == LU_ERROR_MALFORMED_PROPERTY &&
          untouched.struct_size == 55U);

    /* Invalid hook descriptor. */
    lu_delegate_payload_hook bad = hook;
    bad.struct_size = 1U;
    CHECK(lu_package_decode_script_delegate(p.get(), record.data(), record.size(), &bad, &out,
                                            &consumed, nullptr) == LU_ERROR_INVALID_ARGUMENT);

    /* v263 compact suffix form with payload and multicast list ownership. */
    p->package.summary.custom_versions.set(GFortnite, 263);
    std::vector<uint8_t> multicast;
    word(multicast, 2U);
    word(multicast, 1U); /* bound to export 0: non-compactable */
    name(multicast, N_SUFFIX);
    multicast.insert(multicast.end(), payload.begin(), payload.end());
    word(multicast, 0U); /* unbound: removed by load-time compaction */
    name(multicast, N_NONE);
    lu_delegate_list_value* list = nullptr;
    PayloadState list_state;
    lu_delegate_payload_hook list_hook = hook;
    list_hook.user_data = &list_state;
    CHECK(lu_package_decode_multicast_delegate(p.get(), multicast.data(), multicast.size(),
                                               &list_hook, &list, nullptr) == LU_OK &&
          list != nullptr);
    CHECK(lu_delegate_list_count(list) == 1U);
    const lu_script_delegate_value* entry = nullptr;
    CHECK(lu_delegate_list_get(list, 0, &entry, nullptr) == LU_OK && entry != nullptr &&
          entry->has_payload == 1U && entry->compact_payload_suffix == 1U &&
          entry->payload_text.data != nullptr &&
          std::string(entry->payload_text.data) == "Payload");
    CHECK(lu_delegate_list_get(list, 1, &entry, nullptr) == LU_ERROR_INVALID_ARGUMENT);
    lu_delegate_list_release(list);
    list = nullptr;
    CHECK(lu_package_decode_multicast_delegate(p.get(), multicast.data(), multicast.size(), nullptr,
                                               &list, nullptr) == LU_ERROR_SCHEMA_UNRESOLVED);
    CHECK(list == nullptr);
}

void test_argument_data_uint_width() {
    Owner p = make_package(522, 1018, false);
    if (!p)
        return;
    lu_ftext_decode_gates explicit_gates = gates();
    explicit_gates.argument_name_is_fstring = LU_FTEXT_GATE_PRESENT;
    explicit_gates.argument_data_has_variant_type = LU_FTEXT_GATE_PRESENT;
    explicit_gates.argument_data_int64_support = LU_FTEXT_GATE_PRESENT;
    std::vector<uint8_t> base;
    fstring(base, "Arg");
    base.push_back(1U); /* UInt */
    std::vector<uint8_t> bytes32 = base;
    word(bytes32, 0x11223344U);
    explicit_gates.argument_data_uint64_support = LU_FTEXT_GATE_ABSENT;
    lu_property_value* decoded = nullptr;
    size_t consumed = 0;
    CHECK(lu_package_decode_ftext_argument_data(p.get(), bytes32.data(), bytes32.size(),
                                                &explicit_gates, &decoded, &consumed,
                                                nullptr) == LU_OK &&
          decoded != nullptr);
    if (decoded != nullptr) {
        bool saw_u32 = false;
        for (uint32_t i = 0; i < lu_property_value_node_count(decoded); ++i) {
            lu_value_node_info info{};
            if (lu_property_value_get_node(decoded, i, &info, nullptr) == LU_OK &&
                info.kind == LU_VALUE_UINT32 && info.numeric.value.u32 == 0x11223344U)
                saw_u32 = true;
        }
        CHECK(saw_u32);
        lu_property_value_release(decoded);
        decoded = nullptr;
    }
    std::vector<uint8_t> bytes64 = base;
    u64(bytes64, 0x1122334455667788ULL);
    explicit_gates.argument_data_uint64_support = LU_FTEXT_GATE_PRESENT;
    CHECK(lu_package_decode_ftext_argument_data(p.get(), bytes64.data(), bytes64.size(),
                                                &explicit_gates, &decoded, &consumed,
                                                nullptr) == LU_OK &&
          decoded != nullptr);
    if (decoded != nullptr) {
        bool saw_u64 = false;
        for (uint32_t i = 0; i < lu_property_value_node_count(decoded); ++i) {
            lu_value_node_info info{};
            if (lu_property_value_get_node(decoded, i, &info, nullptr) == LU_OK &&
                info.kind == LU_VALUE_UINT64 && info.numeric.value.u64 == 0x1122334455667788ULL)
                saw_u64 = true;
        }
        CHECK(saw_u64);
        lu_property_value_release(decoded);
        decoded = nullptr;
    }
    explicit_gates.argument_data_uint64_support = LU_FTEXT_GATE_AUTO;
    CHECK(lu_package_decode_ftext_argument_data(p.get(), bytes64.data(), bytes64.size(),
                                                &explicit_gates, &decoded, &consumed,
                                                nullptr) == LU_ERROR_SCHEMA_UNRESOLVED &&
          decoded == nullptr);
}

void test_remaining_histories_and_options() {
    Owner p = make_package(522, 1018, false, -1);
    if (!p)
        return;
    auto decode_history = [&](const std::vector<uint8_t>& value, bool swapped, int8_t history,
                              bool with_currency = false) {
        p->package.summary.byte_swapped = swapped;
        p->package.byte_swapped = swapped;
        lu_ftext_decode_gates g = gates();
        if (with_currency)
            g.currency_code_present = LU_FTEXT_GATE_PRESENT;
        lu_property_value* decoded = nullptr;
        size_t consumed = 0;
        const lu_status status = lu_package_decode_ftext_value(p.get(), value.data(), value.size(),
                                                               &g, &decoded, &consumed, nullptr);
        if (status != LU_OK || decoded == nullptr || consumed != value.size())
            return false;
        lu_value_node_info info{};
        const bool ok = lu_property_value_get_node(decoded, 0U, &info, nullptr) == LU_OK &&
                        info.kind == LU_VALUE_TEXT && info.text_history == history;
        lu_property_value_release(decoded);
        return ok;
    };
    for (const bool swapped : {false, true}) {
        std::vector<uint8_t> value;
        /* Base */
        base_text(value, "B", swapped);
        CHECK(decode_history(value, swapped, 0));
        /* OrderedFormat */
        value.clear();
        word(value, 0U, swapped);
        value.push_back(2U);
        base_text(value, "Fmt", swapped);
        word(value, 1U, swapped);
        value.push_back(0U);
        u64(value, 9U, swapped);
        CHECK(decode_history(value, swapped, 2));
        /* AsNumber / AsPercent */
        for (const uint8_t history : {uint8_t{4U}, uint8_t{5U}}) {
            value.clear();
            word(value, 0U, swapped);
            value.push_back(history);
            value.push_back(0U);
            u64(value, 5U, swapped);
            word(value, 0U, swapped);
            fstring(value, "en", swapped);
            CHECK(decode_history(value, swapped, static_cast<int8_t>(history)));
        }
        /* AsCurrency */
        value.clear();
        word(value, 0U, swapped);
        value.push_back(6U);
        fstring(value, "USD", swapped);
        value.push_back(0U);
        u64(value, 5U, swapped);
        word(value, 0U, swapped);
        fstring(value, "en", swapped);
        CHECK(decode_history(value, swapped, 6, true));
        /* AsDate / AsTime / AsDateTime */
        value.clear();
        word(value, 0U, swapped);
        value.push_back(7U);
        u64(value, 100U, swapped);
        value.push_back(1U);
        fstring(value, "UTC", swapped);
        fstring(value, "en", swapped);
        CHECK(decode_history(value, swapped, 7));
        value.clear();
        word(value, 0U, swapped);
        value.push_back(8U);
        u64(value, 100U, swapped);
        value.push_back(2U);
        fstring(value, "UTC", swapped);
        fstring(value, "en", swapped);
        CHECK(decode_history(value, swapped, 8));
        value.clear();
        word(value, 0U, swapped);
        value.push_back(9U);
        u64(value, 100U, swapped);
        value.push_back(1U);
        value.push_back(2U);
        fstring(value, "UTC", swapped);
        fstring(value, "en", swapped);
        CHECK(decode_history(value, swapped, 9));
        /* Transform */
        value.clear();
        word(value, 0U, swapped);
        value.push_back(10U);
        base_text(value, "Src", swapped);
        value.push_back(1U);
        CHECK(decode_history(value, swapped, 10));
        /* StringTableEntry */
        value.clear();
        word(value, 0U, swapped);
        value.push_back(11U);
        name(value, N_FUNC, swapped);
        fstring(value, "Key", swapped);
        CHECK(decode_history(value, swapped, 11));
        /* TextGenerator */
        value.clear();
        word(value, 0U, swapped);
        value.push_back(12U);
        name(value, N_FUNC, swapped);
        word(value, 3U, swapped);
        value.insert(value.end(), {1U, 2U, 3U});
        CHECK(decode_history(value, swapped, 12));
    }

    /* Standalone NumberFormattingOptions both endian + malformed coverage. */
    for (const bool swapped : {false, true}) {
        p->package.byte_swapped = swapped;
        std::vector<uint8_t> options;
        word(options, 1U, swapped);
        word(options, 1U, swapped);
        options.push_back(6U);
        word(options, 1U, swapped);
        word(options, 2U, swapped);
        word(options, 3U, swapped);
        word(options, 4U, swapped);
        lu_number_formatting_options decoded{};
        size_t consumed = 0;
        CHECK(lu_ftext_decode_number_formatting_options(p.get(), options.data(), options.size(), 1U,
                                                        &decoded, &consumed, nullptr) == LU_OK &&
              consumed == options.size() && decoded.always_sign == 1U &&
              decoded.use_grouping == 1U && decoded.rounding_mode == 6U &&
              decoded.minimum_integral_digits == 1U && decoded.maximum_fractional_digits == 4U);
        std::vector<uint8_t> bad_rounding = options;
        bad_rounding[8] = 7U;
        CHECK(lu_ftext_decode_number_formatting_options(
                  p.get(), bad_rounding.data(), bad_rounding.size(), 1U, &decoded, &consumed,
                  nullptr) == LU_ERROR_MALFORMED_PROPERTY);
        std::vector<uint8_t> bad_bool = options;
        bad_bool[0] = 2U;
        CHECK(lu_ftext_decode_number_formatting_options(p.get(), bad_bool.data(), bad_bool.size(),
                                                        1U, &decoded, &consumed,
                                                        nullptr) == LU_ERROR_MALFORMED_PROPERTY);
        CHECK(lu_ftext_decode_number_formatting_options(
                  p.get(), options.data(), options.size() - 2U, 1U, &decoded, &consumed, nullptr) ==
              LU_ERROR_MALFORMED_PROPERTY);
    }
}

void test_get_ftext_property_value() {
    Owner p = make_package(522, 1018, false, -1);
    if (!p)
        return;
    std::vector<uint8_t> stream{0x91};
    const size_t begin = stream.size();
    stream.push_back(0); /* class control */
    name(stream, N_REF);
    name(stream, N_TEXT_PROP);
    word(stream, 0); /* no type children */
    std::vector<uint8_t> value;
    base_text(value, "Hi");
    word(stream, static_cast<uint32_t>(value.size()));
    stream.push_back(0);
    stream.insert(stream.end(), value.begin(), value.end());
    name(stream, N_NONE);
    const size_t end = stream.size();
    word(stream, 0); /* lazy annotation absent */
    stream.push_back(0x9e);
    lu_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_HOLDER;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = static_cast<int64_t>(begin);
    entry.script_serialization_end_offset = static_cast<int64_t>(end);
    uint32_t export_index = 0;
    CHECK(lu_package_add_export(p.get(), &entry, stream.data(), stream.size(), &export_index,
                                nullptr) == LU_OK);
    const lu_tagged_stream_range range{begin, end - begin, export_index, 1};
    lu_property_value* decoded = nullptr;
    lu_error error{};
    CHECK(lu_package_get_ftext_property_value(p.get(), &range, 0U, nullptr, &decoded, &error) ==
              LU_OK &&
          decoded != nullptr);
    if (decoded != nullptr) {
        lu_value_node_info info{};
        CHECK(lu_property_value_get_node(decoded, 0U, &info, nullptr) == LU_OK &&
              info.kind == LU_VALUE_TEXT && info.text_history == 0);
        lu_string label{};
        CHECK(lu_property_value_get_property_name(decoded, 0U, &label, nullptr) == LU_OK);
        CHECK(std::string(label.data, label.length) == "Ref");
        lu_string_release(&label);
        lu_property_value_release(decoded);
    }
}

void test_flag_masking_diagnostics() {
    Owner p = make_package(522, 1018, false, -1);
    if (!p)
        return;
    std::vector<uint8_t> value;
    word(value, 0x1dU);  /* transient, converted, immutable, initialized-from-string */
    value.push_back(0U); /* Base */
    fstring(value, "");
    fstring(value, "");
    fstring(value, "Text");
    lu_ftext_decode_gates g = gates();
    lu_property_value* decoded = nullptr;
    size_t consumed = 0;
    CHECK(lu_package_decode_ftext_value(p.get(), value.data(), value.size(), &g, &decoded,
                                        &consumed, nullptr) == LU_OK &&
          decoded != nullptr);
    if (decoded != nullptr) {
        lu_value_node_info info{};
        CHECK(lu_property_value_get_node(decoded, 0U, &info, nullptr) == LU_OK &&
              info.kind == LU_VALUE_TEXT && info.text_flags == 0x1dU);
        CHECK(lu_property_value_diagnostic_count(decoded) > 0U);
        lu_severity severity = LU_SEVERITY_ERROR;
        lu_string message{};
        CHECK(lu_property_value_get_diagnostic(decoded, 0U, &severity, &message, nullptr) == LU_OK);
        CHECK(severity == LU_SEVERITY_INFO &&
              std::string(message.data, message.length).find("stored flags 29") !=
                  std::string::npos &&
              std::string(message.data, message.length).find("mask save-only bits to 9") !=
                  std::string::npos);
        lu_string_release(&message);
        lu_property_value_release(decoded);
    }
    uint32_t masked = 0;
    CHECK(lu_ftext_mask_save_only_flags(0x1dU, &masked, nullptr) == LU_OK && masked == 0x09U);
}
} // namespace

int main() {
    test_named_format_key_hook();
    test_delegate_payload_hook();
    test_argument_data_uint_width();
    test_remaining_histories_and_options();
    test_get_ftext_property_value();
    test_flag_masking_diagnostics();
    return Failures == 0 ? 0 : 1;
}
