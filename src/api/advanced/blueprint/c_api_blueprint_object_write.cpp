// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_object_write.h>
#include <libuasset/advanced/blueprint/kismet.h>
#include <libuasset/advanced/objects/object_payload.h>

#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_internal.h"
#include "api/advanced/objects/c_api_native_object_internal.h"
#include "api/advanced/property/c_api_property_adapter_internal.h"
#include "api/advanced/property/c_api_values_internal.h"
#include "api/advanced/schema/c_api_schema_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_wire.h"
#include "format/binary_io.h"
#include "property/property_values.h"
#include "property/property_values_detail.h"
#include "schema/immutable_struct_decode.h"
#include "schema/immutable_struct_export.h"
#include "schema/immutable_struct_schema.h"
#include "schema/schema_node_view.h"

namespace {

using libuasset::BinaryReader;
using libuasset::BinaryWriter;
using libuasset::ErrorCategory;
using libuasset::Package;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::read_public_record;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::immutable_struct::FieldSchema;
using libuasset::immutable_struct::FieldValue;
using libuasset::value_detail::DecodeState;

constexpr const char* GSection = "blueprint-object-write";
constexpr const char* GEncodeSection = "blueprint-sparse-encode";
constexpr const char* GKismetRegenerationBlocker =
    "Blueprint bytecode regeneration from source graphs is performed by the editor Blueprint "
    "compiler and is outside this library; validate existing bytecode with "
    "uasset_kismet_validate_bytecode and re-encode preserved bytes with "
    "uasset_kismet_encode_script";
constexpr const char* GSparseBlocker =
    "BlueprintGeneratedClass sparse class data requires a resolved sparse struct schema; use "
    "the schema-driven sparse class data APIs instead of the layout-free boundary entry point";

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return libuasset::c_api_detail::tagged_error(error, code, message, GSection);
}

bool validate_export_index(const uasset_package* package, std::uint32_t export_index) {
    return package != nullptr && export_index < package->package.export_count();
}

/** Builds immutable field schemas from a schema list root node. */
Status build_fields(const Package& package, const uasset_schema_list* schema,
                    std::uint32_t struct_node_index, std::vector<FieldSchema>& out) {
    if (schema == nullptr) {
        return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                     "Schema list is required", GSection));
    }
    const libuasset::schema_detail::SchemaNodeView view{schema->nodes};
    return libuasset::immutable_struct::build_fields_from_schema(package, view, struct_node_index,
                                                                 out);
}

/** Builds immutable field schemas from a decoded native UScriptStruct schema. */
Status build_native_fields(const Package& package, const uasset_native_object* schema_object,
                           std::vector<FieldSchema>& out) {
    if (schema_object == nullptr ||
        schema_object->snapshot.info.kind != libuasset::NativeObjectKind::struct_type) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::unsupported_operation,
                                  "Native schema object is not a decoded UScriptStruct", GSection));
    }
    const libuasset::schema_detail::SchemaNodeView view{schema_object->snapshot.schema.nodes};
    return libuasset::immutable_struct::build_fields_from_schema(package, view, 0U, out);
}

/** Converts caller field value records for immutable encoding. */
Status parse_sparse_values(const uasset_struct_field_value* values, std::uint32_t value_count,
                           const std::vector<FieldSchema>& fields, std::vector<FieldValue>& out) {
    if (value_count != 0U && values == nullptr) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::invalid_argument, "Sparse field values are NULL", GEncodeSection));
    }
    const Status count = libuasset::immutable_struct::validate_immutable_field_value_count(
        fields, static_cast<std::size_t>(value_count));
    if (!count) {
        return std::unexpected(count.error());
    }
    out.clear();
    out.reserve(value_count);
    const std::byte* base = reinterpret_cast<const std::byte*>(values);
    std::size_t stride = 0U;
    for (std::uint32_t index = 0U; index < value_count; ++index) {
        uasset_struct_field_value value{};
        const Status read =
            read_public_record(base, index, stride, "uasset_struct_field_value", value);
        if (!read) {
            return read;
        }
        if (value.reserved != 0U) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::invalid_argument, "uasset_struct_field_value.reserved must be zero",
                GEncodeSection));
        }
        if (value.data == nullptr && value.size != 0U) {
            return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                         "Sparse field value data is NULL",
                                                         GEncodeSection));
        }
        out.push_back(FieldValue{std::span<const std::uint8_t>(value.data, value.size)});
    }
    return {};
}

