#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/libuasset.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "unit/world/world_asset_fixture.h"

namespace {
using namespace world_asset_fixture;

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

/** Builds an AnimSequence payload with a gated compressed-data tail. */
std::vector<uint8_t> build_anim_payload(bool compressed, const std::vector<uint8_t>& block,
                                        int64_t* script_end, int64_t* tail_offset) {
    std::vector<uint8_t> payload;
    payload.push_back(0U);
    tag_terminator(payload);
    *script_end = static_cast<int64_t>(payload.size());
    put_bool32(payload, false);
    *tail_offset = static_cast<int64_t>(payload.size());
    put_bool32(payload, compressed);
    if (compressed) {
        payload.insert(payload.end(), block.begin(), block.end());
    }
    return payload;
}

std::vector<uint8_t> build_compressed_header(bool bulk_flag_gate) {
    std::vector<uint8_t> block;
    put32(block, 4U); /* CompressedRawDataSize */
    put32(block, 1U); /* Track map count */
    put32(block, 2U); /* TrackIndex */
    put32(block, 3U); /* BoneTreeIndex */
    put32(block, 1U); /* Curve count */
    put_fstring(block, "CurveA");
    put32(block, 3U); /* NumBytes */
    if (bulk_flag_gate) {
        put_bool32(block, true); /* bUseBulkDataForLoad */
    }
    return block;
}

void test_anim_sequence_compressed() {
    const std::vector<uint8_t> block = build_compressed_header(false);
    std::vector<uint8_t> inline_block = block;
    const size_t header_size = inline_block.size();
    inline_block.insert(inline_block.end(), {'A', 'B', 'C'});
    int64_t script_end = 0;
    int64_t tail_offset = 0;
    const std::vector<uint8_t> payload =
        build_anim_payload(true, inline_block, &script_end, &tail_offset);
    PackageOwner package =
        make_class_package("/Script/Engine", "AnimSequence", payload, script_end);
    CHECK(package != nullptr);
    if (package) {
        uasset_anim_sequence_compressed_info info;
        std::memset(&info, 0, sizeof(info));
        uasset_anim_compressed_data* data = nullptr;
        CHECK(uasset_package_decode_anim_sequence_compressed(package.get(), 0U, 1U, 0U, &info, &data,
                                                         nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.has_compressed_data_flag == 1U &&
              info.has_compressed_data == 1U && info.flag_offset == (uint64_t)tail_offset &&
              info.compressed_data_offset == (uint64_t)tail_offset + 4U);
        CHECK(info.header.compressed_raw_data_size == 4 && info.header.track_map_count == 1U &&
              info.header.curve_count == 1U &&
              info.header.curve_name_storage == UASSET_CURVE_NAME_STORAGE_DDC_FSTRING &&
              info.header.num_bytes == 3 && info.header.header_end_offset == header_size &&
              info.header.byte_stream_offset == header_size);
        CHECK(data != nullptr && uasset_anim_compressed_data_track_count(data) == 1U &&
              uasset_anim_compressed_data_curve_count(data) == 1U);
        if (data != nullptr) {
            uasset_anim_track_skeleton_pair pair;
            std::memset(&pair, 0, sizeof(pair));
            CHECK(uasset_anim_compressed_data_get_track(data, 0U, &pair, nullptr) == UASSET_OK &&
                  pair.track_index == 2 && pair.bone_tree_index == 3);
            uasset_string curve = {nullptr, 0U};
            CHECK(uasset_anim_compressed_data_get_curve_string(data, 0U, &curve, nullptr) == UASSET_OK &&
                  curve.data != nullptr && curve.length == 6U &&
                  std::memcmp(curve.data, "CurveA", 6U) == 0);
            uasset_string_release(&curve);
            uasset_anim_compressed_data_release(data);
        }
    }

    script_end = 0;
    tail_offset = 0;
    const std::vector<uint8_t> no_data_payload =
        build_anim_payload(false, {}, &script_end, &tail_offset);
    PackageOwner no_data_package =
        make_class_package("/Script/Engine", "AnimSequence", no_data_payload, script_end);
    CHECK(no_data_package != nullptr);
    if (no_data_package) {
        uasset_anim_sequence_compressed_info info;
        std::memset(&info, 0, sizeof(info));
        uasset_anim_compressed_data* sentinel = (uasset_anim_compressed_data*)(uintptr_t)0x1234U;
        uasset_anim_compressed_data* data = sentinel;
        CHECK(uasset_package_decode_anim_sequence_compressed(no_data_package.get(), 0U, 1U, 0U, &info,
                                                         &data, nullptr) == UASSET_OK);
        CHECK(info.has_compressed_data_flag == 1U && info.has_compressed_data == 0U &&
              info.flag_offset == (uint64_t)tail_offset && info.compressed_data_offset == 0U);
        CHECK(data == nullptr);
    }

    const std::vector<uint8_t> bulk_header = build_compressed_header(true);
    std::vector<uint8_t> bulk_block = bulk_header;
    const size_t bulk_record_offset = bulk_block.size();
    put32(bulk_block, 0x40U); /* ForceInlinePayload */
    put32(bulk_block, 3U);    /* ElementCount */
    put32(bulk_block, 3U);    /* SizeOnDisk */
    put32(bulk_block, 0U);    /* Offset low */
    put32(bulk_block, 0U);    /* Offset high */
    const size_t bulk_record_size = bulk_block.size() - bulk_record_offset;
    bulk_block.insert(bulk_block.end(), {'A', 'B', 'C'});
    script_end = 0;
    tail_offset = 0;
    const std::vector<uint8_t> bulk_payload =
        build_anim_payload(true, bulk_block, &script_end, &tail_offset);
    PackageOwner bulk_package =
        make_class_package("/Script/Engine", "AnimSequence", bulk_payload, script_end);
    CHECK(bulk_package != nullptr);
    if (bulk_package) {
        uasset_anim_sequence_compressed_info info;
        std::memset(&info, 0, sizeof(info));
        uasset_anim_compressed_data* data = nullptr;
        CHECK(uasset_package_decode_anim_sequence_compressed(bulk_package.get(), 0U, 1U, 1U, &info,
                                                         &data, nullptr) == UASSET_OK);
        CHECK(info.header.has_bulk_data_flag == 1U && info.header.uses_bulk_data_for_load == 1U &&
              info.header.byte_stream_offset == 0U &&
              info.header.header_end_offset == bulk_header.size());
        CHECK(info.header.has_bulk_record == 1U &&
              info.header.bulk_record_offset == bulk_record_offset &&
              info.header.bulk_record_size == bulk_record_size &&
              info.header.bulk_record.flags == 0x40U &&
              info.header.bulk_record.element_count == 3 &&
              info.header.bulk_record.size_on_disk == 3 &&
              info.header.bulk_record.placement == UASSET_BULK_PLACEMENT_INLINE &&
              info.header.bulk_record.is_compressed == 0U);
        uasset_anim_compressed_data_release(data);
    }

    std::vector<uint8_t> eof_block = build_compressed_header(true);
    put32(eof_block, 0x01U); /* PayloadAtEndOfFile */
    put32(eof_block, 3U);    /* ElementCount */
    put32(eof_block, 3U);    /* SizeOnDisk */
    put32(eof_block, 16U);   /* Offset low */
    put32(eof_block, 0U);    /* Offset high */
    script_end = 0;
    tail_offset = 0;
    const std::vector<uint8_t> eof_payload =
        build_anim_payload(true, eof_block, &script_end, &tail_offset);
    PackageOwner eof_package =
        make_class_package("/Script/Engine", "AnimSequence", eof_payload, script_end);
    CHECK(eof_package != nullptr);
    if (eof_package) {
        uasset_anim_sequence_compressed_info info;
        std::memset(&info, 0, sizeof(info));
        uasset_anim_compressed_data* data = nullptr;
        CHECK(uasset_package_decode_anim_sequence_compressed(eof_package.get(), 0U, 1U, 1U, &info,
                                                         &data, nullptr) == UASSET_OK);
        CHECK(info.header.has_bulk_record == 1U &&
              info.header.bulk_record.placement == UASSET_BULK_PLACEMENT_END_OF_PACKAGE &&
              info.header.bulk_record.offset == 16);
        uasset_anim_compressed_data_release(data);
    }

    std::vector<uint8_t> short_inline = build_compressed_header(false);
    script_end = 0;
    tail_offset = 0;
    const std::vector<uint8_t> short_payload =
        build_anim_payload(true, short_inline, &script_end, &tail_offset);
    PackageOwner short_package =
        make_class_package("/Script/Engine", "AnimSequence", short_payload, script_end);
    CHECK(short_package != nullptr);
    if (short_package) {
        uasset_anim_sequence_compressed_info info;
        std::memset(&info, 0, sizeof(info));
        uasset_anim_compressed_data* data = nullptr;
        CHECK(uasset_package_decode_anim_sequence_compressed(short_package.get(), 0U, 1U, 0U, &info,
                                                         &data,
                                                         nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    }

    /* Stored bulk size exceeding available inline bytes fails even when NumBytes fits. */
    std::vector<uint8_t> overlong_bulk = build_compressed_header(true);
    put32(overlong_bulk, 0x40U); /* ForceInlinePayload */
    put32(overlong_bulk, 10U);   /* ElementCount */
    put32(overlong_bulk, 10U);   /* SizeOnDisk exceeds the 3 supplied bytes */
    put32(overlong_bulk, 0U);
    put32(overlong_bulk, 0U);
    overlong_bulk.insert(overlong_bulk.end(), {'A', 'B', 'C'});
    script_end = 0;
    tail_offset = 0;
    const std::vector<uint8_t> overlong_payload =
        build_anim_payload(true, overlong_bulk, &script_end, &tail_offset);
    PackageOwner overlong_package =
        make_class_package("/Script/Engine", "AnimSequence", overlong_payload, script_end);
    CHECK(overlong_package != nullptr);
    if (overlong_package) {
        uasset_anim_sequence_compressed_info info;
        std::memset(&info, 0, sizeof(info));
        uasset_anim_compressed_data* data = nullptr;
        uasset_error error = {};
        CHECK(uasset_package_decode_anim_sequence_compressed(overlong_package.get(), 0U, 1U, 1U, &info,
                                                         &data,
                                                         &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE &&
              std::strstr(error.message, "Inline bulk") != nullptr && data == nullptr);
    }

    /* Stored bulk size may differ from NumBytes; adjacency is bounded by stored size. */
    std::vector<uint8_t> differing_bulk = build_compressed_header(true);
    put32(differing_bulk, 0x40U); /* ForceInlinePayload */
    put32(differing_bulk, 5U);    /* ElementCount */
    put32(differing_bulk, 5U);    /* SizeOnDisk */
    put32(differing_bulk, 0U);
    put32(differing_bulk, 0U);
    differing_bulk.insert(differing_bulk.end(), {'A', 'B', 'C', 'D', 'E'});
    script_end = 0;
    tail_offset = 0;
    const std::vector<uint8_t> differing_payload =
        build_anim_payload(true, differing_bulk, &script_end, &tail_offset);
    PackageOwner differing_package =
        make_class_package("/Script/Engine", "AnimSequence", differing_payload, script_end);
    CHECK(differing_package != nullptr);
    if (differing_package) {
        uasset_anim_sequence_compressed_info info;
        std::memset(&info, 0, sizeof(info));
        uasset_anim_compressed_data* data = nullptr;
        CHECK(uasset_package_decode_anim_sequence_compressed(differing_package.get(), 0U, 1U, 1U, &info,
                                                         &data, nullptr) == UASSET_OK);
        CHECK(info.header.has_bulk_record == 1U && info.header.bulk_record.size_on_disk == 5 &&
              info.header.num_bytes == 3 &&
              info.header.bulk_record.placement == UASSET_BULK_PLACEMENT_INLINE);
        uasset_anim_compressed_data_release(data);
    }

    PackageOwner data_asset =
        make_class_package("/Script/Engine", "DataAsset", payload, script_end);
    CHECK(data_asset != nullptr);
    if (data_asset) {
        uasset_anim_sequence_compressed_info info;
        std::memset(&info, 0, sizeof(info));
        uasset_anim_compressed_data* data = nullptr;
        CHECK(uasset_package_decode_anim_sequence_compressed(data_asset.get(), 0U, 1U, 0U, &info, &data,
                                                         nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
    CHECK(uasset_package_decode_anim_sequence_compressed(nullptr, 0U, 0U, 0U, nullptr, nullptr,
                                                     nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    std::vector<uint8_t> bad_bool_payload;
    bad_bool_payload.push_back(0U);
    tag_terminator(bad_bool_payload);
    const int64_t bad_script_end = static_cast<int64_t>(bad_bool_payload.size());
    put_bool32(bad_bool_payload, false);
    put32(bad_bool_payload, 2U);
    PackageOwner bad_bool_package =
        make_class_package("/Script/Engine", "AnimSequence", bad_bool_payload, bad_script_end);
    CHECK(bad_bool_package != nullptr);
    if (bad_bool_package) {
        uasset_anim_sequence_compressed_info info;
        std::memset(&info, 0, sizeof(info));
        uasset_anim_compressed_data* data = nullptr;
        CHECK(uasset_package_decode_anim_sequence_compressed(bad_bool_package.get(), 0U, 1U, 0U, &info,
                                                         &data,
                                                         nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    }
}

} // namespace

int main() {
    test_anim_sequence_compressed();
    return GFailures == 0 ? 0 : 1;
}
