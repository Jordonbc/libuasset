// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/frame_time.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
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

constexpr std::uint32_t kUe4Version = 522U;
constexpr std::uint32_t kModernUe5Version = 1018U;
constexpr std::uint32_t kLegacyUe5Version = 1011U;
constexpr std::uint8_t kHasArrayIndexFlag = 0x01U;
constexpr std::uint8_t kBinaryFlag = 0x08U;
constexpr std::uint8_t kBoolTrueFlag = 0x10U;
constexpr std::uint8_t kSkippedFlag = 0x20U;
constexpr std::int32_t kFrameNumberValue = -42;
constexpr std::uint32_t kSubFrameBits = 0x3e800000U;
constexpr std::uint32_t kRateNumerator = 30U;
constexpr std::uint32_t kRateDenominator = 1U;
constexpr std::uint32_t kInvalidArrayIndex = 1U;
constexpr std::uint32_t kNonzeroGuidWord = 1U;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_STRUCT_PROPERTY,
    N_UINT32_PROPERTY,
    N_INT_PROPERTY,
    N_FLOAT_PROPERTY,
    N_DOUBLE_PROPERTY,
    N_BOOL_PROPERTY,
    N_FRAME_TIME,
    N_FRAME_RATE,
    N_QUALIFIED_FRAME_TIME,
    N_TIMECODE,
    N_FRAME_NUMBER,
    N_SUB_FRAME,
    N_NUMERATOR,
    N_DENOMINATOR,
    N_TIME,
    N_RATE,
    N_HOURS,
    N_MINUTES,
    N_SECONDS,
    N_FRAMES,
    N_DROP_FRAME,
    N_PROPERTY,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {"None",
                                          "/Script/CoreUObject",
                                          "Package",
                                          "Class",
                                          "Object",
                                          "Asset",
                                          "StructProperty",
                                          "UInt32Property",
                                          "IntProperty",
                                          "FloatProperty",
                                          "DoubleProperty",
                                          "BoolProperty",
                                          "FrameTime",
                                          "FrameRate",
                                          "QualifiedFrameTime",
                                          "Timecode",
                                          "FrameNumber",
                                          "SubFrame",
                                          "Numerator",
                                          "Denominator",
                                          "Time",
                                          "Rate",
                                          "Hours",
                                          "Minutes",
                                          "Seconds",
                                          "Frames",
                                          "bDropFrame",
                                          "Property"};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t word, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(word >> (8U * byte)));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

struct TypeNode {
    std::uint32_t name;
    std::uint32_t children;
};

void put_modern_tag(std::vector<std::uint8_t>& out, bool swapped, std::uint32_t property_name,
                    const TypeNode* nodes, std::size_t node_count, std::uint8_t flags,
                    std::int32_t array_index, const std::vector<std::uint8_t>& value) {
    put_name(out, property_name, swapped);
    for (std::size_t index = 0U; index < node_count; ++index) {
        put_name(out, nodes[index].name, swapped);
        put_word(out, nodes[index].children, swapped);
    }
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(flags);
    if ((flags & kHasArrayIndexFlag) != 0U) {
        put_word(out, static_cast<std::uint32_t>(array_index), swapped);
    }
    out.insert(out.end(), value.begin(), value.end());
}

void put_modern_scalar_tag(std::vector<std::uint8_t>& out, bool swapped,
                           std::uint32_t property_name, std::uint32_t type_name,
                           std::int32_t array_index, std::uint8_t flags,
                           const std::vector<std::uint8_t>& value) {
    const TypeNode nodes[] = {{type_name, 0U}};
    put_modern_tag(out, swapped, property_name, nodes, 1U, flags, array_index, value);
}

void put_modern_struct_tag(std::vector<std::uint8_t>& out, bool swapped,
                           std::uint32_t property_name, std::uint32_t structure_name,
                           std::int32_t array_index, std::uint8_t flags,
                           const std::vector<std::uint8_t>& value) {
    const TypeNode nodes[] = {{N_STRUCT_PROPERTY, 1U}, {structure_name, 1U}, {N_CORE, 0U}};
    put_modern_tag(out, swapped, property_name, nodes, 3U, flags, array_index, value);
}

