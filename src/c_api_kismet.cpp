#include "libuasset/libuasset_kismet.h"

#include <cstring>
#include <new>
#include <vector>

#include "c_api_tagged_internal.h"
#include "libuasset/libuasset_native_object.h"

/** Owned Kismet bytecode framing snapshot. */
struct lu_kismet_bytecode {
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
};

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "kismet";

lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return libuasset::c_api_detail::tagged_error(error, code, message, GSection);
}

} // namespace

lu_status lu_kismet_decode_bytecode(lu_package* package, uint32_t export_index,
                                    lu_kismet_bytecode** out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required");
            }
            lu_native_object* native = nullptr;
            const lu_status decoded =
                lu_package_decode_native_object(package, export_index, &native, error);
            if (decoded != LU_OK) {
                return decoded;
            }
            lu_native_object_info info{};
            lu_status status = lu_native_object_get_info(native, &info, error);
            if (status != LU_OK) {
                lu_native_object_release(native);
                return status;
            }
            const uint8_t* bytes = nullptr;
            size_t size = 0U;
            status = lu_native_object_get_bytecode(native, &bytes, &size, error);
            if (status != LU_OK) {
                lu_native_object_release(native);
                return status;
            }
            try {
                lu_kismet_bytecode* snapshot = new lu_kismet_bytecode();
                snapshot->export_index = export_index;
                snapshot->native_kind = info.kind;
                snapshot->script_bytecode_size = info.script_bytecode_size;
                snapshot->serialized_script_size = info.serialized_script_size;
                snapshot->has_script_bytecode = info.has_script_bytecode;
                if (bytes != nullptr && size != 0U) {
                    snapshot->bytes.assign(bytes, bytes + size);
                }
                lu_native_object_release(native);
                *out = snapshot;
                return LU_OK;
            } catch (const std::bad_alloc&) {
                lu_native_object_release(native);
                return fail(error, LU_ERROR_INTERNAL, "Failed to allocate Kismet bytecode snapshot");
            }
        },
        GSection, "Unexpected Kismet bytecode decode failure");
}

lu_status lu_kismet_bytecode_get_info(const lu_kismet_bytecode* bytecode,
                                      lu_kismet_bytecode_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (bytecode == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Bytecode snapshot and output are required");
            }
            lu_kismet_bytecode_info info{};
            info.struct_size = static_cast<uint32_t>(sizeof(info));
            info.export_index = bytecode->export_index;
            info.native_kind = bytecode->native_kind;
            info.script_bytecode_size = bytecode->script_bytecode_size;
            info.serialized_script_size = bytecode->serialized_script_size;
            info.stored_bytecode_size = static_cast<uint64_t>(bytecode->bytes.size());
            info.has_script_bytecode = bytecode->has_script_bytecode;
            info.serialized_size_matches_blob =
                (bytecode->bytes.size() ==
                 static_cast<size_t>(bytecode->serialized_script_size))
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
            return LU_OK;
        },
        GSection, "Unexpected Kismet bytecode info failure");
}

lu_status lu_kismet_bytecode_get_bytes(const lu_kismet_bytecode* bytecode,
                                       const uint8_t** out_data, size_t* out_size,
                                       lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (bytecode == nullptr || out_data == nullptr || out_size == nullptr) {
        return fail(error, LU_ERROR_INVALID_ARGUMENT, "Bytecode snapshot and outputs are required");
    }
    *out_data = bytecode->bytes.empty() ? nullptr : bytecode->bytes.data();
    *out_size = bytecode->bytes.size();
    return LU_OK;
}

lu_status lu_kismet_validate_bytecode_framing(const uint8_t* data, size_t size,
                                              uint32_t script_bytecode_size,
                                              uint32_t serialized_script_size,
                                              lu_kismet_framing_validation* out,
                                              lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (out == nullptr || (data == nullptr && size != 0U)) {
        return fail(error, LU_ERROR_INVALID_ARGUMENT, "Validation output and data are required");
    }
    lu_kismet_framing_validation result{};
    result.struct_size = static_cast<uint32_t>(sizeof(result));
    result.script_bytecode_size = script_bytecode_size;
    result.serialized_script_size = serialized_script_size;
    result.stored_bytecode_size = static_cast<uint64_t>(size);
    result.serialized_size_matches_blob =
        (static_cast<uint64_t>(serialized_script_size) == static_cast<uint64_t>(size)) ? 1U : 0U;
    result.size_fields_equal = (script_bytecode_size == serialized_script_size) ? 1U : 0U;
    result.size_fields_consistent =
        (script_bytecode_size >= serialized_script_size &&
         result.serialized_size_matches_blob != 0U)
            ? 1U
            : 0U;
    *out = result;
    if (result.size_fields_consistent == 0U) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Kismet bytecode size fields are inconsistent with the stored blob");
    }
    return LU_OK;
}

void lu_kismet_bytecode_release(lu_kismet_bytecode* bytecode) { delete bytecode; }
