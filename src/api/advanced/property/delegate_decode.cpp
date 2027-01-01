// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/delegates.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/common/c_api_hook_error.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "package/package_tables.h"
#include "property/delegate_codec.h"

struct uasset_delegate_list_value {
    std::vector<uasset_script_delegate_value> entries;
    ~uasset_delegate_list_value() {
        for (uasset_script_delegate_value& entry : entries)
            uasset_script_delegate_value_release(&entry);
    }
};

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "script-delegate";

uasset_status malformed(uasset_error* error, const char* message) noexcept {
    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY, message, GSection);
}

uasset_status unsupported(uasset_error* error, const char* message) noexcept {
    return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION, message, GSection);
}

bool parse_payload_hook(const uasset_delegate_payload_hook* hook, uasset_error* error) {
    if (hook == nullptr)
        return true;
    if (hook->struct_size != 0U && hook->struct_size < sizeof(uasset_delegate_payload_hook)) {
        tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                     "uasset_delegate_payload_hook.struct_size is too small", GSection);
        return false;
    }
    if (hook->decode == nullptr) {
        tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                     "uasset_delegate_payload_hook.decode callback is required", GSection);
        return false;
    }
    return true;
}

/** Bridges the public payload hook into the private delegate codec. */
class PayloadHookDecoder final : public delegate_detail::DelegatePayloadDecoder {
  public:
    explicit PayloadHookDecoder(const uasset_delegate_payload_hook* hook) : hook_(hook) {}

    Status decode(BinaryReader& reader, std::uint64_t /*record_start*/, std::uint32_t& schema_kind,
                  std::uint64_t& scalar, std::optional<std::string>& text,
                  std::uint64_t& consumed) override {
        const std::size_t available = static_cast<std::size_t>(reader.remaining());
        const std::uint8_t* wire = available == 0U ? nullptr : reader.data() + reader.position();
        uasset_delegate_payload_value payload{};
        payload.struct_size = sizeof(payload);
        size_t used = 0U;
        uasset_error hook_error{};
        const uasset_status hook_status =
            hook_->decode(hook_->user_data, wire, available, &payload, &used, &hook_error);
        if (hook_status != UASSET_OK) {
            uasset_string_release(&payload.text);
            return std::unexpected(
                hook_error_from_status(hook_status, hook_error, GSection, reader.position()));
        }
        if (used > available || (payload.text.length != 0U && payload.text.data == nullptr)) {
            uasset_string_release(&payload.text);
            return std::unexpected(
                make_error(ErrorCategory::malformed_property,
                           "Delegate payload decoder returned an invalid byte extent", GSection));
        }
        schema_kind = payload.schema_kind;
        scalar = payload.scalar;
        if (payload.text.data != nullptr)
            text = std::string(payload.text.data, payload.text.length);
        uasset_string_release(&payload.text);
        consumed = static_cast<std::uint64_t>(used);
        return {};
    }

  private:
    const uasset_delegate_payload_hook* hook_;
};

delegate_detail::DelegateErrorContext error_context() {
    delegate_detail::DelegateErrorContext context;
    context.section = GSection;
    return context;
}

/** Translate one private record into the public ABI value. */
uasset_script_delegate_value to_public_value(const delegate_detail::DecodedDelegateRecord& record) {
    uasset_script_delegate_value result{};
    result.struct_size = sizeof(result);
    result.package_index = record.package_index;
    result.table_index = record.classification.resolved_index >= 0
                             ? static_cast<std::int32_t>(record.classification.resolved_index)
                             : -1;
    switch (record.classification.kind) {
    case PackageIndexKind::null_reference:
        result.reference_kind = UASSET_REFERENCE_NULL;
        break;
    case PackageIndexKind::local_export:
        result.reference_kind = UASSET_REFERENCE_EXPORT;
        break;
    case PackageIndexKind::imported_reference:
        result.reference_kind = UASSET_REFERENCE_IMPORT;
        break;
    default:
        result.reference_kind = UASSET_REFERENCE_INVALID;
        result.table_index = -1;
        break;
    }
    result.function_name = {record.function.index, record.function.number};
    result.is_unbound = record.is_unbound;
    result.has_payload_marker = record.has_payload_marker;
    result.payload_marker = record.payload_marker;
    result.compact_payload_suffix = record.compact_payload_suffix;
    result.has_payload = record.has_payload;
    result.reserved0 = record.zero_length_payload;
    result.is_compactable = record.is_compactable;
    result.has_function_name = record.has_function_name;
    result.payload_schema_kind = record.payload_schema_kind;
    result.payload_scalar = record.payload_scalar;
    result.payload_offset = record.payload_offset;
    result.payload_size = record.payload_size;
    if (record.payload_text.has_value() &&
        make_uasset_string(*record.payload_text, &result.payload_text, nullptr) != UASSET_OK) {
        result.payload_text = {};
    }
    return result;
}

