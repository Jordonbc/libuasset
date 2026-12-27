// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/top_level_path.h>
#include <libuasset/advanced/property/tagged_bounds.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_STRUCT_PROPERTY,
    N_BOX2D,
    N_BOX2F,
    N_BOUNDS,
    N_BOUNDS3F,
    N_VECTOR2D,
    N_VECTOR2F,
    N_VECTOR,
    N_VECTOR3F,
    N_MIN,
    N_MAX,
    N_ORIGIN,
    N_BOX_EXTENT,
    N_SPHERE_RADIUS,
    N_FLOAT_PROPERTY,
    N_DOUBLE_PROPERTY,
    N_INT_PROPERTY,
    N_NAME_PROPERTY,
    N_TOP_LEVEL_PATH,
    N_TARGET,
    N_PACKAGE_NAME,
    N_ASSET_NAME,
    N_FUTURE,
    N_ACTUAL_PACKAGE,
    N_ACTUAL_ASSET,
    N_OTHER_PACKAGE,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {"None",
                                          "/Script/CoreUObject",
                                          "Package",
                                          "Class",
                                          "Object",
                                          "Asset",
                                          "StructProperty",
                                          "Box2D",
                                          "Box2f",
                                          "BoxSphereBounds",
                                          "BoxSphereBounds3f",
                                          "Vector2D",
                                          "Vector2f",
                                          "Vector",
                                          "Vector3f",
                                          "Min",
                                          "Max",
                                          "Origin",
                                          "BoxExtent",
                                          "SphereRadius",
                                          "FloatProperty",
                                          "DoubleProperty",
                                          "IntProperty",
                                          "NameProperty",
                                          "TopLevelAssetPath",
                                          "Target",
                                          "PackageName",
                                          "AssetName",
                                          "Future",
                                          "/Game/Synthetic",
                                          "Synthetic",
                                          "/Script/OtherPackage"};

constexpr std::uint8_t GNativeFlag = 0x08U;
constexpr std::uint8_t GSkippedFlag = 0x20U;
constexpr std::uint32_t GModernUe5 = 1018U;
constexpr std::uint32_t GLegacyUe5 = 1011U;
constexpr std::uint32_t GPreLwcUe5 = 1000U;
constexpr std::uint32_t GNameSuffix = 7U;

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
};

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

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number,
              bool swapped) {
    put_word(out, index, swapped);
    put_word(out, number, swapped);
}

void put_word_value(std::vector<std::uint8_t>& out, std::uint32_t word, bool swapped) {
    put_word(out, word, swapped);
}

void put_u64_value(std::vector<std::uint8_t>& out, std::uint64_t word, bool swapped) {
    put_u64(out, word, swapped);
}

void put_modern_tag(std::vector<std::uint8_t>& out, bool swapped, std::uint32_t property_name,
                    std::uint32_t type_name, bool struct_value, std::uint8_t flags,
                    const std::vector<std::uint8_t>& value) {
    put_name(out, property_name, 0U, swapped);
    if (struct_value) {
        put_name(out, N_STRUCT_PROPERTY, 0U, swapped);
        put_word(out, 1U, swapped);
        put_name(out, type_name, 0U, swapped);
        put_word(out, 1U, swapped);
        put_name(out, N_CORE, 0U, swapped);
        put_word(out, 0U, swapped);
    } else {
        put_name(out, type_name, 0U, swapped);
        put_word(out, 0U, swapped);
    }
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(flags);
    out.insert(out.end(), value.begin(), value.end());
}

