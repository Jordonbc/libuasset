// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/texture_readers.h>

int main(void) {
    const uint8_t flags[2] = {0U, 0U};
    uasset_texture_native_info info = {0};
    size_t consumed = 0U;
    const uasset_status status =
        uasset_texture_native_decode(0U, flags, sizeof(flags), &info, &consumed, NULL);
    const uint32_t kUnknownBranch = 7U;
    uasset_texture_export_inspection inspection = {0};
    inspection.source_bulk_branch = kUnknownBranch;
    inspection.source_bulk_flags = 0U;
    inspection.has_source_bulk_prefix = 0U;
    inspection.has_source_bulk_offset_in_file = 0U;
    inspection.source_bulk_requires_trailer_lookup = 0U;
    inspection.has_source_bulk_trailer_entry = 0U;
    inspection.source_bulk_offset_in_file = 0;
    inspection.source_bulk_payload_size = 0;
    inspection.source_bulk_trailer_entry_index = -1;
    inspection.source_bulk_payload_content_id[0] = 0U;
    return status == UASSET_OK && consumed == sizeof(flags) && info.struct_size == sizeof(info) &&
                   info.opaque_tail_size == 0U && inspection.struct_size == 0U &&
                   inspection.source_bulk_trailer_entry_index == -1 &&
                   inspection.source_bulk_branch == kUnknownBranch
               ? 0
               : 1;
}
