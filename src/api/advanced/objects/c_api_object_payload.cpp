// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_payload.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "api/advanced/objects/c_api_object_payload_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

/** Owned object payload framing snapshot handle. */
struct uasset_object_payload {
    libuasset::ObjectPayloadSnapshot snapshot;
};

namespace {

constexpr const char* GSection = "object-payload";

uasset_status require_payload(const uasset_object_payload* payload, uasset_error* error) noexcept {
    if (payload == nullptr) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_INVALID_ARGUMENT, "Object payload snapshot is required", GSection);
    }
    return UASSET_OK;
}

/** Borrows one validated region slice from the stored exact payload bytes. */
uasset_status get_region_bytes(const uasset_object_payload* payload, std::uint64_t offset,
                               std::uint64_t size, const uint8_t** out_data, size_t* out_size,
                               uasset_error* error) {
    const uasset_status required = require_payload(payload, error);
    if (required != UASSET_OK) {
        return required;
    }
    if (out_data == nullptr || out_size == nullptr) {
        return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                     "Byte output pointers are required", GSection);
    }
    const std::vector<std::uint8_t>& bytes = payload->snapshot.payload_bytes;
    if (offset > bytes.size() || size > bytes.size() - offset) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_INTERNAL, "Stored payload region is out of bounds", GSection);
    }
    if (size == 0U) {
        *out_data = nullptr;
        *out_size = 0U;
    } else {
        *out_data = bytes.data() + static_cast<std::size_t>(offset);
        *out_size = static_cast<size_t>(size);
    }
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    return UASSET_OK;
}

/** Translates one private framing classification into its public enum value. */
uasset_export_payload_state to_public_state(libuasset::ExportPayloadState state) noexcept {
    switch (state) {
    case libuasset::ExportPayloadState::decoded:
        return UASSET_EXPORT_PAYLOAD_DECODED;
    case libuasset::ExportPayloadState::decoded_opaque_tail:
        return UASSET_EXPORT_PAYLOAD_DECODED_OPAQUE_TAIL;
    case libuasset::ExportPayloadState::empty:
        return UASSET_EXPORT_PAYLOAD_EMPTY;
    case libuasset::ExportPayloadState::unsupported_framing:
        return UASSET_EXPORT_PAYLOAD_UNSUPPORTED_FRAMING;
    case libuasset::ExportPayloadState::missing_context:
        return UASSET_EXPORT_PAYLOAD_MISSING_CONTEXT;
    case libuasset::ExportPayloadState::malformed:
        return UASSET_EXPORT_PAYLOAD_MALFORMED;
    }
    return UASSET_EXPORT_PAYLOAD_MALFORMED;
}

/** Translates one private native support classification into its public enum value. */
uasset_export_native_support
to_public_native_support(libuasset::ExportNativeSupport support) noexcept {
    switch (support) {
    case libuasset::ExportNativeSupport::supported:
        return UASSET_EXPORT_NATIVE_SUPPORTED;
    case libuasset::ExportNativeSupport::unsupported_class:
        return UASSET_EXPORT_NATIVE_UNSUPPORTED_CLASS;
    case libuasset::ExportNativeSupport::wrong_frame:
        return UASSET_EXPORT_NATIVE_WRONG_FRAME;
    case libuasset::ExportNativeSupport::malformed:
        return UASSET_EXPORT_NATIVE_MALFORMED;
    }
    return UASSET_EXPORT_NATIVE_MALFORMED;
}

} // namespace

uasset_object_payload_info libuasset::c_api_detail::project_object_payload_info(
    const libuasset::ObjectPayloadInfo& info) noexcept {
    uasset_object_payload_info result{};
    result.struct_size = static_cast<std::uint32_t>(sizeof(result));
    result.family = static_cast<std::uint32_t>(info.family);
    result.object_flags = info.object_flags;
    result.class_ref = info.class_ref;
    result.super_ref = info.super_ref;
    result.template_ref = info.template_ref;
    result.outer_ref = info.outer_ref;
    result.payload_size = info.payload_size;
    result.prefix_offset = info.prefix_offset;
    result.prefix_size = info.prefix_size;
    result.script_offset = info.script_offset;
    result.script_size = info.script_size;
    result.marker_offset = info.marker_offset;
    result.marker_size = info.marker_size;
    result.native_tail_offset = info.native_tail_offset;
    result.native_tail_size = info.native_tail_size;
    for (std::size_t index = 0U; index < 4U; ++index) {
        result.lazy_guid_words[index] = info.lazy_guid_words[index];
    }
    result.is_class_default_object = info.is_class_default_object ? 1U : 0U;
    result.has_script_offset_fields = info.has_script_offset_fields ? 1U : 0U;
    result.has_script_block = info.has_script_block ? 1U : 0U;
    result.has_lazy_marker = info.has_lazy_marker ? 1U : 0U;
    result.has_lazy_guid = info.has_lazy_guid ? 1U : 0U;
    result.script_has_class_control_gate = info.script_has_class_control_gate ? 1U : 0U;
    return result;
}