void put_legacy_tag(std::vector<std::uint8_t>& out, bool swapped, std::uint32_t property_name,
                    std::uint32_t type_name, bool struct_value,
                    const std::vector<std::uint8_t>& value, std::uint32_t ue5_version) {
    put_name(out, property_name, 0U, swapped);
    put_name(out, struct_value ? N_STRUCT_PROPERTY : type_name, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    put_word(out, 0U, swapped);
    if (struct_value) {
        put_name(out, type_name, 0U, swapped);
        for (std::uint32_t index = 0U; index < 4U; ++index)
            put_word(out, 0U, swapped);
    }
    out.push_back(0U);
    if (ue5_version >= 1011U)
        out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

Fixture make_fixture(std::vector<std::uint8_t> stream, bool swapped, std::uint32_t ue5_version) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    if (fixture.owner == nullptr)
        return fixture;
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_NAME_COUNT; ++name) {
        if (uasset_package_add_name(fixture.owner.get(), GNames[name], &index, nullptr) !=
            UASSET_OK)
            return Fixture{};
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK)
        return Fixture{};
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK)
        return Fixture{};
    fixture.payload = std::move(stream);
    const std::size_t stream_length = fixture.payload.size();
    fixture.payload.push_back(0xE5U);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(N_ASSET);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    if (uasset_package_add_export(fixture.owner.get(), &entry, fixture.payload.data(),
                                  fixture.payload.size(), &index, nullptr) != UASSET_OK)
        return Fixture{};
    fixture.owner->package.summary.versions.ue4 = 522;
    fixture.owner->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5_version);
    fixture.owner->package.byte_swapped = swapped;
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = 0U;
    fixture.range.class_stream = 0U;
    return fixture;
}

std::vector<std::uint8_t> vector_bytes(const std::uint64_t* words, std::size_t count,
                                       std::size_t width, bool swapped) {
    std::vector<std::uint8_t> bytes;
    for (std::size_t index = 0U; index < count; ++index) {
        if (width == 8U)
            put_u64_value(bytes, words[index], swapped);
        else
            put_word_value(bytes, static_cast<std::uint32_t>(words[index]), swapped);
    }
    return bytes;
}

struct StreamOptions {
    bool modern = true;
    bool swapped = false;
    std::uint32_t ue5 = GModernUe5;
};

void append_struct_member(std::vector<std::uint8_t>& nested, const StreamOptions& options,
                          std::uint32_t property_name, std::uint32_t struct_name,
                          const std::vector<std::uint8_t>& value, bool skipped) {
    if (options.modern) {
        const std::uint8_t flags =
            static_cast<std::uint8_t>(GNativeFlag | (skipped ? GSkippedFlag : 0U));
        put_modern_tag(nested, options.swapped, property_name, struct_name, true, flags,
                       skipped ? std::vector<std::uint8_t>() : value);
    } else {
        put_legacy_tag(nested, options.swapped, property_name, struct_name, true, value,
                       options.ue5);
    }
}

void append_scalar_member(std::vector<std::uint8_t>& nested, const StreamOptions& options,
                          std::uint32_t property_name, std::uint32_t type_name,
                          const std::vector<std::uint8_t>& value) {
    if (options.modern)
        put_modern_tag(nested, options.swapped, property_name, type_name, false, 0U, value);
    else
        put_legacy_tag(nested, options.swapped, property_name, type_name, false, value,
                       options.ue5);
}

void append_outer_struct(std::vector<std::uint8_t>& stream, const StreamOptions& options,
                         std::uint32_t struct_name, const std::vector<std::uint8_t>& nested) {
    if (options.modern)
        put_modern_tag(stream, options.swapped, N_TARGET, struct_name, true, 0U, nested);
    else
        put_legacy_tag(stream, options.swapped, N_TARGET, struct_name, true, nested, options.ue5);
    put_name(stream, N_NONE, 0U, options.swapped);
}

