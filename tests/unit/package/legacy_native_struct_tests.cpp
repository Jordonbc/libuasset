// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/frame_time.h>
#include <libuasset/advanced/property/tagged_native.h>
#include <libuasset/advanced/property/transform.h>
#include <libuasset/advanced/property/values.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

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
constexpr std::uint32_t GPrelwcUe5Version = 1003U;
constexpr std::uint32_t GLegacyTagUe5Version = 1011U;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_STRUCT_PROPERTY,
    N_FLOAT_PROPERTY,
    N_INT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_FRAME_TIME,
    N_FRAME_NUMBER,
    N_SUB_FRAME,
    N_TRANSFORM,
    N_TRANSFORM3F,
    N_QUAT,
    N_QUAT4F,
    N_VECTOR,
    N_VECTOR3F,
    N_ROTATION,
    N_TRANSLATION,
    N_SCALE3D,
    N_WORLD_TRANSFORM,
    N_ARRAY_VALUE,
    N_INNER,
    N_FRAME_RATE,
    N_NUMERATOR,
    N_DENOMINATOR,
    N_QUALIFIED_FRAME_TIME,
    N_TIME,
    N_RATE,
    N_TIMECODE,
    N_HOURS,
    N_MINUTES,
    N_SECONDS,
    N_FRAMES,
    N_DROP_FRAME,
    N_UINT32_PROPERTY,
    N_BOOL_PROPERTY,
    N_ROTATOR,
    N_ROTATOR3F,
    N_DATETIME,
    N_TIMESPAN,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {"None",
                                          "/Script/CoreUObject",
                                          "Package",
                                          "Class",
                                          "Object",
                                          "Asset",
                                          "StructProperty",
                                          "FloatProperty",
                                          "IntProperty",
                                          "ArrayProperty",
                                          "FrameTime",
                                          "FrameNumber",
                                          "SubFrame",
                                          "Transform",
                                          "Transform3f",
                                          "Quat",
                                          "Quat4f",
                                          "Vector",
                                          "Vector3f",
                                          "Rotation",
                                          "Translation",
                                          "Scale3D",
                                          "WorldTransform",
                                          "ArrayValue",
                                          "Inner",
                                          "FrameRate",
                                          "Numerator",
                                          "Denominator",
                                          "QualifiedFrameTime",
                                          "Time",
                                          "Rate",
                                          "Timecode",
                                          "Hours",
                                          "Minutes",
                                          "Seconds",
                                          "Frames",
                                          "bDropFrame",
                                          "UInt32Property",
                                          "BoolProperty",
                                          "Rotator",
                                          "Rotator3f",
                                          "DateTime",
                                          "Timespan"};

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

void put_legacy_tag(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t type,
                    std::uint32_t size, bool swapped, std::uint32_t extra_kind = 0U,
                    std::uint32_t extra_name = 0U, bool extension = true) {
    put_name(out, name, swapped);
    put_name(out, type, swapped);
    put_word(out, size, swapped);
    put_word(out, 0U, swapped);
    if (extra_kind == 1U) {
        put_name(out, extra_name, swapped);
    } else if (extra_kind == 2U) {
        put_name(out, extra_name, swapped);
        for (std::uint32_t index = 0U; index < 4U; ++index) {
            put_word(out, 0U, swapped);
        }
    }
    out.push_back(0U);
    if (extension) {
        out.push_back(0U);
    }
}

void put_legacy_bool_tag(std::vector<std::uint8_t>& out, std::uint32_t name, bool value,
                         bool swapped, bool extension) {
    put_name(out, name, swapped);
    put_name(out, N_BOOL_PROPERTY, swapped);
    put_word(out, 0U, swapped);
    put_word(out, 0U, swapped);
    out.push_back(value ? 1U : 0U);
    out.push_back(0U);
    if (extension) {
        out.push_back(0U);
    }
}

