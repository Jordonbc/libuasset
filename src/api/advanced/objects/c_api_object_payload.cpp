#include <libuasset/advanced/objects/object_payload.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "objects/object_payload.h"

/** Owned object payload framing snapshot handle. */
struct lu_object_payload {
    libuasset::ObjectPayloadSnapshot snapshot;
};

namespace {

constexpr const char* GSection = "object-payload";

lu_status require_payload(const lu_object_payload* payload, lu_error* error) noexcept {
    if (payload == nullptr) {
        return libuasset::c_api_detail::tagged_error(
            error, LU_ERROR_INVALID_ARGUMENT, "Object payload snapshot is required", GSection);
    }
    return LU_OK;
}

/** Borrows one validated region slice from the stored exact payload bytes. */
lu_status get_region_bytes(const lu_object_payload* payload, std::uint64_t offset,
                           std::uint64_t size, const uint8_t** out_data, size_t* out_size,
                           lu_error* error) {
    const lu_status required = require_payload(payload, error);
    if (required != LU_OK) {
        return required;
    }
    if (out_data == nullptr || out_size == nullptr) {
        return libuasset::c_api_detail::tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                                     "Byte output pointers are required", GSection);
    }
    const std::vector<std::uint8_t>& bytes = payload->snapshot.payload_bytes;
    if (offset > bytes.size() || size > bytes.size() - offset) {
        return libuasset::c_api_detail::tagged_error(
            error, LU_ERROR_INTERNAL, "Stored payload region is out of bounds", GSection);
    }
    if (size == 0U) {
        *out_data = nullptr;
        *out_size = 0U;
    } else {
        *out_data = bytes.data() + static_cast<std::size_t>(offset);
        *out_size = static_cast<size_t>(size);
    }
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}

} // namespace

lu_status lu_package_decode_object_payload(const lu_package* package, uint32_t export_index,
                                           lu_object_payload** out_payload, lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_payload == nullptr) {
                return libuasset::c_api_detail::tagged_error(
                    error, LU_ERROR_INVALID_ARGUMENT, "Package and output pointer are required",
                    GSection);
            }
            libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> decoded =
                libuasset::decode_object_payload(package->package, export_index);
            if (!decoded) {
                return libuasset::c_api_detail::set_error(error, decoded.error());
            }
            std::unique_ptr<lu_object_payload> result = std::make_unique<lu_object_payload>();
            result->snapshot = std::move(*decoded);
            *out_payload = result.release();
            return LU_OK;
        },
        GSection, "Unexpected object payload framing failure");
}

lu_status lu_object_payload_get_info(const lu_object_payload* payload,
                                     lu_object_payload_info* out_info, lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_payload(payload, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_info == nullptr) {
                return libuasset::c_api_detail::tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                                             "Info output is required", GSection);
            }
            *out_info = payload->snapshot.info;
            out_info->struct_size = sizeof(*out_info);
            return LU_OK;
        },
        GSection, "Unexpected object payload info read failure");
}

lu_status lu_object_payload_get_class_path(const lu_object_payload* payload, lu_string* out,
                                           lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_payload(payload, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr) {
                return libuasset::c_api_detail::tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                                             "String output is required", GSection);
            }
            return libuasset::c_api_detail::make_lu_string(payload->snapshot.class_path, out,
                                                           error);
        },
        GSection, "Unexpected class path conversion failure");
}

lu_status lu_object_payload_get_prefix_bytes(const lu_object_payload* payload,
                                             const uint8_t** out_data, size_t* out_size,
                                             lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_payload(payload, error);
            if (required != LU_OK) {
                return required;
            }
            return get_region_bytes(payload, payload->snapshot.info.prefix_offset,
                                    payload->snapshot.info.prefix_size, out_data, out_size, error);
        },
        GSection, "Unexpected object payload prefix read failure");
}

lu_status lu_object_payload_get_script_bytes(const lu_object_payload* payload,
                                             const uint8_t** out_data, size_t* out_size,
                                             lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_payload(payload, error);
            if (required != LU_OK) {
                return required;
            }
            return get_region_bytes(payload, payload->snapshot.info.script_offset,
                                    payload->snapshot.info.script_size, out_data, out_size, error);
        },
        GSection, "Unexpected object payload script read failure");
}