/** Encodes direct sparse values and commits to public outputs on success. */
uasset_status encode_sparse_values(const Package& package, const std::vector<FieldSchema>& fields,
                                   const uasset_struct_field_value* values,
                                   std::uint32_t value_count, uint8_t** out_data, size_t* out_size,
                                   uasset_error* error) {
    std::vector<FieldValue> field_values;
    const Status converted = parse_sparse_values(values, value_count, fields, field_values);
    if (!converted) {
        return set_error(error, converted.error());
    }
    std::vector<std::uint8_t> encoded;
    const Status result = libuasset::immutable_struct::encode_immutable_fields(
        package, fields, field_values, encoded);
    if (!result) {
        return set_error(error, result.error());
    }
    std::uint8_t* buffer =
        static_cast<std::uint8_t*>(std::malloc(encoded.empty() ? 1U : encoded.size()));
    if (buffer == nullptr) {
        return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate sparse class data bytes");
    }
    if (!encoded.empty()) {
        std::memcpy(buffer, encoded.data(), encoded.size());
    }
    *out_data = buffer;
    *out_size = encoded.size();
    return UASSET_OK;
}

/** Decodes untagged sparse class data bytes using resolved immutable fields. */
uasset_status decode_sparse_values(const Package& package, const uint8_t* data, size_t size,
                                   const std::vector<FieldSchema>& fields,
                                   uasset_property_value** out_value, uasset_error* error) {
    const std::span<const std::uint8_t> bytes(data, size);
    DecodeState state(package, package.limits);
    state.byte_swapped = package.byte_swapped;
    state.doc.byte_swapped = package.byte_swapped;
    state.doc.value_bytes.assign(bytes.begin(), bytes.end());
    const ValueResult<std::uint32_t> root_index =
        state.create_node(libuasset::GValueNoIndex, libuasset::GValueKindStruct,
                          libuasset::GValueRoleRoot, libuasset::GValueFlagBinaryOrNative);
    if (!root_index) {
        return set_error(error, root_index.error());
    }
    const std::uint32_t root = *root_index;
    BinaryReader reader(bytes, package.byte_swapped);
    const Status decoded = libuasset::immutable_struct::decode_immutable_fields(
        state, reader, 0U, fields, root, libuasset::GValueRoleField, 1U);
    if (!decoded) {
        return set_error(error, decoded.error());
    }
    if (!reader.at_end()) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Sparse class data schema did not consume its exact bytes", GSection);
    }
    state.finish_value(root, 0U, bytes.size());
    libuasset::value_detail::validate_decoded_value(state, root);
    state.doc.diagnostics = state.diagnostics.items();
    std::unique_ptr<uasset_property_value> result = std::make_unique<uasset_property_value>();
    result->document = std::move(state.doc);
    *out_value = result.release();
    return UASSET_OK;
}

/** Reads the recognized sparse class data boundary bytes from an object snapshot. */
uasset_status sparse_object_bytes(const uasset_blueprint_object* object, const uint8_t** data,
                                  size_t* size, uasset_error* error) {
    if (object == nullptr || data == nullptr || size == nullptr) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and outputs are required");
    }
    *data = nullptr;
    *size = 0U;
    if (!object->data.has_sparse_class_data) {
        if (object->data.sparse_class_data_struct_unavailable) {
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Resolved SparseClassDataStruct is missing or mismatched; sparse class "
                        "data is unavailable/opaque");
        }
        if (object->data.sparse_class_data_skipped) {
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Sparse class data was skipped on load (seek to export end); no bytes "
                        "available to decode");
        }
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Object exposes no recognized BGC CDO sparse class data block");
    }
    return uasset_blueprint_object_get_sparse_class_data_bytes(object, data, size, error);
}