delegate_detail::DelegateEncodeSpec to_encode_spec(const uasset_script_delegate_spec& value) {
    delegate_detail::DelegateEncodeSpec spec;
    spec.package_index = value.package_index;
    spec.function = {value.function_name.index, value.function_name.number};
    spec.has_function_name = value.has_function_name != 0U;
    spec.payload_present = value.payload_present != 0U;
    spec.payload = value.payload_size == 0U
                       ? std::span<const std::uint8_t>{}
                       : std::span<const std::uint8_t>(value.payload, value.payload_size);
    return spec;
}

uasset_status validate_delegate_spec(const uasset_script_delegate_spec& value,
                                     const Package& package, uasset_error* error) {
    if (value.struct_size != 0U && value.struct_size < sizeof(uasset_script_delegate_spec)) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "uasset_script_delegate_spec.struct_size is too small", GSection);
    }
    if (value.has_function_name > 1U || value.payload_present > 1U ||
        (value.payload_size != 0U && value.payload == nullptr) ||
        (value.payload_present == 0U && value.payload_size != 0U) ||
        value.payload_size > GDelegateMaxPayloadBytes) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid delegate function or payload description", GSection);
    }
    const Status valid =
        delegate_detail::validate_delegate_spec(package, to_encode_spec(value), error_context());
    if (!valid)
        return set_error(error, valid.error());
    return UASSET_OK;
}

/** Publish the translated list, rolling back the whole value if allocation fails. */
uasset_status export_multicast_list(std::vector<delegate_detail::DecodedMulticastEntry>&& entries,
                                    uasset_delegate_list_value** out_list, uasset_error* error) {
    std::unique_ptr<uasset_delegate_list_value> list =
        std::make_unique<uasset_delegate_list_value>();
    list->entries.reserve(entries.size());
    for (const delegate_detail::DecodedMulticastEntry& entry : entries) {
        const bool has_text = entry.record.payload_text.has_value();
        list->entries.push_back(to_public_value(entry.record));
        if (has_text && list->entries.back().payload_text.data == nullptr)
            return malformed(error, "Delegate output allocation failed");
    }
    *out_list = list.release();
    return UASSET_OK;
}

/** Copy exact encoded bytes into caller-owned malloc storage. */
uasset_status publish_encoded_bytes(BinaryWriter& writer, uint8_t** out_data, size_t* out_size,
                                    uasset_error* error, const char* section) {
    const std::vector<std::uint8_t> bytes = writer.take_bytes();
    return publish_uasset_bytes(bytes, out_data, out_size, "Delegate output allocation failed",
                                section, error);
}

