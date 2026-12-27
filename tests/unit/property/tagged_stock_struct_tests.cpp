// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/tagged_stock_struct.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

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
    N_TARGET,
    N_TRANSFORM,
    N_FTRANSFORM,
    N_TRANSFORM3F,
    N_FTRANSFORM3F,
    N_BOX2D,
    N_FBOX2D,
    N_BOX2F,
    N_FBOX2F,
    N_BOUNDS,
    N_FBOUNDS,
    N_BOUNDS3F,
    N_FBOUNDS3F,
    N_TOP_LEVEL,
    N_FTOP_LEVEL,
    N_FRAME_RATE,
    N_FFRAME_RATE,
    N_FRAME_TIME,
    N_FFRAME_TIME,
    N_QUALIFIED_FRAME_TIME,
    N_FQUALIFIED_FRAME_TIME,
    N_TIMECODE,
    N_FTIMECODE,
    N_RANDOM_STREAM,
    N_FRANDOM_STREAM,
    N_ORIENTED_BOX,
    N_FORIENTED_BOX,
    N_INT_PROPERTY,
    N_UINT32_PROPERTY,
    N_STR_PROPERTY,
    N_NAME_PROPERTY,
    N_FLOAT_PROPERTY,
    N_DOUBLE_PROPERTY,
    N_BOOL_PROPERTY,
    N_UNKNOWN_PROPERTY,
    N_MIN,
    N_MAX,
    N_ORIGIN,
    N_BOX_EXTENT,
    N_SPHERE_RADIUS,
    N_PACKAGE_NAME,
    N_ASSET_NAME,
    N_NUMERATOR,
    N_DENOMINATOR,
    N_FRAME_NUMBER,
    N_SUB_FRAME,
    N_TIME,
    N_RATE,
    N_HOURS,
    N_BDROP_FRAME,
    N_VECTOR,
    N_VECTOR2D,
    N_SYNTHETIC_ALPHA,
    N_SYNTHETIC_BETA,
    N_SYNTHETIC_FUTURE,
    N_SYNTHETIC_EXTRA,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None",
                                     "/Script/CoreUObject",
                                     "Package",
                                     "Class",
                                     "Object",
                                     "Asset",
                                     "StructProperty",
                                     "Target",
                                     "Transform",
                                     "FTransform",
                                     "Transform3f",
                                     "FTransform3f",
                                     "Box2D",
                                     "FBox2D",
                                     "Box2f",
                                     "FBox2f",
                                     "BoxSphereBounds",
                                     "FBoxSphereBounds",
                                     "BoxSphereBounds3f",
                                     "FBoxSphereBounds3f",
                                     "TopLevelAssetPath",
                                     "FTopLevelAssetPath",
                                     "FrameRate",
                                     "FFrameRate",
                                     "FrameTime",
                                     "FFrameTime",
                                     "QualifiedFrameTime",
                                     "FQualifiedFrameTime",
                                     "Timecode",
                                     "FTimecode",
                                     "RandomStream",
                                     "FRandomStream",
                                     "OrientedBox",
                                     "FOrientedBox",
                                     "IntProperty",
                                     "UInt32Property",
                                     "StrProperty",
                                     "NameProperty",
                                     "FloatProperty",
                                     "DoubleProperty",
                                     "BoolProperty",
                                     "UnknownProperty",
                                     "Min",
                                     "Max",
                                     "Origin",
                                     "BoxExtent",
                                     "SphereRadius",
                                     "PackageName",
                                     "AssetName",
                                     "Numerator",
                                     "Denominator",
                                     "FrameNumber",
                                     "SubFrame",
                                     "Time",
                                     "Rate",
                                     "Hours",
                                     "bDropFrame",
                                     "Vector",
                                     "Vector2D",
                                     "SyntheticAlpha",
                                     "SyntheticBeta",
                                     "SyntheticFuture",
                                     "SyntheticExtra"};

