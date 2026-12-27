// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/ftext.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "support/package/version_gate_fixture.h"

namespace {

using version_gate_test::Fixture;
using version_gate_test::PackageOwner;
using version_gate_test::status_is_malformed;

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint32_t kNField = 6U;
constexpr std::uint32_t kNTextProperty = 7U;
constexpr std::uint32_t kPreHistoryVersion = 367U;
constexpr std::uint32_t kHistoryVersion = 368U;
constexpr std::uint32_t kPreDateTimeZoneVersion = 421U;
constexpr std::uint32_t kDateTimeZoneVersion = 422U;
constexpr std::uint32_t kCurrentUe5Version = 1018U;
constexpr std::uint8_t kHistoryNone = 0xFFU;
constexpr std::uint8_t kHistoryBase = 0U;
constexpr std::uint8_t kHistoryAsDate = 7U;
constexpr std::int64_t kSampleTicks = 1234;
constexpr std::uint8_t kDateStyleShort = 1U;

const std::vector<std::string> GNames = {
    "None", "/Script/CoreUObject", "Package", "Class", "Object", "Asset", "Field", "TextProperty"};

/** Fills a gate structure with auto defaults and the current ABI size. */
uasset_ftext_decode_gates make_gates() {
    uasset_ftext_decode_gates gates{};
    gates.struct_size = static_cast<std::uint32_t>(sizeof(gates));
    return gates;
}

/** Appends an ANSI FString using the support fixture's byte order helpers. */
void put_fstring(std::vector<std::uint8_t>& out, const std::string& text, bool swapped) {
    version_gate_test::put_fstring_ansi(out, text, swapped);
}

/** Appends a UTF-16 FString with the archive byte order applied per code unit. */
void put_utf16_fstring(std::vector<std::uint8_t>& out, const std::u16string& text, bool swapped) {
    version_gate_test::put_i32(out, -static_cast<std::int32_t>(text.size() + 1U), swapped);
    for (const char16_t unit : text) {
        const std::uint16_t value = static_cast<std::uint16_t>(unit);
        if (swapped) {
            out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
            out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        } else {
            out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
            out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        }
    }
    out.push_back(0U);
    out.push_back(0U);
}

/** Builds a modern TextProperty tag stream carrying the supplied value bytes. */
std::vector<std::uint8_t> make_text_property_stream(const std::vector<std::uint8_t>& value,
                                                    bool swapped) {
    std::vector<std::uint8_t> stream;
    version_gate_test::put_name(stream, kNField, swapped);
    version_gate_test::put_name(stream, kNTextProperty, swapped);
    version_gate_test::put_i32(stream, 0, swapped);
    version_gate_test::put_i32(stream, static_cast<std::int32_t>(value.size()), swapped);
    stream.push_back(0U);
    stream.insert(stream.end(), value.begin(), value.end());
    version_gate_test::put_name(stream, 0U, swapped);
    return stream;
}

/** Copies one node's resolved field name into a string. */
std::string property_name(const uasset_property_value* value, std::uint32_t index) {
    uasset_string text{};
    if (uasset_property_value_get_property_name(value, index, &text, nullptr) != UASSET_OK) {
        return {};
    }
    std::string result(text.data, text.length);
    uasset_string_release(&text);
    return result;
}

/** Copies one string node's decoded text into a string. */
std::string string_value(const uasset_property_value* value, std::uint32_t index) {
    uasset_string text{};
    if (uasset_property_value_get_string(value, index, &text, nullptr) != UASSET_OK) {
        return {};
    }
    std::string result(text.data, text.length);
    uasset_string_release(&text);
    return result;
}

/** Finds a direct child by field name using the parent's first-child chain. */
bool find_child(const uasset_property_value* value, std::uint32_t parent, const char* name,
                std::uint32_t& out_index, uasset_value_node_info& out_info) {
    uasset_value_node_info parent_info{};
    parent_info.struct_size = static_cast<std::uint32_t>(sizeof(parent_info));
    if (uasset_property_value_get_node(value, parent, &parent_info, nullptr) != UASSET_OK) {
        return false;
    }
    std::uint32_t child = parent_info.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info info{};
        info.struct_size = static_cast<std::uint32_t>(sizeof(info));
        if (uasset_property_value_get_node(value, child, &info, nullptr) != UASSET_OK) {
            return false;
        }
        if (property_name(value, child) == name) {
            out_index = child;
            out_info = info;
            return true;
        }
        child = info.next_sibling;
    }
    return false;
}

