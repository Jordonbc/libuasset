#include <libuasset/advanced/property/tagged_native.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/name_table.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"

namespace {

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::uint32_t GCurrentUe4Version = 522U;
constexpr std::uint32_t GCurrentUe5Version = 1018U;
constexpr std::uint32_t GPrelwcUe5Version = 1003U;
constexpr std::uint32_t GBeforeNativeStructUe4 = 465U;
constexpr std::uint32_t GFirstNativeStructUe4 = 466U;
constexpr std::uint32_t GMatrix44fLaneWords = 16U;
constexpr std::uint32_t GScriptSerializationOffsetUe5Version = 1010U;
constexpr std::uint8_t GNativFlag = 0x08U;
constexpr std::uint32_t GBinary32 = UASSET_FLOAT_STRUCT_BINARY32;
constexpr std::uint32_t GBinary64 = UASSET_FLOAT_STRUCT_BINARY64;
constexpr std::uint64_t GDoubleBase = 0x3ff0000000000000ULL;
constexpr std::uint64_t GFloatBase = 0x3f800000ULL;
constexpr std::uint64_t GEditedDoubleBase = 0x4000000000000000ULL;
constexpr std::uint64_t GEditedFloatBase = 0x40000000ULL;
constexpr std::int32_t GCoreBase = 10;
constexpr std::int32_t GEditedCoreValue = 77;
constexpr std::uint32_t GUnknownKindSentinel = 0xFFFFU;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_STRUCT_PROPERTY,
    N_FIELD,
    N_STRUCT_NAME,
    N_NAME_COUNT
};

