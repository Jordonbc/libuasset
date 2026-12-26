#include <libuasset/advanced/property/container_semantics.h>
#include <libuasset/advanced/property/tagged_edit.h>

#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "api/advanced/property/c_api_container_write_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "property/container_value_encode.h"

namespace {

using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::Package;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::tagged_error;
using libuasset::c_api_detail::translate_container_nodes;
using libuasset::c_api_detail::translate_container_schema;
using libuasset::c_api_detail::translate_struct_codec;
using libuasset::container_detail::ContainerNodeValue;
using libuasset::container_detail::ContainerSchemaStep;
using libuasset::container_detail::Context;
using libuasset::container_detail::decode_value;
using libuasset::container_detail::encode_value;
using libuasset::container_detail::make_context;
using libuasset::container_detail::TypeSpec;
using libuasset::container_detail::Value;

constexpr const char* GSection = "container-semantics";

uasset_status report(uasset_error* error, uasset_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection);
}

uasset_status report_error(uasset_error* error, const Error& source) {
    return libuasset::c_api_detail::set_error(error, source);
}

/** Copies encoded bytes to a caller-released buffer only after success. */
uasset_status publish_output(std::span<const std::uint8_t> bytes, std::uint8_t** out_data,
                             std::size_t* out_size, uasset_error* error) {
    std::uint8_t* buffer = static_cast<std::uint8_t*>(std::malloc(bytes.size()));
    if (buffer == nullptr) {
        return report(error, UASSET_ERROR_INTERNAL, "Container output allocation failed");
    }
    std::memcpy(buffer, bytes.data(), bytes.size());
    *out_data = buffer;
    *out_size = bytes.size();
    return UASSET_OK;
}

/** Validates shared public pointer/byte-order arguments before work. */
uasset_status validate_encode_arguments(const uasset_typed_container_schema_step* schema,
                                        std::size_t schema_count,
                                        const uasset_typed_container_node* nodes,
                                        std::size_t node_count, std::uint8_t swapped,
                                        std::uint8_t** out_data, std::size_t* out_size,
                                        uasset_error* error) {
    if (schema == nullptr || schema_count == 0U || nodes == nullptr || node_count == 0U ||
        swapped > 1U || out_data == nullptr || out_size == nullptr) {
        return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                      "Missing container schema, nodes or output, or invalid byte order");
    }
    return UASSET_OK;
}

Context make_checked_context(const uasset_package* package, std::uint8_t swapped) {
    const libuasset::Package* source = package != nullptr ? &package->package : nullptr;
    Context context = make_context(source, swapped != 0U);
    context.handle =
        reinterpret_cast<const libuasset::container_detail::PackageCallbackHandle*>(package);
    return context;
}

Status check_bounds(const Context& context, std::size_t schema_count, std::size_t node_count) {
    if (schema_count > context.limits.max_depth + 1U || node_count > context.limits.max_nodes) {
        return std::unexpected(libuasset::container_detail::container_error(
            ErrorCategory::unsupported_operation,
            "Container exceeds the schema depth or value node budget"));
    }
    return {};
}

} // namespace

uasset_status uasset_encode_typed_container_value(
    const uasset_package* context_package, const uasset_typed_container_schema_step* schema,
    std::size_t schema_count, const uasset_typed_container_node* nodes, std::size_t node_count,
    std::uint8_t swapped, std::uint8_t** out_data, std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status arguments = validate_encode_arguments(
                schema, schema_count, nodes, node_count, swapped, out_data, out_size, error);
            if (arguments != UASSET_OK)
                return arguments;
            if (context_package != nullptr &&
                context_package->package.byte_swapped != (swapped != 0U)) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Package byte order does not match the encoded output order");
            }
            const Context context = make_checked_context(context_package, swapped);
            const Status bounds = check_bounds(context, schema_count, node_count);
            if (!bounds)
                return report_error(error, bounds.error());
            const std::vector<ContainerSchemaStep> schema_steps =
                translate_container_schema({schema, schema_count});
            const std::vector<ContainerNodeValue> value_nodes =
                translate_container_nodes({nodes, node_count});
            const ValueResult<TypeSpec> type =
                libuasset::container_detail::compile_public_schema(schema_steps);
            if (!type)
                return report_error(error, type.error());
            Value value;
            const Status built =
                libuasset::container_detail::build_value_from_nodes(*type, value_nodes, value);
            if (!built)
                return report_error(error, built.error());
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_value(*type, value, context);
            if (!encoded)
                return report_error(error, encoded.error());
            return publish_output(*encoded, out_data, out_size, error);
        },
        GSection);
}

