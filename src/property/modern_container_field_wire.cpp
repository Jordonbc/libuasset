#include "property/modern_container_field_wire.h"
#include <libuasset/advanced/package/name_types.h>

#include <string>
#include <string_view>
#include <utility>

#include "api/common/c_api_tagged_internal.h"
#include "core/numeric_types.h"
#include "property/name_property_codec.h"
#include "property/property_container_layout.h"

namespace libuasset::c_api_detail {
namespace {

constexpr const char* GSection = "container-struct-field";
constexpr std::size_t GTypeNodeBytes = GNamePropertyWireBytes + sizeof(std::int32_t);

uasset_status invalid(uasset_error* error, const char* description) noexcept {
    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, description, GSection);
}

uasset_status unsupported(uasset_error* error, const char* description) noexcept {
    return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION, description, GSection);
}

/** Uses only stock types accepted by the unary encoder or its scalar codecs. */
std::string_view expected_name(const uasset_container_write_schema_step& step,
                               bool has_inner) noexcept {
    if (has_inner) {
        if (step.numeric_kind != 0U)
            return {};
        switch (step.kind) {
        case UASSET_FIXED_CONTAINER_ARRAY:
            return "ArrayProperty";
        case UASSET_FIXED_CONTAINER_OPTIONAL:
            return "OptionalProperty";
        default:
            return {};
        }
    }
    if (step.kind == UASSET_FIXED_CONTAINER_NUMERIC) {
        const NumericType* type = numeric_type(step.numeric_kind);
        return type != nullptr ? type->name : std::string_view{};
    }
    if (step.numeric_kind != 0U)
        return {};
    switch (step.kind) {
    case UASSET_FIXED_CONTAINER_BOOL:
        return "BoolProperty";
    case UASSET_FIXED_CONTAINER_NAME:
        return "NameProperty";
    case UASSET_STRING_CONTAINER_FSTRING:
        return "StrProperty";
    default:
        return {};
    }
}

} // namespace

uasset_status prepare_modern_container_field(const uasset_package& package,
                                         std::span<const uasset_container_write_schema_step> schema,
                                         std::span<const uasset_name_ref> type_names,
                                         std::span<const uasset_container_write_node> nodes,
                                         ModernContainerChildBudget remaining,
                                         ModernContainerFieldWire& out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&] {
            const Package& context = package.package;
            const std::int32_t version = context.summary.versions.ue5;
            if (version < ue5_version::kPropertyTagCompleteTypeName ||
                version > kMaxSupportedUE5Version) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_VERSION,
                                    "A container field requires a supported modern UE5 tag",
                                    GSection);
            }
            if (schema.size() < 2U || schema.size() != type_names.size() || nodes.empty())
                return invalid(error,
                               "Missing or mismatched container schema, type names, or nodes");
            const std::size_t configured_depth = effective_max_nesting_depth(context.limits);
            const std::size_t max_depth =
                configured_depth < GContainerMaxDepth ? configured_depth : GContainerMaxDepth;
            const std::size_t configured_nodes = effective_max_value_nodes(context.limits);
            const std::size_t max_nodes =
                configured_nodes < GContainerMaxNodes ? configured_nodes : GContainerMaxNodes;
            if (schema.size() > max_depth + 1U || schema.size() > remaining.type_steps ||
                schema.size() > remaining.wire_bytes / GTypeNodeBytes ||
                nodes.size() > remaining.value_nodes || nodes.size() > max_nodes) {
                return unsupported(error, "Container child exceeds the enclosing struct budget");
            }

            ModernContainerFieldWire candidate;
            candidate.type.reserve(schema.size());
            for (std::size_t i = 0U; i < schema.size(); ++i) {
                const bool has_inner = i + 1U < schema.size();
                const std::string_view expected = expected_name(schema[i], has_inner);
                const NameRef ref{type_names[i].index, type_names[i].number};
                if (expected.empty() || ref.number != 0) {
                    return invalid(error,
                                   "Expected a supported stock container type with suffix zero");
                }
                const ValueResult<std::string> actual = context.names.resolve_utf8(ref);
                if (!actual || *actual != expected)
                    return invalid(error,
                                   "Container type FName does not match the explicit schema");
                candidate.type.push_back({ref, has_inner ? 1 : 0});
            }

            std::uint8_t* bytes = nullptr;
            const uasset_status status =
                uasset_encode_container_value(schema.data(), schema.size(), nodes.data(), nodes.size(),
                                          static_cast<std::uint8_t>(context.byte_swapped), &package,
                                          &bytes, &candidate.size, error);
            candidate.data.reset(bytes);
            if (status != UASSET_OK)
                return status;
            if (candidate.size > remaining.wire_bytes - schema.size() * GTypeNodeBytes)
                return unsupported(
                    error, "Container payload does not fit the remaining struct wire budget");

            out = std::move(candidate);
            return UASSET_OK;
        },
        GSection);
}

} // namespace libuasset::c_api_detail
