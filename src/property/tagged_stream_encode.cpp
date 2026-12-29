// SPDX-License-Identifier: MPL-2.0

#include "property/tagged_stream_writer.h"

#include <limits>
#include <utility>

#include "core/numeric_types.h"
#include "property/property_tag_wire.h"
#include "property/property_values.h"
#include "property/tagged_reconstruction_proof.h"
#include "property/tagged_stream_constants.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "property-tag";

Error stream_encode_error(ErrorCategory category, const char* message) {
    return make_error(category, message, GSection);
}

Status fill_type_names(const Package& package, TypeNameNode& node) {
    const ValueResult<std::string> text = package.names.resolve_utf8(node.name);
    if (!text) {
        return std::unexpected(text.error());
    }
    node.name_text = *text;
    for (TypeNameNode& child : node.children) {
        const Status filled = fill_type_names(package, child);
        if (!filled) {
            return filled;
        }
    }
    return {};
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
encode_tagged_stream(const TaggedStreamInput& input, const PropertyTagEncodingContext& context) {
    if (context.package == nullptr) {
        return std::unexpected(stream_encode_error(ErrorCategory::invalid_argument,
                                                   "Stream encoding requires a target package"));
    }
    const Package& package = *context.package;
    const NameTable& names = context.names != nullptr ? *context.names : package.names;
    if (names.empty()) {
        return std::unexpected(stream_encode_error(
            ErrorCategory::invalid_argument, "Stream encoding requires a nonempty name table"));
    }
    if (input.entries.size() > GMaximumTaggedStreamEntries) {
        return std::unexpected(stream_encode_error(ErrorCategory::invalid_argument,
                                                   "Tagged stream has too many entries"));
    }
    const NameRef terminator{0, 0};
    const Status none_valid = names.validate_reference(terminator, package.limits);
    if (!none_valid || !names.is_none(terminator)) {
        return std::unexpected(stream_encode_error(
            ErrorCategory::invalid_argument, "Name table has no conventional None terminator"));
    }
    const bool root_gate =
        tag_class_stream_has_root_control(input.class_stream, package.summary.versions);
    if (!root_gate && input.root_control.has_overridden_operation) {
        return std::unexpected(
            stream_encode_error(ErrorCategory::invalid_argument,
                                "Root control is unavailable for this stream/version"));
    }
    if (input.root_control.has_overridden_operation &&
        !overridden_property_operation_is_valid(input.root_control.overridden_property_operation)) {
        return std::unexpected(stream_encode_error(
            ErrorCategory::invalid_argument, "Root OverriddenPropertyOperation is outside 0..6"));
    }
    std::vector<std::vector<std::uint8_t>> encoded;
    encoded.reserve(input.entries.size());
    std::uint64_t total =
        root_gate ? root_control_wire_bytes(input.root_control.has_overridden_operation) : 0U;
    total += GTagNameRefWireBytes;
    for (const PropertyEntryInput& entry : input.entries) {
        const Status valid = validate_tagged_entry_value(package, entry.tag, entry.value);
        if (!valid) {
            return std::unexpected(valid.error());
        }
        std::vector<std::uint8_t> bytes;
        const ValueResult<PropertyTagLayout> layout =
            encode_property_entry(entry.tag, entry.value, context, bytes);
        if (!layout) {
            return std::unexpected(layout.error());
        }
        if (total > std::numeric_limits<std::uint64_t>::max() - bytes.size() ||
            total + bytes.size() >
                static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
            return std::unexpected(stream_encode_error(ErrorCategory::invalid_argument,
                                                       "Encoded tagged stream length overflows"));
        }
        total += bytes.size();
        encoded.push_back(std::move(bytes));
    }
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(total));
    BinaryWriter prefix(package.byte_swapped);
    if (root_gate) {
        SaveArchive prefix_archive(prefix);
        PropertyRootControlWire wire;
        wire.has_overridden_operation = input.root_control.has_overridden_operation;
        wire.overridden_operation = input.root_control.overridden_property_operation;
        const Status prefix_status = transfer_root_control(prefix_archive, wire, TagWireNoHooks{});
        if (!prefix_status) {
            return std::unexpected(prefix_status.error());
        }
    }
    out.insert(out.end(), prefix.bytes().begin(), prefix.bytes().end());
    for (const std::vector<std::uint8_t>& entry : encoded) {
        out.insert(out.end(), entry.begin(), entry.end());
    }
    BinaryWriter end(package.byte_swapped);
    end.write_name_ref(terminator);
    out.insert(out.end(), end.bytes().begin(), end.bytes().end());
    return out;
}