/** Decodes one FText buffer directly with explicit gates. */
uasset_status decode_direct(const PackageOwner& owner, const std::vector<std::uint8_t>& bytes,
                            const uasset_ftext_decode_gates& gates, uasset_property_value** out,
                            std::size_t* consumed) {
    return uasset_package_decode_ftext_value(owner.get(), bytes.data(), bytes.size(), &gates, out,
                                             consumed, nullptr);
}

/** Decodes the first property of a fixture with exact Size consumption. */
uasset_status decode_property(const Fixture& fixture, uasset_property_value** out) {
    return uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, out,
                                                nullptr);
}

/** Checks the UTF-16 legacy source-only payload at UE4 367. */
void verify_pre_history_layout(bool swapped) {
    PackageOwner package =
        version_gate_test::make_package(GNames, kPreHistoryVersion, kCurrentUe5Version, swapped);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::vector<std::uint8_t> source_only;
    put_utf16_fstring(source_only, u"Hi\u03a9", swapped);
    uasset_ftext_decode_gates gates = make_gates();
    gates.legacy_namespace_key = UASSET_FTEXT_GATE_ABSENT;
    uasset_property_value* value = nullptr;
    std::size_t consumed = 0U;
    CHECK(decode_direct(package, source_only, gates, &value, &consumed) == UASSET_OK &&
          value != nullptr && consumed == source_only.size());
    if (value != nullptr) {
        uasset_value_node_info root{};
        root.struct_size = static_cast<std::uint32_t>(sizeof(root));
        CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK);
        CHECK(root.kind == UASSET_VALUE_TEXT && root.has_text_history == 0U &&
              root.child_count == 1U);
        std::uint32_t source_index = UASSET_VALUE_NO_INDEX;
        uasset_value_node_info source_info{};
        CHECK(find_child(value, 0U, "SourceStringToImplantIntoHistory", source_index, source_info));
        CHECK(source_info.kind == UASSET_VALUE_FSTRING &&
              source_info.string_form == UASSET_VALUE_STRING_FORM_UTF16 &&
              source_info.string_units == 3U);
        CHECK(string_value(value, source_index) == "Hi\xCE\xA9");
        uasset_property_value_release(value);
        value = nullptr;
    }

    std::vector<std::uint8_t> with_keys;
    put_fstring(with_keys, "Hi", swapped);
    put_fstring(with_keys, "NS", swapped);
    put_fstring(with_keys, "KEY", swapped);
    gates.legacy_namespace_key = UASSET_FTEXT_GATE_PRESENT;
    CHECK(decode_direct(package, with_keys, gates, &value, &consumed) == UASSET_OK &&
          value != nullptr && consumed == with_keys.size());
    if (value != nullptr) {
        std::uint32_t index = UASSET_VALUE_NO_INDEX;
        uasset_value_node_info info{};
        CHECK(find_child(value, 0U, "Namespace", index, info));
        CHECK(string_value(value, index) == "NS");
        CHECK(find_child(value, 0U, "Key", index, info));
        CHECK(string_value(value, index) == "KEY");
        CHECK(find_child(value, 0U, "SourceStringToImplantIntoHistory", index, info));
        CHECK(string_value(value, index) == "Hi");
        uasset_property_value_release(value);
        value = nullptr;
    }

    std::vector<std::uint8_t> truncated = source_only;
    truncated.pop_back();
    gates.legacy_namespace_key = UASSET_FTEXT_GATE_ABSENT;
    const uasset_status truncated_status =
        decode_direct(package, truncated, gates, &value, &consumed);
    CHECK(status_is_malformed(truncated_status) && value == nullptr);
}

/** Builds a history-bearing Base FText value. */
std::vector<std::uint8_t> make_base_history_value(bool swapped) {
    std::vector<std::uint8_t> bytes;
    version_gate_test::put_u32(bytes, 0U, swapped);
    bytes.push_back(kHistoryBase);
    put_fstring(bytes, "NS", swapped);
    put_fstring(bytes, "KEY", swapped);
    put_fstring(bytes, "Val", swapped);
    return bytes;
}

