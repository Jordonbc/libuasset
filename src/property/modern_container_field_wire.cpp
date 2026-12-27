// SPDX-License-Identifier: MPL-2.0

#include "property/modern_container_field_wire.h"

#include <string>
#include <string_view>
#include <utility>

#include "core/numeric_types.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "package/package.h"

namespace libuasset::container_detail {
namespace {

constexpr const char* GSection = "container-struct-field";
constexpr std::size_t GNameWireBytes = sizeof(std::int32_t) * 2U;
constexpr std::size_t GTypeNodeBytes = GNameWireBytes + sizeof(std::int32_t);

Error invalid(const char* description) {
    return make_error(ErrorCategory::invalid_argument, description, GSection);
}

Error unsupported(const char* description) {
    return make_error(ErrorCategory::unsupported_operation, description, GSection);
}

/** Uses only stock types accepted by the unary encoder or its scalar codecs. */
std::string_view expected_name(const UnaryContainerSchemaStep& step, bool has_inner) noexcept {
    if (has_inner) {
        if (step.numeric_kind != NumericKind::none)
            return {};
        switch (step.kind) {
        case ContainerValueKind::array:
            return "ArrayProperty";
        case ContainerValueKind::optional:
            return "OptionalProperty";
        default:
            return {};
        }
    }
    if (step.kind == ContainerValueKind::numeric) {
        const NumericType* type = numeric_type(step.numeric_kind);
        return type != nullptr ? type->name : std::string_view{};
    }
    if (step.numeric_kind != NumericKind::none)
        return {};
    switch (step.kind) {
    case ContainerValueKind::boolean:
        return "BoolProperty";
    case ContainerValueKind::name:
        return "NameProperty";
    case ContainerValueKind::fstring:
        return "StrProperty";
    default:
        return {};
    }
}

} // namespace

ValueResult<ModernContainerFieldWire> prepare_modern_container_field(
    const Package& package, std::span<const UnaryContainerSchemaStep> schema,
    std::span<const NameRef> type_names, std::span<const UnaryContainerValueNode> nodes,
    ModernContainerChildBudget remaining) {
    const std::int32_t version = package.summary.versions.ue5;
    if (version < ue5_version::kPropertyTagCompleteTypeName || version > kMaxSupportedUE5Version) {
        return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                          "A container field requires a supported modern UE5 tag",
                                          GSection));
    }
    if (schema.size() < 2U || schema.size() != type_names.size() || nodes.empty()) {
        return std::unexpected(
            invalid("Missing or mismatched container schema, type names, or nodes"));
    }
    const std::size_t configured_depth = effective_max_nesting_depth(package.limits);
    const std::size_t max_depth =
        configured_depth < GDefaultMaxContainerDepth ? configured_depth : GDefaultMaxContainerDepth;
    const std::size_t configured_nodes = effective_max_value_nodes(package.limits);
    const std::size_t max_nodes =
        configured_nodes < GDefaultMaxContainerNodes ? configured_nodes : GDefaultMaxContainerNodes;
    if (schema.size() > max_depth + 1U || schema.size() > remaining.type_steps ||
        schema.size() > remaining.wire_bytes / GTypeNodeBytes ||
        nodes.size() > remaining.value_nodes || nodes.size() > max_nodes) {
        return std::unexpected(unsupported("Container child exceeds the enclosing struct budget"));
    }

    ModernContainerFieldWire candidate;
    candidate.type.reserve(schema.size());
    for (std::size_t i = 0U; i < schema.size(); ++i) {
        const bool has_inner = i + 1U < schema.size();
        const std::string_view expected = expected_name(schema[i], has_inner);
        const NameRef ref = type_names[i];
        if (expected.empty() || ref.number != 0) {
            return std::unexpected(
                invalid("Expected a supported stock container type with suffix zero"));
        }
        const ValueResult<std::string> actual = package.names.resolve_utf8(ref);
        if (!actual || *actual != expected) {
            return std::unexpected(
                invalid("Container type FName does not match the explicit schema"));
        }
        candidate.type.push_back({ref, has_inner ? 1 : 0});
    }

    ValueResult<std::vector<std::uint8_t>> encoded =
        encode_unary_container(schema, nodes, package.byte_swapped, &package);
    if (!encoded)
        return std::unexpected(encoded.error());
    if (encoded->size() > remaining.wire_bytes - schema.size() * GTypeNodeBytes) {
        return std::unexpected(
            unsupported("Container payload does not fit the remaining struct wire budget"));
    }
    candidate.data = std::move(*encoded);
    return candidate;
}

} // namespace libuasset::container_detail