void put_legacy_scalar_tag(std::vector<std::uint8_t>& out, bool swapped,
                           std::uint32_t property_name, std::uint32_t type_name,
                           std::int32_t array_index, const std::vector<std::uint8_t>& value) {
    put_name(out, property_name, swapped);
    put_name(out, type_name, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    put_word(out, static_cast<std::uint32_t>(array_index), swapped);
    out.push_back(0U);
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

void put_legacy_struct_tag(std::vector<std::uint8_t>& out, bool swapped,
                           std::uint32_t property_name, std::uint32_t structure_name,
                           std::int32_t array_index, const std::vector<std::uint8_t>& value,
                           std::uint32_t guid_word) {
    put_name(out, property_name, swapped);
    put_name(out, N_STRUCT_PROPERTY, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    put_word(out, static_cast<std::uint32_t>(array_index), swapped);
    put_name(out, structure_name, swapped);
    put_word(out, guid_word, swapped);
    put_word(out, 0U, swapped);
    put_word(out, 0U, swapped);
    put_word(out, 0U, swapped);
    out.push_back(0U);
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

void put_legacy_bool_tag(std::vector<std::uint8_t>& out, bool swapped, std::uint32_t property_name,
                         bool value, std::int32_t array_index) {
    put_name(out, property_name, swapped);
    put_name(out, N_BOOL_PROPERTY, swapped);
    put_word(out, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(array_index), swapped);
    out.push_back(value ? 1U : 0U);
    out.push_back(0U);
    out.push_back(0U);
}

std::vector<std::uint8_t> sized_word_bytes(std::uint32_t word, int size, bool swapped) {
    if (size == 4) {
        std::vector<std::uint8_t> bytes;
        put_word(bytes, word, swapped);
        return bytes;
    }
    return std::vector<std::uint8_t>(size > 0 ? static_cast<std::size_t>(size) : 0U, 0U);
}

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
};

Fixture make_fixture(std::vector<std::uint8_t> stream, bool swapped, std::uint32_t ue5_version) {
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
    fixture.owner->package.summary.versions.ue4 = static_cast<std::int32_t>(kUe4Version);
    fixture.owner->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5_version);
    fixture.owner->package.byte_swapped = swapped;
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = 0U;
    fixture.range.class_stream = 0U;
    return fixture;
}

inline bool export_unchanged(const Fixture& fixture) {
    const std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    return uasset_package_get_export_payload(fixture.owner.get(), 0U, &bytes, &size, nullptr) ==
               UASSET_OK &&
           bytes != nullptr && size == fixture.payload.size() &&
           std::memcmp(bytes, fixture.payload.data(), size) == 0;
}

#define CHECK_REFUSED(fixture, output, expected, call)                                             \
    do {                                                                                           \
        std::memset(&(output), 0xA5, sizeof(output));                                              \
        decltype(output) before_output = output;                                                   \
        CHECK((call) == (expected));                                                               \
        CHECK(std::memcmp(&(output), &before_output, sizeof(output)) == 0);                        \
        CHECK(export_unchanged(fixture));                                                          \
    } while (false)

struct FrameTimeOptions {
    bool include_frame = true;
    bool skip_frame = false;
    bool frame_wrong_type = false;
    int frame_size = 4;
    bool frame_array = false;
    bool duplicate_frame = false;
    bool include_sub = true;
    bool skip_sub = false;
    bool sub_wrong_type = false;
    int sub_size = 4;
    bool sub_array = false;
    bool duplicate_sub = false;
    bool omit_none = false;
    bool extra_after_none = false;
    std::uint32_t outer_guid = 0U;
    std::uint32_t frame_guid = 0U;
};

void write_scalar_member(std::vector<std::uint8_t>& out, bool modern, bool swapped,
                         std::uint32_t property_name, std::uint32_t type_name,
                         std::uint32_t value_word, int size, bool skip, bool array) {
    if (modern) {
        const std::vector<std::uint8_t> bytes =
            skip ? std::vector<std::uint8_t>() : sized_word_bytes(value_word, size, swapped);
        std::uint8_t flags = 0U;
        if (skip) {
            flags |= kSkippedFlag;
        }
        if (array) {
            flags |= kHasArrayIndexFlag;
        }
        put_modern_scalar_tag(out, swapped, property_name, type_name,
                              array ? static_cast<std::int32_t>(kInvalidArrayIndex) : 0, flags,
                              bytes);
    } else {
        put_legacy_scalar_tag(out, swapped, property_name, type_name,
                              array ? static_cast<std::int32_t>(kInvalidArrayIndex) : 0,
                              sized_word_bytes(value_word, size, swapped));
    }
}

void write_bool_member(std::vector<std::uint8_t>& out, bool modern, bool swapped,
                       std::uint32_t property_name, bool value, bool skip, bool array,
                       bool wrong_type) {
    if (wrong_type) {
        write_scalar_member(out, modern, swapped, property_name, N_INT_PROPERTY, 1U, 4, false,
                            array);
        return;
    }
    if (modern) {
        const TypeNode nodes[] = {{N_BOOL_PROPERTY, 0U}};
        std::uint8_t flags = value ? kBoolTrueFlag : 0U;
        if (skip) {
            flags |= kSkippedFlag;
        }
        if (array) {
            flags |= kHasArrayIndexFlag;
        }
        put_modern_tag(out, swapped, property_name, nodes, 1U, flags,
                       array ? static_cast<std::int32_t>(kInvalidArrayIndex) : 0,
                       std::vector<std::uint8_t>());
    } else {
        put_legacy_bool_tag(out, swapped, property_name, value,
                            array ? static_cast<std::int32_t>(kInvalidArrayIndex) : 0);
    }
}

void write_frame_number_member(std::vector<std::uint8_t>& out, bool modern, bool swapped,
                               const FrameTimeOptions& options) {
    const std::uint32_t identity = options.frame_wrong_type ? N_FRAME_RATE : N_FRAME_NUMBER;
    const std::vector<std::uint8_t> bytes =
        options.skip_frame ? std::vector<std::uint8_t>()
                           : sized_word_bytes(static_cast<std::uint32_t>(kFrameNumberValue),
                                              options.frame_size, swapped);
    if (modern) {
        std::uint8_t flags = 0U;
        if (!options.skip_frame && !options.frame_wrong_type) {
            flags |= kBinaryFlag;
        }
        if (options.skip_frame) {
            flags |= kSkippedFlag;
        }
        if (options.frame_array) {
            flags |= kHasArrayIndexFlag;
        }
        put_modern_struct_tag(
            out, swapped, N_FRAME_NUMBER, identity,
            options.frame_array ? static_cast<std::int32_t>(kInvalidArrayIndex) : 0, flags, bytes);
    } else {
        put_legacy_struct_tag(out, swapped, N_FRAME_NUMBER, identity,
                              options.frame_array ? static_cast<std::int32_t>(kInvalidArrayIndex)
                                                  : 0,
                              bytes, options.frame_guid);
    }
}

void write_sub_frame_member(std::vector<std::uint8_t>& out, bool modern, bool swapped,
                            const FrameTimeOptions& options) {
    const std::uint32_t type_name = options.sub_wrong_type ? N_DOUBLE_PROPERTY : N_FLOAT_PROPERTY;
    write_scalar_member(out, modern, swapped, N_SUB_FRAME, type_name, kSubFrameBits,
                        options.sub_size, options.skip_sub, options.sub_array);
}

std::vector<std::uint8_t> build_frame_time_nested(bool modern, bool swapped,
                                                  const FrameTimeOptions& options) {
    std::vector<std::uint8_t> nested;
    if (options.include_frame) {
        write_frame_number_member(nested, modern, swapped, options);
    }
    if (options.duplicate_frame) {
        write_frame_number_member(nested, modern, swapped, options);
    }
    if (options.include_sub) {
        write_sub_frame_member(nested, modern, swapped, options);
    }
    if (options.duplicate_sub) {
        write_sub_frame_member(nested, modern, swapped, options);
    }
    if (!options.omit_none) {
        put_name(nested, N_NONE, swapped);
    }
    if (options.extra_after_none) {
        nested.push_back(0xFFU);
    }
    return nested;
}

void append_frame_time_property(std::vector<std::uint8_t>& stream, bool modern, bool swapped,
                                const FrameTimeOptions& options) {
    const std::vector<std::uint8_t> nested = build_frame_time_nested(modern, swapped, options);
    if (modern) {
        put_modern_struct_tag(stream, swapped, N_PROPERTY, N_FRAME_TIME, 0, 0U, nested);
    } else {
        put_legacy_struct_tag(stream, swapped, N_PROPERTY, N_FRAME_TIME, 0, nested,
                              options.outer_guid);
    }
}

struct FrameRateOptions {
    bool include_num = true;
    bool skip_num = false;
    bool num_wrong_type = false;
    int num_size = 4;
    bool num_array = false;
    bool duplicate_num = false;
    bool include_den = true;
    bool skip_den = false;
    bool den_wrong_type = false;
    int den_size = 4;
    bool den_array = false;
    bool duplicate_den = false;
    bool omit_none = false;
    bool extra_after_none = false;
    std::uint32_t outer_guid = 0U;
};

void write_rate_member(std::vector<std::uint8_t>& out, bool modern, bool swapped,
                       std::uint32_t name, std::uint32_t value, bool wrong_type, int size,
                       bool skip, bool array) {
    write_scalar_member(out, modern, swapped, name, wrong_type ? N_INT_PROPERTY : N_UINT32_PROPERTY,
                        value, size, skip, array);
}

std::vector<std::uint8_t> build_frame_rate_nested(bool modern, bool swapped,
                                                  const FrameRateOptions& options) {
    std::vector<std::uint8_t> nested;
    if (options.include_num) {
        write_rate_member(nested, modern, swapped, N_NUMERATOR, kRateNumerator,
                          options.num_wrong_type, options.num_size, options.skip_num,
                          options.num_array);
    }
    if (options.duplicate_num) {
        write_rate_member(nested, modern, swapped, N_NUMERATOR, kRateNumerator,
                          options.num_wrong_type, options.num_size, options.skip_num,
                          options.num_array);
    }
    if (options.include_den) {
        write_rate_member(nested, modern, swapped, N_DENOMINATOR, kRateDenominator,
                          options.den_wrong_type, options.den_size, options.skip_den,
                          options.den_array);
    }
    if (options.duplicate_den) {
        write_rate_member(nested, modern, swapped, N_DENOMINATOR, kRateDenominator,
                          options.den_wrong_type, options.den_size, options.skip_den,
                          options.den_array);
    }
    if (!options.omit_none) {
        put_name(nested, N_NONE, swapped);
    }
    if (options.extra_after_none) {
        nested.push_back(0xFFU);
    }
    return nested;
}

void append_frame_rate_property(std::vector<std::uint8_t>& stream, bool modern, bool swapped,
                                const FrameRateOptions& options) {
    const std::vector<std::uint8_t> nested = build_frame_rate_nested(modern, swapped, options);
    if (modern) {
        put_modern_struct_tag(stream, swapped, N_PROPERTY, N_FRAME_RATE, 0, 0U, nested);
    } else {
        put_legacy_struct_tag(stream, swapped, N_PROPERTY, N_FRAME_RATE, 0, nested,
                              options.outer_guid);
    }
}

struct TimecodeFieldOptions {
    std::uint32_t name = 0U;
    bool is_bool = false;
    std::uint32_t value = 0U;
    bool include = true;
    bool skip = false;
    bool duplicate = false;
    bool wrong_type = false;
    int size = 4;
    bool array = false;
};

struct TimecodeOptions {
    TimecodeFieldOptions fields[5];
    bool omit_none = false;
    bool extra_after_none = false;
    std::uint32_t outer_guid = 0U;
};

TimecodeOptions default_timecode_options() {
    TimecodeOptions options;
    options.fields[0] = {N_HOURS, false, 1U, true, false, false, false, 4, false};
    options.fields[1] = {N_MINUTES, false, 2U, true, false, false, false, 4, false};
    options.fields[2] = {N_SECONDS, false, 3U, true, false, false, false, 4, false};
    options.fields[3] = {N_FRAMES, false, 24U, true, false, false, false, 4, false};
    options.fields[4] = {N_DROP_FRAME, true, 1U, true, false, false, false, 0, false};
    return options;
}

void write_timecode_field(std::vector<std::uint8_t>& out, bool modern, bool swapped,
                          const TimecodeFieldOptions& field) {
    if (field.is_bool) {
        write_bool_member(out, modern, swapped, field.name, field.value != 0U, field.skip,
                          field.array, field.wrong_type);
    } else {
        write_scalar_member(out, modern, swapped, field.name,
                            field.wrong_type ? N_UINT32_PROPERTY : N_INT_PROPERTY, field.value,
                            field.size, field.skip, field.array);
    }
}

std::vector<std::uint8_t> build_timecode_nested(bool modern, bool swapped,
                                                const TimecodeOptions& options) {
    std::vector<std::uint8_t> nested;
    for (const TimecodeFieldOptions& field : options.fields) {
        if (!field.include) {
            continue;
        }
        write_timecode_field(nested, modern, swapped, field);
        if (field.duplicate) {
            write_timecode_field(nested, modern, swapped, field);
        }
    }
    if (!options.omit_none) {
        put_name(nested, N_NONE, swapped);
    }
    if (options.extra_after_none) {
        nested.push_back(0xFFU);
    }
    return nested;
}

void append_timecode_property(std::vector<std::uint8_t>& stream, bool modern, bool swapped,
                              const TimecodeOptions& options) {
    const std::vector<std::uint8_t> nested = build_timecode_nested(modern, swapped, options);
    if (modern) {
        put_modern_struct_tag(stream, swapped, N_PROPERTY, N_TIMECODE, 0, 0U, nested);
    } else {
        put_legacy_struct_tag(stream, swapped, N_PROPERTY, N_TIMECODE, 0, nested,
                              options.outer_guid);
    }
}

struct QualifiedOptions {
    bool include_time = true;
    bool skip_time = false;
    bool wrong_time_type = false;
    bool time_array = false;
    bool duplicate_time = false;
    bool include_rate = true;
    bool skip_rate = false;
    bool wrong_rate_type = false;
    bool rate_array = false;
    bool duplicate_rate = false;
    bool omit_none = false;
    bool extra_after_none = false;
    std::uint32_t outer_guid = 0U;
    std::uint32_t time_guid = 0U;
    std::uint32_t rate_guid = 0U;
    FrameTimeOptions time;
    FrameRateOptions rate;
};

void write_qualified_member(std::vector<std::uint8_t>& out, bool modern, bool swapped,
                            std::uint32_t field_name, bool is_time, bool wrong_type, bool skip,
                            bool array, const std::vector<std::uint8_t>& child,
                            std::uint32_t guid_word) {
    const std::uint32_t identity = wrong_type ? (is_time ? N_FRAME_RATE : N_FRAME_TIME)
                                              : (is_time ? N_FRAME_TIME : N_FRAME_RATE);
    if (modern) {
        std::uint8_t flags = 0U;
        if (skip) {
            flags |= kSkippedFlag;
        }
        if (array) {
            flags |= kHasArrayIndexFlag;
        }
        put_modern_struct_tag(out, swapped, field_name, identity,
                              array ? static_cast<std::int32_t>(kInvalidArrayIndex) : 0, flags,
                              skip ? std::vector<std::uint8_t>() : child);
    } else {
        put_legacy_struct_tag(out, swapped, field_name, identity,
                              array ? static_cast<std::int32_t>(kInvalidArrayIndex) : 0, child,
                              guid_word);
    }
}

std::vector<std::uint8_t> build_qualified_nested(bool modern, bool swapped,
                                                 const QualifiedOptions& options) {
    std::vector<std::uint8_t> nested;
    const std::vector<std::uint8_t> time_child =
        build_frame_time_nested(modern, swapped, options.time);
    const std::vector<std::uint8_t> rate_child =
        build_frame_rate_nested(modern, swapped, options.rate);
    if (options.include_time) {
        write_qualified_member(nested, modern, swapped, N_TIME, true, options.wrong_time_type,
                               options.skip_time, options.time_array, time_child,
                               options.time_guid);
    }
    if (options.duplicate_time) {
        write_qualified_member(nested, modern, swapped, N_TIME, true, options.wrong_time_type,
                               options.skip_time, options.time_array, time_child,
                               options.time_guid);
    }
    if (options.include_rate) {
        write_qualified_member(nested, modern, swapped, N_RATE, false, options.wrong_rate_type,
                               options.skip_rate, options.rate_array, rate_child,
                               options.rate_guid);
    }
    if (options.duplicate_rate) {
        write_qualified_member(nested, modern, swapped, N_RATE, false, options.wrong_rate_type,
                               options.skip_rate, options.rate_array, rate_child,
                               options.rate_guid);
    }
    if (!options.omit_none) {
        put_name(nested, N_NONE, swapped);
    }
    if (options.extra_after_none) {
        nested.push_back(0xFFU);
    }
    return nested;
}

void append_qualified_property(std::vector<std::uint8_t>& stream, bool modern, bool swapped,
                               const QualifiedOptions& options) {
    const std::vector<std::uint8_t> nested = build_qualified_nested(modern, swapped, options);
    if (modern) {
        put_modern_struct_tag(stream, swapped, N_PROPERTY, N_QUALIFIED_FRAME_TIME, 0, 0U, nested);
    } else {
        put_legacy_struct_tag(stream, swapped, N_PROPERTY, N_QUALIFIED_FRAME_TIME, 0, nested,
                              options.outer_guid);
    }
}

} // namespace