void put_legacy_word_member(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t type,
                            std::uint32_t value, bool swapped, bool extension) {
    put_legacy_tag(out, name, type, 4U, swapped, 0U, 0U, extension);
    put_word(out, value, swapped);
}

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
};

Fixture make_fixture(std::vector<std::uint8_t> stream, bool swapped,
                     std::uint32_t ue5_version = GLegacyTagUe5Version) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    if (fixture.owner == nullptr) {
        return fixture;
    }
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_NAME_COUNT; ++name) {
        if (uasset_package_add_name(fixture.owner.get(), GNames[name], &index, nullptr) !=
            UASSET_OK) {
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
                                  fixture.payload.size(), &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    fixture.owner->package.summary.versions.ue4 = static_cast<std::int32_t>(GCurrentUe4Version);
    fixture.owner->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5_version);
    fixture.owner->package.byte_swapped = swapped;
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = 0U;
    fixture.range.class_stream = 0U;
    return fixture;
}

bool test_legacy_frame_time() {
    const bool swapped = false;
    std::vector<std::uint8_t> nested;
    put_legacy_tag(nested, N_FRAME_NUMBER, N_STRUCT_PROPERTY, 4U, swapped, 2U, N_FRAME_NUMBER);
    put_word(nested, static_cast<std::uint32_t>(-42), swapped);
    const std::uint32_t sub_frame_bits = 0x3e800000U;
    put_legacy_tag(nested, N_SUB_FRAME, N_FLOAT_PROPERTY, 4U, swapped);
    put_word(nested, sub_frame_bits, swapped);
    put_name(nested, N_NONE, swapped);

    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(nested.size()), swapped, 2U, N_FRAME_TIME);
    stream.insert(stream.end(), nested.begin(), nested.end());
    put_name(stream, N_NONE, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);

    uasset_frame_time_value value{};
    CHECK(uasset_package_get_frame_time_property(fixture.owner.get(), &fixture.range, 0U, &value,
                                                 nullptr) == UASSET_OK);
    CHECK(value.present == (UASSET_FRAME_TIME_FRAME_NUMBER | UASSET_FRAME_TIME_SUB_FRAME));
    CHECK(value.frame_number == -42);
    CHECK(value.sub_frame_bits == sub_frame_bits);
    return true;
}

bool append_transform_member(std::vector<std::uint8_t>& nested, std::uint32_t field_name,
                             std::uint32_t struct_name, const std::uint64_t* words,
                             std::size_t word_count, std::size_t word_bytes, bool swapped,
                             bool extension) {
    const std::uint32_t byte_size = static_cast<std::uint32_t>(word_count * word_bytes);
    put_legacy_tag(nested, field_name, N_STRUCT_PROPERTY, byte_size, swapped, 2U, struct_name,
                   extension);
    for (std::size_t index = 0U; index < word_count; ++index) {
        if (word_bytes == 8U) {
            put_u64(nested, words[index], swapped);
        } else {
            put_word(nested, static_cast<std::uint32_t>(words[index]), swapped);
        }
    }
    return true;
}

