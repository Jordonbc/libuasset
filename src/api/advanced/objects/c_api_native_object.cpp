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
struct lu_native_object {
    libuasset::NativeObjectSnapshot snapshot;
};

namespace {

using libuasset::Error;
using libuasset::NativeObjectSnapshot;
using libuasset::SchemaNodeRecord;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "native-object";

/** Validates a snapshot pointer and returns its record. */
lu_status require_object(const lu_native_object* object, lu_error* error) {
    if (object == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Native object is required",
                            GSection);
    }
    return LU_OK;
}

/** Validates and converts the public decode options. */
lu_status parse_decode_options(const lu_native_object_decode_options* options,
                               bool& out_duplicate_archive, lu_error* error) {
    out_duplicate_archive = false;
    if (options == nullptr) {
        return LU_OK;
    }
    const std::uint32_t minimum_size =
        static_cast<std::uint32_t>(sizeof(lu_native_object_decode_options));
    if (options->struct_size != 0U && options->struct_size < minimum_size) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "lu_native_object_decode_options struct_size is too small", GSection);
    }
    if (options->duplicate_archive > 1U || options->reserved[0] != 0U ||
        options->reserved[1] != 0U || options->reserved[2] != 0U) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "lu_native_object_decode_options fields are invalid", GSection);
    }
    out_duplicate_archive = options->duplicate_archive != 0U;
    return LU_OK;
}

/** Decodes a native object after caller and option validation. */
lu_status decode_native_object_checked(const lu_package* package, uint32_t export_index,
                                       const lu_schema_registry* registry,
                                       const lu_native_object_decode_options* options,
                                       lu_native_object** out_object, lu_error* error) {
    if (package == nullptr || out_object == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required",
                            GSection);
    }
    bool duplicate_archive = false;
    const lu_status option_status = parse_decode_options(options, duplicate_archive, error);
    if (option_status != LU_OK) {
        return option_status;
    }
    ValueResult<NativeObjectSnapshot> decoded = libuasset::decode_native_object(
        package->package, export_index, registry != nullptr ? &registry->registry : nullptr,
        duplicate_archive);
    if (!decoded) {
        return set_error(error, decoded.error());
    }
    std::unique_ptr<lu_native_object> result = std::make_unique<lu_native_object>();
    result->snapshot = std::move(*decoded);
    *out_object = result.release();
    return LU_OK;
}

} // namespace

lu_status lu_package_decode_native_object(lu_package* package, uint32_t export_index,
                                          lu_native_object** out_object, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            return decode_native_object_checked(package, export_index, nullptr, nullptr, out_object,
                                                error);
        },
        GSection, "Unexpected native object decode failure");
}

lu_status lu_package_decode_native_object_with_registry(const lu_package* package,
                                                        uint32_t export_index,
                                                        const lu_schema_registry* registry,
                                                        lu_native_object** out_object,
                                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            return decode_native_object_checked(package, export_index, registry, nullptr,
                                                out_object, error);
        },
        GSection, "Unexpected native object decode failure");
}

lu_status
lu_package_decode_native_object_with_options(const lu_package* package, uint32_t export_index,
                                             const lu_schema_registry* registry,
                                             const lu_native_object_decode_options* options,
                                             lu_native_object** out_object, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            return decode_native_object_checked(package, export_index, registry, options,
                                                out_object, error);
        },
        GSection, "Unexpected native object decode failure");
}

lu_status lu_native_object_get_info(const lu_native_object* object, lu_native_object_info* out_info,
                                    lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_object(object, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_info == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Info output is required",
                                    GSection);
            }
            *out_info = object->snapshot.info;
            out_info->struct_size = sizeof(*out_info);
            return LU_OK;
        },
        GSection, "Unexpected native object info read failure");
}

uint32_t lu_native_object_schema_node_count(const lu_native_object* object) {
    if (object == nullptr || object->snapshot.schema.nodes.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<uint32_t>(object->snapshot.schema.nodes.size());
}

lu_status lu_native_object_get_schema_node(const lu_native_object* object, uint32_t node_index,
                                           lu_schema_node_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_object(object, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr || node_index >= object->snapshot.schema.nodes.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid schema node index or output", GSection);
            }
            const SchemaNodeRecord& node = object->snapshot.schema.nodes[node_index];
            *out = node.info;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected native schema node read failure");
}

lu_status lu_native_object_get_schema_metadata_value(const lu_native_object* object,
                                                     uint32_t node_index, lu_string* out,
                                                     lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_object(object, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "String output is required",
                                    GSection);
            }
            if (node_index >= object->snapshot.schema.nodes.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Schema node index is out of range", GSection);
            }
            const SchemaNodeRecord& node = object->snapshot.schema.nodes[node_index];
            if (node.info.kind != static_cast<std::uint32_t>(LU_SCHEMA_METADATA)) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Schema node does not carry a metadata value", GSection);
            }
            return make_lu_string(node.metadata_value, out, error);
        },
        GSection, "Unexpected schema metadata read failure");
}

