// SPDX-License-Identifier: MPL-2.0

#include "support/property/frame_time_stream_fixture.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#undef CHECK

#include <libuasset/advanced/package/top_level_path.h>
#include <libuasset/advanced/property/core_struct.h>
#include <libuasset/advanced/property/float_struct.h>
#include <libuasset/advanced/property/native_geometry.h>
#include <libuasset/advanced/property/numeric.h>
#include <libuasset/advanced/property/tagged_bounds.h>
#include <libuasset/advanced/property/tagged_native.h>
#include <libuasset/advanced/property/transform.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "support/allocation/allocation_core_support.h"
#include "support/allocation/allocation_sweep_case.h"

using namespace allocation_test;

namespace {

constexpr std::uint32_t GUe4 = 522U;
constexpr std::uint8_t GNativeTagFlag = 0x08U;

struct NoOutputs {
    std::uint8_t reserved = 0U;
};

PackageOwner make_basic_package(const char* const* names, std::size_t name_count, std::uint32_t ue5,
                                std::uint32_t* out_class_import, std::uint32_t* out_class_object,
                                std::uint32_t* out_asset) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = static_cast<std::int32_t>(GUe4);
    package->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5);
    std::uint32_t index = 0U;
    for (std::size_t i = 0U; i < name_count; ++i) {
        CHECK(uasset_package_add_name(package.get(), names[i], &index, nullptr) == UASSET_OK);
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK);
    import.class_name.index = 3;
    import.object_name.index = 4;
    import.outer_index = -1;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK);
    if (out_class_import != nullptr) {
        *out_class_import = import_index;
    }
    if (out_class_object != nullptr) {
        *out_class_object = 4U;
    }
    if (out_asset != nullptr) {
        *out_asset = 5U;
    }
    return package;
}

struct RawStreamFixture {
    PackageOwner package{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
};

RawStreamFixture make_raw_stream_package(const char* const* names, std::size_t name_count,
                                         std::uint32_t ue5, std::vector<std::uint8_t> stream) {
    RawStreamFixture fixture;
    fixture.package = make_basic_package(names, name_count, ue5, nullptr, nullptr, nullptr);
    if (!fixture.package) {
        return fixture;
    }
    const std::size_t script_end = stream.size();
    fixture.payload = std::move(stream);
    fixture.payload.push_back(0xE5U);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(fixture.package.get(), &entry, fixture.payload.data(),
                                    fixture.payload.size(), &export_index, nullptr) == UASSET_OK);
    fixture.range = uasset_tagged_stream_range{0U, script_end, export_index, 0U};
    return fixture;
}

void put_le32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t i = 0U; i < 4U; ++i) {
        out.push_back(static_cast<std::uint8_t>(value >> (8U * i)));
    }
}

void put_le64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (std::uint32_t i = 0U; i < 8U; ++i) {
        out.push_back(static_cast<std::uint8_t>(value >> (8U * i)));
    }
}

void put_le_name(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number = 0U) {
    put_le32(out, index);
    put_le32(out, number);
}

void put_modern_struct_tag(std::vector<std::uint8_t>& out, std::uint32_t property_name,
                           std::uint32_t struct_name, const std::vector<std::uint8_t>& value,
                           std::uint8_t flags = 0U) {
    put_le_name(out, property_name);
    put_le_name(out, 6U); /* StructProperty. */
    put_le32(out, 1U);
    put_le_name(out, struct_name);
    put_le32(out, 1U);
    put_le_name(out, 1U); /* /Script/CoreUObject. */
    put_le32(out, 0U);
    put_le32(out, static_cast<std::uint32_t>(value.size()));
    out.push_back(flags);
    out.insert(out.end(), value.begin(), value.end());
}

