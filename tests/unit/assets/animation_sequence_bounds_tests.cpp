// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/animation_sequence_bounds.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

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

constexpr const char* GNames[] = {"None", "/Script/CoreUObject", "Class", "/Script/Engine",
                                  "AnimSequence"};
constexpr std::uint32_t GNameCount = 5U;
constexpr std::uint32_t GUe4Version = 522U;
constexpr std::uint32_t GUe5Version = 1018U;
constexpr std::int32_t GRawDataSize = 4;
constexpr std::int32_t GNumBytes = 5;
constexpr std::int32_t GElementCount = 5;
constexpr std::int32_t GInlineBulkSize = 5;
constexpr std::int64_t GExternalBulkOffset = 64;
constexpr std::uint32_t GBulkInlineFlags = UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD;
constexpr std::uint32_t GBulkEndFlags = UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
constexpr std::size_t GStreamBytes = 5U;
constexpr std::size_t GBulkRecordBytes = 20U;
constexpr std::uint8_t GStream[GStreamBytes] = {0x10U, 0x20U, 0x30U, 0x40U, 0x50U};
constexpr std::uint8_t GInlineBulkPayload[GStreamBytes] = {0x11U, 0x22U, 0x33U, 0x44U, 0x55U};
constexpr std::uint8_t GTail[] = {0xDEU, 0xADU, 0xBEU, 0xEFU, 0x01U, 0x02U};
constexpr std::uint8_t GExternalTail[] = {0x77U, 0x88U, 0x99U};

void put_u32(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

void put_i32(Bytes& out, std::int32_t value, bool swapped) {
    put_u32(out, static_cast<std::uint32_t>(value), swapped);
}

void put_i64(Bytes& out, std::int64_t value, bool swapped) {
    const std::uint64_t raw = static_cast<std::uint64_t>(value);
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        const std::uint32_t byte = swapped ? 7U - index : index;
        out.push_back(static_cast<std::uint8_t>((raw >> (8U * byte)) & 0xFFU));
    }
}

void put_name(Bytes& out, std::uint32_t index, bool swapped) {
    put_u32(out, index, swapped);
    put_u32(out, 0U, swapped);
}

void put_fstring(Bytes& out, const char* text, bool swapped) {
    const std::uint32_t length = static_cast<std::uint32_t>(std::strlen(text));
    put_i32(out, static_cast<std::int32_t>(length + 1U), swapped);
    out.insert(out.end(), text, text + length);
    out.push_back(0U);
}

void put_bool32(Bytes& out, bool value, bool swapped) {
    put_i32(out, value ? 1 : 0, swapped);
}

void append_framing_header(Bytes& block, bool swapped, bool ddc_curve_names,
                           bool has_bulk_flag_gate, bool use_bulk_data) {
    put_i32(block, GRawDataSize, swapped);
    put_i32(block, 1, swapped); // Track map count.
    put_i32(block, 2, swapped); // TrackIndex.
    put_i32(block, 3, swapped); // BoneTreeIndex.
    if (ddc_curve_names) {
        put_i32(block, 2, swapped); // Curve count.
        put_fstring(block, "curvea", swapped);
        put_fstring(block, "curveb", swapped);
    } else {
        put_i32(block, 2, swapped);
        put_name(block, 5U, swapped);
        put_name(block, 6U, swapped);
    }
    put_i32(block, GNumBytes, swapped);
    if (has_bulk_flag_gate) {
        put_bool32(block, use_bulk_data, swapped);
    }
}

void append_bulk_record(Bytes& block, bool swapped, std::uint32_t flags, std::int32_t size,
                        std::int64_t offset) {
    put_u32(block, flags, swapped);
    put_i32(block, GElementCount, swapped);
    put_i32(block, size, swapped);
    put_i64(block, offset, swapped);
}

void append_bytes(Bytes& out, const std::uint8_t* data, size_t size) {
    out.insert(out.end(), data, data + size);
}

PackageOwner make_package(const Bytes& payload, std::size_t script_end, bool swapped) {
    PackageOwner owner(uasset_package_create(nullptr), uasset_package_release);
    CHECK(owner != nullptr);
    if (owner == nullptr) {
        return owner;
    }
    owner->package.summary.versions.ue4 = GUe4Version;
    owner->package.summary.versions.ue5 = GUe5Version;
    owner->package.byte_swapped = swapped;
    owner->package.summary.byte_swapped = swapped;
    for (std::uint32_t index = 0U; index < GNameCount; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(owner.get(), GNames[index], &added, nullptr) == UASSET_OK);
        CHECK(added == index);
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 4;
    import.package_name.index = 3;
    import.has_package_name = 1U;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(owner.get(), &import, &import_index, nullptr) == UASSET_OK);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -1;
    entry.object_name.index = 4;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(owner.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK);
    return owner;
}

