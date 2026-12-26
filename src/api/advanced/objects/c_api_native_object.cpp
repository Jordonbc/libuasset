#include <libuasset/advanced/objects/native_object.h>

#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

#include "api/advanced/schema/c_api_schema_registry_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "objects/native_object.h"

/** Owned native object snapshot handle. */
struct uasset_native_object {
    libuasset::NativeObjectSnapshot snapshot;
};

namespace {

using libuasset::Error;
using libuasset::NativeObjectSnapshot;
using libuasset::SchemaNodeRecord;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "native-object";

/** Validates a snapshot pointer and returns its record. */
uasset_status require_object(const uasset_native_object* object, uasset_error* error) {
    if (object == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Native object is required",
                            GSection);
    }
    return UASSET_OK;
}

/** Validates and converts the public decode options. */
uasset_status parse_decode_options(const uasset_native_object_decode_options* options,
                               bool& out_duplicate_archive, uasset_error* error) {
    out_duplicate_archive = false;
    if (options == nullptr) {
        return UASSET_OK;
    }
    const std::uint32_t minimum_size =
        static_cast<std::uint32_t>(sizeof(uasset_native_object_decode_options));
    if (options->struct_size != 0U && options->struct_size < minimum_size) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "uasset_native_object_decode_options struct_size is too small", GSection);
    }
    if (options->duplicate_archive > 1U || options->reserved[0] != 0U ||
        options->reserved[1] != 0U || options->reserved[2] != 0U) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "uasset_native_object_decode_options fields are invalid", GSection);
    }
    out_duplicate_archive = options->duplicate_archive != 0U;
    return UASSET_OK;
}

/** Decodes a native object after caller and option validation. */
uasset_status decode_native_object_checked(const uasset_package* package, uint32_t export_index,
                                       const uasset_schema_registry* registry,
                                       const uasset_native_object_decode_options* options,
                                       uasset_native_object** out_object, uasset_error* error) {
    if (package == nullptr || out_object == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Package and output are required",
                            GSection);
    }
    bool duplicate_archive = false;
    const uasset_status option_status = parse_decode_options(options, duplicate_archive, error);
    if (option_status != UASSET_OK) {
        return option_status;
    }
    ValueResult<NativeObjectSnapshot> decoded = libuasset::decode_native_object(
        package->package, export_index, registry != nullptr ? &registry->registry : nullptr,
        duplicate_archive);
    if (!decoded) {
        return set_error(error, decoded.error());
    }
    std::unique_ptr<uasset_native_object> result = std::make_unique<uasset_native_object>();
    result->snapshot = std::move(*decoded);
    *out_object = result.release();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_decode_native_object(uasset_package* package, uint32_t export_index,
                                          uasset_native_object** out_object, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return decode_native_object_checked(package, export_index, nullptr, nullptr, out_object,
                                                error);
        },
        GSection, "Unexpected native object decode failure");
}

uasset_status uasset_package_decode_native_object_with_registry(const uasset_package* package,
                                                        uint32_t export_index,
                                                        const uasset_schema_registry* registry,
                                                        uasset_native_object** out_object,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return decode_native_object_checked(package, export_index, registry, nullptr,
                                                out_object, error);
        },
        GSection, "Unexpected native object decode failure");
}

uasset_status
uasset_package_decode_native_object_with_options(const uasset_package* package, uint32_t export_index,
                                             const uasset_schema_registry* registry,
                                             const uasset_native_object_decode_options* options,
                                             uasset_native_object** out_object, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return decode_native_object_checked(package, export_index, registry, options,
                                                out_object, error);
        },
        GSection, "Unexpected native object decode failure");
}

uasset_status uasset_native_object_get_info(const uasset_native_object* object, uasset_native_object_info* out_info,
                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_object(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Info output is required",
                                    GSection);
            }
            *out_info = object->snapshot.info;
            out_info->struct_size = sizeof(*out_info);
            return UASSET_OK;
        },
        GSection, "Unexpected native object info read failure");
}

uint32_t uasset_native_object_schema_node_count(const uasset_native_object* object) {
    if (object == nullptr || object->snapshot.schema.nodes.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<uint32_t>(object->snapshot.schema.nodes.size());
}

uasset_status uasset_native_object_get_schema_node(const uasset_native_object* object, uint32_t node_index,
                                           uasset_schema_node_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_object(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr || node_index >= object->snapshot.schema.nodes.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid schema node index or output", GSection);
            }
            const SchemaNodeRecord& node = object->snapshot.schema.nodes[node_index];
            *out = node.info;
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected native schema node read failure");
}

uasset_status uasset_native_object_get_schema_metadata_value(const uasset_native_object* object,
                                                     uint32_t node_index, uasset_string* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_object(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "String output is required",
                                    GSection);
            }
            if (node_index >= object->snapshot.schema.nodes.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Schema node index is out of range", GSection);
            }
            const SchemaNodeRecord& node = object->snapshot.schema.nodes[node_index];
            if (node.info.kind != static_cast<std::uint32_t>(UASSET_SCHEMA_METADATA)) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Schema node does not carry a metadata value", GSection);
            }
            return make_uasset_string(node.metadata_value, out, error);
        },
        GSection, "Unexpected schema metadata read failure");
}