/** Parses the public object context for the sparse tail encoder. */
uasset_status parse_tail_context(const uasset_blueprint_object_context* source,
                                 libuasset::blueprint_objects::ObjectGateContext& out,
                                 uasset_error* error) {
    out = {};
    if (source == nullptr) {
        return UASSET_OK;
    }
    if (source->struct_size != 0U &&
        source->struct_size < static_cast<std::uint32_t>(sizeof(uasset_blueprint_object_context))) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "uasset_blueprint_object_context struct_size is too small");
    }
    if (source->sparse_class_data_serializable > 1U || source->sparse_class_data_cooked > 1U ||
        source->sparse_class_data_overrides_archetype > 1U ||
        source->sparse_class_data_skipped > 1U ||
        source->sparse_class_data_struct_unavailable > 1U || source->reserved[0] != 0U ||
        source->reserved[1] != 0U || source->reserved[2] != 0U) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "uasset_blueprint_object_context flags must be 0 or 1 with zero reserved");
    }
    out.sparse_class_data_serializable = source->sparse_class_data_serializable != 0U;
    out.sparse_class_data_cooked = source->sparse_class_data_cooked != 0U;
    out.sparse_class_data_overrides_archetype = source->sparse_class_data_overrides_archetype != 0U;
    out.sparse_class_data_skipped = source->sparse_class_data_skipped != 0U;
    out.sparse_class_data_struct_unavailable = source->sparse_class_data_struct_unavailable != 0U;
    return UASSET_OK;
}

} // namespace

uasset_status uasset_blueprint_encode_native_object_payload(
    const uasset_package* package, const uasset_native_object* native_object,
    const uasset_property_stream_desc* reflected_stream,
    const uasset_reflected_property_rule* rules, std::size_t rule_count, std::uint8_t** out_data,
    std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || native_object == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, native object snapshot and outputs are required");
            }
            if ((reflected_stream == nullptr && (rules != nullptr || rule_count != 0U)) ||
                (reflected_stream != nullptr && reflected_stream->class_stream == 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Reflected property rules require a class_stream descriptor");
            }
            std::uint8_t* script = nullptr;
            std::size_t script_size = 0U;
            if (reflected_stream != nullptr) {
                const uasset_status encoded = uasset_package_encode_reflected_property_stream(
                    package, reflected_stream, rules, rule_count, &script, &script_size, error);
                if (encoded != UASSET_OK) {
                    return encoded;
                }
            }
            const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> script_owner(
                script, uasset_buffer_release);
            std::uint8_t* payload = nullptr;
            std::size_t payload_size = 0U;
            const uasset_status status = uasset_package_encode_native_object_payload(
                package, native_object, script, script_size, &payload, &payload_size, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_data = payload;
            *out_size = payload_size;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint native object payload encode failure");
}

uasset_status uasset_blueprint_decode_kismet_opcodes(const std::uint8_t* bytecode,
                                                     std::size_t bytecode_size,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (bytecode == nullptr && bytecode_size != 0U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing bytecode bytes");
            }
            uasset_kismet_script* script = nullptr;
            const uasset_status decoded =
                uasset_kismet_decode_script(bytecode, bytecode_size, nullptr, &script, error);
            if (decoded != UASSET_OK) {
                return decoded;
            }
            uasset_kismet_script_release(script);
            return UASSET_OK;
        },
        GSection, "Unexpected Kismet opcode decode failure");
}