Bytes build_anim_payload(bool compressed, const Bytes& block, bool swapped,
                         std::size_t* out_tail_offset) {
    Bytes payload;
    payload.push_back(0U); // Root class-control byte.
    put_name(payload, 0U, swapped);
    const std::size_t script_end = payload.size();
    put_bool32(payload, false, swapped); // Lazy GUID marker.
    *out_tail_offset = payload.size();
    put_bool32(payload, compressed, swapped);
    if (compressed) {
        payload.insert(payload.end(), block.begin(), block.end());
    }
    (void)script_end;
    return payload;
}

bool span_equals(const std::uint8_t* data, size_t size, const std::uint8_t* expected,
                 size_t expected_size) {
    return size == expected_size &&
           (size == 0U || (data != nullptr && std::memcmp(data, expected, size) == 0));
}

void test_raw_inline(bool swapped) {
    Bytes block;
    append_framing_header(block, swapped, true, true, false);
    const std::size_t header_end = block.size();
    append_bytes(block, GStream, sizeof(GStream));
    const std::size_t tail_offset = block.size();
    append_bytes(block, GTail, sizeof(GTail));
    uasset_anim_compressed_bounds_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_anim_compressed_inspect_bounds(swapped ? 1U : 0U, block.data(), block.size(), 1U,
                                                1U, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.flags == (UASSET_ANIM_COMPRESSED_BOUNDS_INLINE_STREAM |
                         UASSET_ANIM_COMPRESSED_BOUNDS_OPAQUE_TAIL_PRESENT));
    CHECK(info.header.has_bulk_data_flag == 1U && info.header.uses_bulk_data_for_load == 0U);
    CHECK(info.header.compressed_raw_data_size == GRawDataSize &&
          info.header.track_map_count == 1U && info.header.curve_count == 2U &&
          info.header.curve_name_storage == UASSET_CURVE_NAME_STORAGE_DDC_FSTRING);
    CHECK(info.header.num_bytes == GNumBytes && info.header.header_end_offset == header_end);
    CHECK(info.header.byte_stream_offset == header_end && info.header.bulk_record_offset == 0U);
    CHECK(info.byte_stream_size == sizeof(GStream));
    CHECK(info.bulk_inline_payload_offset == 0U && info.bulk_inline_payload_size == 0U);
    CHECK(info.opaque_tail_offset == tail_offset && info.opaque_tail_size == sizeof(GTail));
    CHECK(span_equals(block.data() + info.opaque_tail_offset,
                      static_cast<size_t>(info.opaque_tail_size), GTail, sizeof(GTail)));

    Bytes indexed;
    append_framing_header(indexed, swapped, false, false, false);
    const std::size_t indexed_stream = indexed.size();
    append_bytes(indexed, GStream, sizeof(GStream));
    info = {};
    CHECK(uasset_anim_compressed_inspect_bounds(swapped ? 1U : 0U, indexed.data(), indexed.size(),
                                                0U, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.flags == UASSET_ANIM_COMPRESSED_BOUNDS_INLINE_STREAM &&
          info.header.curve_name_storage == UASSET_CURVE_NAME_STORAGE_INDEXED_FNAME &&
          info.header.byte_stream_offset == indexed_stream &&
          info.byte_stream_size == GStreamBytes && info.opaque_tail_offset == indexed.size() &&
          info.opaque_tail_size == 0U);
}

void test_raw_bulk(bool swapped) {
    Bytes inline_bulk;
    append_framing_header(inline_bulk, swapped, false, true, true);
    const std::size_t record_offset = inline_bulk.size();
    append_bulk_record(inline_bulk, swapped, GBulkInlineFlags, GInlineBulkSize, 0);
    const std::size_t payload_offset = inline_bulk.size();
    append_bytes(inline_bulk, GInlineBulkPayload, sizeof(GInlineBulkPayload));
    const std::size_t tail_offset = inline_bulk.size();
    append_bytes(inline_bulk, GTail, sizeof(GTail));
    uasset_anim_compressed_bounds_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_anim_compressed_inspect_bounds(swapped ? 1U : 0U, inline_bulk.data(),
                                                inline_bulk.size(), 0U, 1U, &info,
                                                nullptr) == UASSET_OK);
    const std::uint32_t expected_inline_flags = UASSET_ANIM_COMPRESSED_BOUNDS_BULK_RECORD |
                                                UASSET_ANIM_COMPRESSED_BOUNDS_BULK_INLINE_PAYLOAD |
                                                UASSET_ANIM_COMPRESSED_BOUNDS_OPAQUE_TAIL_PRESENT;
    CHECK(info.flags == expected_inline_flags);
    CHECK(info.header.has_bulk_data_flag == 1U && info.header.uses_bulk_data_for_load == 1U);
    CHECK(info.header.bulk_record_offset == record_offset &&
          info.header.bulk_record_size == GBulkRecordBytes);
    CHECK(info.header.bulk_record.flags == GBulkInlineFlags &&
          info.header.bulk_record.placement == UASSET_BULK_PLACEMENT_INLINE &&
          info.header.bulk_record.size_on_disk == GInlineBulkSize);
    CHECK(info.byte_stream_size == 0U && info.bulk_inline_payload_offset == payload_offset &&
          info.bulk_inline_payload_size == sizeof(GInlineBulkPayload));
    CHECK(info.opaque_tail_offset == tail_offset && info.opaque_tail_size == sizeof(GTail));
    CHECK(span_equals(inline_bulk.data() + info.bulk_inline_payload_offset,
                      static_cast<size_t>(info.bulk_inline_payload_size), GInlineBulkPayload,
                      sizeof(GInlineBulkPayload)));
    CHECK(span_equals(inline_bulk.data() + info.opaque_tail_offset,
                      static_cast<size_t>(info.opaque_tail_size), GTail, sizeof(GTail)));

    Bytes external_bulk;
    append_framing_header(external_bulk, swapped, true, true, true);
    const std::size_t external_record_offset = external_bulk.size();
    append_bulk_record(external_bulk, swapped, GBulkEndFlags, GInlineBulkSize, GExternalBulkOffset);
    const std::size_t external_tail_offset = external_bulk.size();
    append_bytes(external_bulk, GExternalTail, sizeof(GExternalTail));
    info = {};
    CHECK(uasset_anim_compressed_inspect_bounds(swapped ? 1U : 0U, external_bulk.data(),
                                                external_bulk.size(), 1U, 1U, &info,
                                                nullptr) == UASSET_OK);
    CHECK(info.flags == (UASSET_ANIM_COMPRESSED_BOUNDS_BULK_RECORD |
                         UASSET_ANIM_COMPRESSED_BOUNDS_OPAQUE_TAIL_PRESENT));
    CHECK(info.header.bulk_record.placement == UASSET_BULK_PLACEMENT_END_OF_PACKAGE &&
          info.header.bulk_record.offset == GExternalBulkOffset);
    CHECK(info.bulk_inline_payload_offset == 0U && info.bulk_inline_payload_size == 0U);
    CHECK(info.opaque_tail_offset == external_record_offset + GBulkRecordBytes &&
          info.opaque_tail_offset == external_tail_offset &&
          info.opaque_tail_size == sizeof(GExternalTail));
    CHECK(info.header.bulk_record_offset == external_record_offset);
}