/** Checks the modern history payload at UE4 368 via direct and tagged paths. */
void verify_history_layout(bool swapped) {
    const std::vector<std::uint8_t> modern = make_base_history_value(swapped);
    PackageOwner old_package =
        version_gate_test::make_package(GNames, kPreHistoryVersion, kCurrentUe5Version, swapped);
    CHECK(old_package != nullptr);
    if (old_package != nullptr) {
        uasset_ftext_decode_gates gates = make_gates();
        gates.legacy_namespace_key = UASSET_FTEXT_GATE_ABSENT;
        uasset_property_value* value = nullptr;
        std::size_t consumed = 0U;
        CHECK(decode_direct(old_package, modern, gates, &value, &consumed) == UASSET_OK &&
              value != nullptr);
        if (value != nullptr) {
            CHECK(consumed < modern.size());
            uasset_value_node_info root{};
            root.struct_size = static_cast<std::uint32_t>(sizeof(root));
            CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK);
            CHECK(root.kind == UASSET_VALUE_TEXT && root.has_text_history == 0U);
            uasset_property_value_release(value);
        }
    }

    PackageOwner package =
        version_gate_test::make_package(GNames, kHistoryVersion, kCurrentUe5Version, swapped);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_ftext_decode_gates gates = make_gates();
    uasset_property_value* value = nullptr;
    std::size_t consumed = 0U;
    CHECK(decode_direct(package, modern, gates, &value, &consumed) == UASSET_OK &&
          value != nullptr && consumed == modern.size());
    if (value != nullptr) {
        uasset_value_node_info root{};
        root.struct_size = static_cast<std::uint32_t>(sizeof(root));
        CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK);
        CHECK(root.kind == UASSET_VALUE_TEXT && root.has_text_history != 0U &&
              root.text_history == static_cast<std::int8_t>(kHistoryBase) &&
              root.child_count == 3U);
        std::uint32_t index = UASSET_VALUE_NO_INDEX;
        uasset_value_node_info info{};
        CHECK(find_child(value, 0U, "Namespace", index, info));
        CHECK(string_value(value, index) == "NS");
        CHECK(find_child(value, 0U, "Key", index, info));
        CHECK(string_value(value, index) == "KEY");
        CHECK(find_child(value, 0U, "SourceString", index, info));
        CHECK(string_value(value, index) == "Val");
        uasset_property_value_release(value);
        value = nullptr;
    }

    Fixture fixture =
        version_gate_test::make_fixture(GNames, make_text_property_stream(modern, swapped),
                                        kHistoryVersion, kCurrentUe5Version, swapped);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner != nullptr) {
        CHECK(decode_property(fixture, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            root.struct_size = static_cast<std::uint32_t>(sizeof(root));
            CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK);
            CHECK(root.kind == UASSET_VALUE_TEXT && root.has_text_history != 0U &&
                  root.text_history == static_cast<std::int8_t>(kHistoryBase));
            uasset_property_value_release(value);
            value = nullptr;
        }
    }

    std::vector<std::uint8_t> truncated = modern;
    truncated.pop_back();
    const uasset_status truncated_status =
        decode_direct(package, truncated, gates, &value, &consumed);
    CHECK(status_is_malformed(truncated_status) && value == nullptr);
}

/** Builds an FText value with a None history and no optional marker absent. */
std::vector<std::uint8_t> make_empty_history_value(bool swapped) {
    std::vector<std::uint8_t> bytes;
    version_gate_test::put_u32(bytes, 0U, swapped);
    bytes.push_back(kHistoryNone);
    return bytes;
}

/** Builds an AsDate history layout with or without the 422 timezone string. */
std::vector<std::uint8_t> make_as_date_value(bool swapped, bool include_timezone) {
    std::vector<std::uint8_t> bytes;
    version_gate_test::put_u32(bytes, 0U, swapped);
    bytes.push_back(kHistoryAsDate);
    version_gate_test::put_i64(bytes, kSampleTicks, swapped);
    bytes.push_back(kDateStyleShort);
    if (include_timezone) {
        put_fstring(bytes, "UTC", swapped);
    }
    put_fstring(bytes, "en", swapped);
    return bytes;
}