uasset_status uasset_blueprint_regenerate_kismet_bytecode(const uasset_package* package,
                                                          std::uint32_t export_index,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "A package is required to regenerate bytecode");
            }
            if (!validate_export_index(package, export_index)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Export index is outside the package export table");
            }
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION, GKismetRegenerationBlocker);
        },
        GSection, "Unexpected Kismet bytecode regeneration failure");
}

uasset_status uasset_blueprint_decode_bgc_sparse_class_data(const uasset_package* package,
                                                            std::uint32_t export_index,
                                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "A package is required for sparse class data decoding");
            }
            if (!validate_export_index(package, export_index)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Export index is outside the package export table");
            }
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION, GSparseBlocker);
        },
        GSection, "Unexpected BGC sparse class data decode failure");
}

uasset_status uasset_blueprint_encode_bgc_sparse_class_data(const uasset_package* package,
                                                            std::uint32_t export_index,
                                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "A package is required for sparse class data encoding");
            }
            if (!validate_export_index(package, export_index)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Export index is outside the package export table");
            }
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION, GSparseBlocker);
        },
        GSection, "Unexpected BGC sparse class data encode failure");
}

uasset_status uasset_blueprint_decode_sparse_class_data_from_schema(
    const uasset_package* package, const uasset_blueprint_object* object,
    const uasset_schema_list* schema, std::uint32_t struct_node_index,
    uasset_property_value** out_value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || object == nullptr || schema == nullptr ||
                out_value == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, object, schema and output are required");
            }
            const uint8_t* data = nullptr;
            size_t size = 0U;
            const uasset_status range_status = sparse_object_bytes(object, &data, &size, error);
            if (range_status != UASSET_OK) {
                return range_status;
            }
            std::vector<FieldSchema> fields;
            const Status built = build_fields(package->package, schema, struct_node_index, fields);
            if (!built) {
                return set_error(error, built.error());
            }
            return decode_sparse_values(package->package, data, size, fields, out_value, error);
        },
        GSection, "Unexpected BGC sparse class data schema decode failure");
}

uasset_status uasset_blueprint_decode_sparse_class_data_from_native_schema(
    const uasset_package* package, const uasset_blueprint_object* object,
    const uasset_native_object* schema_object, uasset_property_value** out_value,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || object == nullptr || schema_object == nullptr ||
                out_value == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, object, native schema and output are required");
            }
            const uint8_t* data = nullptr;
            size_t size = 0U;
            const uasset_status range_status = sparse_object_bytes(object, &data, &size, error);
            if (range_status != UASSET_OK) {
                return range_status;
            }
            std::vector<FieldSchema> fields;
            const Status built = build_native_fields(package->package, schema_object, fields);
            if (!built) {
                return set_error(error, built.error());
            }
            return decode_sparse_values(package->package, data, size, fields, out_value, error);
        },
        GSection, "Unexpected BGC sparse class data native-schema decode failure");
}

uasset_status uasset_blueprint_encode_sparse_class_data_from_schema(
    const uasset_package* package, const uasset_schema_list* schema,
    std::uint32_t struct_node_index, const uasset_struct_field_value* values,
    std::uint32_t value_count, uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || schema == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, schema and output pointers are required");
            }
            std::vector<FieldSchema> fields;
            const Status built = build_fields(package->package, schema, struct_node_index, fields);
            if (!built) {
                return set_error(error, built.error());
            }
            return encode_sparse_values(package->package, fields, values, value_count, out_data,
                                        out_size, error);
        },
        GSection, "Unexpected BGC sparse class data schema encode failure");
}

uasset_status uasset_blueprint_encode_sparse_class_data_from_native_schema(
    const uasset_package* package, const uasset_native_object* schema_object,
    const uasset_struct_field_value* values, std::uint32_t value_count, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || schema_object == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, native schema and output pointers are required");
            }
            std::vector<FieldSchema> fields;
            const Status built = build_native_fields(package->package, schema_object, fields);
            if (!built) {
                return set_error(error, built.error());
            }
            return encode_sparse_values(package->package, fields, values, value_count, out_data,
                                        out_size, error);
        },
        GSection, "Unexpected BGC sparse class data native-schema encode failure");
}