constexpr std::uint32_t GModernUe5 = 1018U;
constexpr std::uint32_t GLegacyUe5 = 1011U;
constexpr std::uint8_t GBinaryFlag = 0x08U;
constexpr std::uint8_t GBoolTrueFlag = 0x10U;
constexpr std::uint32_t GUe4Version = 522U;
constexpr std::int32_t GBetaValue = -7;
constexpr std::uint32_t GNumeratorValue = 30000U;
constexpr std::uint32_t GDenominatorValue = 1001U;
constexpr std::int32_t GHoursValue = 2;
constexpr std::uint64_t GDoubleBits = 0x4004000000000000ULL;
constexpr std::uint8_t GUnknownBytes[4] = {0xDEU, 0xADU, 0xBEU, 0xEFU};

struct StockCase {
    std::uint32_t kind;
    std::uint32_t name;
    std::uint8_t reader;
};

const StockCase GStockCases[] = {
    {UASSET_TAGGED_STOCK_STRUCT_TRANSFORM, N_TRANSFORM, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TRANSFORM, N_FTRANSFORM, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TRANSFORM3F, N_TRANSFORM3F, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TRANSFORM3F, N_FTRANSFORM3F, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX2D, N_BOX2D, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX2D, N_FBOX2D, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX2F, N_BOX2F, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX2F, N_FBOX2F, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX_SPHERE_BOUNDS, N_BOUNDS, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX_SPHERE_BOUNDS, N_FBOUNDS, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX_SPHERE_BOUNDS3F, N_BOUNDS3F, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_BOX_SPHERE_BOUNDS3F, N_FBOUNDS3F, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TOP_LEVEL_ASSET_PATH, N_TOP_LEVEL, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TOP_LEVEL_ASSET_PATH, N_FTOP_LEVEL, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_FRAME_RATE, N_FRAME_RATE, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_FRAME_RATE, N_FFRAME_RATE, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_FRAME_TIME, N_FRAME_TIME, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_FRAME_TIME, N_FFRAME_TIME, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_QUALIFIED_FRAME_TIME, N_QUALIFIED_FRAME_TIME, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_QUALIFIED_FRAME_TIME, N_FQUALIFIED_FRAME_TIME, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TIMECODE, N_TIMECODE, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_TIMECODE, N_FTIMECODE, 1U},
    {UASSET_TAGGED_STOCK_STRUCT_RANDOM_STREAM, N_RANDOM_STREAM, 0U},
    {UASSET_TAGGED_STOCK_STRUCT_RANDOM_STREAM, N_FRANDOM_STREAM, 0U},
    {UASSET_TAGGED_STOCK_STRUCT_ORIENTED_BOX, N_ORIENTED_BOX, 0U},
    {UASSET_TAGGED_STOCK_STRUCT_ORIENTED_BOX, N_FORIENTED_BOX, 0U}};

