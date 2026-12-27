// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/export_prefix.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_CLASS,
    N_OBJECT,
    N_ENGINE,
    N_UNKNOWN_DERIVED,
    N_HEALTH,
    N_INT_PROPERTY,
    N_ASSET,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None",   "/Script/CoreUObject", "Class",
                                     "Object", "/Script/Engine",      "UnknownDerived",
                                     "Health", "IntProperty",         "Asset"};

constexpr std::uint32_t GClassDefaultObjectFlag = 0x10U;
constexpr std::uint32_t GModernTagValue = 0x12345678U;
constexpr std::uint8_t GPrefixByte0 = 0xA1U;
constexpr std::uint8_t GPrefixByte1 = 0xB2U;
constexpr std::uint8_t GPrefixByte2 = 0xC3U;
constexpr std::uint8_t GTailByte0 = 0xDEU;
constexpr std::uint8_t GTailByte1 = 0xADU;
constexpr std::uint8_t GControlMaskOverride = 0x02U;
constexpr std::uint8_t GControlOperation = 0x03U;
constexpr std::uint8_t GBadControlMask = 0x80U;
constexpr std::uint32_t GGuidA = 0x11223344U;
constexpr std::uint32_t GGuidB = 0x55667788U;
constexpr std::uint32_t GGuidC = 0x99AABBCCU;
constexpr std::uint32_t GGuidD = 0xDDEEFF00U;
constexpr std::uint8_t GCanary = 0x5AU;

/** Writes an unsigned 32-bit word in the selected byte order. */
void put_u32(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

/** Writes an FName reference in the selected byte order. */
void put_name(Bytes& out, std::uint32_t index, bool swapped, std::uint32_t number = 0U) {
    put_u32(out, index, swapped);
    put_u32(out, number, swapped);
}

/** Writes a generic 32-bit bool in the selected byte order. */
void put_bool32(Bytes& out, bool value, bool swapped) {
    put_u32(out, value ? 1U : 0U, swapped);
}

/** Overwrites an existing word in the selected byte order. */
void write_u32(Bytes& bytes, std::size_t offset, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        bytes[offset + index] = static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU);
    }
}

/** Appends one IntProperty tag using the package version's tag layout. */
void append_int_property(Bytes& out, std::int32_t version, bool swapped) {
    put_name(out, N_HEALTH, swapped);
    put_name(out, N_INT_PROPERTY, swapped);
    if (version >= 1012) {
        put_u32(out, 0U, swapped); // no child types
        put_u32(out, 4U, swapped); // value size
        out.push_back(0U);         // modern flags
    } else {
        put_u32(out, 4U, swapped); // value size
        put_u32(out, 0U, swapped); // legacy ArrayIndex
        out.push_back(0U);         // legacy HasPropertyGuid marker
        if (version >= 1011) {
            out.push_back(0U); // legacy extension mask
        }
    }
    put_u32(out, GModernTagValue, swapped);
}

/** Builds one tagged script stream for the requested version. */
Bytes build_script(std::int32_t version, bool swapped, bool override_control) {
    Bytes script;
    if (version >= 1011) {
        if (override_control) {
            script.push_back(GControlMaskOverride);
            script.push_back(GControlOperation);
        } else {
            script.push_back(0U);
        }
    }
    append_int_property(script, version, swapped);
    put_name(script, N_NONE, swapped);
    return script;
}

struct BuiltPayload {
    Bytes bytes;
    std::size_t script_start = 0U;
    std::size_t script_end = 0U;
};

/** Builds a modern export payload with opaque prefix, script, marker and tail. */
BuiltPayload build_modern_payload(std::int32_t version, bool swapped, bool cdo, bool with_guid,
                                  bool override_control) {
    BuiltPayload built;
    built.bytes.push_back(GPrefixByte0);
    built.bytes.push_back(GPrefixByte1);
    built.bytes.push_back(GPrefixByte2);
    built.script_start = built.bytes.size();
    const Bytes script = build_script(version, swapped, override_control);
    built.bytes.insert(built.bytes.end(), script.begin(), script.end());
    built.script_end = built.bytes.size();
    if (!cdo) {
        put_bool32(built.bytes, with_guid, swapped);
        if (with_guid) {
            put_u32(built.bytes, GGuidA, swapped);
            put_u32(built.bytes, GGuidB, swapped);
            put_u32(built.bytes, GGuidC, swapped);
            put_u32(built.bytes, GGuidD, swapped);
        }
    }
    built.bytes.push_back(GTailByte0);
    built.bytes.push_back(GTailByte1);
    return built;
}

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    std::int32_t unknown_class_index = 0;
    std::int32_t exact_object_class_index = 0;
    std::int32_t exact_uclass_class_index = 0;
};