void put_modern_scalar_tag(std::vector<std::uint8_t>& out, std::uint32_t property_name,
                           std::uint32_t type_name, const std::vector<std::uint8_t>& value) {
    put_le_name(out, property_name);
    put_le_name(out, type_name);
    put_le32(out, 0U);
    put_le32(out, static_cast<std::uint32_t>(value.size()));
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

RawStreamFixture make_bounds_box2d_fixture() {
    const char* const names[] = {"None",
                                 "/Script/CoreUObject",
                                 "Package",
                                 "Class",
                                 "Object",
                                 "Asset",
                                 "StructProperty",
                                 "Box2D",
                                 "Vector2D",
                                 "Min",
                                 "Max",
                                 "Target"};
    constexpr std::uint64_t GMin[2] = {0x3FF0000000000000ULL, 0x4000000000000000ULL};
    constexpr std::uint64_t GMax[2] = {0x4008000000000000ULL, 0x4010000000000000ULL};
    std::vector<std::uint8_t> nested;
    for (std::uint32_t i = 0U; i < 2U; ++i) {
        put_le64(nested, GMin[i]);
    }
    const std::vector<std::uint8_t> min_bytes = nested;
    nested.clear();
    for (std::uint32_t i = 0U; i < 2U; ++i) {
        put_le64(nested, GMax[i]);
    }
    const std::vector<std::uint8_t> max_bytes = nested;
    nested.clear();
    put_modern_struct_tag(nested, 9U, 8U, min_bytes, GNativeTagFlag);
    put_modern_struct_tag(nested, 10U, 8U, max_bytes, GNativeTagFlag);
    put_le_name(nested, 0U);
    std::vector<std::uint8_t> stream;
    put_modern_struct_tag(stream, 11U, 7U, nested);
    put_le_name(stream, 0U);
    return make_raw_stream_package(names, sizeof(names) / sizeof(names[0]), 1018U,
                                   std::move(stream));
}

RawStreamFixture make_bounds_sphere_fixture() {
    const char* const names[] = {
        "None",      "/Script/CoreUObject", "Package",         "Class",  "Object",
        "Asset",     "StructProperty",      "BoxSphereBounds", "Vector", "Origin",
        "BoxExtent", "SphereRadius",        "DoubleProperty",  "Target"};
    constexpr std::uint64_t GOrigin[3] = {0x3FF0000000000000ULL, 0x4000000000000000ULL,
                                          0x4008000000000000ULL};
    constexpr std::uint64_t GExtent[3] = {0x4010000000000000ULL, 0x4014000000000000ULL,
                                          0x4018000000000000ULL};
    constexpr std::uint64_t GRadius = 0x4010000000000000ULL;
    std::vector<std::uint8_t> bytes;
    for (std::uint32_t i = 0U; i < 3U; ++i) {
        put_le64(bytes, GOrigin[i]);
    }
    const std::vector<std::uint8_t> origin = bytes;
    bytes.clear();
    for (std::uint32_t i = 0U; i < 3U; ++i) {
        put_le64(bytes, GExtent[i]);
    }
    const std::vector<std::uint8_t> extent = bytes;
    bytes.clear();
    put_le64(bytes, GRadius);
    const std::vector<std::uint8_t> radius = bytes;
    std::vector<std::uint8_t> nested;
    put_modern_struct_tag(nested, 9U, 8U, origin, GNativeTagFlag);
    put_modern_struct_tag(nested, 10U, 8U, extent, GNativeTagFlag);
    put_modern_scalar_tag(nested, 11U, 12U, radius);
    put_le_name(nested, 0U);
    std::vector<std::uint8_t> stream;
    put_modern_struct_tag(stream, 13U, 7U, nested);
    put_le_name(stream, 0U);
    return make_raw_stream_package(names, sizeof(names) / sizeof(names[0]), 1018U,
                                   std::move(stream));
}

RawStreamFixture make_top_level_fixture() {
    const char* const names[] = {
        "None",         "/Script/CoreUObject", "Package",           "Class",       "Object",
        "Asset",        "StructProperty",      "TopLevelAssetPath", "PackageName", "AssetName",
        "NameProperty", "ActualPackage",       "ActualAsset",       "Target"};
    std::vector<std::uint8_t> package_ref;
    put_le_name(package_ref, 11U, 7U);
    std::vector<std::uint8_t> asset_ref;
    put_le_name(asset_ref, 12U, 7U);
    std::vector<std::uint8_t> nested;
    put_modern_scalar_tag(nested, 8U, 10U, package_ref);
    put_modern_scalar_tag(nested, 9U, 10U, asset_ref);
    put_le_name(nested, 0U);
    std::vector<std::uint8_t> stream;
    put_modern_struct_tag(stream, 13U, 7U, nested);
    put_le_name(stream, 0U);
    return make_raw_stream_package(names, sizeof(names) / sizeof(names[0]), 1018U,
                                   std::move(stream));
}

void put_legacy_tag(std::vector<std::uint8_t>& out, std::uint32_t property_name,
                    std::uint32_t type_name, std::uint32_t size, std::uint32_t struct_name,
                    bool struct_value) {
    put_le_name(out, property_name);
    put_le_name(out, type_name);
    put_le32(out, size);
    put_le32(out, 0U);
    if (struct_value) {
        put_le_name(out, struct_name);
        for (std::uint32_t i = 0U; i < 4U; ++i) {
            put_le32(out, 0U);
        }
    }
    out.push_back(0U);
    out.push_back(0U);
}

RawStreamFixture make_transform_fixture() {
    const char* const names[] = {
        "None",     "/Script/CoreUObject", "Package",   "Class",         "Object",
        "Asset",    "StructProperty",      "Transform", "Quat",          "Vector",
        "Rotation", "Translation",         "Scale3D",   "WorldTransform"};
    constexpr std::uint64_t GRotation[4] = {0x3FF0000000000000ULL, 0x4000000000000000ULL,
                                            0x4008000000000000ULL, 0x4010000000000000ULL};
    constexpr std::uint64_t GTranslation[3] = {0x4014000000000000ULL, 0x4018000000000000ULL,
                                               0x401C000000000000ULL};
    constexpr std::uint64_t GScale[3] = {0x4020000000000000ULL, 0x4022000000000000ULL,
                                         0x4024000000000000ULL};
    std::vector<std::uint8_t> nested;
    put_legacy_tag(nested, 10U, 6U, 32U, 8U, true);
    for (std::uint64_t value : GRotation) {
        put_le64(nested, value);
    }
    put_legacy_tag(nested, 11U, 6U, 24U, 9U, true);
    for (std::uint64_t value : GTranslation) {
        put_le64(nested, value);
    }
    put_legacy_tag(nested, 12U, 6U, 24U, 9U, true);
    for (std::uint64_t value : GScale) {
        put_le64(nested, value);
    }
    put_le_name(nested, 0U);
    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, 13U, 6U, static_cast<std::uint32_t>(nested.size()), 7U, true);
    stream.insert(stream.end(), nested.begin(), nested.end());
    put_le_name(stream, 0U);
    return make_raw_stream_package(names, sizeof(names) / sizeof(names[0]), 1011U,
                                   std::move(stream));
}