void put_word(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

void put_u64(Bytes& out, std::uint64_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        const std::uint32_t byte = swapped ? 7U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

void put_name(Bytes& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

void put_fstring(Bytes& out, const char* text, bool swapped) {
    const std::uint32_t length = static_cast<std::uint32_t>(std::strlen(text));
    put_word(out, length + 1U, swapped);
    out.insert(out.end(), text, text + length);
    out.push_back(0U);
}

void put_outer_modern(Bytes& out, bool swapped, std::uint32_t stock_name, const Bytes& nested) {
    put_name(out, N_TARGET, swapped);
    put_name(out, N_STRUCT_PROPERTY, swapped);
    put_word(out, 1U, swapped);
    put_name(out, stock_name, swapped);
    put_word(out, 1U, swapped);
    put_name(out, N_CORE, swapped);
    put_word(out, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(nested.size()), swapped);
    out.push_back(0U);
    out.insert(out.end(), nested.begin(), nested.end());
}

void put_outer_legacy(Bytes& out, bool swapped, std::uint32_t stock_name, const Bytes& nested) {
    put_name(out, N_TARGET, swapped);
    put_name(out, N_STRUCT_PROPERTY, swapped);
    put_word(out, static_cast<std::uint32_t>(nested.size()), swapped);
    put_word(out, 0U, swapped);
    put_name(out, stock_name, swapped);
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        put_word(out, 0U, swapped);
    }
    out.push_back(0U);
    out.push_back(0U);
    out.insert(out.end(), nested.begin(), nested.end());
}

void put_leaf(Bytes& out, bool swapped, std::uint32_t property, std::uint32_t type,
              std::uint8_t flags, const Bytes& value) {
    put_name(out, property, swapped);
    put_name(out, type, swapped);
    put_word(out, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(flags);
    out.insert(out.end(), value.begin(), value.end());
}

void put_stock_member(Bytes& out, bool swapped, std::uint32_t property, std::uint32_t stock_type,
                      std::uint8_t flags, const Bytes& value) {
    put_name(out, property, swapped);
    put_name(out, N_STRUCT_PROPERTY, swapped);
    put_word(out, 1U, swapped);
    put_name(out, stock_type, swapped);
    put_word(out, 1U, swapped);
    put_name(out, N_CORE, swapped);
    put_word(out, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(flags);
    out.insert(out.end(), value.begin(), value.end());
}

void put_none(Bytes& out, bool swapped) {
    put_name(out, N_NONE, swapped);
}

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    Bytes payload;
    uasset_tagged_stream_range range{};
};

Fixture make_fixture(Bytes stream, bool swapped, std::uint32_t ue5) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    if (fixture.owner == nullptr) {
        return fixture;
    }
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        if (uasset_package_add_name(fixture.owner.get(), GNames[index], &added, nullptr) !=
            UASSET_OK) {
            return Fixture{};
        }
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    std::uint32_t index = 0U;
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    import.outer_index = -1;
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }
    const std::size_t stream_length = stream.size();
    fixture.payload = std::move(stream);
    fixture.payload.push_back(0xE5U);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(N_ASSET);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    if (uasset_package_add_export(fixture.owner.get(), &entry, fixture.payload.data(),
                                  fixture.payload.size(), &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }
    fixture.owner->package.summary.versions.ue4 = GUe4Version;
    fixture.owner->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5);
    fixture.owner->package.byte_swapped = swapped;
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = 0U;
    fixture.range.class_stream = 0U;
    return fixture;
}

bool node_name_is(const uasset_property_value* value, std::uint32_t node, const char* expected) {
    uasset_string text{nullptr, 0U};
    const uasset_status status =
        uasset_property_value_get_property_name(value, node, &text, nullptr);
    const bool equal = status == UASSET_OK && text.data != nullptr &&
                       text.length == std::strlen(expected) &&
                       std::memcmp(text.data, expected, text.length) == 0;
    uasset_string_release(&text);
    return equal;
}

bool node_type_is(const uasset_property_value* value, std::uint32_t node, const char* expected) {
    uasset_string text{nullptr, 0U};
    const uasset_status status = uasset_property_value_get_type_name(value, node, &text, nullptr);
    const bool equal = status == UASSET_OK && text.data != nullptr &&
                       text.length == std::strlen(expected) &&
                       std::memcmp(text.data, expected, text.length) == 0;
    uasset_string_release(&text);
    return equal;
}

bool root_name_is(const uasset_property_value* value, const char* expected) {
    uasset_string text{nullptr, 0U};
    const uasset_status status = uasset_property_value_get_name_text(value, 0U, &text, nullptr);
    const bool equal = status == UASSET_OK && text.data != nullptr &&
                       text.length == std::strlen(expected) &&
                       std::memcmp(text.data, expected, text.length) == 0;
    uasset_string_release(&text);
    return equal;
}

void test_stock_identity_and_empty_generic(bool swapped) {
    for (const StockCase& entry : GStockCases) {
        for (std::uint32_t legacy = 0U; legacy <= 1U; ++legacy) {
            Bytes nested;
            put_none(nested, swapped);
            Bytes stream;
            if (legacy != 0U) {
                put_outer_legacy(stream, swapped, entry.name, nested);
            } else {
                put_outer_modern(stream, swapped, entry.name, nested);
            }
            put_none(stream, swapped);
            Fixture fixture =
                make_fixture(std::move(stream), swapped, legacy != 0U ? GLegacyUe5 : GModernUe5);
            CHECK(fixture.owner != nullptr);
            if (fixture.owner == nullptr) {
                continue;
            }
            uasset_tagged_stock_struct_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_classify_tagged_stock_struct(fixture.owner.get(), &fixture.range,
                                                              0U, &info, nullptr) == UASSET_OK);
            CHECK(info.struct_size == sizeof(info) && info.kind == entry.kind);
            CHECK(info.stored_identity.index == static_cast<std::int32_t>(entry.name));
            CHECK(info.modern_identity == (legacy == 0U ? 1U : 0U));
            CHECK(info.legacy_tag == (legacy != 0U ? 1U : 0U));
            CHECK(info.dedicated_reader_available == entry.reader);

            uasset_property_value* value = nullptr;
            CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U,
                                                       &value, nullptr) == UASSET_OK);
            CHECK(value != nullptr);
            if (value != nullptr) {
                uasset_value_node_info root;
                std::memset(&root, 0, sizeof(root));
                CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK);
                CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 0U);
                CHECK(root_name_is(value, GNames[entry.name]));
                uasset_property_value_release(value);
            }
        }
    }
}

