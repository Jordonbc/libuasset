// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/kismet.h>

#include <memory>
#include <new>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/kismet_codec.h"
#include <libuasset/advanced/objects/native_object.h>

/** Owned Kismet bytecode framing snapshot. */
struct uasset_kismet_bytecode {
    /** Export table index. */
    uint32_t export_index = 0U;
    /** Native object kind. */
    uint32_t native_kind = 0U;
    /** Stored ScriptBytecodeSize. */
    uint32_t script_bytecode_size = 0U;
    /** Stored SerializedScriptSize. */
    uint32_t serialized_script_size = 0U;
    /** Nonzero when a bytecode section was present. */
    uint8_t has_script_bytecode = 0U;
    /** Copied bytecode bytes. */
    std::vector<uint8_t> bytes;
    /** Nonzero when offsets were derived and verified against the payload. */
    uint8_t offset_known = 0U;
    /** Verified payload-relative ScriptBytecodeSize field offset. */
    uint64_t sizes_offset = 0U;
    /** Verified payload-relative bytecode start offset. */
    uint64_t bytecode_offset = 0U;
    /** Verified payload-relative bytecode end offset. */
    uint64_t bytecode_end_offset = 0U;
};

namespace {

using libuasset::c_api_detail::guard_tagged_operation;

constexpr const char* GSection = "kismet";

/** Releases an owned decoded native object handle. */
struct NativeObjectDeleter {
    void operator()(uasset_native_object* value) const noexcept {
        uasset_native_object_release(value);
    }
};

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return libuasset::c_api_detail::tagged_error(error, code, message, GSection);
}

/** Converts public native object info into the private layout summary. */
libuasset::NativeObjectInfo layout_info(const uasset_native_object_info& info) noexcept {
    libuasset::NativeObjectInfo result{};
    result.kind = static_cast<libuasset::NativeObjectKind>(info.kind);
    result.native_tail_offset = info.native_tail_offset;
    result.trailing_offset = info.trailing_offset;
    result.script_bytecode_size = info.script_bytecode_size;
    result.serialized_script_size = info.serialized_script_size;
    result.func_map_count = info.func_map_count;
    result.interface_count = info.interface_count;
    result.has_struct_flags = info.has_struct_flags != 0U;
    result.has_rep_offset = info.has_rep_offset != 0U;
    result.has_event_graph = info.has_event_graph != 0U;
    result.has_is_cooked = info.has_is_cooked != 0U;
    return result;
}

} // namespace

uasset_status uasset_kismet_decode_bytecode(uasset_package* package, uint32_t export_index,
                                            uasset_kismet_bytecode** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            uasset_native_object* raw_native = nullptr;
            const uasset_status decoded =
                uasset_package_decode_native_object(package, export_index, &raw_native, error);
            if (decoded != UASSET_OK) {
                return decoded;
            }
            std::unique_ptr<uasset_native_object, NativeObjectDeleter> native(raw_native);
            uasset_native_object_info info{};
            uasset_status status = uasset_native_object_get_info(native.get(), &info, error);
            if (status != UASSET_OK) {
                return status;
            }
            const uint8_t* bytes = nullptr;
            size_t size = 0U;
            status = uasset_native_object_get_bytecode(native.get(), &bytes, &size, error);
            if (status != UASSET_OK) {
                return status;
            }
            try {
                std::unique_ptr<uasset_kismet_bytecode> snapshot =
                    std::make_unique<uasset_kismet_bytecode>();
                snapshot->export_index = export_index;
                snapshot->native_kind = info.kind;
                snapshot->script_bytecode_size = info.script_bytecode_size;
                snapshot->serialized_script_size = info.serialized_script_size;
                snapshot->has_script_bytecode = info.has_script_bytecode;
                if (bytes != nullptr && size != 0U) {
                    snapshot->bytes.assign(bytes, bytes + size);
                }
                libuasset::blueprint_kismet::BytecodeOffsets offsets{};
                if (libuasset::blueprint_kismet::derive_bytecode_offsets(
                        package->package, export_index, layout_info(info), snapshot->bytes,
                        offsets)) {
                    snapshot->offset_known = 1U;
                    snapshot->sizes_offset = offsets.sizes_offset;
                    snapshot->bytecode_offset = offsets.bytecode_offset;
                    snapshot->bytecode_end_offset = offsets.bytecode_end_offset;
                }
                *out = snapshot.release();
                return UASSET_OK;
            } catch (const std::bad_alloc&) {
                return fail(error, UASSET_ERROR_INTERNAL,
                            "Failed to allocate Kismet bytecode snapshot");
            }
        },
        GSection, "Unexpected Kismet bytecode decode failure");
}