uasset_status uasset_transform_typed_container_value(
    const uasset_package* context_package, const uasset_typed_container_schema_step* schema,
    std::size_t schema_count, const std::uint8_t* original, std::size_t original_size,
    std::uint8_t swapped, std::uint32_t operation, std::uint32_t target_node_index,
    std::uint32_t position, std::uint32_t edit_flags, const uasset_typed_container_node* new_nodes,
    std::size_t new_node_count, std::uint8_t** out_data, std::size_t* out_size,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (schema == nullptr || schema_count == 0U || original == nullptr ||
                original_size == 0U || swapped > 1U || out_data == nullptr || out_size == nullptr ||
                (new_node_count > 0U && new_nodes == nullptr)) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing container schema, value, mutation or output");
            }
            if (context_package != nullptr &&
                context_package->package.byte_swapped != (swapped != 0U)) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Package byte order does not match the value order");
            }
            const Context context = make_checked_context(context_package, swapped);
            const Status bounds = check_bounds(context, schema_count, new_node_count);
            if (!bounds)
                return report_error(error, bounds.error());
            const std::vector<ContainerSchemaStep> schema_steps =
                translate_container_schema({schema, schema_count});
            const std::vector<ContainerNodeValue> translated_nodes =
                translate_container_nodes({new_nodes, new_node_count});
            const ValueResult<TypeSpec> type =
                libuasset::container_detail::compile_public_schema(schema_steps);
            if (!type)
                return report_error(error, type.error());
            ValueResult<Value> decoded = decode_value(*type, {original, original_size}, context);
            if (!decoded)
                return report_error(error, decoded.error());
            const Status mutated = libuasset::container_detail::apply_edit_operation(
                *type, *decoded,
                static_cast<libuasset::container_detail::ContainerEditOperation>(operation),
                target_node_index, position,
                static_cast<libuasset::container_detail::ContainerEditFlag>(edit_flags),
                translated_nodes, context);
            if (!mutated)
                return report_error(error, mutated.error());
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_value(*type, *decoded, context);
            if (!encoded)
                return report_error(error, encoded.error());
            return publish_output(*encoded, out_data, out_size, error);
        },
        GSection);
}

uasset_status uasset_package_edit_container_value(
    uasset_package* package, const uasset_tagged_stream_range* range,
    std::uint32_t property_ordinal, const uasset_typed_container_struct_codec* struct_codec,
    std::uint32_t operation, std::uint32_t target_node_index, std::uint32_t position,
    std::uint32_t edit_flags, const uasset_typed_container_node* new_nodes,
    std::size_t new_node_count, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr ||
                (new_nodes == nullptr && new_node_count > 0U)) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Package, tagged range and mutation inputs are required");
            }
            const Package& source = package->package;
            const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(source, *range);
            if (!parsed)
                return report_error(error, parsed.error());
            const std::vector<libuasset::TaggedPropertyTag>& tags = parsed->stream.properties;
            if (property_ordinal >= tags.size() || tags[property_ordinal].terminator) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Container property ordinal is out of range");
            }
            const libuasset::TaggedPropertyTag& tag = tags[property_ordinal];
            if (!tag.modern || tag.type_tree.size() != 1U || !tag.has_value_bytes ||
                tag.skipped_serialize || tag.bool_true || tag.has_unknown_flags ||
                tag.has_binary_or_native_serialize || tag.has_extensions ||
                (tag.has_overridable_information && tag.experimental_overridable_logic) ||
                (tag.has_external_objects && tag.experimental_external_objects)) {
                return report(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                              "Tag does not identify a standard modern container value");
            }
            const std::uint64_t offset64 =
                static_cast<std::uint64_t>(range->offset) + tag.value_offset;
            if (offset64 > parsed->payload.size() ||
                tag.value_size > parsed->payload.size() - offset64) {
                return report(error, UASSET_ERROR_MALFORMED_PROPERTY,
                              "Container tag value exceeds its export payload");
            }
            const std::size_t offset = static_cast<std::size_t>(offset64);
            const std::size_t value_size = static_cast<std::size_t>(tag.value_size);
            libuasset::container_detail::ContainerStructCodec private_codec{};
            if (struct_codec != nullptr) {
                private_codec = translate_struct_codec(*struct_codec);
            }
            const ValueResult<TypeSpec> type = libuasset::container_detail::compile_tag_schema(
                tag.type_tree.front(), struct_codec != nullptr ? &private_codec : nullptr);
            if (!type)
                return report_error(error, type.error());
            const std::uint8_t swapped = source.byte_swapped ? 1U : 0U;
            Context context = make_context(&source, swapped != 0U);
            context.handle =
                reinterpret_cast<const libuasset::container_detail::PackageCallbackHandle*>(
                    package);
            const Status bounds = check_bounds(context, 1U, new_node_count);
            if (!bounds)
                return report_error(error, bounds.error());
            ValueResult<Value> decoded =
                decode_value(*type, parsed->payload.subspan(offset, value_size), context);
            if (!decoded)
                return report_error(error, decoded.error());
            const std::vector<ContainerNodeValue> translated_nodes =
                translate_container_nodes({new_nodes, new_node_count});
            const Status mutated = libuasset::container_detail::apply_edit_operation(
                *type, *decoded,
                static_cast<libuasset::container_detail::ContainerEditOperation>(operation),
                target_node_index, position,
                static_cast<libuasset::container_detail::ContainerEditFlag>(edit_flags),
                translated_nodes, context);
            if (!mutated)
                return report_error(error, mutated.error());
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_value(*type, *decoded, context);
            if (!encoded)
                return report_error(error, encoded.error());

            uasset_tagged_value_edit* edit = nullptr;
            const uasset_status prepared = uasset_package_prepare_tagged_value_edit(
                package, range->export_index, property_ordinal, &edit, error);
            if (prepared != UASSET_OK) {
                return prepared;
            }
            const std::unique_ptr<uasset_tagged_value_edit,
                                  decltype(&uasset_tagged_value_edit_release)>
                owner(edit, uasset_tagged_value_edit_release);
            return uasset_package_apply_tagged_value_edit(package, edit, encoded->data(),
                                                          encoded->size(), error);
        },
        GSection);
}

namespace libuasset::container_detail {

/** Encodes one opaque public FString value through the shared FString codec. */
ValueResult<std::vector<std::uint8_t>> encode_fstring_value(const void* value, bool swapped) {
    if (value == nullptr) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Missing FString value"));
    }
    return c_api_detail::encode_public_fstring_wire(
        *static_cast<const uasset_fstring_value*>(value), swapped);
}

} // namespace libuasset::container_detail