void test_package_bounds(bool swapped) {
    Bytes block;
    append_framing_header(block, swapped, true, false, false);
    append_bytes(block, GStream, sizeof(GStream));
    const std::size_t block_tail = block.size();
    append_bytes(block, GTail, sizeof(GTail));
    std::size_t tail_offset = 0U;
    const Bytes payload = build_anim_payload(true, block, swapped, &tail_offset);
    PackageOwner package = make_package(payload, tail_offset - 4U, swapped);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_anim_sequence_compressed_bounds_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_inspect_anim_sequence_compressed_bounds(package.get(), 0U, 1U, 0U, &info,
                                                                 nullptr) == UASSET_OK);
    const std::uint64_t compressed_offset = static_cast<std::uint64_t>(tail_offset) + 4U;
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.has_compressed_data_flag == 1U && info.has_compressed_data == 1U &&
          info.has_framing == 1U);
    CHECK(info.flag_offset == tail_offset && info.compressed_data_offset == compressed_offset);
    CHECK(info.framing.header.curve_count == 2U &&
          info.framing.header.curve_name_storage == UASSET_CURVE_NAME_STORAGE_DDC_FSTRING &&
          info.framing.header.byte_stream_offset == block_tail - sizeof(GStream));
    CHECK(info.framing.byte_stream_size == sizeof(GStream) &&
          info.framing.opaque_tail_offset == block_tail &&
          info.framing.opaque_tail_size == sizeof(GTail));
    CHECK(info.flags == (UASSET_ANIM_COMPRESSED_BOUNDS_INLINE_STREAM |
                         UASSET_ANIM_COMPRESSED_BOUNDS_OPAQUE_TAIL_PRESENT));
    CHECK(span_equals(payload.data() + compressed_offset + info.framing.opaque_tail_offset,
                      static_cast<size_t>(info.framing.opaque_tail_size), GTail, sizeof(GTail)));

    uasset_anim_sequence_compressed_info existing;
    std::memset(&existing, 0, sizeof(existing));
    existing.struct_size = sizeof(existing);
    uasset_anim_compressed_data* handle = nullptr;
    CHECK(uasset_package_decode_anim_sequence_compressed(package.get(), 0U, 1U, 0U, &existing,
                                                         &handle, nullptr) == UASSET_OK);
    CHECK(handle != nullptr && uasset_anim_compressed_data_track_count(handle) == 1U &&
          uasset_anim_compressed_data_curve_count(handle) == 2U);
    uasset_anim_compressed_data_release(handle);

    std::size_t false_tail_offset = 0U;
    const Bytes false_payload = build_anim_payload(false, Bytes(), swapped, &false_tail_offset);
    PackageOwner false_package = make_package(false_payload, false_tail_offset - 4U, swapped);
    CHECK(false_package != nullptr);
    if (false_package != nullptr) {
        info = {};
        CHECK(uasset_package_inspect_anim_sequence_compressed_bounds(
                  false_package.get(), 0U, 1U, 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.has_compressed_data_flag == 1U && info.has_compressed_data == 0U &&
              info.has_framing == 0U && info.flag_offset == false_tail_offset &&
              info.compressed_data_offset == 0U && info.flags == 0U);
    }

    Bytes bulk_block;
    append_framing_header(bulk_block, swapped, false, true, true);
    const std::size_t bulk_record_offset = bulk_block.size();
    append_bulk_record(bulk_block, swapped, GBulkInlineFlags, GInlineBulkSize, 0);
    const std::size_t bulk_payload_offset = bulk_block.size();
    append_bytes(bulk_block, GInlineBulkPayload, sizeof(GInlineBulkPayload));
    const std::size_t bulk_tail_offset = bulk_block.size();
    append_bytes(bulk_block, GTail, sizeof(GTail));
    std::size_t bulk_native_offset = 0U;
    const Bytes bulk_payload = build_anim_payload(true, bulk_block, swapped, &bulk_native_offset);
    PackageOwner bulk_package = make_package(bulk_payload, bulk_native_offset - 4U, swapped);
    CHECK(bulk_package != nullptr);
    if (bulk_package != nullptr) {
        info = {};
        CHECK(uasset_package_inspect_anim_sequence_compressed_bounds(bulk_package.get(), 0U, 0U, 1U,
                                                                     &info, nullptr) == UASSET_OK);
        CHECK(info.flags == (UASSET_ANIM_COMPRESSED_BOUNDS_BULK_RECORD |
                             UASSET_ANIM_COMPRESSED_BOUNDS_BULK_INLINE_PAYLOAD |
                             UASSET_ANIM_COMPRESSED_BOUNDS_OPAQUE_TAIL_PRESENT));
        CHECK(info.framing.header.bulk_record_offset == bulk_record_offset &&
              info.framing.bulk_inline_payload_offset == bulk_payload_offset &&
              info.framing.bulk_inline_payload_size == sizeof(GInlineBulkPayload) &&
              info.framing.opaque_tail_offset == bulk_tail_offset &&
              info.framing.opaque_tail_size == sizeof(GTail));
    }
}