lu_status lu_native_object_get_child(const lu_native_object* object, uint32_t index,
                                     int32_t* out_package_index, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_object(object, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_package_index == nullptr || index >= object->snapshot.children.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid child index or output", GSection);
            }
            *out_package_index = object->snapshot.children[index];
            return LU_OK;
        },
        GSection, "Unexpected native object child read failure");
}

uint32_t lu_native_object_schema_node_extra_count(const lu_native_object* object,
                                                  uint32_t node_index) {
    if (object == nullptr || node_index >= object->snapshot.schema.nodes.size()) {
        return 0U;
    }
    const std::size_t count = object->snapshot.schema.nodes[node_index].external_extras.size();
    return count > UINT32_MAX ? 0U : static_cast<uint32_t>(count);
}

lu_status lu_native_object_get_schema_node_extra(const lu_native_object* object,
                                                 uint32_t node_index, uint32_t extra_index,
                                                 lu_schema_extra_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_object(object, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr || node_index >= object->snapshot.schema.nodes.size() ||
                extra_index >= object->snapshot.schema.nodes[node_index].external_extras.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid native schema extra index or output", GSection);
            }
            *out = object->snapshot.schema.nodes[node_index].external_extras[extra_index];
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected native schema extra read failure");
}

lu_status lu_native_object_get_bytecode(const lu_native_object* object, const uint8_t** out_data,
                                        size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_object(object, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Bytecode output pointers are required", GSection);
            }
            const std::vector<std::uint8_t>& bytes = object->snapshot.bytecode;
            *out_data = bytes.empty() ? nullptr : bytes.data();
            *out_size = bytes.size();
            return LU_OK;
        },
        GSection, "Unexpected native bytecode read failure");
}

lu_status lu_native_object_get_trailing_bytes(const lu_native_object* object,
                                              const uint8_t** out_data, size_t* out_size,
                                              lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_object(object, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Trailing-byte output pointers are required", GSection);
            }
            const std::vector<std::uint8_t>& bytes = object->snapshot.trailing_bytes;
            *out_data = bytes.empty() ? nullptr : bytes.data();
            *out_size = bytes.size();
            return LU_OK;
        },
        GSection, "Unexpected native trailing bytes read failure");
}

lu_status lu_native_object_get_func_map_entry(const lu_native_object* object, uint32_t index,
                                              lu_native_object_func_map_entry* out_entry,
                                              lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_object(object, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_entry == nullptr || index >= object->snapshot.func_map.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid FuncMap entry index or output", GSection);
            }
            *out_entry = object->snapshot.func_map[index];
            return LU_OK;
        },
        GSection, "Unexpected native FuncMap entry read failure");
}

lu_status lu_native_object_get_interface_entry(const lu_native_object* object, uint32_t index,
                                               lu_native_object_interface_entry* out_entry,
                                               lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_object(object, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_entry == nullptr || index >= object->snapshot.interfaces.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid interface entry index or output", GSection);
            }
            *out_entry = object->snapshot.interfaces[index];
            return LU_OK;
        },
        GSection, "Unexpected native interface entry read failure");
}

lu_status lu_native_object_get_script_stream(const lu_native_object* object,
                                             const uint8_t** out_data, size_t* out_size,
                                             lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_object(object, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Script stream output pointers are required", GSection);
            }
            const std::vector<std::uint8_t>& bytes = object->snapshot.script_stream;
            *out_data = bytes.empty() ? nullptr : bytes.data();
            *out_size = bytes.size();
            return LU_OK;
        },
        GSection, "Unexpected native script stream read failure");
}

lu_status lu_package_encode_native_object_payload(const lu_package* package,
                                                  const lu_native_object* object,
                                                  const uint8_t* script_stream, size_t script_size,
                                                  uint8_t** out_data, size_t* out_size,
                                                  lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || object == nullptr || out_data == nullptr ||
                out_size == nullptr || (script_stream == nullptr && script_size != 0U)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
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
                return tagged_error(error, LU_ERROR_INTERNAL,
                                    "Failed to allocate native object payload", GSection);
            }
            if (!encoded->empty()) {
                std::memcpy(output, encoded->data(), encoded->size());
            }
            *out_data = output;
            *out_size = encoded->size();
            return LU_OK;
        },
        GSection, "Unexpected native object payload encode failure");
}

void lu_native_object_release(lu_native_object* object) {
    delete object;
}
