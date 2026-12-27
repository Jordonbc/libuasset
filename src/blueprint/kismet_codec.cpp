// SPDX-License-Identifier: MPL-2.0

#include "blueprint/kismet_codec.h"

#include <cstring>

#include "format/binary_io.h"

namespace libuasset::blueprint_kismet {

namespace {

constexpr std::uint64_t kInt32Bytes = 4U;
constexpr std::uint64_t kNameBytes = 8U;

/** Computes the fixed serialized layout tail following the bytecode blob. */
std::uint64_t layout_tail_bytes(const NativeObjectInfo& info) {
    if (info.kind == NativeObjectKind::struct_type) {
        return info.has_struct_flags ? kInt32Bytes : 0U;
    }
    if (info.kind == NativeObjectKind::function) {
        std::uint64_t tail = kInt32Bytes; /* FunctionFlags */
        if (info.has_rep_offset) {
            tail += 2U;
        }
        if (info.has_event_graph) {
            tail += kInt32Bytes + kInt32Bytes;
        }
        return tail;
    }
    if (info.kind == NativeObjectKind::class_type) {
        return kInt32Bytes +
               static_cast<std::uint64_t>(info.func_map_count) * (kNameBytes + kInt32Bytes) +
               kInt32Bytes + /* ClassFlags */
               kInt32Bytes + /* ClassWithin */
               kNameBytes +  /* ClassConfigName */
               kInt32Bytes +
               static_cast<std::uint64_t>(info.interface_count) *
                   (kInt32Bytes + kInt32Bytes + kInt32Bytes) +
               kInt32Bytes + /* ClassGeneratedBy */
               kInt32Bytes + /* bDeprecatedForceScriptOrder bool32 */
               kNameBytes +  /* dummy FName */
               (info.has_is_cooked ? kInt32Bytes : 0U) + kInt32Bytes /* CDO ref */;
    }
    return 0U;
}

} // namespace

bool derive_bytecode_offsets(const Package& package, std::uint32_t export_index,
                             const NativeObjectInfo& info,
                             std::span<const std::uint8_t> stored_bytes, BytecodeOffsets& out) {
    if (info.kind != NativeObjectKind::struct_type && info.kind != NativeObjectKind::function &&
        info.kind != NativeObjectKind::class_type) {
        return false;
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return false;
    }
    const std::uint64_t tail = layout_tail_bytes(info);
    if (info.trailing_offset < tail || info.trailing_offset > payload.size()) {
        return false;
    }
    const std::uint64_t bytecode_end = info.trailing_offset - tail;
    const std::uint64_t serialized = info.serialized_script_size;
    if (bytecode_end < serialized || bytecode_end - serialized < 2U * kInt32Bytes) {
        return false;
    }
    const std::uint64_t bytecode_offset = bytecode_end - serialized;
    const std::uint64_t sizes_offset = bytecode_offset - 2U * kInt32Bytes;
    if (sizes_offset < info.native_tail_offset || bytecode_end > payload.size()) {
        return false;
    }
    const BinaryReader payload_reader(payload, package.byte_swapped);
    ValueResult<BinaryReader> size_reader =
        payload_reader.reader_at(sizes_offset, 2U * kInt32Bytes);
    if (!size_reader) {
        return false;
    }
    std::int32_t stored_buffer_size = 0;
    std::int32_t stored_serialized_size = 0;
    if (!size_reader->read_i32(stored_buffer_size) ||
        !size_reader->read_i32(stored_serialized_size)) {
        return false;
    }
    if (stored_buffer_size < 0 || stored_serialized_size < 0 ||
        static_cast<std::uint32_t>(stored_buffer_size) != info.script_bytecode_size ||
        static_cast<std::uint32_t>(stored_serialized_size) != info.serialized_script_size) {
        return false;
    }
    if (stored_bytes.size() != serialized ||
        (stored_bytes.size() != 0U && std::memcmp(payload.data() + bytecode_offset,
                                                  stored_bytes.data(), stored_bytes.size()) != 0)) {
        return false;
    }
    out.sizes_offset = sizes_offset;
    out.bytecode_offset = bytecode_offset;
    out.bytecode_end_offset = bytecode_end;
    return true;
}

} // namespace libuasset::blueprint_kismet