/** Adds one synthetic native class import and returns its negative package index. */
std::int32_t add_class_import(uasset_package* package, std::uint32_t object_name,
                              std::uint32_t package_name) {
    uasset_import_info import{};
    import.class_package.index = N_CORE;
    import.class_name.index = N_CLASS;
    import.object_name.index = object_name;
    import.package_name.index = package_name;
    import.has_package_name = 1U;
    import.outer_index = 0;
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_import(package, &import, &index, nullptr) == UASSET_OK);
    return static_cast<std::int32_t>(-static_cast<std::int64_t>(index) - 1);
}

/** Creates a synthetic package with derived, exact Object and exact Class imports. */
Fixture make_fixture(bool swapped, std::int32_t version) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return fixture;
    }
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(fixture.owner.get(), GNames[index], &added, nullptr) ==
                  UASSET_OK &&
              added == index);
    }
    fixture.unknown_class_index =
        add_class_import(fixture.owner.get(), N_UNKNOWN_DERIVED, N_ENGINE);
    fixture.exact_object_class_index = add_class_import(fixture.owner.get(), N_OBJECT, N_CORE);
    fixture.exact_uclass_class_index = add_class_import(fixture.owner.get(), N_CLASS, N_CORE);
    fixture.owner->package.summary.versions.ue5 = version;
    fixture.owner->package.summary.byte_swapped = swapped;
    fixture.owner->package.byte_swapped = swapped;
    return fixture;
}

/** Adds one synthetic export with caller-provided script bounds/flag state. */
std::uint32_t add_export(uasset_package* package, std::int32_t class_index, const Bytes& payload,
                         bool has_offsets, std::int64_t start, std::int64_t end,
                         std::uint32_t flags) {
    uasset_export_info entry{};
    entry.class_index = class_index;
    entry.object_name.index = class_index == 0 ? N_CLASS : N_ASSET;
    entry.object_flags = flags;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = has_offsets ? 1U : 0U;
    entry.script_serialization_start_offset = start;
    entry.script_serialization_end_offset = end;
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_export(package, &entry, payload.data(), payload.size(), &index,
                                    nullptr) == UASSET_OK);
    return index;
}

/** Verifies the common expected values of a successful detection result. */
void check_modern(std::int32_t version, bool swapped, bool cdo, bool with_guid,
                  bool override_control) {
    BuiltPayload built = build_modern_payload(version, swapped, cdo, with_guid, override_control);
    Fixture fixture = make_fixture(swapped, version);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return;
    }
    add_export(fixture.owner.get(), fixture.unknown_class_index, built.bytes, true,
               static_cast<std::int64_t>(built.script_start),
               static_cast<std::int64_t>(built.script_end), cdo ? GClassDefaultObjectFlag : 0U);
    uasset_export_prefix_info info;
    std::memset(&info, GCanary, sizeof(info));
    CHECK(uasset_package_detect_export_property_prefix(fixture.owner.get(), 0U, &info, nullptr) ==
          UASSET_OK);
    CHECK(info.struct_size == sizeof(info) &&
          info.framing == UASSET_EXPORT_PREFIX_FRAMING_MODERN_OFFSETS);
    CHECK(info.export_index == 0U && info.class_index == fixture.unknown_class_index &&
          info.tag_count == 1U && info.byte_swapped == (swapped ? 1U : 0U));
    CHECK(info.payload_size == built.bytes.size() && info.prefix_offset == 0U &&
          info.prefix_size == built.script_start && info.script_offset == built.script_start &&
          info.script_size == built.script_end - built.script_start);
    CHECK(info.terminator_offset == built.script_end - 8U && info.terminator_size == 8U);
    const bool root_control = version >= 1011;
    CHECK(info.has_root_class_control == (root_control ? 1U : 0U));
    if (root_control) {
        CHECK(info.root_control_offset == built.script_start);
        CHECK(info.root_control_size == (override_control ? 2U : 1U));
        CHECK(info.root_control_mask == (override_control ? GControlMaskOverride : 0U));
        CHECK(info.has_root_overridden_operation == (override_control ? 1U : 0U));
        CHECK(info.root_overridden_property_operation ==
              (override_control ? GControlOperation : 0U));
    } else {
        CHECK(info.root_control_offset == 0U && info.root_control_size == 0U &&
              info.root_control_mask == 0U && info.has_root_overridden_operation == 0U);
    }
    CHECK(info.is_class_default_object == (cdo ? 1U : 0U));
    if (cdo) {
        CHECK(info.marker_offset == 0U && info.marker_size == 0U && info.has_lazy_marker == 0U &&
              info.native_tail_offset == built.script_end && info.native_tail_size == 2U);
    } else {
        const std::uint64_t marker_size = with_guid ? 20U : 4U;
        CHECK(info.marker_offset == built.script_end && info.marker_size == marker_size &&
              info.has_lazy_marker == 1U && info.has_lazy_guid == (with_guid ? 1U : 0U) &&
              info.native_tail_offset == built.script_end + marker_size &&
              info.native_tail_size == 2U);
        if (with_guid) {
            CHECK(info.lazy_guid_words[0] == GGuidA && info.lazy_guid_words[1] == GGuidB &&
                  info.lazy_guid_words[2] == GGuidC && info.lazy_guid_words[3] == GGuidD);
        } else {
            CHECK(info.lazy_guid_words[0] == 0U && info.lazy_guid_words[3] == 0U);
        }
    }
    for (std::size_t index = 0U; index < sizeof(info.reserved); ++index) {
        CHECK(info.reserved[index] == 0U);
    }
}