struct NativeFixture {
    PackageOwner owner{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
};

NativeFixture make_native_fixture(const char* struct_name, const std::vector<std::uint8_t>& value,
                                  std::uint32_t ue4_version = 522U) {
    const char* const names[] = {"None",  "/Script/CoreUObject", "Package", "Class",    "Object",
                                 "Asset", "StructProperty",      "Field",   struct_name};
    NativeFixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    if (!fixture.owner) {
        return fixture;
    }
    std::uint32_t index = 0U;
    for (std::size_t i = 0U; i < sizeof(names) / sizeof(names[0]); ++i) {
        CHECK(uasset_package_add_name(fixture.owner.get(), names[i], &index, nullptr) == UASSET_OK);
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    CHECK(uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) == UASSET_OK);
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = 4;
    CHECK(uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) == UASSET_OK);
    fixture.owner->package.summary.versions.ue4 = static_cast<std::int32_t>(ue4_version);
    fixture.owner->package.summary.versions.ue5 = 1018;
    std::vector<std::uint8_t> stream;
    put_le_name(stream, 7U);
    put_le_name(stream, 6U);
    put_le32(stream, 1U);
    put_le_name(stream, 8U);
    put_le32(stream, 1U);
    put_le_name(stream, 1U);
    put_le32(stream, 0U);
    put_le32(stream, static_cast<std::uint32_t>(value.size()));
    stream.push_back(0x08U);
    stream.insert(stream.end(), value.begin(), value.end());
    put_le_name(stream, 0U);
    fixture.payload = std::move(stream);
    const std::size_t stream_length = fixture.payload.size();
    fixture.payload.push_back(0xE5U);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(fixture.owner.get(), &entry, fixture.payload.data(),
                                    fixture.payload.size(), &export_index, nullptr) == UASSET_OK);
    fixture.range = uasset_tagged_stream_range{0U, stream_length, export_index, 0U};
    return fixture;
}