void test_box2d_variant(bool box2f, const StreamOptions& options) {
    const std::uint64_t min_words[2] = {0x3ff0000000000000ULL, 0x4000000000000000ULL};
    const std::uint64_t max_words[2] = {0x4008000000000000ULL, 0x4010000000000000ULL};
    const std::uint64_t min32_words[2] = {0x3f800000ULL, 0x40000000ULL};
    const std::uint64_t max32_words[2] = {0x40400000ULL, 0x40800000ULL};
    const bool wide = !box2f && options.ue5 >= 1004U;
    const std::size_t width = wide ? 8U : 4U;
    const std::uint64_t* min_source = wide ? min_words : min32_words;
    const std::uint64_t* max_source = wide ? max_words : max32_words;
    const std::vector<std::uint8_t> min_value =
        vector_bytes(min_source, 2U, width, options.swapped);
    const std::vector<std::uint8_t> max_value =
        vector_bytes(max_source, 2U, width, options.swapped);
    const std::uint32_t vector_name = box2f ? N_VECTOR2F : N_VECTOR2D;

    std::vector<std::uint8_t> nested;
    append_struct_member(nested, options, N_MIN, vector_name, min_value, false);
    append_scalar_member(nested, options, N_FUTURE, N_INT_PROPERTY,
                         vector_bytes(&min32_words[0], 1U, 4U, options.swapped));
    append_struct_member(nested, options, N_MAX, vector_name, max_value, false);
    put_name(nested, N_NONE, 0U, options.swapped);

    std::vector<std::uint8_t> stream;
    append_outer_struct(stream, options, box2f ? N_BOX2F : N_BOX2D, nested);
    Fixture fixture = make_fixture(std::move(stream), options.swapped, options.ue5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr)
        return;
    uasset_tagged_box2d_value value;
    std::memset(&value, 0x5A, sizeof(value));
    CHECK(uasset_package_get_tagged_box2d_property(fixture.owner.get(), &fixture.range, 0U, &value,
                                                   nullptr) == UASSET_OK);
    CHECK(value.kind == (box2f ? UASSET_TAGGED_BOX2F : UASSET_TAGGED_BOX2D));
    CHECK(value.present == (UASSET_TAGGED_BOX2D_MIN | UASSET_TAGGED_BOX2D_MAX));
    CHECK(value.min.kind == (box2f ? UASSET_FLOAT_STRUCT_VECTOR2F : UASSET_FLOAT_STRUCT_VECTOR2D));
    CHECK(value.min.component_width == width);
    CHECK(value.min.component_bits[0] == min_source[0] &&
          value.min.component_bits[1] == min_source[1]);
    CHECK(value.max.component_bits[0] == max_source[0] &&
          value.max.component_bits[1] == max_source[1]);
    CHECK(value.min.component_bits[2] == 0U && value.max.component_bits[3] == 0U);

    if (options.modern) {
        CHECK(uasset_package_get_tagged_box2d_property(fixture.owner.get(), &fixture.range, 1U,
                                                       &value,
                                                       nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }
}

void test_box_sphere_bounds_variant(bool float_schema, const StreamOptions& options) {
    const std::uint64_t origin64[3] = {0x3ff0000000000000ULL, 0x4000000000000000ULL,
                                       0x4008000000000000ULL};
    const std::uint64_t extent64[3] = {0x4010000000000000ULL, 0x4014000000000000ULL,
                                       0x4018000000000000ULL};
    const std::uint64_t origin32[3] = {0x3f800000ULL, 0x40000000ULL, 0x40400000ULL};
    const std::uint64_t extent32[3] = {0x40800000ULL, 0x40a00000ULL, 0x40c00000ULL};
    const bool lwc = !float_schema && options.ue5 >= 1004U;
    const std::size_t width = lwc ? 8U : 4U;
    const std::uint64_t* origin_source = float_schema ? origin32 : (lwc ? origin64 : origin32);
    const std::uint64_t* extent_source = float_schema ? extent32 : (lwc ? extent64 : extent32);
    const std::vector<std::uint8_t> origin =
        vector_bytes(origin_source, 3U, width, options.swapped);
    const std::vector<std::uint8_t> extent =
        vector_bytes(extent_source, 3U, width, options.swapped);
    const std::uint64_t radius_bits = lwc ? 0x4010000000000000ULL : 0x40800000ULL;
    std::vector<std::uint8_t> radius_bytes;
    if (lwc)
        put_u64_value(radius_bytes, radius_bits, options.swapped);
    else
        put_word_value(radius_bytes, static_cast<std::uint32_t>(radius_bits), options.swapped);
    const std::uint32_t vector_name = float_schema ? N_VECTOR3F : N_VECTOR;
    const std::uint32_t scalar_name = lwc ? N_DOUBLE_PROPERTY : N_FLOAT_PROPERTY;

    std::vector<std::uint8_t> nested;
    append_struct_member(nested, options, N_ORIGIN, vector_name, origin, false);
    append_struct_member(nested, options, N_BOX_EXTENT, vector_name, extent, false);
    append_scalar_member(nested, options, N_SPHERE_RADIUS, scalar_name, radius_bytes);
    put_name(nested, N_NONE, 0U, options.swapped);

    std::vector<std::uint8_t> stream;
    append_outer_struct(stream, options, float_schema ? N_BOUNDS3F : N_BOUNDS, nested);
    Fixture fixture = make_fixture(std::move(stream), options.swapped, options.ue5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr)
        return;
    uasset_tagged_box_sphere_bounds_value value;
    std::memset(&value, 0x5A, sizeof(value));
    CHECK(uasset_package_get_tagged_box_sphere_bounds_property(fixture.owner.get(), &fixture.range,
                                                               0U, &value, nullptr) == UASSET_OK);
    CHECK(value.kind ==
          (float_schema ? UASSET_TAGGED_BOX_SPHERE_BOUNDS3F : UASSET_TAGGED_BOX_SPHERE_BOUNDS));
    CHECK(value.present == (UASSET_TAGGED_BOUNDS_ORIGIN | UASSET_TAGGED_BOUNDS_BOX_EXTENT |
                            UASSET_TAGGED_BOUNDS_SPHERE_RADIUS));
    CHECK(value.origin.kind ==
          (float_schema ? UASSET_FLOAT_STRUCT_VECTOR3F : UASSET_FLOAT_STRUCT_VECTOR));
    CHECK(value.origin.component_width == width && value.box_extent.component_width == width);
    for (std::size_t index = 0U; index < 3U; ++index) {
        CHECK(value.origin.component_bits[index] == origin_source[index]);
        CHECK(value.box_extent.component_bits[index] == extent_source[index]);
    }
    CHECK(value.origin.component_bits[3] == 0U);
    CHECK(value.sphere_radius.width == (lwc ? 8U : 4U) && value.sphere_radius.bits == radius_bits);
}

void test_bounds_rejections(const StreamOptions& options) {
    const std::uint64_t words[3] = {1U, 2U, 3U};
    const std::vector<std::uint8_t> vector =
        vector_bytes(words, 3U, options.ue5 >= 1004U ? 8U : 4U, options.swapped);
    {
        std::vector<std::uint8_t> nested;
        append_struct_member(nested, options, N_ORIGIN, N_VECTOR, vector, false);
        append_struct_member(nested, options, N_ORIGIN, N_VECTOR, vector, false);
        append_scalar_member(nested, options, N_SPHERE_RADIUS,
                             options.ue5 >= 1004U ? N_DOUBLE_PROPERTY : N_FLOAT_PROPERTY,
                             std::vector<std::uint8_t>(options.ue5 >= 1004U ? 8U : 4U, 0U));
        put_name(nested, N_NONE, 0U, options.swapped);
        std::vector<std::uint8_t> stream;
        append_outer_struct(stream, options, N_BOUNDS, nested);
        Fixture fixture = make_fixture(std::move(stream), options.swapped, options.ue5);
        CHECK(fixture.owner != nullptr);
        if (fixture.owner != nullptr) {
            uasset_tagged_box_sphere_bounds_value value;
            std::memset(&value, 0x5A, sizeof(value));
            const uasset_tagged_box_sphere_bounds_value sentinel = value;
            CHECK(uasset_package_get_tagged_box_sphere_bounds_property(
                      fixture.owner.get(), &fixture.range, 0U, &value, nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY);
            CHECK(std::memcmp(&value, &sentinel, sizeof(value)) == 0);
        }
    }
    {
        std::vector<std::uint8_t> nested;
        append_struct_member(nested, options, N_MIN, N_VECTOR, vector, false);
        put_name(nested, N_NONE, 0U, options.swapped);
        std::vector<std::uint8_t> stream;
        append_outer_struct(stream, options, N_BOX2D, nested);
        Fixture fixture = make_fixture(std::move(stream), options.swapped, options.ue5);
        CHECK(fixture.owner != nullptr);
        if (fixture.owner != nullptr) {
            uasset_tagged_box2d_value value;
            std::memset(&value, 0x5A, sizeof(value));
            CHECK(uasset_package_get_tagged_box2d_property(fixture.owner.get(), &fixture.range, 0U,
                                                           &value, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
        }
    }
    {
        std::vector<std::uint8_t> nested;
        append_struct_member(nested, options, N_ORIGIN, N_VECTOR, vector, false);
        append_scalar_member(nested, options, N_SPHERE_RADIUS, N_INT_PROPERTY,
                             std::vector<std::uint8_t>(4U, 0U));
        put_name(nested, N_NONE, 0U, options.swapped);
        std::vector<std::uint8_t> stream;
        append_outer_struct(stream, options, N_BOUNDS, nested);
        Fixture fixture = make_fixture(std::move(stream), options.swapped, options.ue5);
        CHECK(fixture.owner != nullptr);
        if (fixture.owner != nullptr) {
            uasset_tagged_box_sphere_bounds_value value;
            std::memset(&value, 0, sizeof(value));
            CHECK(uasset_package_get_tagged_box_sphere_bounds_property(
                      fixture.owner.get(), &fixture.range, 0U, &value, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
        }
    }
}

void test_skipped_member(bool swapped) {
    StreamOptions options;
    options.modern = true;
    options.swapped = swapped;
    options.ue5 = GModernUe5;
    const std::uint64_t min_words[2] = {0x3ff0000000000000ULL, 0x4000000000000000ULL};
    const std::vector<std::uint8_t> min_value = vector_bytes(min_words, 2U, 8U, options.swapped);
    std::vector<std::uint8_t> nested;
    append_struct_member(nested, options, N_MIN, N_VECTOR2D, min_value, false);
    append_struct_member(nested, options, N_MAX, N_VECTOR2D, min_value, true);
    put_name(nested, N_NONE, 0U, options.swapped);
    std::vector<std::uint8_t> stream;
    append_outer_struct(stream, options, N_BOX2D, nested);
    Fixture fixture = make_fixture(std::move(stream), options.swapped, options.ue5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr)
        return;
    uasset_tagged_box2d_value value;
    std::memset(&value, 0x5A, sizeof(value));
    CHECK(uasset_package_get_tagged_box2d_property(fixture.owner.get(), &fixture.range, 0U, &value,
                                                   nullptr) == UASSET_OK);
    CHECK(value.present == UASSET_TAGGED_BOX2D_MIN);
    CHECK(value.min.component_bits[0] == min_words[0] &&
          value.min.component_bits[1] == min_words[1]);
    CHECK(value.max.component_width == 0U);
}

void test_top_level_path_legacy(bool swapped) {
    std::vector<std::uint8_t> nested;
    auto append_legacy_name = [&](std::uint32_t field_name, std::uint32_t name_index,
                                  std::uint32_t suffix) {
        put_name(nested, field_name, 0U, swapped);
        put_name(nested, N_NAME_PROPERTY, 0U, swapped);
        put_word(nested, 8U, swapped);
        put_word(nested, 0U, swapped);
        nested.push_back(0U); /* HasPropertyGuid = false. */
        nested.push_back(0U); /* Empty extension block. */
        put_name(nested, name_index, suffix, swapped);
    };
    append_legacy_name(N_PACKAGE_NAME, N_ACTUAL_PACKAGE, GNameSuffix);
    append_legacy_name(N_ASSET_NAME, N_ACTUAL_ASSET, GNameSuffix);
    put_name(nested, N_NONE, 0U, swapped);

    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, swapped, N_TARGET, N_TOP_LEVEL_PATH, true, nested, GLegacyUe5);
    put_name(stream, N_NONE, 0U, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped, GLegacyUe5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr)
        return;
    uasset_top_level_path_value value;
    std::memset(&value, 0x5A, sizeof(value));
    CHECK(uasset_package_get_top_level_asset_path_property(fixture.owner.get(), &fixture.range, 0U,
                                                           &value, nullptr) == UASSET_OK);
    CHECK(value.present == (UASSET_TOP_LEVEL_PATH_PACKAGE_NAME | UASSET_TOP_LEVEL_PATH_ASSET_NAME));
    CHECK(value.package_name.index == static_cast<std::int32_t>(N_ACTUAL_PACKAGE) &&
          value.package_name.number == static_cast<std::int32_t>(GNameSuffix));
    CHECK(value.asset_name.index == static_cast<std::int32_t>(N_ACTUAL_ASSET) &&
          value.asset_name.number == static_cast<std::int32_t>(GNameSuffix));
}

void test_top_level_path_modern(bool swapped) {
    StreamOptions options;
    options.modern = true;
    options.swapped = swapped;
    options.ue5 = GModernUe5;
    std::vector<std::uint8_t> package_name;
    put_name(package_name, N_ACTUAL_PACKAGE, GNameSuffix, swapped);
    std::vector<std::uint8_t> asset_name;
    put_name(asset_name, N_ACTUAL_ASSET, GNameSuffix, swapped);
    std::vector<std::uint8_t> nested;
    put_modern_tag(nested, swapped, N_PACKAGE_NAME, N_NAME_PROPERTY, false, 0U, package_name);
    put_modern_tag(nested, swapped, N_ASSET_NAME, N_NAME_PROPERTY, false, 0U, asset_name);
    put_name(nested, N_NONE, 0U, swapped);
    std::vector<std::uint8_t> stream;
    append_outer_struct(stream, options, N_TOP_LEVEL_PATH, nested);
    Fixture fixture = make_fixture(std::move(stream), swapped, GModernUe5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr)
        return;
    uasset_top_level_path_value value;
    std::memset(&value, 0x5A, sizeof(value));
    CHECK(uasset_package_get_top_level_asset_path_property(fixture.owner.get(), &fixture.range, 0U,
                                                           &value, nullptr) == UASSET_OK);
    CHECK(value.present == (UASSET_TOP_LEVEL_PATH_PACKAGE_NAME | UASSET_TOP_LEVEL_PATH_ASSET_NAME));
    CHECK(value.package_name.index == static_cast<std::int32_t>(N_ACTUAL_PACKAGE) &&
          value.package_name.number == static_cast<std::int32_t>(GNameSuffix));
    CHECK(value.asset_name.index == static_cast<std::int32_t>(N_ACTUAL_ASSET) &&
          value.asset_name.number == static_cast<std::int32_t>(GNameSuffix));
}

bool export_unchanged(const Fixture& fixture) {
    const std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    return uasset_package_get_export_payload(fixture.owner.get(), 0U, &bytes, &size, nullptr) ==
               UASSET_OK &&
           bytes != nullptr && size == fixture.payload.size() &&
           std::memcmp(bytes, fixture.payload.data(), size) == 0;
}

std::vector<std::uint8_t> export_bytes(const Fixture& fixture) {
    const std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    if (uasset_package_get_export_payload(fixture.owner.get(), 0U, &bytes, &size, nullptr) !=
            UASSET_OK ||
        bytes == nullptr)
        return {};
    return std::vector<std::uint8_t>(bytes, bytes + size);
}

void test_box2d_setter(const StreamOptions& options) {
    const bool wide = options.ue5 >= 1004U;
    const std::size_t width = wide ? 8U : 4U;
    const std::uint64_t min_source[2] = {0x3ff0000000000000ULL, 0x4000000000000000ULL};
    const std::uint64_t max_source[2] = {0x4008000000000000ULL, 0x4010000000000000ULL};
    const std::uint64_t min32[2] = {0x3f800000ULL, 0x40000000ULL};
    const std::uint64_t max32[2] = {0x40400000ULL, 0x40800000ULL};
    const std::uint64_t* min_values = wide ? min_source : min32;
    const std::uint64_t* max_values = wide ? max_source : max32;
    std::vector<std::uint8_t> nested;
    append_struct_member(nested, options, N_MIN, N_VECTOR2D,
                         vector_bytes(min_values, 2U, width, options.swapped), false);
    append_struct_member(nested, options, N_MAX, N_VECTOR2D,
                         vector_bytes(max_values, 2U, width, options.swapped), false);
    append_scalar_member(nested, options, N_FUTURE, N_INT_PROPERTY,
                         vector_bytes(max_values, 1U, 4U, options.swapped));
    put_name(nested, N_NONE, 0U, options.swapped);
    std::vector<std::uint8_t> stream;
    append_outer_struct(stream, options, N_BOX2D, nested);
    Fixture fixture = make_fixture(std::move(stream), options.swapped, options.ue5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr)
        return;
    uasset_tagged_box2d_value value{};
    CHECK(uasset_package_get_tagged_box2d_property(fixture.owner.get(), &fixture.range, 0U, &value,
                                                   nullptr) == UASSET_OK);
    CHECK(uasset_package_set_tagged_box2d_property(fixture.owner.get(), &fixture.range, 0U, &value,
                                                   nullptr) == UASSET_OK);
    CHECK(export_unchanged(fixture));

    uasset_tagged_box2d_value changed = value;
    changed.present = UASSET_TAGGED_BOX2D_MIN;
    changed.min.component_bits[0] = 0x3ff8000000000000ULL;
    changed.min.component_bits[1] = 0x4004000000000000ULL;
    if (!wide) {
        changed.min.component_bits[0] = 0x3fc00000ULL;
        changed.min.component_bits[1] = 0x40100000ULL;
    }
    CHECK(uasset_package_set_tagged_box2d_property(fixture.owner.get(), &fixture.range, 0U,
                                                   &changed, nullptr) == UASSET_OK);
    uasset_tagged_box2d_value read{};
    CHECK(uasset_package_get_tagged_box2d_property(fixture.owner.get(), &fixture.range, 0U, &read,
                                                   nullptr) == UASSET_OK);
    CHECK(read.min.component_bits[0] == changed.min.component_bits[0] &&
          read.min.component_bits[1] == changed.min.component_bits[1]);
    CHECK(read.max.component_bits[0] == value.max.component_bits[0] &&
          read.max.component_bits[1] == value.max.component_bits[1]);
    const std::vector<std::uint8_t> after_change = export_bytes(fixture);
    CHECK(after_change.size() == fixture.payload.size() && !after_change.empty() &&
          after_change.back() == fixture.payload.back());

    uasset_tagged_box2d_value bad = changed;
    bad.kind = UASSET_TAGGED_BOX2F;
    CHECK(uasset_package_set_tagged_box2d_property(fixture.owner.get(), &fixture.range, 0U, &bad,
                                                   nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(export_bytes(fixture) == after_change);
    bad = changed;
    bad.present = 0x80U;
    CHECK(uasset_package_set_tagged_box2d_property(fixture.owner.get(), &fixture.range, 0U, &bad,
                                                   nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(export_bytes(fixture) == after_change);
}

void test_bounds_setter(const StreamOptions& options) {
    const bool wide = options.modern && options.ue5 >= 1004U;
    const std::size_t width = wide ? 8U : 4U;
    const std::uint64_t origin[3] = {0x3ff0000000000000ULL, 0x4000000000000000ULL,
                                     0x4008000000000000ULL};
    const std::uint64_t extent[3] = {0x4010000000000000ULL, 0x4014000000000000ULL,
                                     0x4018000000000000ULL};
    const std::uint64_t origin32[3] = {0x3f800000ULL, 0x40000000ULL, 0x40400000ULL};
    const std::uint64_t extent32[3] = {0x40800000ULL, 0x40a00000ULL, 0x40c00000ULL};
    const std::uint64_t* o = wide ? origin : origin32;
    const std::uint64_t* e = wide ? extent : extent32;
    std::vector<std::uint8_t> radius_bytes;
    if (wide)
        put_u64_value(radius_bytes, 0x4010000000000000ULL, options.swapped);
    else
        put_word_value(radius_bytes, 0x40800000U, options.swapped);
    std::vector<std::uint8_t> nested;
    append_struct_member(nested, options, N_ORIGIN, wide ? N_VECTOR : N_VECTOR3F,
                         vector_bytes(o, 3U, width, options.swapped), false);
    append_struct_member(nested, options, N_BOX_EXTENT, wide ? N_VECTOR : N_VECTOR3F,
                         vector_bytes(e, 3U, width, options.swapped), false);
    append_scalar_member(nested, options, N_SPHERE_RADIUS,
                         wide ? N_DOUBLE_PROPERTY : N_FLOAT_PROPERTY, radius_bytes);
    put_name(nested, N_NONE, 0U, options.swapped);
    std::vector<std::uint8_t> stream;
    append_outer_struct(stream, options, wide ? N_BOUNDS : N_BOUNDS3F, nested);
    Fixture fixture = make_fixture(std::move(stream), options.swapped, options.ue5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr)
        return;
    uasset_tagged_box_sphere_bounds_value value{};
    CHECK(uasset_package_get_tagged_box_sphere_bounds_property(fixture.owner.get(), &fixture.range,
                                                               0U, &value, nullptr) == UASSET_OK);
    CHECK(uasset_package_set_tagged_box_sphere_bounds_property(fixture.owner.get(), &fixture.range,
                                                               0U, &value, nullptr) == UASSET_OK);
    CHECK(export_unchanged(fixture));

    uasset_tagged_box_sphere_bounds_value changed = value;
    changed.present = UASSET_TAGGED_BOUNDS_ORIGIN | UASSET_TAGGED_BOUNDS_SPHERE_RADIUS;
    changed.origin.component_bits[0] = wide ? 0x3ff8000000000000ULL : 0x3fc00000ULL;
    changed.sphere_radius.bits = wide ? 0x4000000000000000ULL : 0x40000000ULL;
    CHECK(uasset_package_set_tagged_box_sphere_bounds_property(fixture.owner.get(), &fixture.range,
                                                               0U, &changed, nullptr) == UASSET_OK);
    uasset_tagged_box_sphere_bounds_value read{};
    CHECK(uasset_package_get_tagged_box_sphere_bounds_property(fixture.owner.get(), &fixture.range,
                                                               0U, &read, nullptr) == UASSET_OK);
    CHECK(read.origin.component_bits[0] == changed.origin.component_bits[0] &&
          read.sphere_radius.bits == changed.sphere_radius.bits);
    CHECK(read.box_extent.component_bits[0] == value.box_extent.component_bits[0]);
    const std::vector<std::uint8_t> after_change = export_bytes(fixture);
    CHECK(after_change.size() == fixture.payload.size() && !after_change.empty() &&
          after_change.back() == fixture.payload.back());

    uasset_tagged_box_sphere_bounds_value bad = changed;
    bad.sphere_radius.width = wide ? 4U : 8U;
    CHECK(uasset_package_set_tagged_box_sphere_bounds_property(fixture.owner.get(), &fixture.range,
                                                               0U, &bad, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(export_bytes(fixture) == after_change);
    bad = changed;
    bad.kind = wide ? UASSET_TAGGED_BOX_SPHERE_BOUNDS3F : UASSET_TAGGED_BOX_SPHERE_BOUNDS;
    CHECK(uasset_package_set_tagged_box_sphere_bounds_property(fixture.owner.get(), &fixture.range,
                                                               0U, &bad, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(export_bytes(fixture) == after_change);
}

void test_skipped_setter_refusals() {
    StreamOptions options;
    options.modern = true;
    options.swapped = false;
    options.ue5 = GModernUe5;
    const std::uint64_t min_words[2] = {0x3ff0000000000000ULL, 0x4000000000000000ULL};
    std::vector<std::uint8_t> nested;
    append_struct_member(nested, options, N_MIN, N_VECTOR2D, vector_bytes(min_words, 2U, 8U, false),
                         false);
    append_struct_member(nested, options, N_MAX, N_VECTOR2D, {}, true);
    put_name(nested, N_NONE, 0U, false);
    std::vector<std::uint8_t> stream;
    append_outer_struct(stream, options, N_BOX2D, nested);
    Fixture fixture = make_fixture(std::move(stream), false, GModernUe5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr)
        return;
    uasset_tagged_box2d_value value{};
    value.kind = UASSET_TAGGED_BOX2D;
    value.present = UASSET_TAGGED_BOX2D_MAX;
    value.max.kind = UASSET_FLOAT_STRUCT_VECTOR2D;
    value.max.component_width = 8U;
    value.max.component_bits[0] = min_words[0];
    value.max.component_bits[1] = min_words[1];
    CHECK(uasset_package_set_tagged_box2d_property(fixture.owner.get(), &fixture.range, 0U, &value,
                                                   nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(export_unchanged(fixture));
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        StreamOptions modern;
        modern.modern = true;
        modern.swapped = is_swapped;
        modern.ue5 = GModernUe5;
        test_box2d_variant(false, modern);
        test_box2d_variant(true, modern);
        test_box_sphere_bounds_variant(false, modern);
        test_box_sphere_bounds_variant(true, modern);
        test_bounds_rejections(modern);
        test_skipped_member(is_swapped);
        test_box2d_setter(modern);
        test_bounds_setter(modern);
        if (!is_swapped)
            test_skipped_setter_refusals();

        StreamOptions legacy;
        legacy.modern = false;
        legacy.swapped = is_swapped;
        legacy.ue5 = GLegacyUe5;
        test_box2d_variant(false, legacy);
        test_box2d_variant(true, legacy);
        test_box_sphere_bounds_variant(false, legacy);
        test_box_sphere_bounds_variant(true, legacy);
        test_bounds_rejections(legacy);
        test_box2d_setter(legacy);
        test_bounds_setter(legacy);

        StreamOptions pre_lwc = legacy;
        pre_lwc.ue5 = GPreLwcUe5;
        test_box2d_variant(false, pre_lwc);
        test_box_sphere_bounds_variant(false, pre_lwc);

        test_top_level_path_legacy(is_swapped);
        test_top_level_path_modern(is_swapped);
    }
    return GFailures == 0 ? 0 : 1;
}