Status validate_tagged_entry_value(const Package& package, const PropertyTagDescriptor& descriptor,
                                   std::span<const std::uint8_t> value) {
    const PropertyTagEncodingContext context{&package, nullptr};
    const ValueResult<PropertyTagLayout> layout = plan_property_tag(descriptor, context);
    if (!layout) {
        return std::unexpected(layout.error());
    }
    if (!layout->has_value_bytes) {
        if (!value.empty()) {
            return std::unexpected(
                stream_encode_error(ErrorCategory::invalid_argument,
                                    "Tagged bool/skipped entry must have an empty value"));
        }
        return {};
    }
    TaggedPropertyTag proxy;
    proxy.name = descriptor.name;
    proxy.modern = layout->modern;
    proxy.has_value_bytes = layout->has_value_bytes;
    proxy.has_binary_or_native_serialize = descriptor.binary_or_native_serialize;
    proxy.has_extensions = descriptor.has_extensions;
    proxy.extension_mask = descriptor.extension_mask;
    proxy.has_overridable_information =
        descriptor.has_extensions && extension_mask_is_overridable(descriptor.extension_mask);
    proxy.overridden_property_operation = descriptor.overridden_property_operation;
    proxy.experimental_overridable_logic = descriptor.experimental_overridable_logic;
    proxy.has_external_objects =
        descriptor.has_extensions && extension_mask_has_external_objects(descriptor.extension_mask);
    proxy.experimental_external_objects = descriptor.experimental_external_objects;
    if (layout->modern) {
        const ValueResult<std::string> root = package.names.resolve_utf8(descriptor.type_tree.name);
        if (!root) {
            return std::unexpected(root.error());
        }
        proxy.root_type_name = *root;
        proxy.type_tree.push_back(descriptor.type_tree);
        const Status filled = fill_type_names(package, proxy.type_tree.front());
        if (!filled) {
            return std::unexpected(filled.error());
        }
    } else {
        proxy.legacy_type = descriptor.legacy_type;
        const ValueResult<std::string> root = package.names.resolve_utf8(descriptor.legacy_type);
        if (!root) {
            return std::unexpected(root.error());
        }
        proxy.root_type_name = *root;
        proxy.legacy_inner_type = descriptor.legacy_inner_type;
        proxy.legacy_value_type = descriptor.legacy_value_type;
        proxy.legacy_struct_name = descriptor.legacy_struct_name;
        proxy.legacy_enum_name = descriptor.legacy_enum_name;
        proxy.has_legacy_inner_type =
            tagged_has_extra_name(package.names, descriptor.legacy_inner_type);
        proxy.has_legacy_value_type =
            tagged_has_extra_name(package.names, descriptor.legacy_value_type);
        proxy.has_legacy_struct_name =
            tagged_has_extra_name(package.names, descriptor.legacy_struct_name);
        proxy.has_legacy_enum_name =
            tagged_has_extra_name(package.names, descriptor.legacy_enum_name);
        proxy.legacy_struct_guid = descriptor.legacy_struct_guid;
        proxy.has_legacy_struct_guid = !descriptor.legacy_struct_guid.is_zero();
    }
    const Status builtin = prove_reconstructable_tagged_value(package, proxy, value);
    if (builtin) {
        return {};
    }
    if (builtin.error().category != ErrorCategory::unsupported_operation) {
        return builtin;
    }
    return validate_tagged_source_value(package, proxy, value);
}

Status validate_tagged_source_value(const Package& package, const TaggedPropertyTag& tag,
                                    std::span<const std::uint8_t> value) {
    if (tag_type_is_bool_property(tag.root_type_name)) {
        if (!value.empty()) {
            return std::unexpected(stream_encode_error(ErrorCategory::invalid_argument,
                                                       "BoolProperty value is stored in the tag"));
        }
        return {};
    }
    if (tag.terminator) {
        return std::unexpected(
            stream_encode_error(ErrorCategory::invalid_argument, "Terminator is not a value tag"));
    }
    if (tag.has_unknown_flags) {
        return std::unexpected(stream_encode_error(ErrorCategory::unsupported_operation,
                                                   "Unknown tag flags are refused"));
    }
    if (!tag.has_value_bytes) {
        if (!value.empty()) {
            return std::unexpected(
                stream_encode_error(ErrorCategory::invalid_argument,
                                    "Tagged bool/skipped entry must have an empty value"));
        }
        return {};
    }
    const ValueResult<DecodedPropertyValue> decoded =
        decode_tagged_property_value(package, tag, value, package.limits);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    for (const Diagnostic& diagnostic : decoded->diagnostics) {
        if (diagnostic.severity != Severity::info &&
            diagnostic.category != ErrorCategory::schema_unresolved) {
            return std::unexpected(stream_encode_error(
                ErrorCategory::unsupported_operation,
                "Canonical property decode reported a semantic warning for the supplied value"));
        }
    }
    if (decoded->nodes.empty()) {
        return std::unexpected(stream_encode_error(
            ErrorCategory::unsupported_operation,
            "Property type and value are not fully proved by the canonical decoder"));
    }
    for (const DecodedValueNode& node : decoded->nodes) {
        if (node.kind == GValueKindUnknown) {
            return std::unexpected(stream_encode_error(
                ErrorCategory::unsupported_operation,
                "Property type and value are not fully proved by the canonical decoder"));
        }
    }
    return {};
}

bool is_standard_scalar_width(const std::string& root_type_name, std::size_t value_size) noexcept {
    const NumericType* numeric = numeric_type(std::string_view(root_type_name));
    return numeric != nullptr && numeric->width == value_size;
}

} // namespace libuasset