void sweep_frame_time() {
    struct FrameOutput {
        uasset_frame_time_value value{};
    };
    std::vector<std::uint8_t> frame_stream;
    append_frame_time_property(frame_stream, true, false, FrameTimeOptions{});
    put_name(frame_stream, N_NONE, false);
    Fixture frame_fixture = make_fixture(std::move(frame_stream), false, kModernUe5Version);
    CHECK(frame_fixture.owner != nullptr);
    if (frame_fixture.owner) {
        sweep_package_case<FrameOutput>(
            "uasset_package_get_frame_time_property", frame_fixture.owner.get(),
            [&frame_fixture](uasset_package* p, FrameOutput& o, uasset_error* e) {
                return uasset_package_get_frame_time_property(p, &frame_fixture.range, 0U, &o.value,
                                                              e);
            },
            [](const FrameOutput&, const SweepResult&) {}, [](FrameOutput&) {});
    }
    std::vector<std::uint8_t> rate_stream;
    append_frame_rate_property(rate_stream, true, false, FrameRateOptions{});
    put_name(rate_stream, N_NONE, false);
    Fixture rate_fixture = make_fixture(std::move(rate_stream), false, kModernUe5Version);
    CHECK(rate_fixture.owner != nullptr);
    if (rate_fixture.owner) {
        struct RateOutput {
            uasset_frame_rate_value value{};
        };
        sweep_package_case<RateOutput>(
            "uasset_package_get_frame_rate_property", rate_fixture.owner.get(),
            [&rate_fixture](uasset_package* p, RateOutput& o, uasset_error* e) {
                return uasset_package_get_frame_rate_property(p, &rate_fixture.range, 0U, &o.value,
                                                              e);
            },
            [](const RateOutput&, const SweepResult&) {}, [](RateOutput&) {});
    }
    std::vector<std::uint8_t> qualified_stream;
    append_qualified_property(qualified_stream, true, false, QualifiedOptions{});
    put_name(qualified_stream, N_NONE, false);
    Fixture qualified_fixture = make_fixture(std::move(qualified_stream), false, kModernUe5Version);
    CHECK(qualified_fixture.owner != nullptr);
    if (qualified_fixture.owner) {
        struct QualifiedOutput {
            uasset_qualified_frame_time_value value{};
        };
        sweep_package_case<QualifiedOutput>(
            "uasset_package_get_qualified_frame_time_property", qualified_fixture.owner.get(),
            [&qualified_fixture](uasset_package* p, QualifiedOutput& o, uasset_error* e) {
                return uasset_package_get_qualified_frame_time_property(p, &qualified_fixture.range,
                                                                        0U, &o.value, e);
            },
            [](const QualifiedOutput&, const SweepResult&) {}, [](QualifiedOutput&) {});
    }
    std::vector<std::uint8_t> timecode_stream;
    append_timecode_property(timecode_stream, true, false, default_timecode_options());
    put_name(timecode_stream, N_NONE, false);
    Fixture timecode_fixture = make_fixture(std::move(timecode_stream), false, kModernUe5Version);
    CHECK(timecode_fixture.owner != nullptr);
    if (timecode_fixture.owner) {
        struct TimecodeOutput {
            uasset_timecode_value value{};
        };
        sweep_package_case<TimecodeOutput>(
            "uasset_package_get_timecode_property", timecode_fixture.owner.get(),
            [&timecode_fixture](uasset_package* p, TimecodeOutput& o, uasset_error* e) {
                return uasset_package_get_timecode_property(p, &timecode_fixture.range, 0U,
                                                            &o.value, e);
            },
            [](const TimecodeOutput&, const SweepResult&) {}, [](TimecodeOutput&) {});
    }
}

