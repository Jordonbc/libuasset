#include <libuasset/libuasset_frame_time.h>
#include <libuasset/libuasset_transform.h>
#include <libuasset/libuasset_values.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "c_api_internal.h"

namespace {

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;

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
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {
    "None",           "/Script/CoreUObject", "Package",      "Class",
    "Object",         "Asset",                "StructProperty", "FloatProperty",
    "IntProperty",    "ArrayProperty",        "FrameTime",    "FrameNumber",
    "SubFrame",       "Transform",            "Transform3f",  "Quat",
    "Quat4f",         "Vector",               "Vector3f",     "Rotation",
    "Translation",    "Scale3D",              "WorldTransform", "ArrayValue",
    "Inner"};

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

struct Fixture {
    PackageOwner owner{nullptr, lu_package_release};
    std::vector<std::uint8_t> payload;
    lu_tagged_stream_range range{};
};

Fixture make_fixture(std::vector<std::uint8_t> stream, bool swapped,
                     std::uint32_t ue5_version = GLegacyTagUe5Version) {
    Fixture fixture;
    fixture.owner.reset(lu_package_create(nullptr));
    if (fixture.owner == nullptr) {
        return fixture;
    }
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_NAME_COUNT; ++name) {
        if (lu_package_add_name(fixture.owner.get(), GNames[name], &index, nullptr) != LU_OK) {
            return fixture;
        }
    }
    lu_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    if (lu_package_add_import(fixture.owner.get(), &import, &index, nullptr) != LU_OK) {
        return fixture;
    }
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    if (lu_package_add_import(fixture.owner.get(), &import, &index, nullptr) != LU_OK) {
        return fixture;
    }
    fixture.payload = std::move(stream);
    const std::size_t stream_length = fixture.payload.size();
    fixture.payload.push_back(0xE5U);
    lu_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(N_ASSET);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    if (lu_package_add_export(fixture.owner.get(), &entry, fixture.payload.data(),
                              fixture.payload.size(), &index, nullptr) != LU_OK) {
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

    lu_frame_time_value value{};
    CHECK(lu_package_get_frame_time_property(fixture.owner.get(), &fixture.range, 0U, &value,
                                             nullptr) == LU_OK);
    CHECK(value.present == (LU_FRAME_TIME_FRAME_NUMBER | LU_FRAME_TIME_SUB_FRAME));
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
    append_transform_member(nested, N_TRANSLATION, N_VECTOR, translation, 3U, 8U, swapped,
                            true);
    append_transform_member(nested, N_SCALE3D, N_VECTOR, scale, 3U, 8U, swapped, true);
    put_name(nested, N_NONE, swapped);

    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(nested.size()), swapped, 2U, N_TRANSFORM);
    stream.insert(stream.end(), nested.begin(), nested.end());
    put_name(stream, N_NONE, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);

    lu_tagged_transform_value decoded{};
    CHECK(lu_package_get_tagged_transform(fixture.owner.get(), &fixture.range, 0U, &decoded,
                                          nullptr) == LU_OK);
    CHECK(decoded.kind == LU_TAGGED_TRANSFORM);
    CHECK(decoded.present ==
          (LU_TRANSFORM_ROTATION | LU_TRANSFORM_TRANSLATION | LU_TRANSFORM_SCALE3D));
    CHECK(decoded.rotation.component_width == LU_FLOAT_STRUCT_BINARY64 &&
          decoded.rotation.component_bits[0] == rotation[0] &&
          decoded.rotation.component_bits[3] == rotation[3]);
    CHECK(decoded.translation.component_width == LU_FLOAT_STRUCT_BINARY64 &&
          decoded.translation.component_bits[2] == translation[2]);
    CHECK(decoded.scale3d.component_width == LU_FLOAT_STRUCT_BINARY64 &&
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
    append_transform_member(nested, N_TRANSLATION, N_VECTOR3F, translation, 3U, 4U, swapped,
                            true);
    append_transform_member(nested, N_SCALE3D, N_VECTOR3F, scale, 3U, 4U, swapped, true);
    put_name(nested, N_NONE, swapped);

    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(nested.size()), swapped, 2U, N_TRANSFORM3F);
    stream.insert(stream.end(), nested.begin(), nested.end());
    put_name(stream, N_NONE, swapped);
    Fixture fixture = make_fixture(std::move(stream), swapped);
    CHECK(fixture.owner != nullptr);

    lu_tagged_transform_value decoded{};
    CHECK(lu_package_get_tagged_transform(fixture.owner.get(), &fixture.range, 0U, &decoded,
                                          nullptr) == LU_OK);
    CHECK(decoded.kind == LU_TAGGED_TRANSFORM3F);
    CHECK(decoded.present ==
          (LU_TRANSFORM_ROTATION | LU_TRANSFORM_TRANSLATION | LU_TRANSFORM_SCALE3D));
    CHECK(decoded.rotation.component_width == LU_FLOAT_STRUCT_BINARY32 &&
          decoded.rotation.component_bits[0] == rotation[0] &&
          decoded.rotation.component_bits[3] == rotation[3]);
    CHECK(decoded.translation.component_width == LU_FLOAT_STRUCT_BINARY32 &&
          decoded.translation.component_bits[0] == translation[0]);
    CHECK(decoded.scale3d.component_width == LU_FLOAT_STRUCT_BINARY32 &&
          decoded.scale3d.component_bits[2] == scale[2]);
    return true;
}

bool test_pre_lwc_legacy_transform() {
    const bool swapped = false;
    const std::uint64_t rotation[4] = {0x3f800000ULL, 0x40000000ULL, 0x40400000ULL, 0x40800000ULL};
    const std::uint64_t translation[3] = {0x40a00000ULL, 0x40c00000ULL, 0x40e00000ULL};
    std::vector<std::uint8_t> nested;
    append_transform_member(nested, N_ROTATION, N_QUAT, rotation, 4U, 4U, swapped, false);
    append_transform_member(nested, N_TRANSLATION, N_VECTOR, translation, 3U, 4U, swapped,
                            false);
    put_name(nested, N_NONE, swapped);

    std::vector<std::uint8_t> stream;
    put_legacy_tag(stream, N_WORLD_TRANSFORM, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(nested.size()), swapped, 2U, N_TRANSFORM,
                   false);
    stream.insert(stream.end(), nested.begin(), nested.end());
    put_name(stream, N_NONE, swapped);
    Fixture fixture =
        make_fixture(std::move(stream), swapped, GPrelwcUe5Version);
    CHECK(fixture.owner != nullptr);

    lu_tagged_transform_value decoded{};
    CHECK(lu_package_get_tagged_transform(fixture.owner.get(), &fixture.range, 0U, &decoded,
                                          nullptr) == LU_OK);
    CHECK(decoded.kind == LU_TAGGED_TRANSFORM &&
          decoded.present == (LU_TRANSFORM_ROTATION | LU_TRANSFORM_TRANSLATION));
    CHECK(decoded.rotation.component_width == LU_FLOAT_STRUCT_BINARY32 &&
          decoded.rotation.component_bits[0] == rotation[0]);
    CHECK(decoded.translation.component_width == LU_FLOAT_STRUCT_BINARY32 &&
          decoded.translation.component_bits[2] == translation[2]);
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

    lu_property_value* value = nullptr;
    CHECK(lu_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &value,
                                           nullptr) == LU_ERROR_MALFORMED_PROPERTY &&
          value == nullptr);
    return true;
}

} // namespace

int main() {
    if (!test_legacy_frame_time()) {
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