/** Match one plain delegate tag in either tag generation. */
uasset_status locate_delegate(const Package& package, const uasset_tagged_stream_range& range,
                              std::uint32_t ordinal, bool multicast,
                              std::span<const std::uint8_t>& value_out, uasset_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return set_error(error, parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Delegate property ordinal is out of range", GSection);
    const TaggedPropertyTag& tag = tags[ordinal];
    if (tag.has_unknown_flags || tag.has_binary_or_native_serialize || tag.skipped_serialize ||
        tag.bool_true || !tag.has_value_bytes)
        return unsupported(error, "Delegate tag has unsupported flags or no value bytes");
    if (tag.array_index < 0)
        return malformed(error, "Delegate tag array index is negative");
    if (tag.modern) {
        if (tag.type_tree.size() != 1U)
            return unsupported(error, "Modern delegate tag lacks an exact root type");
        const TypeNameNode& root = tag.type_tree.front();
        if (root.name.number != 0 || !root.children.empty())
            return unsupported(error, "Modern delegate tag has unsupported type parameters");
    }
    bool type_ok = false;
    if (multicast) {
        type_ok = tag.root_type_name == "MulticastInlineDelegateProperty" ||
                  tag.root_type_name == "MulticastSparseDelegateProperty" ||
                  tag.root_type_name == "MulticastDelegateProperty";
    } else {
        type_ok = tag.root_type_name == "DelegateProperty";
    }
    if (!type_ok)
        return unsupported(error, "Tag type does not match the requested delegate property");
    const std::uint64_t absolute = range.offset + tag.value_offset;
    if (absolute > parsed->payload.size() || tag.value_size > parsed->payload.size() - absolute)
        return malformed(error, "Delegate value exceeds the parsed payload");
    value_out = parsed->payload.subspan(static_cast<std::size_t>(absolute),
                                        static_cast<std::size_t>(tag.value_size));
    return UASSET_OK;
}

uasset_status decode_single_value(const Package& source, std::span<const std::uint8_t> value,
                                  const uasset_delegate_payload_hook* payload_hook,
                                  uasset_script_delegate_value* out, size_t* consumed,
                                  uasset_error* error) {
    const VersionView versions(source.summary.versions, source.summary.custom_versions);
    std::unique_ptr<delegate_detail::DelegatePayloadDecoder> decoder;
    if (payload_hook != nullptr)
        decoder = std::make_unique<PayloadHookDecoder>(payload_hook);
    else
        decoder = delegate_detail::make_builtin_payload_decoder(source);
    delegate_detail::DelegateDecodeOptions options;
    options.require_end = true;
    options.error = error_context();
    const ValueResult<delegate_detail::DecodedDelegateExtent> decoded =
        delegate_detail::decode_delegate_single(source, value, versions, decoder.get(), options);
    if (!decoded)
        return set_error(error, decoded.error());
    uasset_script_delegate_value result = to_public_value(decoded->record);
    if (decoded->record.payload_text.has_value() && result.payload_text.data == nullptr)
        return malformed(error, "Delegate output allocation failed");
    *out = result;
    if (consumed != nullptr)
        *consumed = decoded->wire_size;
    return UASSET_OK;
}

uasset_status decode_multicast_value(const Package& source, std::span<const std::uint8_t> value,
                                     const uasset_delegate_payload_hook* payload_hook,
                                     uasset_delegate_list_value** out_list, uasset_error* error) {
    const VersionView versions(source.summary.versions, source.summary.custom_versions);
    std::unique_ptr<delegate_detail::DelegatePayloadDecoder> decoder;
    if (payload_hook != nullptr)
        decoder = std::make_unique<PayloadHookDecoder>(payload_hook);
    else
        decoder = delegate_detail::make_builtin_payload_decoder(source);
    delegate_detail::MulticastDecodeOptions options;
    options.require_end = true;
    options.compact_entries = true;
    options.error = error_context();
    ValueResult<std::vector<delegate_detail::DecodedMulticastEntry>> decoded =
        delegate_detail::decode_multicast_delegate(source, value, versions, decoder.get(), options);
    if (!decoded)
        return set_error(error, decoded.error());
    return export_multicast_list(std::move(*decoded), out_list, error);
}

} // namespace

void uasset_script_delegate_value_release(uasset_script_delegate_value* value) {
    if (value == nullptr)
        return;
    uasset_string_release(&value->payload_text);
    *value = uasset_script_delegate_value{};
}

uasset_status
uasset_package_decode_script_delegate(uasset_package* package, const uint8_t* data, size_t size,
                                      const uasset_delegate_payload_hook* payload_hook,
                                      uasset_script_delegate_value* out, size_t* consumed,
                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out == nullptr || consumed == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input and output are required", GSection);
            if (!parse_payload_hook(payload_hook, error))
                return UASSET_ERROR_INVALID_ARGUMENT;
            return decode_single_value(package->package, std::span<const std::uint8_t>(data, size),
                                       payload_hook, out, consumed, error);
        },
        GSection, "Unexpected delegate decode error");
}