const char* const GBaseNames[N_NAME_COUNT] = {
    "None",  "/Script/CoreUObject", "Package", "Class",      "Object",
    "Asset", "StructProperty",      "Field",   "Placeholder"};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t word, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(word >> (8U * byte)));
    }
}

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t word, bool swapped) {
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        const std::uint32_t byte = swapped ? 7U - index : index;
        out.push_back(static_cast<std::uint8_t>(word >> (8U * byte)));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

void put_type_node(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t children,
                   bool swapped) {
    put_name(out, name, swapped);
    put_word(out, children, swapped);
}

void put_modern_tag(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& value,
                    bool swapped) {
    put_name(out, N_FIELD, swapped);
    put_type_node(out, N_STRUCT_PROPERTY, 1U, swapped);
    put_type_node(out, N_STRUCT_NAME, 1U, swapped);
    put_type_node(out, N_CORE, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(GNativFlag);
    out.insert(out.end(), value.begin(), value.end());
}

std::size_t put_legacy_tag(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& value,
                           bool swapped, std::uint32_t ue4_version) {
    put_name(out, N_FIELD, swapped);
    put_name(out, N_STRUCT_PROPERTY, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    put_word(out, 0U, swapped);
    put_name(out, N_STRUCT_NAME, swapped);
    if (ue4_version >= libuasset::ue4_version::kStructGuidInPropertyTag) {
        for (std::uint32_t index = 0U; index < 16U; ++index) {
            out.push_back(0U);
        }
    }
    if (ue4_version >= libuasset::ue4_version::kPropertyGuidInTag) {
        out.push_back(0U);
    }
    const std::size_t offset = out.size();
    out.insert(out.end(), value.begin(), value.end());
    return offset;
}

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
    std::size_t value_offset = 0U;
};

Fixture make_fixture(const char* struct_name, const std::vector<std::uint8_t>& value, bool swapped,
                     std::uint32_t ue5_version, bool modern,
                     std::uint32_t ue4_version = GCurrentUe4Version) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    if (fixture.owner == nullptr) {
        return fixture;
    }
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_NAME_COUNT; ++name) {
        const char* text = name == N_STRUCT_NAME ? struct_name : GBaseNames[name];
        if (uasset_package_add_name(fixture.owner.get(), text, &index, nullptr) != UASSET_OK) {
            return fixture;
        }
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    fixture.owner->package.summary.versions.ue4 = static_cast<std::int32_t>(ue4_version);
    fixture.owner->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5_version);
    fixture.owner->package.byte_swapped = swapped;
    std::vector<std::uint8_t> stream;
    if (modern) {
        put_modern_tag(stream, value, swapped);
        const std::size_t field_name_bytes = 8U;
        const std::size_t node_bytes = 12U;
        const std::size_t size_and_flags = 5U;
        fixture.value_offset = field_name_bytes + 3U * node_bytes + size_and_flags;
    } else {
        fixture.value_offset = put_legacy_tag(stream, value, swapped, ue4_version);
    }
    put_name(stream, N_NONE, swapped);
    fixture.payload = std::move(stream);
    const std::size_t stream_length = fixture.payload.size();
    fixture.payload.push_back(0xE5U);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(N_ASSET);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = ue5_version >= GScriptSerializationOffsetUe5Version
                                                ? static_cast<std::int64_t>(stream_length)
                                                : 0;
    if (uasset_package_add_export(fixture.owner.get(), &entry, fixture.payload.data(),
                              fixture.payload.size(), &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = 0U;
    fixture.range.class_stream = 0U;
    return fixture;
}

struct FloatSpec {
    const char* name;
    std::uint32_t kind;
    std::uint32_t lanes;
    bool lwc_variant;
};

constexpr FloatSpec GFloatSpecs[] = {
    {"Vector2D", UASSET_FLOAT_STRUCT_VECTOR2D, 2U, true},
    {"FVector2D", UASSET_FLOAT_STRUCT_VECTOR2D, 2U, true},
    {"Vector2d", UASSET_FLOAT_STRUCT_VECTOR2D, 2U, true},
    {"FVector2d", UASSET_FLOAT_STRUCT_VECTOR2D, 2U, true},
    {"Vector2f", UASSET_FLOAT_STRUCT_VECTOR2F, 2U, false},
    {"FVector2f", UASSET_FLOAT_STRUCT_VECTOR2F, 2U, false},
    {"Vector4", UASSET_FLOAT_STRUCT_VECTOR4, 4U, true},
    {"FVector4", UASSET_FLOAT_STRUCT_VECTOR4, 4U, true},
    {"Vector4d", UASSET_FLOAT_STRUCT_VECTOR4, 4U, true},
    {"FVector4d", UASSET_FLOAT_STRUCT_VECTOR4, 4U, true},
    {"Vector4f", UASSET_FLOAT_STRUCT_VECTOR4F, 4U, false},
    {"FVector4f", UASSET_FLOAT_STRUCT_VECTOR4F, 4U, false},
    {"LinearColor", UASSET_FLOAT_STRUCT_LINEAR_COLOR, 4U, false},
    {"FLinearColor", UASSET_FLOAT_STRUCT_LINEAR_COLOR, 4U, false},
    {"Rotator", UASSET_FLOAT_STRUCT_ROTATOR, 3U, true},
    {"Rotator3d", UASSET_FLOAT_STRUCT_ROTATOR, 3U, true},
    {"FRotator", UASSET_FLOAT_STRUCT_ROTATOR, 3U, true},
    {"FRotator3d", UASSET_FLOAT_STRUCT_ROTATOR, 3U, true},
    {"Rotator3f", UASSET_FLOAT_STRUCT_ROTATOR3F, 3U, false},
    {"FRotator3f", UASSET_FLOAT_STRUCT_ROTATOR3F, 3U, false},
};

struct CoreSpec {
    const char* name;
    std::uint32_t kind;
    std::uint32_t count;
};

constexpr CoreSpec GCoreSpecs[] = {
    {"IntPoint", UASSET_CORE_INT_POINT, 2U},     {"FIntPoint", UASSET_CORE_INT_POINT, 2U},
    {"IntVector", UASSET_CORE_INT_VECTOR, 3U},   {"FIntVector", UASSET_CORE_INT_VECTOR, 3U},
    {"IntVector4", UASSET_CORE_INT_VECTOR4, 4U}, {"FIntVector4", UASSET_CORE_INT_VECTOR4, 4U},
};

std::vector<std::uint8_t> float_wire(const FloatSpec& spec, std::uint64_t base, std::uint32_t width,
                                     bool swapped) {
    std::vector<std::uint8_t> value;
    for (std::uint32_t lane = 0U; lane < spec.lanes; ++lane) {
        const std::uint64_t bits = base + static_cast<std::uint64_t>(lane);
        if (width == GBinary64) {
            put_u64(value, bits, swapped);
        } else {
            put_word(value, static_cast<std::uint32_t>(bits), swapped);
        }
    }
    return value;
}

std::vector<std::uint8_t> core_wire(const CoreSpec& spec, bool swapped) {
    std::vector<std::uint8_t> value;
    for (std::uint32_t index = 0U; index < spec.count; ++index) {
        put_word(value, static_cast<std::uint32_t>(GCoreBase) + index, swapped);
    }
    return value;
}

bool payload_matches(const Fixture& fixture, const std::vector<std::uint8_t>& expected) {
    const std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    return uasset_package_get_export_payload(fixture.owner.get(), 0U, &bytes, &size, nullptr) ==
               UASSET_OK &&
           bytes != nullptr && size == expected.size() &&
           std::memcmp(bytes, expected.data(), size) == 0;
}

bool test_float_modern(bool swapped) {
    for (const FloatSpec& spec : GFloatSpecs) {
        const std::uint32_t width = spec.lwc_variant ? GBinary64 : GBinary32;
        const std::vector<std::uint8_t> initial =
            float_wire(spec, width == GBinary64 ? GDoubleBase : GFloatBase, width, swapped);
        Fixture fixture = make_fixture(spec.name, initial, swapped, GCurrentUe5Version, true);
        CHECK(fixture.owner != nullptr);
        uasset_float_struct_value decoded{};
        CHECK(uasset_package_get_native_float_struct_property(fixture.owner.get(), &fixture.range, 0U,
                                                          &decoded, nullptr) == UASSET_OK);
        CHECK(decoded.kind == spec.kind && decoded.component_width == width);
        const std::uint64_t base = width == GBinary64 ? GDoubleBase : GFloatBase;
        for (std::uint32_t lane = 0U; lane < spec.lanes; ++lane) {
            CHECK(decoded.component_bits[lane] == base + lane);
        }

        const std::uint64_t edited_base = width == GBinary64 ? GEditedDoubleBase : GEditedFloatBase;
        uasset_float_struct_value replacement = decoded;
        for (std::uint32_t lane = 0U; lane < spec.lanes; ++lane) {
            replacement.component_bits[lane] = edited_base + lane;
        }
        CHECK(uasset_package_set_native_float_struct_property(fixture.owner.get(), &fixture.range, 0U,
                                                          &replacement, nullptr) == UASSET_OK);
        std::vector<std::uint8_t> expected = fixture.payload;
        const std::vector<std::uint8_t> edited = float_wire(spec, edited_base, width, swapped);
        std::memcpy(expected.data() + fixture.value_offset, edited.data(), edited.size());
        CHECK(payload_matches(fixture, expected));

        Fixture refused = make_fixture(spec.name, initial, swapped, GCurrentUe5Version, true);
        CHECK(refused.owner != nullptr);
        uasset_float_struct_value wrong = decoded;
        wrong.component_width = width == GBinary64 ? GBinary32 : GBinary64;
        const std::vector<std::uint8_t> unchanged = refused.payload;
        CHECK(uasset_package_set_native_float_struct_property(refused.owner.get(), &refused.range, 0U,
                                                          &wrong,
                                                          nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(payload_matches(refused, unchanged));

        uasset_float_struct_value malformed_out{};
        malformed_out.kind = GUnknownKindSentinel;
        std::vector<std::uint8_t> truncated = initial;
        truncated.pop_back();
        Fixture malformed = make_fixture(spec.name, truncated, swapped, GCurrentUe5Version, true);
        CHECK(malformed.owner != nullptr);
        CHECK(uasset_package_get_native_float_struct_property(malformed.owner.get(), &malformed.range,
                                                          0U, &malformed_out,
                                                          nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(malformed_out.kind == GUnknownKindSentinel);
        CHECK(uasset_package_set_native_float_struct_property(malformed.owner.get(), &malformed.range,
                                                          0U, &replacement,
                                                          nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(payload_matches(malformed, malformed.payload));
    }
    return true;
}

bool test_float_prelwc(bool swapped) {
    for (const FloatSpec& spec : GFloatSpecs) {
        const std::vector<std::uint8_t> initial = float_wire(spec, GFloatBase, GBinary32, swapped);
        Fixture fixture = make_fixture(spec.name, initial, swapped, GPrelwcUe5Version, false);
        CHECK(fixture.owner != nullptr);
        uasset_float_struct_value decoded{};
        CHECK(uasset_package_get_native_float_struct_property(fixture.owner.get(), &fixture.range, 0U,
                                                          &decoded, nullptr) == UASSET_OK);
        CHECK(decoded.kind == spec.kind && decoded.component_width == GBinary32);
        for (std::uint32_t lane = 0U; lane < spec.lanes; ++lane) {
            CHECK(decoded.component_bits[lane] == GFloatBase + lane);
        }

        uasset_float_struct_value wrong = decoded;
        wrong.component_width = GBinary64;
        const std::vector<std::uint8_t> unchanged = fixture.payload;
        CHECK(uasset_package_set_native_float_struct_property(fixture.owner.get(), &fixture.range, 0U,
                                                          &wrong,
                                                          nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(payload_matches(fixture, unchanged));

        uasset_float_struct_value replacement = decoded;
        for (std::uint32_t lane = 0U; lane < spec.lanes; ++lane) {
            replacement.component_bits[lane] = GEditedFloatBase + lane;
        }
        CHECK(uasset_package_set_native_float_struct_property(fixture.owner.get(), &fixture.range, 0U,
                                                          &replacement, nullptr) == UASSET_OK);
        std::vector<std::uint8_t> expected = fixture.payload;
        const std::vector<std::uint8_t> edited =
            float_wire(spec, GEditedFloatBase, GBinary32, swapped);
        std::memcpy(expected.data() + fixture.value_offset, edited.data(), edited.size());
        CHECK(payload_matches(fixture, expected));
    }
    return true;
}

bool test_version_gate(bool swapped) {
    const FloatSpec rotator{"Rotator", UASSET_FLOAT_STRUCT_ROTATOR, 3U, true};
    const std::vector<std::uint8_t> rotator_value =
        float_wire(rotator, GFloatBase, GBinary32, swapped);
    for (const std::uint32_t ue4_version : {GBeforeNativeStructUe4, GFirstNativeStructUe4}) {
        Fixture fixture =
            make_fixture("Rotator", rotator_value, swapped, GPrelwcUe5Version, false, ue4_version);
        CHECK(fixture.owner != nullptr);
        uasset_float_struct_value decoded{};
        decoded.kind = GUnknownKindSentinel;
        uasset_float_struct_value replacement = {};
        replacement.kind = UASSET_FLOAT_STRUCT_ROTATOR;
        replacement.component_width = GBinary32;
        replacement.component_bits[0] = GEditedFloatBase;
        replacement.component_bits[1] = GFloatBase + 1U;
        replacement.component_bits[2] = GFloatBase + 2U;
        const std::vector<std::uint8_t> unchanged = fixture.payload;
        if (ue4_version == GBeforeNativeStructUe4) {
            CHECK(uasset_package_get_native_float_struct_property(fixture.owner.get(), &fixture.range,
                                                              0U, &decoded, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(decoded.kind == GUnknownKindSentinel);
            CHECK(uasset_package_set_native_float_struct_property(fixture.owner.get(), &fixture.range,
                                                              0U, &replacement, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(payload_matches(fixture, unchanged));
        } else {
            CHECK(uasset_package_get_native_float_struct_property(fixture.owner.get(), &fixture.range,
                                                              0U, &decoded, nullptr) == UASSET_OK);
            CHECK(decoded.kind == UASSET_FLOAT_STRUCT_ROTATOR && decoded.component_width == GBinary32);
            CHECK(uasset_package_set_native_float_struct_property(fixture.owner.get(), &fixture.range,
                                                              0U, &replacement, nullptr) == UASSET_OK);
            std::vector<std::uint8_t> expected = fixture.payload;
            std::vector<std::uint8_t> edited;
            put_word(edited, GEditedFloatBase, swapped);
            put_word(edited, GFloatBase + 1U, swapped);
            put_word(edited, GFloatBase + 2U, swapped);
            std::memcpy(expected.data() + fixture.value_offset, edited.data(), edited.size());
            CHECK(payload_matches(fixture, expected));
        }
    }

    const CoreSpec int_point{"IntPoint", UASSET_CORE_INT_POINT, 2U};
    const std::vector<std::uint8_t> int_value = core_wire(int_point, swapped);
    for (const std::uint32_t ue4_version : {GBeforeNativeStructUe4, GFirstNativeStructUe4}) {
        Fixture fixture =
            make_fixture("IntPoint", int_value, swapped, GPrelwcUe5Version, false, ue4_version);
        CHECK(fixture.owner != nullptr);
        uasset_core_struct_value decoded{};
        decoded.kind = GUnknownKindSentinel;
        uasset_core_struct_value replacement = {};
        replacement.kind = UASSET_CORE_INT_POINT;
        replacement.value.coordinates[0] = GEditedCoreValue;
        replacement.value.coordinates[1] = GCoreBase + 1;
        const std::vector<std::uint8_t> unchanged = fixture.payload;
        if (ue4_version == GBeforeNativeStructUe4) {
            CHECK(uasset_package_get_native_core_struct_property(fixture.owner.get(), &fixture.range,
                                                             0U, &decoded, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(decoded.kind == GUnknownKindSentinel);
            CHECK(uasset_package_set_native_core_struct_property(fixture.owner.get(), &fixture.range,
                                                             0U, &replacement, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(payload_matches(fixture, unchanged));
        } else {
            CHECK(uasset_package_get_native_core_struct_property(fixture.owner.get(), &fixture.range,
                                                             0U, &decoded, nullptr) == UASSET_OK);
            CHECK(decoded.kind == UASSET_CORE_INT_POINT);
            CHECK(uasset_package_set_native_core_struct_property(fixture.owner.get(), &fixture.range,
                                                             0U, &replacement, nullptr) == UASSET_OK);
            std::vector<std::uint8_t> expected = fixture.payload;
            std::vector<std::uint8_t> edited;
            put_word(edited, static_cast<std::uint32_t>(GEditedCoreValue), swapped);
            put_word(edited, static_cast<std::uint32_t>(GCoreBase + 1), swapped);
            std::memcpy(expected.data() + fixture.value_offset, edited.data(), edited.size());
            CHECK(payload_matches(fixture, expected));
        }
    }

    std::vector<std::uint8_t> matrix_value(GMatrix44fLaneWords * 4U, 0U);
    for (const std::uint32_t ue4_version : {GBeforeNativeStructUe4, GFirstNativeStructUe4}) {
        Fixture fixture =
            make_fixture("Matrix44f", matrix_value, swapped, GCurrentUe5Version, true, ue4_version);
        CHECK(fixture.owner != nullptr);
        uasset_native_geometry_value decoded{};
        decoded.kind = GUnknownKindSentinel;
        uasset_native_geometry_value replacement = {};
        replacement.kind = UASSET_NATIVE_MATRIX44F;
        replacement.component_width = GBinary32;
        const std::vector<std::uint8_t> unchanged = fixture.payload;
        if (ue4_version == GBeforeNativeStructUe4) {
            CHECK(uasset_package_get_native_geometry_property(fixture.owner.get(), &fixture.range, 0U,
                                                          &decoded, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(decoded.kind == GUnknownKindSentinel);
            CHECK(uasset_package_set_native_geometry_property(fixture.owner.get(), &fixture.range, 0U,
                                                          &replacement, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(payload_matches(fixture, unchanged));
        } else {
            CHECK(uasset_package_get_native_geometry_property(fixture.owner.get(), &fixture.range, 0U,
                                                          &decoded, nullptr) == UASSET_OK);
            CHECK(decoded.kind == UASSET_NATIVE_MATRIX44F && decoded.component_width == GBinary32);
            CHECK(uasset_package_set_native_geometry_property(fixture.owner.get(), &fixture.range, 0U,
                                                          &replacement, nullptr) == UASSET_OK);
            CHECK(payload_matches(fixture, unchanged));
        }
    }
    return true;
}

bool test_core_case(bool swapped, bool modern, std::uint32_t ue5_version) {
    for (const CoreSpec& spec : GCoreSpecs) {
        const std::vector<std::uint8_t> initial = core_wire(spec, swapped);
        Fixture fixture = make_fixture(spec.name, initial, swapped, ue5_version, modern);
        CHECK(fixture.owner != nullptr);
        uasset_core_struct_value decoded{};
        CHECK(uasset_package_get_native_core_struct_property(fixture.owner.get(), &fixture.range, 0U,
                                                         &decoded, nullptr) == UASSET_OK);
        CHECK(decoded.kind == spec.kind);
        for (std::uint32_t index = 0U; index < spec.count; ++index) {
            CHECK(decoded.value.coordinates[index] == GCoreBase + static_cast<std::int32_t>(index));
        }
        uasset_core_struct_value replacement = decoded;
        replacement.value.coordinates[spec.count - 1U] = GEditedCoreValue;
        CHECK(uasset_package_set_native_core_struct_property(fixture.owner.get(), &fixture.range, 0U,
                                                         &replacement, nullptr) == UASSET_OK);
        std::vector<std::uint8_t> expected = fixture.payload;
        std::vector<std::uint8_t> edited;
        for (std::uint32_t index = 0U; index < spec.count; ++index) {
            const std::int32_t value = index + 1U == spec.count
                                           ? GEditedCoreValue
                                           : GCoreBase + static_cast<std::int32_t>(index);
            put_word(edited, static_cast<std::uint32_t>(value), swapped);
        }
        std::memcpy(expected.data() + fixture.value_offset, edited.data(), edited.size());
        CHECK(payload_matches(fixture, expected));

        Fixture refused = make_fixture(spec.name, initial, swapped, ue5_version, modern);
        CHECK(refused.owner != nullptr);
        uasset_core_struct_value wrong = decoded;
        wrong.kind = UASSET_CORE_GUID;
        const std::vector<std::uint8_t> unchanged = refused.payload;
        CHECK(uasset_package_set_native_core_struct_property(refused.owner.get(), &refused.range, 0U,
                                                         &wrong,
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(payload_matches(refused, unchanged));

        std::vector<std::uint8_t> truncated = initial;
        truncated.pop_back();
        Fixture malformed = make_fixture(spec.name, truncated, swapped, ue5_version, modern);
        CHECK(malformed.owner != nullptr);
        uasset_core_struct_value malformed_out{};
        malformed_out.kind = GUnknownKindSentinel;
        CHECK(uasset_package_get_native_core_struct_property(malformed.owner.get(), &malformed.range,
                                                         0U, &malformed_out,
                                                         nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(malformed_out.kind == GUnknownKindSentinel);
        CHECK(uasset_package_set_native_core_struct_property(malformed.owner.get(), &malformed.range,
                                                         0U, &replacement,
                                                         nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(payload_matches(malformed, malformed.payload));
    }
    return true;
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        if (!test_float_modern(swapped) || !test_float_prelwc(swapped) ||
            !test_core_case(swapped, true, GCurrentUe5Version) ||
            !test_core_case(swapped, false, GPrelwcUe5Version) || !test_version_gate(swapped)) {
            return 1;
        }
    }
    return 0;
}