void test_modern_frames() {
    for (const std::int32_t version : {1010, 1011, 1012, 1018}) {
        for (const bool swapped : {false, true}) {
            check_modern(version, swapped, false, true, version >= 1011);
            check_modern(version, swapped, false, false, false);
            check_modern(version, swapped, true, false, false);
        }
    }
}

void test_legacy_frames() {
    for (const bool swapped : {false, true}) {
        for (const bool with_guid : {false, true}) {
            const Bytes script = build_script(1009, swapped, false);
            Bytes payload = script;
            put_bool32(payload, with_guid, swapped);
            if (with_guid) {
                put_u32(payload, GGuidA, swapped);
                put_u32(payload, GGuidB, swapped);
                put_u32(payload, GGuidC, swapped);
                put_u32(payload, GGuidD, swapped);
            }
            Fixture fixture = make_fixture(swapped, 1009);
            CHECK(fixture.owner != nullptr);
            if (fixture.owner == nullptr) {
                continue;
            }
            add_export(fixture.owner.get(), fixture.exact_object_class_index, payload, false, 0, 0,
                       0U);
            uasset_export_prefix_info info;
            std::memset(&info, GCanary, sizeof(info));
            CHECK(uasset_package_detect_export_property_prefix(fixture.owner.get(), 0U, &info,
                                                               nullptr) == UASSET_OK);
            CHECK(info.struct_size == sizeof(info) &&
                  info.framing == UASSET_EXPORT_PREFIX_FRAMING_LEGACY_EXACT_UOBJECT);
            CHECK(info.class_index == fixture.exact_object_class_index && info.tag_count == 1U &&
                  info.byte_swapped == (swapped ? 1U : 0U) && info.payload_size == payload.size() &&
                  info.prefix_size == 0U && info.script_offset == 0U &&
                  info.script_size == script.size());
            CHECK(info.root_control_size == 0U && info.has_root_class_control == 0U);
            CHECK(info.terminator_offset == script.size() - 8U && info.terminator_size == 8U);
            const std::uint64_t marker_size = with_guid ? 20U : 4U;
            CHECK(info.marker_offset == script.size() && info.marker_size == marker_size &&
                  info.native_tail_offset == payload.size() && info.native_tail_size == 0U &&
                  info.has_lazy_marker == 1U && info.has_lazy_guid == (with_guid ? 1U : 0U));
            if (with_guid) {
                CHECK(info.lazy_guid_words[0] == GGuidA && info.lazy_guid_words[3] == GGuidD);
            }
        }
    }
}

void expect_rejected(const Fixture& fixture, std::uint32_t export_index, uasset_status expected) {
    uasset_export_prefix_info info;
    std::memset(&info, GCanary, sizeof(info));
    const uasset_export_prefix_info before = info;
    CHECK(uasset_package_detect_export_property_prefix(fixture.owner.get(), export_index, &info,
                                                       nullptr) == expected);
    CHECK(std::memcmp(&info, &before, sizeof(info)) == 0);
}

