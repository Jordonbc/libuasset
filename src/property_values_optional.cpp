#include "property_values_detail.h"

#include "property_values_convert_internal.h"

namespace libuasset::value_detail {
namespace {

constexpr const char* GContainerSection = "property-container";

} // namespace

/** Decodes an OptionalProperty without or with a legacy inner tag. */
ValueResult<std::uint32_t> decode_optional_value(DecodeState& state, BinaryReader& reader,
                                                 std::uint64_t base_offset,
                                                 const PropertyTypeSpec& type,
                                                 std::uint32_t parent, std::uint32_t role,
                                                 std::size_t depth) {
    if (type.children.size() != 1U) {
        if (type.legacy && type.children.empty()) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "Legacy OptionalProperty inner type requires schema",
                                              GContainerSection, base_offset + reader.position()));
        }
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "OptionalProperty type tree must have one child type",
                                          GContainerSection, base_offset + reader.position()));
    }
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, LU_VALUE_OPTIONAL, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    bool present = false;
    const Status presence = reader.read_bool32(present);
    if (!presence) {
        Error error = normalize_value_error(presence.error());
        error.path = "optional.presence";
        error.limit = "0|1";
        return std::unexpected(std::move(error));
    }
    if (!present) {
        state.finish_value(*created, start, base_offset + reader.position() - start);
        return *created;
    }
    state.doc.nodes[*created].flags |= LU_VALUE_FLAG_OPTIONAL_PRESENT;
    const PropertyTypeSpec& destination = type.children.front();
    const bool modern = state.versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName);
    if (modern) {
        const ValueResult<std::uint32_t> child =
            decode_typed_value(state, reader, base_offset, destination, *created,
                               LU_VALUE_ROLE_OPTIONAL_VALUE, depth + 1U, true, nullptr);
        if (!child) {
            return std::unexpected(child.error());
        }
        state.attach_child(*created, *child);
        state.finish_value(*created, start, base_offset + reader.position() - start);
        return *created;
    }
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyTag> inner_tag =
        parse_single_legacy_property_tag(reader, state.versions, state.package.names,
                                         state.limits, diagnostics);
    if (!inner_tag) {
        return std::unexpected(normalize_value_error(inner_tag.error()));
    }
    state.diagnostics.merge(diagnostics);
    const std::uint64_t value_offset = base_offset + reader.position();
    const std::size_t node_mark = state.doc.nodes.size();
    const std::size_t text_mark = state.doc.text_pool.size();
    const std::size_t diagnostic_mark = state.diagnostics.items().size();
    auto preserve_unset = [&]() -> ValueResult<std::uint32_t> {
        state.rollback(node_mark, text_mark);
        state.diagnostics.items().resize(diagnostic_mark);
        const ValueResult<std::uint32_t> unknown =
            state.create_node(*created, LU_VALUE_UNKNOWN, LU_VALUE_ROLE_OPTIONAL_VALUE, 0);
        if (!unknown) {
            return std::unexpected(unknown.error());
        }
        state.finish_value(*unknown, value_offset, inner_tag->value_size);
        state.attach_child(*created, *unknown);
        const std::uint64_t relative_start = value_offset - base_offset;
        const std::uint64_t target = relative_start + inner_tag->value_size;
        if (reader.position() < target) {
            const Status skipped = reader.skip(target - reader.position());
            if (!skipped) {
                return std::unexpected(normalize_value_error(skipped.error()));
            }
        }
        state.doc.nodes[*created].flags &= ~static_cast<std::uint32_t>(
            LU_VALUE_FLAG_OPTIONAL_PRESENT);
        state.doc.nodes[*created].flags |= LU_VALUE_FLAG_NORMALIZED_EMPTY;
        state.diagnostics.warning(
            ErrorCategory::schema_unresolved,
            "Legacy optional inner value cannot be converted or is unsupported; "
            "preserved bytes and treated as unset",
            GContainerSection, true, value_offset, "optional.value", "legacy-unsupported");
        state.finish_value(*created, start, base_offset + reader.position() - start);
        return *created;
    };
    if (inner_tag->root_type_name == "BoolProperty") {
        if (destination.name != "BoolProperty") {
            return preserve_unset();
        }
        const ValueResult<std::uint32_t> child =
            state.create_node(*created, LU_VALUE_BOOL, LU_VALUE_ROLE_OPTIONAL_VALUE, 0);
        if (!child) {
            return std::unexpected(child.error());
        }
        DecodedValueNode& node = state.doc.nodes[*child];
        node.boolean = inner_tag->bool_true ? 1U : 0U;
        node.value_offset = value_offset;
        node.value_size = 0U;
        Status status = state.set_type_text(*child, "BoolProperty");
        if (!status) {
            return std::unexpected(status.error());
        }
        status = state.set_text(node.property_name_text, inner_tag->name_text);
        if (!status) {
            return std::unexpected(status.error());
        }
        state.attach_child(*created, *child);
        state.finish_value(*created, start, base_offset + reader.position() - start);
        return *created;
    }
    if (!inner_tag->has_value_bytes || inner_tag->value_size > reader.remaining()) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_property,
            "Legacy optional inner tag exceeds value region", GContainerSection,
            base_offset + reader.position(), "optional.value", "value-region"));
    }
    const ValueResult<PropertyTypeSpec> inner_type =
        build_property_type_spec(state.package, *inner_tag);
    if (!inner_type) {
        if (inner_type.error().category == ErrorCategory::schema_unresolved ||
            inner_type.error().category == ErrorCategory::unsupported_operation) {
            return preserve_unset();
        }
        return std::unexpected(inner_type.error());
    }
    ValueResult<BinaryReader> inner_reader = reader.subreader(inner_tag->value_size);
    if (!inner_reader) {
        return std::unexpected(normalize_value_error(inner_reader.error()));
    }
    const ValueResult<std::uint32_t> child =
        decode_typed_value(state, *inner_reader, value_offset, *inner_type, *created,
                           LU_VALUE_ROLE_OPTIONAL_VALUE, depth + 1U, true, nullptr);
    if (!child) {
        if (child.error().limit == GValueNodeLimitName) {
            return std::unexpected(child.error());
        }
        if (child.error().category == ErrorCategory::schema_unresolved ||
            child.error().category == ErrorCategory::unsupported_operation) {
            return preserve_unset();
        }
        return std::unexpected(child.error());
    }
    if (!inner_reader->at_end()) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_property,
            "Legacy optional inner value did not consume its inner tag Size", GContainerSection,
            value_offset + inner_reader->position(), "optional.value", "exact-size"));
    }
    const bool keep_inner_type = destination.legacy && destination.children.empty() &&
                                 destination.name == inner_type->name;
    if (!keep_inner_type) {
        ConvertContext context{state.package, state.doc, state.diagnostics, state.enum_resolver,
                               state.limits};
        bool converted = false;
        const Status conversion =
            convert_node(context, *child, *inner_type, destination, depth + 1U, converted);
        (void)converted;
        if (!conversion) {
            if (conversion.error().category == ErrorCategory::schema_unresolved ||
                conversion.error().category == ErrorCategory::unsupported_operation) {
                return preserve_unset();
            }
            return std::unexpected(conversion.error());
        }
    }
    const PropertyTypeSpec& display_type = keep_inner_type ? *inner_type : destination;
    Status status = state.set_text(state.doc.nodes[*child].type_text,
                                   render_property_type(display_type));
    if (!status) {
        return std::unexpected(status.error());
    }
    status = state.set_text(state.doc.nodes[*child].property_name_text, inner_tag->name_text);
    if (!status) {
        return std::unexpected(status.error());
    }
    state.attach_child(*created, *child);
    state.finish_value(*created, start, base_offset + reader.position() - start);
    return *created;
}

} // namespace libuasset::value_detail