bool test_legacy_transform_double() {
    const bool swapped = false;
    const std::uint64_t rotation[4] = {0x3FF0000000000000ULL, 0x4000000000000000ULL,
                                       0x4008000000000000ULL, 0x4010000000000000ULL};
    const std::uint64_t translation[3] = {0x4014000000000000ULL, 0x4018000000000000ULL,
                                          0x401C000000000000ULL};
    const std::uint64_t scale[3] = {0x4020000000000000ULL, 0x4022000000000000ULL,
                                    0x4024000000000000ULL};
    std::vector<std::uint8_t> nested;
    append_transform_member(nested, N_ROTATION, N_QUAT, rotation, 4U, 8U, swapped, true);
    append_transform_member(nested, N_TRANSLATION, N_VECTOR, translation, 3U, 8U, swapped, true);
    append_transform_member(nested, N_SCALE3D, N_VECTOR, scale, 3U, 8U, swapped, true);
    put_name(nested, N_NONE, swapped);

    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(nested.size()), swapped, 2U, N_TRANSFORM);
    stream.insert(stream.end(), nested.begin(), nested.end());
    put_name(stream, N_NONE, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);

    uasset_tagged_transform_value decoded{};
    CHECK(uasset_package_get_tagged_transform(fixture.owner.get(), &fixture.range, 0U, &decoded,
                                              nullptr) == UASSET_OK);
    CHECK(decoded.kind == UASSET_TAGGED_TRANSFORM);
    CHECK(decoded.present ==
          (UASSET_TRANSFORM_ROTATION | UASSET_TRANSFORM_TRANSLATION | UASSET_TRANSFORM_SCALE3D));
    CHECK(decoded.rotation.component_width == UASSET_FLOAT_STRUCT_BINARY64 &&
          decoded.rotation.component_bits[0] == rotation[0] &&
          decoded.rotation.component_bits[3] == rotation[3]);
    CHECK(decoded.translation.component_width == UASSET_FLOAT_STRUCT_BINARY64 &&
          decoded.translation.component_bits[2] == translation[2]);
    CHECK(decoded.scale3d.component_width == UASSET_FLOAT_STRUCT_BINARY64 &&
          decoded.scale3d.component_bits[0] == scale[0]);
    return true;
}

bool test_legacy_transform_float() {
    const bool swapped = false;
    const std::uint64_t rotation[4] = {0x3f800000ULL, 0x40000000ULL, 0x40400000ULL, 0x40800000ULL};
    const std::uint64_t translation[3] = {0x40a00000ULL, 0x40c00000ULL, 0x40e00000ULL};
    const std::uint64_t scale[3] = {0x41000000ULL, 0x41100000ULL, 0x41200000ULL};
    std::vector<std::uint8_t> nested;
    append_transform_member(nested, N_ROTATION, N_QUAT4F, rotation, 4U, 4U, swapped, true);
    append_transform_member(nested, N_TRANSLATION, N_VECTOR3F, translation, 3U, 4U, swapped, true);
    append_transform_member(nested, N_SCALE3D, N_VECTOR3F, scale, 3U, 4U, swapped, true);
    put_name(nested, N_NONE, swapped);

    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(nested.size()), swapped, 2U, N_TRANSFORM3F);
    stream.insert(stream.end(), nested.begin(), nested.end());
    put_name(stream, N_NONE, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);

    uasset_tagged_transform_value decoded{};
    CHECK(uasset_package_get_tagged_transform(fixture.owner.get(), &fixture.range, 0U, &decoded,
                                              nullptr) == UASSET_OK);
    CHECK(decoded.kind == UASSET_TAGGED_TRANSFORM3F);
    CHECK(decoded.present ==
          (UASSET_TRANSFORM_ROTATION | UASSET_TRANSFORM_TRANSLATION | UASSET_TRANSFORM_SCALE3D));
    CHECK(decoded.rotation.component_width == UASSET_FLOAT_STRUCT_BINARY32 &&
          decoded.rotation.component_bits[0] == rotation[0] &&
          decoded.rotation.component_bits[3] == rotation[3]);
    CHECK(decoded.translation.component_width == UASSET_FLOAT_STRUCT_BINARY32 &&
          decoded.translation.component_bits[0] == translation[0]);
    CHECK(decoded.scale3d.component_width == UASSET_FLOAT_STRUCT_BINARY32 &&
          decoded.scale3d.component_bits[2] == scale[2]);
    return true;
}