uasset_status uasset_package_decode_object_payload(const uasset_package* package,
                                                   uint32_t export_index,
                                                   uasset_object_payload** out_payload,
                                                   uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_payload == nullptr) {
                return libuasset::c_api_detail::tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT, "Package and output pointer are required",
                    GSection);
            }
            libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> decoded =
                libuasset::decode_object_payload(package->package, export_index);
            if (!decoded) {
                return libuasset::c_api_detail::set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_object_payload> result =
                std::make_unique<uasset_object_payload>();
            result->snapshot = std::move(*decoded);
            *out_payload = result.release();
            return UASSET_OK;
        },
        GSection, "Unexpected object payload framing failure");
}

uasset_status uasset_package_classify_export_payload(
    const uasset_package* package, uint32_t export_index, uasset_export_payload_state* out_state,
    uasset_object_payload_info* out_info, uasset_error* out_detail, uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_state == nullptr) {
                return libuasset::c_api_detail::tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Package and state output pointer are required", GSection);
            }
            libuasset::ExportPayloadState state = libuasset::ExportPayloadState::malformed;
            libuasset::ObjectPayloadInfo info{};
            libuasset::Error detail{};
            const libuasset::Status classified = libuasset::classify_export_payload(
                package->package, export_index, state, info, detail);
            if (!classified) {
                return libuasset::c_api_detail::set_error(error, classified.error());
            }
            const uasset_export_payload_state public_state = to_public_state(state);
            const bool decoded_frame = public_state == UASSET_EXPORT_PAYLOAD_DECODED ||
                                       public_state == UASSET_EXPORT_PAYLOAD_DECODED_OPAQUE_TAIL;
            if (out_info != nullptr && decoded_frame) {
                *out_info = libuasset::c_api_detail::project_object_payload_info(info);
            }
            if (out_detail != nullptr) {
                const bool failure_state =
                    public_state == UASSET_EXPORT_PAYLOAD_UNSUPPORTED_FRAMING ||
                    public_state == UASSET_EXPORT_PAYLOAD_MISSING_CONTEXT ||
                    public_state == UASSET_EXPORT_PAYLOAD_MALFORMED;
                if (failure_state && !detail.empty()) {
                    libuasset::c_api_detail::set_error(out_detail, detail);
                } else {
                    uasset_error_clear(out_detail);
                }
            }
            *out_state = public_state;
            return UASSET_OK;
        },
        GSection, "Unexpected export payload classification failure");
}

uasset_status
uasset_package_classify_export_native_support(const uasset_package* package, uint32_t export_index,
                                              uasset_export_native_support* out_support,
                                              uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_support == nullptr) {
                return libuasset::c_api_detail::tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Package and support output pointer are required", GSection);
            }
            libuasset::ExportNativeSupport support = libuasset::ExportNativeSupport::malformed;
            const libuasset::Status classified =
                libuasset::classify_export_native_support(package->package, export_index, support);
            if (!classified) {
                return libuasset::c_api_detail::set_error(error, classified.error());
            }
            *out_support = to_public_native_support(support);
            return UASSET_OK;
        },
        GSection, "Unexpected export native classification failure");
}

uasset_status uasset_object_payload_get_info(const uasset_object_payload* payload,
                                             uasset_object_payload_info* out_info,
                                             uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_payload(payload, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_info == nullptr) {
                return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                             "Info output is required", GSection);
            }
            *out_info =
                libuasset::c_api_detail::project_object_payload_info(payload->snapshot.info);
            return UASSET_OK;
        },
        GSection, "Unexpected object payload info read failure");
}