uasset_status uasset_native_object_get_child(const uasset_native_object* object, uint32_t index,
                                     int32_t* out_package_index, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_object(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_package_index == nullptr || index >= object->snapshot.children.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid child index or output", GSection);
            }
            *out_package_index = object->snapshot.children[index];
            return UASSET_OK;
        },
        GSection, "Unexpected native object child read failure");
}

uint32_t uasset_native_object_schema_node_extra_count(const uasset_native_object* object,
                                                  uint32_t node_index) {
    if (object == nullptr || node_index >= object->snapshot.schema.nodes.size()) {
        return 0U;
    }
    const std::size_t count = object->snapshot.schema.nodes[node_index].external_extras.size();
    return count > UINT32_MAX ? 0U : static_cast<uint32_t>(count);
}

uasset_status uasset_native_object_get_schema_node_extra(const uasset_native_object* object,
                                                 uint32_t node_index, uint32_t extra_index,
                                                 uasset_schema_extra_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_object(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr || node_index >= object->snapshot.schema.nodes.size() ||
                extra_index >= object->snapshot.schema.nodes[node_index].external_extras.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid native schema extra index or output", GSection);
            }
            *out = object->snapshot.schema.nodes[node_index].external_extras[extra_index];
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected native schema extra read failure");
}

uasset_status uasset_native_object_get_bytecode(const uasset_native_object* object, const uint8_t** out_data,
                                        size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_object(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Bytecode output pointers are required", GSection);
            }
            const std::vector<std::uint8_t>& bytes = object->snapshot.bytecode;
            *out_data = bytes.empty() ? nullptr : bytes.data();
            *out_size = bytes.size();
            return UASSET_OK;
        },
        GSection, "Unexpected native bytecode read failure");
}

uasset_status uasset_native_object_get_trailing_bytes(const uasset_native_object* object,
                                              const uint8_t** out_data, size_t* out_size,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_object(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Trailing-byte output pointers are required", GSection);
            }
            const std::vector<std::uint8_t>& bytes = object->snapshot.trailing_bytes;
            *out_data = bytes.empty() ? nullptr : bytes.data();
            *out_size = bytes.size();
            return UASSET_OK;
        },
        GSection, "Unexpected native trailing bytes read failure");
}

uasset_status uasset_native_object_get_func_map_entry(const uasset_native_object* object, uint32_t index,
                                              uasset_native_object_func_map_entry* out_entry,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_object(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_entry == nullptr || index >= object->snapshot.func_map.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid FuncMap entry index or output", GSection);
            }
            *out_entry = object->snapshot.func_map[index];
            return UASSET_OK;
        },
        GSection, "Unexpected native FuncMap entry read failure");
}

uasset_status uasset_native_object_get_interface_entry(const uasset_native_object* object, uint32_t index,
                                               uasset_native_object_interface_entry* out_entry,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_object(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_entry == nullptr || index >= object->snapshot.interfaces.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid interface entry index or output", GSection);
            }
            *out_entry = object->snapshot.interfaces[index];
            return UASSET_OK;
        },
        GSection, "Unexpected native interface entry read failure");
}

uasset_status uasset_native_object_get_script_stream(const uasset_native_object* object,
                                             const uint8_t** out_data, size_t* out_size,
                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_object(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Script stream output pointers are required", GSection);
            }
            const std::vector<std::uint8_t>& bytes = object->snapshot.script_stream;
            *out_data = bytes.empty() ? nullptr : bytes.data();
            *out_size = bytes.size();
            return UASSET_OK;
        },
        GSection, "Unexpected native script stream read failure");
}

uasset_status uasset_package_encode_native_object_payload(const uasset_package* package,
                                                  const uasset_native_object* object,
                                                  const uint8_t* script_stream, size_t script_size,
                                                  uint8_t** out_data, size_t* out_size,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || object == nullptr || out_data == nullptr ||
                out_size == nullptr || (script_stream == nullptr && script_size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, object, script input and outputs are required",
                                    GSection);
            }
            const std::span<const std::uint8_t> script =
                script_stream == nullptr
                    ? std::span<const std::uint8_t>()
                    : std::span<const std::uint8_t>(script_stream, script_size);
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_native_object_payload(
                    package->package, object->snapshot, script,
                    object->snapshot.info.has_duplicate_fields != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            uint8_t* output =
                static_cast<uint8_t*>(std::malloc(encoded->empty() ? 1U : encoded->size()));
            if (output == nullptr) {
                return tagged_error(error, UASSET_ERROR_INTERNAL,
                                    "Failed to allocate native object payload", GSection);
            }
            if (!encoded->empty()) {
                std::memcpy(output, encoded->data(), encoded->size());
            }
            *out_data = output;
            *out_size = encoded->size();
            return UASSET_OK;
        },
        GSection, "Unexpected native object payload encode failure");
}

void uasset_native_object_release(uasset_native_object* object) {
    delete object;
}