bool test_pre_lwc_legacy_transform() {
    const bool swapped = false;
    const std::uint64_t rotation[4] = {0x3f800000ULL, 0x40000000ULL, 0x40400000ULL, 0x40800000ULL};
    const std::uint64_t translation[3] = {0x40a00000ULL, 0x40c00000ULL, 0x40e00000ULL};
    std::vector<std::uint8_t> nested;
    append_transform_member(nested, N_ROTATION, N_QUAT, rotation, 4U, 4U, swapped, false);
    append_transform_member(nested, N_TRANSLATION, N_VECTOR, translation, 3U, 4U, swapped, false);
    put_name(nested, N_NONE, swapped);

    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(nested.size()), swapped, 2U, N_TRANSFORM, false);
    stream.insert(stream.end(), nested.begin(), nested.end());
    put_name(stream, N_NONE, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped, GPrelwcUe5Version);
    CHECK(fixture.owner != nullptr);

    uasset_tagged_transform_value decoded{};
    CHECK(uasset_package_get_tagged_transform(fixture.owner.get(), &fixture.range, 0U, &decoded,
                                              nullptr) == UASSET_OK);
    CHECK(decoded.kind == UASSET_TAGGED_TRANSFORM &&
          decoded.present == (UASSET_TRANSFORM_ROTATION | UASSET_TRANSFORM_TRANSLATION));
    CHECK(decoded.rotation.component_width == UASSET_FLOAT_STRUCT_BINARY32 &&
          decoded.rotation.component_bits[0] == rotation[0]);
    CHECK(decoded.translation.component_width == UASSET_FLOAT_STRUCT_BINARY32 &&
          decoded.translation.component_bits[2] == translation[2]);
    return true;
}

bool test_legacy_frame_rate_and_timecode() {
    const bool swapped = false;
    std::vector<std::uint8_t> rate_stream;
    put_legacy_word_member(rate_stream, N_NUMERATOR, N_UINT32_PROPERTY, 24U, swapped, true);
    put_legacy_word_member(rate_stream, N_DENOMINATOR, N_UINT32_PROPERTY, 1U, swapped, true);
    put_name(rate_stream, N_NONE, swapped);
    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(rate_stream.size()), swapped, 2U, N_FRAME_RATE);
    stream.insert(stream.end(), rate_stream.begin(), rate_stream.end());
    put_name(stream, N_NONE, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);
    uasset_frame_rate_value rate{};
    CHECK(uasset_package_get_frame_rate_property(fixture.owner.get(), &fixture.range, 0U, &rate,
                                                 nullptr) == UASSET_OK);
    CHECK(rate.present == (UASSET_FRAME_RATE_NUMERATOR | UASSET_FRAME_RATE_DENOMINATOR));
    CHECK(rate.numerator == 24U && rate.denominator == 1U);

    std::vector<std::uint8_t> timecode_stream;
    put_legacy_word_member(timecode_stream, N_HOURS, N_INT_PROPERTY, 1U, swapped, true);
    put_legacy_word_member(timecode_stream, N_MINUTES, N_INT_PROPERTY, 2U, swapped, true);
    put_legacy_word_member(timecode_stream, N_FRAMES, N_INT_PROPERTY, 24U, swapped, true);
    put_legacy_bool_tag(timecode_stream, N_DROP_FRAME, true, swapped, true);
    put_name(timecode_stream, N_NONE, swapped);
    std::vector<std::uint8_t> timecode_outer;
    put_legacy_tag(timecode_outer, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(timecode_stream.size()), swapped, 2U, N_TIMECODE);
    timecode_outer.insert(timecode_outer.end(), timecode_stream.begin(), timecode_stream.end());
    put_name(timecode_outer, N_NONE, swapped);
    Fixture timecode_fixture = make_fixture(std::move(timecode_outer), swapped);
    CHECK(timecode_fixture.owner != nullptr);
    uasset_timecode_value timecode{};
    CHECK(uasset_package_get_timecode_property(timecode_fixture.owner.get(),
                                               &timecode_fixture.range, 0U, &timecode,
                                               nullptr) == UASSET_OK);
    CHECK(timecode.present == (UASSET_TIMECODE_HOURS | UASSET_TIMECODE_MINUTES |
                               UASSET_TIMECODE_FRAMES | UASSET_TIMECODE_DROP_FRAME));
    CHECK(timecode.hours == 1 && timecode.minutes == 2 && timecode.seconds == 0 &&
          timecode.frames == 24 && timecode.drop_frame == 1U);
    return true;
}

