// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/property/property_value_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

enum legacy_name {
    N_FIELD = PV_FIRST,
    N_OPTIONAL,
    N_BYTE,
    N_BOOL,
    N_ENUM,
    N_OPTION,
    N_EVALUE,
    N_RUNNING
};

const char* const GNames[] = {"Field",        "OptionalProperty", "ByteProperty", "BoolProperty",
                              "EnumProperty", "OptionProperty",   "EValue",       "Running"};

constexpr std::uint32_t kLegacyUe5WithExtensions = 1011U;
constexpr std::uint32_t kOptionalPresent = 1U;
constexpr std::uint32_t kArrayIndexDefault = 0U;
constexpr std::uint8_t kLegacyBoolByte = 0U;
constexpr std::uint8_t kLegacyBoolFalse = 0U;
constexpr std::uint8_t kLegacyBoolTrue = 1U;
constexpr std::uint8_t kLegacyExtensionMask = 0U;
constexpr std::uint32_t kCoreEnumGateClosed = 1;
constexpr std::uint8_t kPlainByteValue = 0x7FU;

void append_word(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < sizeof(value); ++index) {
        out.push_back(static_cast<std::uint8_t>(value >> (8U * index)));
    }
}

void append_name(std::vector<std::uint8_t>& out, std::uint32_t index) {
    append_word(out, index);
    append_word(out, 0U);
}

void append_legacy_tag(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t type,
                       std::uint32_t size, bool has_extra, std::uint32_t extra,
                       bool has_extension) {
    append_name(out, name);
    append_name(out, type);
    append_word(out, size);
    append_word(out, kArrayIndexDefault);
    if (has_extra) {
        append_name(out, extra);
    }
    out.push_back(kLegacyBoolByte);
    if (has_extension) {
        out.push_back(kLegacyExtensionMask);
    }
}

std::vector<std::uint8_t> build_inner_tag(std::uint32_t inner_type, bool has_extra,
                                          std::uint32_t extra, std::uint32_t value_size) {
    std::vector<std::uint8_t> tag;
    append_legacy_tag(tag, N_FIELD, inner_type, value_size, has_extra, extra, true);
    return tag;
}

std::vector<std::uint8_t> build_legacy_bool_tag(std::uint8_t bool_value) {
    std::vector<std::uint8_t> tag;
    append_name(tag, N_FIELD);
    append_name(tag, N_BOOL);
    append_word(tag, 0U);
    append_word(tag, kArrayIndexDefault);
    tag.push_back(bool_value);
    tag.push_back(kLegacyBoolByte);
    tag.push_back(kLegacyExtensionMask);
    return tag;
}

std::vector<std::uint8_t> build_optional_stream(std::uint32_t declared_inner_type,
                                                const std::vector<std::uint8_t>& inner_tag,
                                                const std::vector<std::uint8_t>& inner_value) {
    std::vector<std::uint8_t> stream;
    const std::uint32_t value_size =
        static_cast<std::uint32_t>(sizeof(std::uint32_t) + inner_tag.size() + inner_value.size());
    append_legacy_tag(stream, N_FIELD, N_OPTIONAL, value_size, true, declared_inner_type, true);
    append_word(stream, kOptionalPresent);
    stream.insert(stream.end(), inner_tag.begin(), inner_tag.end());
    stream.insert(stream.end(), inner_value.begin(), inner_value.end());
    append_name(stream, PV_NONE);
    return stream;
}

pv_package make_fixture(const std::vector<std::uint8_t>& stream, bool enum_gate_closed) {
    std::vector<std::uint8_t> payload = stream;
    payload.push_back(0xE5U);
    pv_package fixture = pv_make_package(GNames, sizeof(GNames) / sizeof(GNames[0]), payload.data(),
                                         payload.size(), stream.size());
    if (fixture.package != nullptr) {
        fixture.package->package.summary.versions.ue5 = kLegacyUe5WithExtensions;
        if (enum_gate_closed) {
            fixture.package->package.summary.custom_versions.set(libuasset::kCoreObjectVersionKey,
                                                                 kCoreEnumGateClosed);
        }
    }
    return fixture;
}

std::vector<std::uint8_t> encoded_name(std::uint32_t index) {
    std::vector<std::uint8_t> out;
    append_name(out, index);
    return out;
}

void test_legacy_optional_plain_byte() {
    const std::vector<std::uint8_t> inner_tag = build_inner_tag(N_BYTE, true, PV_NONE, 1U);
    const std::vector<std::uint8_t> inner_value = {kPlainByteValue};
    const std::vector<std::uint8_t> stream = build_optional_stream(N_BYTE, inner_tag, inner_value);
    pv_package fixture = make_fixture(stream, false);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        pv_release(&fixture);
        return;
    }
    uasset_property_value* value = nullptr;
    CHECK(pv_child(&fixture, 0U, &value) == UASSET_OK && value != nullptr);
    uasset_value_node_info info{};
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_OPTIONAL &&
          (info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U && info.child_count == 1U);
    CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_UINT8 && info.byte_value == kPlainByteValue &&
          info.role == UASSET_VALUE_ROLE_OPTIONAL_VALUE && info.value_size == 1U);
    uasset_property_value_release(value);
    pv_release(&fixture);
}