void sweep_transform_and_native() {
    RawStreamFixture transform = make_transform_fixture();
    CHECK(transform.package != nullptr);
    if (transform.package) {
        struct TransformOutput {
            uasset_tagged_transform_value value{};
        };
        sweep_package_case<TransformOutput>(
            "uasset_package_get_tagged_transform", transform.package.get(),
            [&transform](uasset_package* p, TransformOutput& o, uasset_error* e) {
                return uasset_package_get_tagged_transform(p, &transform.range, 0U, &o.value, e);
            },
            [](const TransformOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value.kind == UASSET_TAGGED_TRANSFORM);
                }
            },
            [](TransformOutput&) {});
        uasset_tagged_transform_value decoded{};
        CHECK(uasset_package_get_tagged_transform(transform.package.get(), &transform.range, 0U,
                                                  &decoded, nullptr) == UASSET_OK);
        uasset_float_struct_value rotation = decoded.rotation;
        sweep_package_case<NoOutputs>(
            "uasset_package_set_tagged_transform_member", transform.package.get(),
            [&transform, &rotation](uasset_package* p, NoOutputs&, uasset_error* e) {
                return uasset_package_set_tagged_transform_member(
                    p, &transform.range, 0U, UASSET_TRANSFORM_ROTATION, &rotation, e);
            },
            [](const NoOutputs&, const SweepResult&) {}, [](NoOutputs&) {});
    }

    std::vector<std::uint8_t> float_value;
    put_le32(float_value, 0x3F800000U);
    put_le32(float_value, 0x40000000U);
    NativeFixture float_fixture = make_native_fixture("Vector2f", float_value);
    CHECK(float_fixture.owner != nullptr);
    if (float_fixture.owner) {
        struct FloatOutput {
            uasset_float_struct_value value{};
        };
        uasset_float_struct_value decoded{};
        CHECK(uasset_package_get_native_float_struct_property(float_fixture.owner.get(),
                                                              &float_fixture.range, 0U, &decoded,
                                                              nullptr) == UASSET_OK);
        sweep_package_case<FloatOutput>(
            "uasset_package_get_native_float_struct_property", float_fixture.owner.get(),
            [&float_fixture](uasset_package* p, FloatOutput& o, uasset_error* e) {
                return uasset_package_get_native_float_struct_property(p, &float_fixture.range, 0U,
                                                                       &o.value, e);
            },
            [](const FloatOutput&, const SweepResult&) {}, [](FloatOutput&) {});
        sweep_package_case<NoOutputs>(
            "uasset_package_set_native_float_struct_property", float_fixture.owner.get(),
            [&float_fixture, &decoded](uasset_package* p, NoOutputs&, uasset_error* e) {
                return uasset_package_set_native_float_struct_property(p, &float_fixture.range, 0U,
                                                                       &decoded, e);
            },
            [](const NoOutputs&, const SweepResult&) {}, [](NoOutputs&) {});
    }

    std::vector<std::uint8_t> geometry_value(64U, 0U);
    NativeFixture geometry_fixture = make_native_fixture("Matrix44f", geometry_value);
    CHECK(geometry_fixture.owner != nullptr);
    if (geometry_fixture.owner) {
        struct GeometryOutput {
            uasset_native_geometry_value value{};
        };
        uasset_native_geometry_value decoded{};
        CHECK(uasset_package_get_native_geometry_property(geometry_fixture.owner.get(),
                                                          &geometry_fixture.range, 0U, &decoded,
                                                          nullptr) == UASSET_OK);
        sweep_package_case<GeometryOutput>(
            "uasset_package_get_native_geometry_property", geometry_fixture.owner.get(),
            [&geometry_fixture](uasset_package* p, GeometryOutput& o, uasset_error* e) {
                return uasset_package_get_native_geometry_property(p, &geometry_fixture.range, 0U,
                                                                   &o.value, e);
            },
            [](const GeometryOutput&, const SweepResult&) {}, [](GeometryOutput&) {});
        sweep_package_case<NoOutputs>(
            "uasset_package_set_native_geometry_property", geometry_fixture.owner.get(),
            [&geometry_fixture, &decoded](uasset_package* p, NoOutputs&, uasset_error* e) {
                return uasset_package_set_native_geometry_property(p, &geometry_fixture.range, 0U,
                                                                   &decoded, e);
            },
            [](const NoOutputs&, const SweepResult&) {}, [](NoOutputs&) {});
    }

    std::vector<std::uint8_t> core_value;
    put_le32(core_value, 10U);
    put_le32(core_value, 11U);
    NativeFixture core_fixture = make_native_fixture("IntPoint", core_value);
    CHECK(core_fixture.owner != nullptr);
    if (core_fixture.owner) {
        struct CoreOutput {
            uasset_core_struct_value value{};
        };
        uasset_core_struct_value decoded{};
        CHECK(uasset_package_get_native_core_struct_property(core_fixture.owner.get(),
                                                             &core_fixture.range, 0U, &decoded,
                                                             nullptr) == UASSET_OK);
        sweep_package_case<CoreOutput>(
            "uasset_package_get_native_core_struct_property", core_fixture.owner.get(),
            [&core_fixture](uasset_package* p, CoreOutput& o, uasset_error* e) {
                return uasset_package_get_native_core_struct_property(p, &core_fixture.range, 0U,
                                                                      &o.value, e);
            },
            [](const CoreOutput&, const SweepResult&) {}, [](CoreOutput&) {});
        sweep_package_case<NoOutputs>(
            "uasset_package_set_native_core_struct_property", core_fixture.owner.get(),
            [&core_fixture, &decoded](uasset_package* p, NoOutputs&, uasset_error* e) {
                return uasset_package_set_native_core_struct_property(p, &core_fixture.range, 0U,
                                                                      &decoded, e);
            },
            [](const NoOutputs&, const SweepResult&) {}, [](NoOutputs&) {});
    }
}