uasset_status uasset_package_get_delegate_property(uasset_package* package,
                                                   const uasset_tagged_stream_range* range,
                                                   uint32_t ordinal,
                                                   const uasset_delegate_payload_hook* payload_hook,
                                                   uasset_script_delegate_value* out,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, range and output are required", GSection);
            if (!parse_payload_hook(payload_hook, error))
                return UASSET_ERROR_INVALID_ARGUMENT;
            std::span<const std::uint8_t> value;
            const uasset_status located =
                locate_delegate(package->package, *range, ordinal, false, value, error);
            if (located != UASSET_OK)
                return located;
            return decode_single_value(package->package, value, payload_hook, out, nullptr, error);
        },
        GSection, "Unexpected delegate property error");
}

uasset_status
uasset_package_decode_multicast_delegate(uasset_package* package, const uint8_t* data, size_t size,
                                         const uasset_delegate_payload_hook* payload_hook,
                                         uasset_delegate_list_value** out_list,
                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out_list == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input and output are required", GSection);
            if (!parse_payload_hook(payload_hook, error))
                return UASSET_ERROR_INVALID_ARGUMENT;
            return decode_multicast_value(package->package,
                                          std::span<const std::uint8_t>(data, size), payload_hook,
                                          out_list, error);
        },
        GSection, "Unexpected multicast delegate error");
}

uasset_status uasset_package_get_multicast_delegate_property(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    const uasset_delegate_payload_hook* payload_hook, uasset_delegate_list_value** out_list,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out_list == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, range and output are required", GSection);
            if (!parse_payload_hook(payload_hook, error))
                return UASSET_ERROR_INVALID_ARGUMENT;
            std::span<const std::uint8_t> value;
            const uasset_status located =
                locate_delegate(package->package, *range, ordinal, true, value, error);
            if (located != UASSET_OK)
                return located;
            return decode_multicast_value(package->package, value, payload_hook, out_list, error);
        },
        GSection, "Unexpected multicast delegate property error");
}

uint32_t uasset_delegate_list_count(const uasset_delegate_list_value* list) {
    return list == nullptr ? 0U : static_cast<uint32_t>(list->entries.size());
}

uasset_status uasset_delegate_list_get(const uasset_delegate_list_value* list, uint32_t index,
                                       const uasset_script_delegate_value** out,
                                       uasset_error* error) {
    if (list == nullptr || out == nullptr || index >= list->entries.size())
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid delegate list index or output", GSection);
    if (error != nullptr)
        uasset_error_clear(error);
    *out = &list->entries[index];
    return UASSET_OK;
}

void uasset_delegate_list_release(uasset_delegate_list_value* list) {
    delete list;
}

uasset_status uasset_package_encode_script_delegate(const uasset_package* package,
                                                    const uasset_script_delegate_spec* value,
                                                    uint8_t** out_data, size_t* out_size,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || value == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, delegate description and outputs are required",
                                    GSection);
            }
            const uasset_status valid = validate_delegate_spec(*value, package->package, error);
            if (valid != UASSET_OK)
                return valid;
            const Package& source = package->package;
            const VersionView versions(source.summary.versions, source.summary.custom_versions);
            BinaryWriter writer(source.byte_swapped);
            const Status encoded = delegate_detail::encode_delegate_record(
                source, to_encode_spec(*value), versions, writer, error_context());
            if (!encoded)
                return set_error(error, encoded.error());
            return publish_encoded_bytes(writer, out_data, out_size, error, GSection);
        },
        GSection, "Unexpected script delegate encode error");
}