void test_unknown_reflected_generic(bool swapped, std::uint32_t stock_name,
                                    std::uint32_t expected_kind) {
    Bytes nested;
    Bytes beta;
    put_word(beta, static_cast<std::uint32_t>(GBetaValue), swapped);
    put_leaf(nested, swapped, N_SYNTHETIC_BETA, N_INT_PROPERTY, 0U, beta);
    Bytes alpha;
    put_fstring(alpha, "opaque", swapped);
    put_leaf(nested, swapped, N_SYNTHETIC_ALPHA, N_STR_PROPERTY, 0U, alpha);
    const Bytes future = {GUnknownBytes[0], GUnknownBytes[1], GUnknownBytes[2], GUnknownBytes[3]};
    put_leaf(nested, swapped, N_SYNTHETIC_FUTURE, N_UNKNOWN_PROPERTY, 0U, future);
    put_none(nested, swapped);

    Bytes stream;
    put_outer_modern(stream, swapped, stock_name, nested);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped, GModernUe5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return;
    }
    uasset_tagged_stock_struct_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_classify_tagged_stock_struct(fixture.owner.get(), &fixture.range, 0U,
                                                      &info, nullptr) == UASSET_OK);
    CHECK(info.kind == expected_kind && info.dedicated_reader_available == 0U);

    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                               nullptr) == UASSET_OK);
    CHECK(value != nullptr);
    if (value == nullptr) {
        return;
    }
    uasset_value_node_info root;
    std::memset(&root, 0, sizeof(root));
    CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK);
    CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 3U);
    CHECK(root_name_is(value, GNames[stock_name]));

    const std::uint32_t beta_node = root.first_child;
    CHECK(beta_node != UASSET_VALUE_NO_INDEX && node_name_is(value, beta_node, "SyntheticBeta") &&
          node_type_is(value, beta_node, "IntProperty"));
    uasset_value_node_info beta_info;
    std::memset(&beta_info, 0, sizeof(beta_info));
    CHECK(uasset_property_value_get_node(value, beta_node, &beta_info, nullptr) == UASSET_OK);
    CHECK(beta_info.kind == UASSET_VALUE_INT32 && beta_info.numeric.value.i32 == GBetaValue);

    const std::uint32_t alpha_node = beta_info.next_sibling;
    CHECK(alpha_node != UASSET_VALUE_NO_INDEX &&
          node_name_is(value, alpha_node, "SyntheticAlpha") &&
          node_type_is(value, alpha_node, "StrProperty"));
    uasset_value_node_info alpha_info;
    std::memset(&alpha_info, 0, sizeof(alpha_info));
    CHECK(uasset_property_value_get_node(value, alpha_node, &alpha_info, nullptr) == UASSET_OK);
    CHECK(alpha_info.kind == UASSET_VALUE_FSTRING);
    uasset_string text{nullptr, 0U};
    CHECK(uasset_property_value_get_string(value, alpha_node, &text, nullptr) == UASSET_OK);
    CHECK(text.data != nullptr && text.length == std::strlen("opaque") &&
          std::memcmp(text.data, "opaque", text.length) == 0);
    uasset_string_release(&text);

    const std::uint32_t future_node = alpha_info.next_sibling;
    CHECK(future_node != UASSET_VALUE_NO_INDEX &&
          node_name_is(value, future_node, "SyntheticFuture") &&
          node_type_is(value, future_node, "UnknownProperty"));
    uasset_value_node_info future_info;
    std::memset(&future_info, 0, sizeof(future_info));
    CHECK(uasset_property_value_get_node(value, future_node, &future_info, nullptr) == UASSET_OK);
    CHECK(future_info.kind == UASSET_VALUE_UNKNOWN && future_info.value_size == future.size());
    uasset_value_wire_view wire{};
    CHECK(uasset_property_value_get_wire(value, future_node, &wire, nullptr) == UASSET_OK);
    CHECK(wire.size == future.size() && wire.data != nullptr &&
          std::memcmp(wire.data, future.data(), future.size()) == 0);
    CHECK(future_info.next_sibling == UASSET_VALUE_NO_INDEX);
    uasset_property_value_release(value);
}