void test_modern_rejections() {
    for (const bool swapped : {false, true}) {
        BuiltPayload built = build_modern_payload(1018, swapped, false, true, true);
        {
            Fixture fixture = make_fixture(swapped, 1018);
            add_export(fixture.owner.get(), fixture.exact_uclass_class_index, built.bytes, true,
                       static_cast<std::int64_t>(built.script_start),
                       static_cast<std::int64_t>(built.script_end), 0U);
            expect_rejected(fixture, 0U, UASSET_ERROR_UNSUPPORTED_OPERATION);
        }
        {
            Fixture fixture = make_fixture(swapped, 1018);
            add_export(fixture.owner.get(), 0, built.bytes, true,
                       static_cast<std::int64_t>(built.script_start),
                       static_cast<std::int64_t>(built.script_end), 0U);
            expect_rejected(fixture, 0U, UASSET_ERROR_UNSUPPORTED_OPERATION);
        }
        {
            Fixture fixture = make_fixture(swapped, 1018);
            add_export(fixture.owner.get(), fixture.unknown_class_index, built.bytes, false, 0, 0,
                       0U);
            expect_rejected(fixture, 0U, UASSET_ERROR_UNSUPPORTED_OPERATION);
        }
        {
            Fixture fixture = make_fixture(swapped, 1018);
            add_export(fixture.owner.get(), fixture.unknown_class_index, built.bytes, true,
                       static_cast<std::int64_t>(built.script_start),
                       static_cast<std::int64_t>(built.script_end + 1U), 0U);
            expect_rejected(fixture, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
        }
        {
            BuiltPayload bad_marker = build_modern_payload(1018, swapped, false, false, true);
            write_u32(bad_marker.bytes, bad_marker.script_end, 2U, swapped);
            Fixture fixture = make_fixture(swapped, 1018);
            add_export(fixture.owner.get(), fixture.unknown_class_index, bad_marker.bytes, true,
                       static_cast<std::int64_t>(bad_marker.script_start),
                       static_cast<std::int64_t>(bad_marker.script_end), 0U);
            expect_rejected(fixture, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
        }
        {
            BuiltPayload zero_guid = build_modern_payload(1018, swapped, false, true, true);
            for (std::size_t index = 0U; index < 16U; ++index) {
                zero_guid.bytes[zero_guid.script_end + 4U + index] = 0U;
            }
            Fixture fixture = make_fixture(swapped, 1018);
            add_export(fixture.owner.get(), fixture.unknown_class_index, zero_guid.bytes, true,
                       static_cast<std::int64_t>(zero_guid.script_start),
                       static_cast<std::int64_t>(zero_guid.script_end), 0U);
            expect_rejected(fixture, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
        }
        {
            BuiltPayload truncated = build_modern_payload(1018, swapped, false, true, true);
            truncated.bytes.resize(truncated.script_end);
            Fixture fixture = make_fixture(swapped, 1018);
            add_export(fixture.owner.get(), fixture.unknown_class_index, truncated.bytes, true,
                       static_cast<std::int64_t>(truncated.script_start),
                       static_cast<std::int64_t>(truncated.script_end), 0U);
            expect_rejected(fixture, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
        }
        {
            BuiltPayload bad_control = build_modern_payload(1018, swapped, false, false, false);
            bad_control.bytes[bad_control.script_start] = GBadControlMask;
            Fixture fixture = make_fixture(swapped, 1018);
            add_export(fixture.owner.get(), fixture.unknown_class_index, bad_control.bytes, true,
                       static_cast<std::int64_t>(bad_control.script_start),
                       static_cast<std::int64_t>(bad_control.script_end), 0U);
            expect_rejected(fixture, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
        }
    }
}

void test_legacy_rejections() {
    for (const bool swapped : {false, true}) {
        Bytes payload = build_script(1009, swapped, false);
        put_bool32(payload, false, swapped);
        {
            Fixture fixture = make_fixture(swapped, 1009);
            add_export(fixture.owner.get(), fixture.unknown_class_index, payload, false, 0, 0, 0U);
            expect_rejected(fixture, 0U, UASSET_ERROR_UNSUPPORTED_OPERATION);
        }
        {
            Fixture fixture = make_fixture(swapped, 1009);
            add_export(fixture.owner.get(), fixture.exact_object_class_index, payload, false, 0, 0,
                       GClassDefaultObjectFlag);
            expect_rejected(fixture, 0U, UASSET_ERROR_UNSUPPORTED_OPERATION);
        }
        {
            Bytes trailing = payload;
            trailing.push_back(0x7FU);
            Fixture fixture = make_fixture(swapped, 1009);
            add_export(fixture.owner.get(), fixture.exact_object_class_index, trailing, false, 0, 0,
                       0U);
            expect_rejected(fixture, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
        }
    }
}

void test_argument_errors() {
    Fixture fixture = make_fixture(false, 1018);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return;
    }
    uasset_export_prefix_info info;
    std::memset(&info, GCanary, sizeof(info));
    const uasset_export_prefix_info before = info;
    CHECK(uasset_package_detect_export_property_prefix(nullptr, 0U, &info, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          std::memcmp(&info, &before, sizeof(info)) == 0);
    CHECK(uasset_package_detect_export_property_prefix(fixture.owner.get(), 0U, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_detect_export_property_prefix(fixture.owner.get(), 0U, &info, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          std::memcmp(&info, &before, sizeof(info)) == 0);
}

} // namespace

int main() {
    test_modern_frames();
    test_legacy_frames();
    test_modern_rejections();
    test_legacy_rejections();
    test_argument_errors();
    if (GFailures == 0) {
        std::printf("[PASS] unit.export_prefix\n");
        return 0;
    }
    std::fprintf(stderr, "%d export prefix check(s) failed\n", GFailures);
    return 1;
}