void expect_preserved_unset(const std::vector<std::uint8_t>& stream, bool enum_gate_closed,
                            std::uint64_t expected_inner_bytes) {
    pv_package fixture = make_fixture(stream, enum_gate_closed);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        pv_release(&fixture);
        return;
    }
    uasset_property_value* value = nullptr;
    CHECK(pv_child(&fixture, 0U, &value) == UASSET_OK && value != nullptr);
    if (value == nullptr) {
        pv_release(&fixture);
        return;
    }
    uasset_value_node_info info{};
    CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_OPTIONAL &&
          (info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) == 0U &&
          (info.flags & UASSET_VALUE_FLAG_NORMALIZED_EMPTY) != 0U && info.child_count == 1U);
    CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_UNKNOWN && info.role == UASSET_VALUE_ROLE_OPTIONAL_VALUE &&
          info.value_size == expected_inner_bytes);
    CHECK(uasset_property_value_diagnostic_count(value) >= 1U);
    uasset_property_value_release(value);
    pv_release(&fixture);
}

void test_legacy_optional_bool_destination_mismatch() {
    for (const std::uint8_t bool_value : {kLegacyBoolFalse, kLegacyBoolTrue}) {
        const std::vector<std::uint8_t> inner_tag = build_legacy_bool_tag(bool_value);
        const std::vector<std::uint8_t> inner_value;
        const std::vector<std::uint8_t> stream =
            build_optional_stream(N_BYTE, inner_tag, inner_value);
        expect_preserved_unset(stream, false, inner_value.size());
    }
}

void test_legacy_optional_enums_and_byte_backed_enum() {
    const std::vector<std::uint8_t> running = encoded_name(N_RUNNING);
    const std::vector<std::uint8_t> enum_backed_byte_tag =
        build_inner_tag(N_BYTE, true, N_EVALUE, static_cast<std::uint32_t>(running.size()));
    pv_package byte_fixture =
        make_fixture(build_optional_stream(N_BYTE, enum_backed_byte_tag, running), false);
    CHECK(byte_fixture.package != nullptr);
    if (byte_fixture.package != nullptr) {
        uasset_property_value* value = nullptr;
        CHECK(pv_child(&byte_fixture, 0U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info info{};
            CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
            CHECK(info.kind == UASSET_VALUE_OPTIONAL &&
                  (info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U &&
                  info.child_count == 1U);
            CHECK(uasset_property_value_get_node(value, 1U, &info, nullptr) == UASSET_OK);
            CHECK(info.kind == UASSET_VALUE_ENUM && info.has_name_ref &&
                  info.name_ref.index == (int32_t)N_RUNNING &&
                  info.role == UASSET_VALUE_ROLE_OPTIONAL_VALUE && info.value_size == 8U);
            uasset_property_value_release(value);
        }
        pv_release(&byte_fixture);
    }

    const std::vector<std::uint8_t> enum_tag =
        build_inner_tag(N_ENUM, true, N_EVALUE, static_cast<std::uint32_t>(running.size()));
    expect_preserved_unset(build_optional_stream(N_ENUM, enum_tag, running), true, running.size());

    const std::vector<std::uint8_t> option_payload = {0xAAU, 0xBBU, 0xCCU};
    const std::vector<std::uint8_t> option_tag = build_inner_tag(
        N_OPTION, false, PV_NONE, static_cast<std::uint32_t>(option_payload.size()));
    expect_preserved_unset(build_optional_stream(N_OPTION, option_tag, option_payload), false,
                           option_payload.size());
}

void test_legacy_optional_node_budget_propagates() {
    const std::vector<std::uint8_t> inner_tag = build_inner_tag(N_BYTE, true, PV_NONE, 1U);
    const std::vector<std::uint8_t> inner_value = {kPlainByteValue};
    const std::vector<std::uint8_t> stream = build_optional_stream(N_BYTE, inner_tag, inner_value);
    pv_package fixture = make_fixture(stream, false);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        pv_release(&fixture);
        return;
    }
    fixture.package->package.limits.max_value_nodes = 1U;
    uasset_property_value* value = nullptr;
    uasset_error error{};
    const uasset_status status =
        uasset_package_decode_property_value(fixture.package, &fixture.range, 0U, &value, &error);
    CHECK(status == UASSET_ERROR_UNSUPPORTED_OPERATION && value == nullptr);
    CHECK(std::string(error.limit) == "max_value_nodes");
    fixture.package->package.limits.max_value_nodes = 2U;
    CHECK(uasset_package_decode_property_value(fixture.package, &fixture.range, 0U, &value,
                                               nullptr) == UASSET_OK &&
          value != nullptr);
    uasset_property_value_release(value);
    pv_release(&fixture);
}

} // namespace

int main() {
    test_legacy_optional_plain_byte();
    test_legacy_optional_bool_destination_mismatch();
    test_legacy_optional_enums_and_byte_backed_enum();
    test_legacy_optional_node_budget_propagates();
    if (GFailures == 0) {
        std::printf("[PASS] unit.property_value_legacy_optional\n");
        return 0;
    }
    std::fprintf(stderr, "%d legacy optional check(s) failed\n", GFailures);
    return 1;
}