void sweep_bounds_and_paths() {
    RawStreamFixture box = make_bounds_box2d_fixture();
    CHECK(box.package != nullptr);
    if (box.package) {
        struct BoxOutput {
            uasset_tagged_box2d_value value{};
        };
        sweep_package_case<BoxOutput>(
            "uasset_package_get_tagged_box2d_property", box.package.get(),
            [&box](uasset_package* p, BoxOutput& o, uasset_error* e) {
                return uasset_package_get_tagged_box2d_property(p, &box.range, 0U, &o.value, e);
            },
            [](const BoxOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value.kind == UASSET_TAGGED_BOX2D);
                }
            },
            [](BoxOutput&) {});
    }
    RawStreamFixture bounds = make_bounds_sphere_fixture();
    CHECK(bounds.package != nullptr);
    if (bounds.package) {
        struct BoundsOutput {
            uasset_tagged_box_sphere_bounds_value value{};
        };
        sweep_package_case<BoundsOutput>(
            "uasset_package_get_tagged_box_sphere_bounds_property", bounds.package.get(),
            [&bounds](uasset_package* p, BoundsOutput& o, uasset_error* e) {
                return uasset_package_get_tagged_box_sphere_bounds_property(p, &bounds.range, 0U,
                                                                            &o.value, e);
            },
            [](const BoundsOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value.kind == UASSET_TAGGED_BOX_SPHERE_BOUNDS);
                }
            },
            [](BoundsOutput&) {});
    }
    RawStreamFixture top = make_top_level_fixture();
    CHECK(top.package != nullptr);
    if (top.package) {
        struct TopOutput {
            uasset_top_level_path_value value{};
        };
        sweep_package_case<TopOutput>(
            "uasset_package_get_top_level_asset_path_property", top.package.get(),
            [&top](uasset_package* p, TopOutput& o, uasset_error* e) {
                return uasset_package_get_top_level_asset_path_property(p, &top.range, 0U, &o.value,
                                                                        e);
            },
            [](const TopOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value.present ==
                          (UASSET_TOP_LEVEL_PATH_PACKAGE_NAME | UASSET_TOP_LEVEL_PATH_ASSET_NAME));
                }
            },
            [](TopOutput&) {});
    }
}

} // namespace

int main() {
    sweep_transform_and_native();
    sweep_bounds_and_paths();
    sweep_frame_time();
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_package_geometry_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d package geometry allocation sweep check(s) failed\n", GFailures);
    return 1;
}