lu_status lu_object_payload_get_marker_bytes(const lu_object_payload* payload,
                                             const uint8_t** out_data, size_t* out_size,
                                             lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_payload(payload, error);
            if (required != LU_OK) {
                return required;
            }
            return get_region_bytes(payload, payload->snapshot.info.marker_offset,
                                    payload->snapshot.info.marker_size, out_data, out_size, error);
        },
        GSection, "Unexpected object payload marker read failure");
}

lu_status lu_object_payload_get_native_tail_bytes(const lu_object_payload* payload,
                                                  const uint8_t** out_data, size_t* out_size,
                                                  lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_payload(payload, error);
            if (required != LU_OK) {
                return required;
            }
            return get_region_bytes(payload, payload->snapshot.info.native_tail_offset,
                                    payload->snapshot.info.native_tail_size, out_data, out_size,
                                    error);
        },
        GSection, "Unexpected object payload native tail read failure");
}

lu_status lu_object_payload_get_payload_bytes(const lu_object_payload* payload,
                                              const uint8_t** out_data, size_t* out_size,
                                              lu_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_payload(payload, error);
            if (required != LU_OK) {
                return required;
            }
            return get_region_bytes(payload, 0U, payload->snapshot.info.payload_size, out_data,
                                    out_size, error);
        },
        GSection, "Unexpected object payload byte read failure");
}

lu_status lu_object_payload_classify_guid_remap(const lu_object_payload* payload,
                                                const lu_lazy_guid_remap_entry* entries,
                                                uint32_t entry_count, uint32_t out_words[4],
                                                uint8_t* out_remapped, uint32_t* out_entry_index,
                                                lu_error* error) {
    try {
        if (error != nullptr) {
            lu_error_clear(error);
        }
        if (payload == nullptr || out_words == nullptr || out_remapped == nullptr ||
            out_entry_index == nullptr || (entry_count != 0U && entries == nullptr)) {
            return libuasset::c_api_detail::tagged_error(
                error, LU_ERROR_INVALID_ARGUMENT, "Payload, entries and outputs are required",
                GSection);
        }
        std::uint32_t result_words[4] = {};
        for (std::size_t index = 0U; index < 4U; ++index) {
            result_words[index] = payload->snapshot.info.lazy_guid_words[index];
        }
        bool remapped = false;
        std::uint32_t selected = UINT32_MAX;
        if (payload->snapshot.info.has_lazy_guid != 0U) {
            for (std::uint32_t index = 0U; index < entry_count; ++index) {
                const lu_lazy_guid_remap_entry& entry = entries[index];
                bool same = true;
                bool nonzero = false;
                for (std::size_t word = 0U; word < 4U; ++word) {
                    if (entry.from_words[word] != result_words[word]) {
                        same = false;
                    }
                    if (entry.to_words[word] != 0U) {
                        nonzero = true;
                    }
                }
                if (!same) {
                    continue;
                }
                if (!nonzero) {
                    return libuasset::c_api_detail::tagged_error(
                        error, LU_ERROR_INVALID_ARGUMENT, "Remap target GUID must be nonzero",
                        GSection);
                }
                for (std::size_t word = 0U; word < 4U; ++word) {
                    result_words[word] = entry.to_words[word];
                }
                remapped = true;
                selected = index;
                break;
            }
        }
        for (std::size_t index = 0U; index < 4U; ++index) {
            out_words[index] = result_words[index];
        }
        *out_remapped = remapped ? 1U : 0U;
        *out_entry_index = selected;
        return LU_OK;
    } catch (const std::bad_alloc&) {
        return libuasset::c_api_detail::tagged_error(error, LU_ERROR_INTERNAL, "Allocation failed",
                                                     GSection);
    } catch (...) {
        return libuasset::c_api_detail::tagged_error(
            error, LU_ERROR_INTERNAL, "Unexpected GUID remap classification failure", GSection);
    }
}

void lu_object_payload_release(lu_object_payload* payload) {
    delete payload;
}