uasset_status uasset_object_payload_get_class_path(const uasset_object_payload* payload,
                                                   uasset_string* out, uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_payload(payload, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr) {
                return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                             "String output is required", GSection);
            }
            return libuasset::c_api_detail::make_uasset_string(payload->snapshot.class_path, out,
                                                               error);
        },
        GSection, "Unexpected class path conversion failure");
}

uasset_status uasset_object_payload_get_prefix_bytes(const uasset_object_payload* payload,
                                                     const uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_payload(payload, error);
            if (required != UASSET_OK) {
                return required;
            }
            return get_region_bytes(payload, payload->snapshot.info.prefix_offset,
                                    payload->snapshot.info.prefix_size, out_data, out_size, error);
        },
        GSection, "Unexpected object payload prefix read failure");
}

uasset_status uasset_object_payload_get_script_bytes(const uasset_object_payload* payload,
                                                     const uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_payload(payload, error);
            if (required != UASSET_OK) {
                return required;
            }
            return get_region_bytes(payload, payload->snapshot.info.script_offset,
                                    payload->snapshot.info.script_size, out_data, out_size, error);
        },
        GSection, "Unexpected object payload script read failure");
}

uasset_status uasset_object_payload_get_marker_bytes(const uasset_object_payload* payload,
                                                     const uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_payload(payload, error);
            if (required != UASSET_OK) {
                return required;
            }
            return get_region_bytes(payload, payload->snapshot.info.marker_offset,
                                    payload->snapshot.info.marker_size, out_data, out_size, error);
        },
        GSection, "Unexpected object payload marker read failure");
}

uasset_status uasset_object_payload_get_native_tail_bytes(const uasset_object_payload* payload,
                                                          const uint8_t** out_data,
                                                          size_t* out_size, uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_payload(payload, error);
            if (required != UASSET_OK) {
                return required;
            }
            return get_region_bytes(payload, payload->snapshot.info.native_tail_offset,
                                    payload->snapshot.info.native_tail_size, out_data, out_size,
                                    error);
        },
        GSection, "Unexpected object payload native tail read failure");
}

uasset_status uasset_object_payload_get_payload_bytes(const uasset_object_payload* payload,
                                                      const uint8_t** out_data, size_t* out_size,
                                                      uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_payload(payload, error);
            if (required != UASSET_OK) {
                return required;
            }
            return get_region_bytes(payload, 0U, payload->snapshot.info.payload_size, out_data,
                                    out_size, error);
        },
        GSection, "Unexpected object payload byte read failure");
}

uasset_status uasset_object_payload_classify_guid_remap(const uasset_object_payload* payload,
                                                        const uasset_lazy_guid_remap_entry* entries,
                                                        uint32_t entry_count, uint32_t out_words[4],
                                                        uint8_t* out_remapped,
                                                        uint32_t* out_entry_index,
                                                        uasset_error* error) {
    try {
        if (error != nullptr) {
            uasset_error_clear(error);
        }
        if (payload == nullptr || out_words == nullptr || out_remapped == nullptr ||
            out_entry_index == nullptr || (entry_count != 0U && entries == nullptr)) {
            return libuasset::c_api_detail::tagged_error(
                error, UASSET_ERROR_INVALID_ARGUMENT, "Payload, entries and outputs are required",
                GSection);
        }
        std::uint32_t result_words[4] = {};
        for (std::size_t index = 0U; index < 4U; ++index) {
            result_words[index] = payload->snapshot.info.lazy_guid_words[index];
        }
        bool remapped = false;
        std::uint32_t selected = UINT32_MAX;
        if (payload->snapshot.info.has_lazy_guid) {
            for (std::uint32_t index = 0U; index < entry_count; ++index) {
                const uasset_lazy_guid_remap_entry& entry = entries[index];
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
                        error, UASSET_ERROR_INVALID_ARGUMENT, "Remap target GUID must be nonzero",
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
        return UASSET_OK;
    } catch (const std::bad_alloc&) {
        return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INTERNAL,
                                                     "Allocation failed", GSection);
    } catch (...) {
        return libuasset::c_api_detail::tagged_error(
            error, UASSET_ERROR_INTERNAL, "Unexpected GUID remap classification failure", GSection);
    }
}

void uasset_object_payload_release(uasset_object_payload* payload) {
    delete payload;
}