void test_invalid_arguments(void) {
    uasset_anim_compressed_bounds_info raw_sentinel;
    std::memset(&raw_sentinel, 0x5A, sizeof(raw_sentinel));
    uasset_anim_compressed_bounds_info raw = raw_sentinel;
    CHECK(uasset_anim_compressed_inspect_bounds(0U, nullptr, 1U, 0U, 0U, &raw, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&raw, &raw_sentinel, sizeof(raw)) == 0);
    CHECK(uasset_anim_compressed_inspect_bounds(0U, nullptr, 0U, 0U, 0U, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_anim_sequence_compressed_bounds_info sequence_sentinel;
    std::memset(&sequence_sentinel, 0x5A, sizeof(sequence_sentinel));
    uasset_anim_sequence_compressed_bounds_info sequence = sequence_sentinel;
    CHECK(uasset_package_inspect_anim_sequence_compressed_bounds(
              nullptr, 0U, 0U, 0U, &sequence, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&sequence, &sequence_sentinel, sizeof(sequence)) == 0);
}

} // namespace

int main() {
    test_raw_inline(false);
    test_raw_inline(true);
    test_raw_bulk(false);
    test_raw_bulk(true);
    test_package_bounds(false);
    test_package_bounds(true);
    test_invalid_arguments();
    if (GFailures == 0) {
        std::printf("[PASS] unit.animation_sequence_bounds\n");
        return 0;
    }
    std::fprintf(stderr, "%d animation sequence bounds check(s) failed\n", GFailures);
    return 1;
}