uasset_status uasset_package_encode_multicast_delegate(const uasset_package* package,
                                                       const uasset_multicast_delegate_spec* value,
                                                       uint8_t** out_data, size_t* out_size,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || value == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, multicast description and outputs are required",
                                    GSection);
            }
            if (value->struct_size != 0U &&
                value->struct_size < sizeof(uasset_multicast_delegate_spec)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "uasset_multicast_delegate_spec.struct_size is too small",
                                    GSection);
            }
            if ((value->entry_count != 0U && value->entries == nullptr) ||
                static_cast<std::uint64_t>(value->entry_count) >
                    package->package.limits.max_container_elements ||
                value->entry_count > GDelegateMaxMulticastCount) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Multicast invocation list is invalid or exceeds limits",
                                    GSection);
            }
            std::vector<delegate_detail::DelegateEncodeSpec> specs;
            specs.reserve(value->entry_count);
            for (std::uint32_t index = 0U; index < value->entry_count; ++index) {
                const uasset_status valid =
                    validate_delegate_spec(value->entries[index], package->package, error);
                if (valid != UASSET_OK)
                    return valid;
                specs.push_back(to_encode_spec(value->entries[index]));
            }
            const Package& source = package->package;
            const VersionView versions(source.summary.versions, source.summary.custom_versions);
            BinaryWriter writer(source.byte_swapped);
            const Status encoded = delegate_detail::encode_multicast_delegate(
                source, specs, versions, writer, error_context());
            if (!encoded)
                return set_error(error, encoded.error());
            return publish_encoded_bytes(writer, out_data, out_size, error, GSection);
        },
        GSection, "Unexpected multicast delegate encode error");
}

namespace {

uasset_status publish_property_document(DecodedPropertyValue&& document,
                                        uasset_property_value** out_value, uasset_error* error) {
    std::unique_ptr<uasset_property_value> snapshot = std::make_unique<uasset_property_value>();
    snapshot->document = std::move(document);
    *out_value = snapshot.release();
    if (error != nullptr)
        uasset_error_clear(error);
    return UASSET_OK;
}

constexpr std::size_t GPayloadDescriptorDepthLimit = 16U;

ValueResult<delegate_detail::DelegatePayloadEncodeField>
convert_payload_field_desc(const uasset_delegate_payload_field_desc& desc, const uint8_t* wire,
                           size_t wire_size, std::size_t depth, const Package& package,
                           const char* section) {
    if (desc.struct_size != 0U && desc.struct_size < sizeof(uasset_delegate_payload_field_desc)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "uasset_delegate_payload_field_desc.struct_size is too "
                                          "small",
                                          section));
    }
    for (const uint8_t byte : desc.reserved) {
        if (byte != 0U) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "uasset_delegate_payload_field_desc.reserved must "
                                              "be zero",
                                              section));
        }
    }
    if (depth > GPayloadDescriptorDepthLimit) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Delegate payload descriptor nesting exceeds limit",
                                          section));
    }
    if (static_cast<std::uint64_t>(desc.inner_count) > package.limits.max_container_elements ||
        (desc.inner_count != 0U && desc.inner_fields == nullptr)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Delegate payload inner descriptor list is invalid",
                                          section));
    }
    if (wire_size != 0U && wire == nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Delegate payload field value pointer is NULL", section));
    }
    delegate_detail::DelegatePayloadEncodeField field;
    field.field_name = {desc.field_name.index, desc.field_name.number};
    field.property_type_name = {desc.property_type_name.index, desc.property_type_name.number};
    field.extended_type_name = {desc.extended_type_name.index, desc.extended_type_name.number};
    field.value_wire = std::span<const std::uint8_t>(wire, wire_size);
    field.inner_fields.resize(desc.inner_count);
    for (std::uint32_t index = 0U; index < desc.inner_count; ++index) {
        const ValueResult<delegate_detail::DelegatePayloadEncodeField> inner =
            convert_payload_field_desc(desc.inner_fields[index], nullptr, 0U, depth + 1U, package,
                                       section);
        if (!inner)
            return std::unexpected(inner.error());
        field.inner_fields[index] = *inner;
    }
    return field;
}

} // namespace