/** Checks the 421/422 AsDate timezone gate via direct and tagged paths. */
void verify_date_timezone_layout(bool swapped) {
    PackageOwner pre = version_gate_test::make_package(GNames, kPreDateTimeZoneVersion,
                                                       kCurrentUe5Version, swapped);
    PackageOwner at =
        version_gate_test::make_package(GNames, kDateTimeZoneVersion, kCurrentUe5Version, swapped);
    CHECK(pre != nullptr && at != nullptr);
    if (pre == nullptr || at == nullptr) {
        return;
    }
    const std::vector<std::uint8_t> without_zone = make_as_date_value(swapped, false);
    const std::vector<std::uint8_t> with_zone = make_as_date_value(swapped, true);
    uasset_ftext_decode_gates gates = make_gates();
    uasset_property_value* value = nullptr;
    std::size_t consumed = 0U;

    CHECK(decode_direct(pre, without_zone, gates, &value, &consumed) == UASSET_OK &&
          value != nullptr && consumed == without_zone.size());
    if (value != nullptr) {
        uasset_value_node_info root{};
        root.struct_size = static_cast<std::uint32_t>(sizeof(root));
        CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK);
        CHECK(root.kind == UASSET_VALUE_TEXT && root.has_text_history != 0U &&
              root.text_history == static_cast<std::int8_t>(kHistoryAsDate) &&
              root.child_count == 3U);
        std::uint32_t index = UASSET_VALUE_NO_INDEX;
        uasset_value_node_info info{};
        CHECK(find_child(value, 0U, "SourceDateTime", index, info));
        CHECK(info.kind == UASSET_VALUE_INT64 && info.numeric.value.i64 == kSampleTicks);
        CHECK(find_child(value, 0U, "DateStyle", index, info));
        CHECK(info.kind == UASSET_VALUE_INT8 &&
              info.numeric.value.i8 == static_cast<std::int8_t>(kDateStyleShort));
        CHECK(find_child(value, 0U, "CultureName", index, info));
        CHECK(string_value(value, index) == "en");
        CHECK(!find_child(value, 0U, "TimeZone", index, info));
        uasset_property_value_release(value);
        value = nullptr;
    }

    CHECK(decode_direct(at, without_zone, gates, &value, &consumed) != UASSET_OK &&
          value == nullptr);

    CHECK(decode_direct(at, with_zone, gates, &value, &consumed) == UASSET_OK && value != nullptr &&
          consumed == with_zone.size());
    if (value != nullptr) {
        uasset_value_node_info root{};
        root.struct_size = static_cast<std::uint32_t>(sizeof(root));
        CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK);
        CHECK(root.kind == UASSET_VALUE_TEXT && root.child_count == 4U);
        std::uint32_t index = UASSET_VALUE_NO_INDEX;
        uasset_value_node_info info{};
        CHECK(find_child(value, 0U, "TimeZone", index, info));
        CHECK(string_value(value, index) == "UTC");
        CHECK(find_child(value, 0U, "CultureName", index, info));
        CHECK(string_value(value, index) == "en");
        uasset_property_value_release(value);
        value = nullptr;
    }

    CHECK(decode_direct(pre, with_zone, gates, &value, &consumed) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        CHECK(consumed < with_zone.size());
        uasset_property_value_release(value);
        value = nullptr;
    }

    Fixture pre_fixture =
        version_gate_test::make_fixture(GNames, make_text_property_stream(with_zone, swapped),
                                        kPreDateTimeZoneVersion, kCurrentUe5Version, swapped);
    CHECK(pre_fixture.owner != nullptr);
    if (pre_fixture.owner != nullptr) {
        CHECK(status_is_malformed(decode_property(pre_fixture, &value)) && value == nullptr);
    }

    Fixture at_fixture =
        version_gate_test::make_fixture(GNames, make_text_property_stream(with_zone, swapped),
                                        kDateTimeZoneVersion, kCurrentUe5Version, swapped);
    CHECK(at_fixture.owner != nullptr);
    if (at_fixture.owner != nullptr) {
        CHECK(decode_property(at_fixture, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            std::uint32_t index = UASSET_VALUE_NO_INDEX;
            uasset_value_node_info info{};
            CHECK(find_child(value, 0U, "TimeZone", index, info));
            CHECK(string_value(value, index) == "UTC");
            uasset_property_value_release(value);
            value = nullptr;
        }
    }

    std::vector<std::uint8_t> truncated = with_zone;
    truncated.pop_back();
    const uasset_status truncated_status = decode_direct(at, truncated, gates, &value, &consumed);
    CHECK(status_is_malformed(truncated_status) && value == nullptr);

    const std::vector<std::uint8_t> empty = make_empty_history_value(swapped);
    CHECK(decode_direct(at, empty, gates, &value, &consumed) == UASSET_OK && value != nullptr &&
          consumed == empty.size());
    if (value != nullptr) {
        uasset_property_value_release(value);
    }
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        verify_pre_history_layout(swapped);
        verify_history_layout(swapped);
        verify_date_timezone_layout(swapped);
    }
    return GFailures == 0 ? 0 : 1;
}
