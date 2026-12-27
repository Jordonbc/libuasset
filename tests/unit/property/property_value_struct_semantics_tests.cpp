// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "support/property/property_value_semantics_fixture.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using namespace property_value_semantics;

void test_custom_unknown_structs() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        const libuasset::Package package = make_package(names, swapped, kModernUe5Version);
        const TypeNode custom_type = struct_type(N_MYSTRUCT, N_MYGAME);
        const TypeNode unknown_type = struct_type(N_UNKNOWN_STRUCT, N_MYGAME);
        {
            std::vector<std::uint8_t> value;
            append_terminator(value, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, custom_type, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_STRUCT &&
                      decoded->nodes[0].child_count == 0U &&
                      node_text(*decoded, decoded->nodes[0].name_text) == "MyStruct");
                const libuasset::Diagnostic* diagnostic =
                    find_diagnostic(*decoded, "not a known core layout");
                CHECK(diagnostic != nullptr);
                if (diagnostic != nullptr) {
                    CHECK(diagnostic->severity == libuasset::Severity::warning &&
                          diagnostic->path == "struct.identity" &&
                          diagnostic->limit == "known-core=false");
                }
            }
        }
        {
            std::vector<std::uint8_t> value;
            std::vector<std::uint8_t> field_value;
            append_i32(field_value, 5, swapped);
            append_modern_tag_bytes(value, swapped, N_FIELD, leaf_type(N_INT), 0U, field_value);
            append_terminator(value, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, custom_type, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_STRUCT &&
                      decoded->nodes[0].child_count == 1U);
                CHECK(decoded->nodes[1].kind == UASSET_VALUE_INT32 &&
                      decoded->nodes[1].numeric.value.i32 == 5 &&
                      decoded->nodes[1].role == UASSET_VALUE_ROLE_FIELD);
                CHECK(find_diagnostic(*decoded, "not a known core layout") != nullptr);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_terminator(value, swapped);
            value.push_back(0xAAU);
            value.push_back(0xBBU);
            value.push_back(0xCCU);
            value.push_back(0xDDU);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, unknown_type, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_UNKNOWN &&
                      decoded->nodes[0].value_size == value.size());
                const libuasset::Diagnostic* diagnostic =
                    find_diagnostic(*decoded, "preserved as opaque bytes");
                CHECK(diagnostic != nullptr);
                if (diagnostic != nullptr) {
                    CHECK(diagnostic->path == "property-value" &&
                          diagnostic->limit == "unknown-type=StructProperty");
                }
            }
        }
        {
            std::vector<std::uint8_t> value = {0x11U, 0x22U, 0x33U, 0x44U};
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, unknown_type, value.size(), kFlagBinaryOrNative);
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_UNKNOWN &&
                      decoded->nodes[0].value_size == value.size());
                CHECK(find_diagnostic(*decoded, "preserved as opaque bytes") != nullptr);
            }
        }
        {
            std::vector<std::uint8_t> value;
            std::vector<std::uint8_t> unknown_value = {0xAAU, 0xBBU, 0xCCU};
            append_modern_tag_bytes(value, swapped, N_FIELD, leaf_type(N_UNKNOWN_PROPERTY), 0U,
                                    unknown_value);
            append_terminator(value, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, custom_type, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_STRUCT &&
                      decoded->nodes[0].child_count == 1U);
                CHECK(decoded->nodes[1].kind == UASSET_VALUE_UNKNOWN &&
                      decoded->nodes[1].value_size == unknown_value.size() &&
                      decoded->nodes[1].role == UASSET_VALUE_ROLE_FIELD);
                CHECK(decoded->nodes[1].value_offset + 3U <= decoded->value_bytes.size());
                if (decoded->nodes[1].value_offset + 3U <= decoded->value_bytes.size()) {
                    CHECK(decoded->value_bytes[decoded->nodes[1].value_offset] == 0xAAU);
                }
                CHECK(find_diagnostic(*decoded, "preserved as opaque bytes") != nullptr);
                CHECK(find_diagnostic(*decoded, "not a known core layout") != nullptr);
            }
        }
        {
            std::vector<std::uint8_t> value = {0xAAU, 0xBBU, 0xCCU};
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, leaf_type(N_UNKNOWN_PROPERTY), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_UNKNOWN &&
                      decoded->nodes[0].value_size == value.size());
                const libuasset::Diagnostic* diagnostic =
                    find_diagnostic(*decoded, "preserved as opaque bytes");
                CHECK(diagnostic != nullptr);
                if (diagnostic != nullptr) {
                    CHECK(diagnostic->limit == "unknown-type=UnknownFutureProperty");
                }
            }
        }
    }
}

} // namespace

int main() {
    test_custom_unknown_structs();
    if (GFailures == 0) {
        std::printf("[PASS] unit.property_value_struct_semantics\n");
        return 0;
    }
    std::fprintf(stderr, "%d property struct semantics check(s) failed\n", GFailures);
    return 1;
}