uasset_status
uasset_package_encode_delegate_payload(const uasset_package* package,
                                       const uasset_delegate_payload_encode_desc* desc,
                                       uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, payload description and outputs are required",
                                    GSection);
            }
            if (desc->struct_size != 0U &&
                desc->struct_size < sizeof(uasset_delegate_payload_encode_desc)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "uasset_delegate_payload_encode_desc.struct_size is too small",
                                    GSection);
            }
            for (const uint8_t byte : desc->reserved) {
                if (byte != 0U) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "uasset_delegate_payload_encode_desc.reserved must be zero",
                                        GSection);
                }
            }
            if (static_cast<std::uint64_t>(desc->field_count) >
                    package->package.limits.max_container_elements ||
                (desc->field_count != 0U && desc->fields == nullptr) ||
                (desc->field_count != 0U && desc->value_wires == nullptr) ||
                (desc->field_count != 0U && desc->value_sizes == nullptr)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Delegate payload field list is invalid", GSection);
            }
            std::vector<delegate_detail::DelegatePayloadEncodeField> fields;
            fields.reserve(desc->field_count);
            for (std::uint32_t index = 0U; index < desc->field_count; ++index) {
                const ValueResult<delegate_detail::DelegatePayloadEncodeField> field =
                    convert_payload_field_desc(desc->fields[index], desc->value_wires[index],
                                               desc->value_sizes[index], 0U, package->package,
                                               GSection);
                if (!field)
                    return set_error(error, field.error());
                fields.push_back(*field);
            }
            const ValueResult<std::vector<std::uint8_t>> encoded =
                delegate_detail::encode_builtin_payload(package->package, fields);
            if (!encoded)
                return set_error(error, encoded.error());
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "Delegate payload output allocation failed", GSection,
                                        error);
        },
        GSection, "Unexpected delegate payload encode error");
}

uasset_status uasset_package_decode_delegate_payload(const uasset_package* package,
                                                     const uint8_t* data, size_t size,
                                                     uasset_property_value** out_value,
                                                     size_t* consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out_value == nullptr ||
                consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input, snapshot and consumed outputs are required",
                                    GSection);
            }
            std::uint64_t used = 0U;
            ValueResult<DecodedPropertyValue> decoded =
                delegate_detail::decode_builtin_payload_document(
                    package->package, std::span<const std::uint8_t>(data, size), used);
            if (!decoded)
                return set_error(error, decoded.error());
            if (used != size) {
                return malformed(error, "Trailing bytes after delegate payload");
            }
            *consumed = static_cast<size_t>(used);
            return publish_property_document(std::move(*decoded), out_value, error);
        },
        GSection, "Unexpected delegate payload decode error");
}

uasset_status uasset_package_get_delegate_property_payload(uasset_package* package,
                                                           const uasset_tagged_stream_range* range,
                                                           uint32_t ordinal,
                                                           uasset_property_value** out_value,
                                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out_value == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, range and snapshot output are required", GSection);
            }
            std::span<const std::uint8_t> value;
            const uasset_status located =
                locate_delegate(package->package, *range, ordinal, false, value, error);
            if (located != UASSET_OK)
                return located;
            uasset_script_delegate_value record{};
            const uasset_status decoded =
                decode_single_value(package->package, value, nullptr, &record, nullptr, error);
            if (decoded != UASSET_OK)
                return decoded;
            if (record.has_payload == 0U) {
                uasset_script_delegate_value_release(&record);
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Delegate record has no payload", GSection);
            }
            const std::uint64_t offset = record.payload_offset;
            const std::uint64_t size = record.payload_size;
            uasset_script_delegate_value_release(&record);
            if (offset > value.size() || size > value.size() - offset) {
                return malformed(error, "Delegate payload extent exceeds record bytes");
            }
            std::uint64_t used = 0U;
            const std::span<const std::uint8_t> payload =
                value.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(size));
            ValueResult<DecodedPropertyValue> document =
                delegate_detail::decode_builtin_payload_document(package->package, payload, used);
            if (!document)
                return set_error(error, document.error());
            if (used != payload.size()) {
                return malformed(error, "Trailing bytes after delegate payload");
            }
            return publish_property_document(std::move(*document), out_value, error);
        },
        GSection, "Unexpected delegate property payload error");
}