bool test_legacy_qualified_frame_time() {
    const bool swapped = false;
    std::vector<std::uint8_t> frame_time_stream;
    put_legacy_tag(frame_time_stream, N_FRAME_NUMBER, N_STRUCT_PROPERTY, 4U, swapped, 2U,
                   N_FRAME_NUMBER);
    put_word(frame_time_stream, static_cast<std::uint32_t>(-42), swapped);
    put_legacy_word_member(frame_time_stream, N_SUB_FRAME, N_FLOAT_PROPERTY, 0x3e800000U, swapped,
                           true);
    put_name(frame_time_stream, N_NONE, swapped);
    std::vector<std::uint8_t> rate_stream;
    put_legacy_word_member(rate_stream, N_NUMERATOR, N_UINT32_PROPERTY, 30U, swapped, true);
    put_legacy_word_member(rate_stream, N_DENOMINATOR, N_UINT32_PROPERTY, 1U, swapped, true);
    put_name(rate_stream, N_NONE, swapped);

    std::vector<std::uint8_t> qualified_stream;
    put_legacy_tag(qualified_stream, N_TIME, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(frame_time_stream.size()), swapped, 2U, N_FRAME_TIME);
    qualified_stream.insert(qualified_stream.end(), frame_time_stream.begin(),
                            frame_time_stream.end());
    put_legacy_tag(qualified_stream, N_RATE, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(rate_stream.size()), swapped, 2U, N_FRAME_RATE);
    qualified_stream.insert(qualified_stream.end(), rate_stream.begin(), rate_stream.end());
    put_name(qualified_stream, N_NONE, swapped);

    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(qualified_stream.size()), swapped, 2U,
                   N_QUALIFIED_FRAME_TIME);
    stream.insert(stream.end(), qualified_stream.begin(), qualified_stream.end());
    put_name(stream, N_NONE, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);
    uasset_qualified_frame_time_value qualified{};
    CHECK(uasset_package_get_qualified_frame_time_property(fixture.owner.get(), &fixture.range, 0U,
                                                           &qualified, nullptr) == UASSET_OK);
    CHECK(qualified.present ==
          (UASSET_QUALIFIED_FRAME_TIME_TIME | UASSET_QUALIFIED_FRAME_TIME_RATE));
    CHECK(qualified.time.present == (UASSET_FRAME_TIME_FRAME_NUMBER | UASSET_FRAME_TIME_SUB_FRAME));
    CHECK(qualified.time.frame_number == -42 && qualified.time.sub_frame_bits == 0x3e800000U);
    CHECK(qualified.rate.present == (UASSET_FRAME_RATE_NUMERATOR | UASSET_FRAME_RATE_DENOMINATOR));
    CHECK(qualified.rate.numerator == 30U && qualified.rate.denominator == 1U);
    return true;
}