void test_supported_generic_members(bool swapped) {
    // Box2D: reversed fields plus unknown extra; generic decoder matches by tag names.
    {
        Bytes min_value;
        put_u64(min_value, 0x3FF0000000000000ULL, swapped);
        put_u64(min_value, 0x4000000000000000ULL, swapped);
        Bytes max_value;
        put_u64(max_value, 0x4008000000000000ULL, swapped);
        put_u64(max_value, 0x4010000000000000ULL, swapped);
        Bytes nested;
        put_stock_member(nested, swapped, N_MAX, N_VECTOR2D, GBinaryFlag, max_value);
        Bytes extra;
        put_word(extra, 9U, swapped);
        put_leaf(nested, swapped, N_SYNTHETIC_EXTRA, N_INT_PROPERTY, 0U, extra);
        put_stock_member(nested, swapped, N_MIN, N_VECTOR2D, GBinaryFlag, min_value);
        put_none(nested, swapped);
        Bytes stream;
        put_outer_modern(stream, swapped, N_BOX2D, nested);
        put_none(stream, swapped);
        Fixture fixture = make_fixture(std::move(stream), swapped, GModernUe5);
        CHECK(fixture.owner != nullptr);
        if (fixture.owner == nullptr) {
            return;
        }
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                                   nullptr) == UASSET_OK);
        CHECK(value != nullptr && root_name_is(value, "Box2D"));
        if (value != nullptr) {
            uasset_value_node_info root;
            std::memset(&root, 0, sizeof(root));
            CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK &&
                  root.child_count == 3U);
            CHECK(node_name_is(value, root.first_child, "Max"));
            uasset_value_node_info first;
            std::memset(&first, 0, sizeof(first));
            CHECK(uasset_property_value_get_node(value, root.first_child, &first, nullptr) ==
                      UASSET_OK &&
                  first.kind == UASSET_VALUE_STRUCT && first.child_count == 2U);
            CHECK(node_name_is(value, first.next_sibling, "SyntheticExtra"));
            uasset_value_node_info second;
            std::memset(&second, 0, sizeof(second));
            CHECK(uasset_property_value_get_node(value, first.next_sibling, &second, nullptr) ==
                  UASSET_OK);
            CHECK(node_name_is(value, second.next_sibling, "Min"));
            uasset_property_value_release(value);
        }
    }
    // BoxSphereBounds: SphereRadius scalar and unknown well-framed child.
    {
        Bytes nested;
        Bytes radius;
        put_u64(radius, GDoubleBits, swapped);
        put_leaf(nested, swapped, N_SPHERE_RADIUS, N_DOUBLE_PROPERTY, 0U, radius);
        Bytes extra;
        put_word(extra, 1U, swapped);
        put_leaf(nested, swapped, N_SYNTHETIC_EXTRA, N_INT_PROPERTY, 0U, extra);
        put_none(nested, swapped);
        Bytes stream;
        put_outer_modern(stream, swapped, N_BOUNDS, nested);
        put_none(stream, swapped);
        Fixture fixture = make_fixture(std::move(stream), swapped, GModernUe5);
        CHECK(fixture.owner != nullptr);
        if (fixture.owner == nullptr) {
            return;
        }
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                                   nullptr) == UASSET_OK);
        CHECK(value != nullptr && root_name_is(value, "BoxSphereBounds"));
        if (value != nullptr) {
            uasset_value_node_info root;
            std::memset(&root, 0, sizeof(root));
            CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK &&
                  root.child_count == 2U && node_name_is(value, root.first_child, "SphereRadius"));
            uasset_value_node_info radius_info;
            std::memset(&radius_info, 0, sizeof(radius_info));
            CHECK(uasset_property_value_get_node(value, root.first_child, &radius_info, nullptr) ==
                  UASSET_OK);
            CHECK(radius_info.kind == UASSET_VALUE_DOUBLE && radius_info.numeric.value.f64 == 2.5);
            uasset_property_value_release(value);
        }
    }
    // TopLevelAssetPath: both FName members decoded generically.
    {
        Bytes nested;
        Bytes package_name;
        put_name(package_name, N_PACKAGE, swapped);
        Bytes asset_name;
        put_name(asset_name, N_ASSET, swapped);
        put_leaf(nested, swapped, N_PACKAGE_NAME, N_NAME_PROPERTY, 0U, package_name);
        put_leaf(nested, swapped, N_ASSET_NAME, N_NAME_PROPERTY, 0U, asset_name);
        put_none(nested, swapped);
        Bytes stream;
        put_outer_modern(stream, swapped, N_TOP_LEVEL, nested);
        put_none(stream, swapped);
        Fixture fixture = make_fixture(std::move(stream), swapped, GModernUe5);
        CHECK(fixture.owner != nullptr);
        if (fixture.owner == nullptr) {
            return;
        }
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                                   nullptr) == UASSET_OK);
        CHECK(value != nullptr && root_name_is(value, "TopLevelAssetPath"));
        if (value != nullptr) {
            uasset_value_node_info root;
            std::memset(&root, 0, sizeof(root));
            CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK &&
                  root.child_count == 2U && node_name_is(value, root.first_child, "PackageName"));
            uasset_value_node_info package_info;
            std::memset(&package_info, 0, sizeof(package_info));
            CHECK(uasset_property_value_get_node(value, root.first_child, &package_info, nullptr) ==
                  UASSET_OK);
            CHECK(package_info.kind == UASSET_VALUE_NAME &&
                  package_info.name_ref.index == static_cast<std::int32_t>(N_PACKAGE));
            CHECK(node_name_is(value, package_info.next_sibling, "AssetName"));
            uasset_property_value_release(value);
        }
    }
    // FrameRate and Timecode scalar/bool fields.
    {
        Bytes nested;
        Bytes numerator;
        put_word(numerator, GNumeratorValue, swapped);
        Bytes denominator;
        put_word(denominator, GDenominatorValue, swapped);
        put_leaf(nested, swapped, N_NUMERATOR, N_UINT32_PROPERTY, 0U, numerator);
        put_leaf(nested, swapped, N_DENOMINATOR, N_UINT32_PROPERTY, 0U, denominator);
        put_none(nested, swapped);
        Bytes stream;
        put_outer_modern(stream, swapped, N_FRAME_RATE, nested);
        put_none(stream, swapped);
        Fixture fixture = make_fixture(std::move(stream), swapped, GModernUe5);
        CHECK(fixture.owner != nullptr);
        if (fixture.owner == nullptr) {
            return;
        }
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                                   nullptr) == UASSET_OK);
        CHECK(value != nullptr && root_name_is(value, "FrameRate"));
        if (value != nullptr) {
            uasset_value_node_info root;
            std::memset(&root, 0, sizeof(root));
            CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK &&
                  root.child_count == 2U);
            uasset_value_node_info first;
            std::memset(&first, 0, sizeof(first));
            CHECK(uasset_property_value_get_node(value, root.first_child, &first, nullptr) ==
                  UASSET_OK);
            CHECK(first.kind == UASSET_VALUE_UINT32 && first.numeric.value.u32 == GNumeratorValue);
            uasset_value_node_info second;
            std::memset(&second, 0, sizeof(second));
            CHECK(uasset_property_value_get_node(value, first.next_sibling, &second, nullptr) ==
                  UASSET_OK);
            CHECK(second.kind == UASSET_VALUE_UINT32 &&
                  second.numeric.value.u32 == GDenominatorValue);
            uasset_property_value_release(value);
        }

        Bytes timecode;
        Bytes hours;
        put_word(hours, static_cast<std::uint32_t>(GHoursValue), swapped);
        put_leaf(timecode, swapped, N_HOURS, N_INT_PROPERTY, 0U, hours);
        put_leaf(timecode, swapped, N_BDROP_FRAME, N_BOOL_PROPERTY, GBoolTrueFlag, Bytes());
        put_none(timecode, swapped);
        stream.clear();
        put_outer_modern(stream, swapped, N_TIMECODE, timecode);
        put_none(stream, swapped);
        Fixture timecode_fixture = make_fixture(std::move(stream), swapped, GModernUe5);
        CHECK(timecode_fixture.owner != nullptr);
        if (timecode_fixture.owner == nullptr) {
            return;
        }
        value = nullptr;
        CHECK(uasset_package_decode_property_value(timecode_fixture.owner.get(),
                                                   &timecode_fixture.range, 0U, &value,
                                                   nullptr) == UASSET_OK);
        CHECK(value != nullptr && root_name_is(value, "Timecode"));
        if (value != nullptr) {
            uasset_value_node_info root;
            std::memset(&root, 0, sizeof(root));
            CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK &&
                  root.child_count == 2U);
            uasset_value_node_info first;
            std::memset(&first, 0, sizeof(first));
            CHECK(uasset_property_value_get_node(value, root.first_child, &first, nullptr) ==
                      UASSET_OK &&
                  first.kind == UASSET_VALUE_INT32 && first.numeric.value.i32 == GHoursValue);
            uasset_value_node_info second;
            std::memset(&second, 0, sizeof(second));
            CHECK(uasset_property_value_get_node(value, first.next_sibling, &second, nullptr) ==
                  UASSET_OK);
            CHECK(second.kind == UASSET_VALUE_BOOL && second.boolean == 1U);
            uasset_property_value_release(value);
        }
    }
}