uasset_status uasset_blueprint_encode_sparse_class_data_tail(
    const uasset_package* package, const uasset_blueprint_format* format,
    const uasset_blueprint_object_context* context, const uasset_schema_list* schema,
    std::uint32_t struct_node_index, const uasset_struct_field_value* values,
    std::uint32_t value_count, uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || context == nullptr ||
                out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, context and outputs are required");
            }
            const ValueResult<libuasset::BlueprintFormat> parsed_format =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            libuasset::blueprint_objects::ObjectGateContext gate;
            const uasset_status context_status = parse_tail_context(context, gate, error);
            if (context_status != UASSET_OK) {
                return context_status;
            }
            if (gate.sparse_class_data_struct_unavailable) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Resolved SparseClassDataStruct is unavailable; cannot encode sparse "
                            "class data");
            }
            const bool gate33 = parsed_format->ue5_main_stream_version >= 33;
            const bool block_condition =
                gate.sparse_class_data_serializable || gate.sparse_class_data_cooked;

            std::vector<std::uint8_t> output;
            BinaryWriter writer(parsed_format->swapped);
            if (gate33) {
                if (!gate.sparse_class_data_overrides_archetype) {
                    /* No archetype override: write null struct reference and skip. */
                    writer.write_i32(0);
                    *out_data = static_cast<std::uint8_t*>(std::malloc(4U));
                    if (*out_data == nullptr) {
                        return fail(error, UASSET_ERROR_INTERNAL,
                                    "Failed to allocate sparse tail bytes");
                    }
                    std::memcpy(*out_data, writer.bytes().data(), 4U);
                    *out_size = 4U;
                    return UASSET_OK;
                }
            }
            /* Override path at >= 33 or direct pre-33 path. */
            std::vector<std::uint8_t> sparse_bytes;
            const bool write_data = block_condition && !gate.sparse_class_data_skipped;
            if (write_data) {
                if (schema == nullptr) {
                    return fail(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                                "Sparse class data schema is required to encode the data block");
                }
                std::vector<FieldSchema> fields;
                const Status built =
                    build_fields(package->package, schema, struct_node_index, fields);
                if (!built) {
                    return set_error(error, built.error());
                }
                std::vector<FieldValue> field_values;
                const Status converted =
                    parse_sparse_values(values, value_count, fields, field_values);
                if (!converted) {
                    return set_error(error, converted.error());
                }
                const Status encoded = libuasset::immutable_struct::encode_immutable_fields(
                    package->package, fields, field_values, sparse_bytes);
                if (!encoded) {
                    return set_error(error, encoded.error());
                }
            }
            if (gate33) {
                const std::int32_t struct_ref = context->sparse_class_data_struct_ref;
                const Status valid_ref = libuasset::blueprint_wire::validate_package_ref(
                    package->package, struct_ref, "SparseClassDataStruct", 0U);
                if (!valid_ref || struct_ref == 0) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "SparseClassDataStruct reference must be a valid non-null package "
                                "reference when overriding archetype data");
                }
                writer.write_i32(struct_ref);
            }
            if (!sparse_bytes.empty()) {
                writer.write_bytes(sparse_bytes);
            }
            const std::vector<std::uint8_t>& bytes = writer.bytes();
            std::uint8_t* buffer =
                static_cast<std::uint8_t*>(std::malloc(bytes.empty() ? 1U : bytes.size()));
            if (buffer == nullptr) {
                return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate sparse tail bytes");
            }
            if (!bytes.empty()) {
                std::memcpy(buffer, bytes.data(), bytes.size());
            }
            *out_data = buffer;
            *out_size = bytes.size();
            return UASSET_OK;
        },
        GSection, "Unexpected BGC sparse class data tail encode failure");
}