bool test_legacy_native_structure_reads() {
    const bool swapped = false;
    const std::uint64_t rotation[3] = {0x3ff0000000000000ULL, 0xc004000000000000ULL,
                                       0x400a000000000000ULL};
    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY, 24U, swapped, 2U, N_ROTATOR);
    for (const std::uint64_t word : rotation) {
        put_u64(stream, word, swapped);
    }
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY, 8U, swapped, 2U, N_DATETIME);
    put_u64(stream, 0x0102030405060708ULL, swapped);
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY, 8U, swapped, 2U, N_TIMESPAN);
    put_u64(stream, 0x1122334455667788ULL, swapped);
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY, 4U, swapped, 2U, N_FRAME_NUMBER);
    put_word(stream, static_cast<std::uint32_t>(-42), swapped);
    put_name(stream, N_NONE, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);

    uasset_float_struct_value rotator{};
    CHECK(uasset_package_get_native_float_struct_property(fixture.owner.get(), &fixture.range, 0U,
                                                          &rotator, nullptr) == UASSET_OK);
    CHECK(rotator.kind == UASSET_FLOAT_STRUCT_ROTATOR &&
          rotator.component_width == UASSET_FLOAT_STRUCT_BINARY64 &&
          rotator.component_bits[0] == rotation[0] && rotator.component_bits[1] == rotation[1] &&
          rotator.component_bits[2] == rotation[2]);

    uasset_core_struct_value datetime{};
    CHECK(uasset_package_get_native_core_struct_property(fixture.owner.get(), &fixture.range, 1U,
                                                         &datetime, nullptr) == UASSET_OK);
    CHECK(datetime.kind == UASSET_CORE_DATETIME &&
          datetime.value.ticks == INT64_C(0x0102030405060708));
    uasset_core_struct_value timespan{};
    CHECK(uasset_package_get_native_core_struct_property(fixture.owner.get(), &fixture.range, 2U,
                                                         &timespan, nullptr) == UASSET_OK);
    CHECK(timespan.kind == UASSET_CORE_TIMESPAN &&
          timespan.value.ticks == INT64_C(0x1122334455667788));
    uasset_core_struct_value frame_number{};
    CHECK(uasset_package_get_native_core_struct_property(fixture.owner.get(), &fixture.range, 3U,
                                                         &frame_number, nullptr) == UASSET_OK);
    CHECK(frame_number.kind == UASSET_CORE_FRAME_NUMBER && frame_number.value.frame_number == -42);
    return true;
}

bool test_pre_lwc_legacy_rotator() {
    const bool swapped = false;
    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY, 12U, swapped, 2U, N_ROTATOR,
                   false);
    put_word(stream, 0x3f800000U, swapped);
    put_word(stream, 0xbf800000U, swapped);
    put_word(stream, 0x40400000U, swapped);
    put_name(stream, N_NONE, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped, GPrelwcUe5Version);
    CHECK(fixture.owner != nullptr);

    uasset_float_struct_value rotator{};
    CHECK(uasset_package_get_native_float_struct_property(fixture.owner.get(), &fixture.range, 0U,
                                                          &rotator, nullptr) == UASSET_OK);
    CHECK(rotator.kind == UASSET_FLOAT_STRUCT_ROTATOR &&
          rotator.component_width == UASSET_FLOAT_STRUCT_BINARY32 &&
          rotator.component_bits[0] == 0x3f800000ULL &&
          rotator.component_bits[1] == 0xbf800000ULL && rotator.component_bits[2] == 0x40400000ULL);
    return true;
}

bool test_legacy_array_inner_tag_mismatch() {
    const bool swapped = false;
    std::vector<std::uint8_t> inner_tag;
    put_legacy_tag(inner_tag, N_INNER, N_INT_PROPERTY, 4U, swapped);
    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_ARRAY_VALUE, N_ARRAY_PROPERTY,
                   static_cast<std::uint32_t>(4U + inner_tag.size() + 4U), swapped, 1U,
                   N_STRUCT_PROPERTY);
    put_word(stream, 1U, swapped);
    stream.insert(stream.end(), inner_tag.begin(), inner_tag.end());
    put_word(stream, 42U, swapped);
    put_name(stream, N_NONE, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);

    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                               nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
          value == nullptr);
    return true;
}

} // namespace

int main() {
    if (!test_legacy_frame_time()) {
        return 1;
    }
    if (!test_legacy_frame_rate_and_timecode()) {
        return 1;
    }
    if (!test_legacy_qualified_frame_time()) {
        return 1;
    }
    if (!test_legacy_native_structure_reads()) {
        return 1;
    }
    if (!test_pre_lwc_legacy_rotator()) {
        return 1;
    }
    if (!test_legacy_transform_double()) {
        return 1;
    }
    if (!test_legacy_transform_float()) {
        return 1;
    }
    if (!test_pre_lwc_legacy_transform()) {
        return 1;
    }
    if (!test_legacy_array_inner_tag_mismatch()) {
        return 1;
    }
    return 0;
}