void test_classifier_rejections(bool swapped) {
    Bytes nested;
    put_none(nested, swapped);
    Bytes stream;
    put_outer_modern(stream, swapped, N_PACKAGE, nested);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped, GModernUe5);
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return;
    }
    uasset_tagged_stock_struct_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_classify_tagged_stock_struct(fixture.owner.get(), &fixture.range, 0U,
                                                      &info, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(info.struct_size == 0U);
    CHECK(uasset_package_classify_tagged_stock_struct(nullptr, nullptr, 0U, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_classify_tagged_stock_struct(fixture.owner.get(), &fixture.range, 1U,
                                                      &info,
                                                      nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_stock_identity_and_empty_generic(is_swapped);
        test_unknown_reflected_generic(is_swapped, N_RANDOM_STREAM,
                                       UASSET_TAGGED_STOCK_STRUCT_RANDOM_STREAM);
        test_unknown_reflected_generic(is_swapped, N_FRANDOM_STREAM,
                                       UASSET_TAGGED_STOCK_STRUCT_RANDOM_STREAM);
        test_unknown_reflected_generic(is_swapped, N_ORIENTED_BOX,
                                       UASSET_TAGGED_STOCK_STRUCT_ORIENTED_BOX);
        test_unknown_reflected_generic(is_swapped, N_FORIENTED_BOX,
                                       UASSET_TAGGED_STOCK_STRUCT_ORIENTED_BOX);
        test_supported_generic_members(is_swapped);
        test_classifier_rejections(is_swapped);
    }
    if (GFailures == 0) {
        std::printf("[PASS] unit.tagged_stock_struct\n");
        return 0;
    }
    std::fprintf(stderr, "%d tagged stock struct check(s) failed\n", GFailures);
    return 1;
}