uasset_status uasset_kismet_bytecode_get_info(const uasset_kismet_bytecode* bytecode,
                                              uasset_kismet_bytecode_info* out,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (bytecode == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Bytecode snapshot and output are required");
            }
            uasset_kismet_bytecode_info info{};
            info.struct_size = static_cast<uint32_t>(sizeof(info));
            info.export_index = bytecode->export_index;
            info.native_kind = bytecode->native_kind;
            info.script_bytecode_size = bytecode->script_bytecode_size;
            info.serialized_script_size = bytecode->serialized_script_size;
            info.stored_bytecode_size = static_cast<uint64_t>(bytecode->bytes.size());
            info.bytecode_offset_known = bytecode->offset_known;
            if (bytecode->offset_known != 0U) {
                info.script_sizes_offset = bytecode->sizes_offset;
                info.bytecode_offset = bytecode->bytecode_offset;
                info.bytecode_end_offset = bytecode->bytecode_end_offset;
            }
            info.has_script_bytecode = bytecode->has_script_bytecode;
            info.serialized_size_matches_blob =
                (bytecode->bytes.size() == static_cast<size_t>(bytecode->serialized_script_size))
                    ? 1U
                    : 0U;
            info.size_fields_equal =
                (bytecode->script_bytecode_size == bytecode->serialized_script_size) ? 1U : 0U;
            info.size_fields_consistent =
                (bytecode->script_bytecode_size >= bytecode->serialized_script_size &&
                 info.serialized_size_matches_blob != 0U)
                    ? 1U
                    : 0U;
            info.opcode_decode_supported = 0U;
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Kismet bytecode info failure");
}

uasset_status uasset_kismet_bytecode_get_bytes(const uasset_kismet_bytecode* bytecode,
                                               const uint8_t** out_data, size_t* out_size,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (bytecode == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Bytecode snapshot and outputs are required");
            }
            *out_data = bytecode->bytes.empty() ? nullptr : bytecode->bytes.data();
            *out_size = bytecode->bytes.size();
            return UASSET_OK;
        },
        GSection, "Unexpected Kismet bytecode bytes failure");
}

uasset_status uasset_kismet_validate_bytecode_framing(const uint8_t* data, size_t size,
                                                      uint32_t script_bytecode_size,
                                                      uint32_t serialized_script_size,
                                                      uasset_kismet_framing_validation* out,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || (data == nullptr && size != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Validation output and data are required");
            }
            uasset_kismet_framing_validation result{};
            result.struct_size = static_cast<uint32_t>(sizeof(result));
            result.script_bytecode_size = script_bytecode_size;
            result.serialized_script_size = serialized_script_size;
            result.stored_bytecode_size = static_cast<uint64_t>(size);
            result.serialized_size_matches_blob =
                (static_cast<uint64_t>(serialized_script_size) == static_cast<uint64_t>(size)) ? 1U
                                                                                               : 0U;
            result.size_fields_equal = (script_bytecode_size == serialized_script_size) ? 1U : 0U;
            result.size_fields_consistent = (script_bytecode_size >= serialized_script_size &&
                                             result.serialized_size_matches_blob != 0U)
                                                ? 1U
                                                : 0U;
            *out = result;
            if (result.size_fields_consistent == 0U) {
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Kismet bytecode size fields are inconsistent with the stored blob");
            }
            return UASSET_OK;
        },
        GSection, "Unexpected Kismet framing validation failure");
}

void uasset_kismet_bytecode_release(uasset_kismet_bytecode* bytecode) {
    delete bytecode;
}
