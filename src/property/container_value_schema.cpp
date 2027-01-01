// SPDX-License-Identifier: MPL-2.0

#include "property/container_value_encode.h"

#include <algorithm>
#include <cstring>
#include <string_view>
#include <utility>

#include "core/numeric_types.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "property/container_value_wire.h"
#include "property/properties.h"

namespace libuasset::container_detail {
namespace {

constexpr std::uint32_t GAllowedStepFlags = GStepAllFlags;

/** Renders a resolved type-name node including outer parameters. */
std::string render_type_node_name(const TypeNameNode& node) {
    std::string result = node.name_text;
    if (node.children.empty()) {
        return result;
    }
    result.push_back('(');
    for (std::size_t index = 0U; index < node.children.size(); ++index) {
        if (index != 0U) {
            result.push_back(',');
        }
        result += render_type_node_name(node.children[index]);
    }
    result.push_back(')');
    return result;
}

bool is_container_kind(ContainerValueKind kind) noexcept {
    return is_container_value_kind(kind);
}

bool is_known_kind(ContainerValueKind kind) noexcept {
    return static_cast<std::uint32_t>(kind) >=
               static_cast<std::uint32_t>(ContainerValueKind::numeric) &&
           static_cast<std::uint32_t>(kind) <=
               static_cast<std::uint32_t>(ContainerValueKind::structure);
}

bool is_object_type_name(std::string_view name) noexcept {
    return name == "ObjectProperty" || name == "ClassProperty" || name == "InterfaceProperty" ||
           name == "WeakObjectProperty" || name == "LazyObjectProperty" ||
           name == "AssetObjectProperty";
}

bool is_soft_path_type_name(std::string_view name) noexcept {
    return name == "SoftObjectProperty" || name == "SoftClassProperty" ||
           name == "AssetObjectProperty";
}

/** Resolves one explicit type name to its semantic kind. */
ValueResult<ContainerValueKind> kind_from_type_name(std::string_view name) {
    if (name == "ArrayProperty")
        return ContainerValueKind::array;
    if (name == "SetProperty")
        return ContainerValueKind::set;
    if (name == "MapProperty")
        return ContainerValueKind::map;
    if (name == "OptionalProperty" || name == "OptionProperty")
        return ContainerValueKind::optional;
    if (name == "BoolProperty")
        return ContainerValueKind::boolean;
    if (name == "NameProperty")
        return ContainerValueKind::name;
    if (name == "StrProperty")
        return ContainerValueKind::fstring;
    if (name == "ByteProperty")
        return ContainerValueKind::byte;
    if (name == "EnumProperty")
        return ContainerValueKind::enum_value;
    if (is_object_type_name(name))
        return ContainerValueKind::object;
    if (is_soft_path_type_name(name))
        return ContainerValueKind::soft_path;
    if (name == "StructProperty")
        return ContainerValueKind::structure;
    if (numeric_type(name) != nullptr)
        return ContainerValueKind::numeric;
    return std::unexpected(
        container_error(ErrorCategory::unsupported_operation, "Unsupported container leaf type"));
}

/** Returns the canonical type name for one kind, rejecting ambiguous combos. */
ValueResult<std::string> canonical_type_name(ContainerValueKind kind, NumericKind numeric_kind,
                                             std::uint32_t flags) {
    switch (kind) {
    case ContainerValueKind::numeric: {
        const NumericType* type = numeric_type(numeric_kind);
        if (type == nullptr) {
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument, "Unknown numeric leaf kind"));
        }
        return std::string(type->name);
    }
    case ContainerValueKind::array:
        return std::string("ArrayProperty");
    case ContainerValueKind::set:
        return std::string("SetProperty");
    case ContainerValueKind::map:
        return std::string("MapProperty");
    case ContainerValueKind::optional:
        return std::string("OptionalProperty");
    case ContainerValueKind::boolean:
        return std::string("BoolProperty");
    case ContainerValueKind::name:
        return std::string("NameProperty");
    case ContainerValueKind::fstring:
        return std::string("StrProperty");
    case ContainerValueKind::byte:
        return std::string((flags & GStepFlagByteEnum) != 0U ? "ByteProperty" : "ByteProperty");
    case ContainerValueKind::enum_value:
        return std::string("EnumProperty");
    case ContainerValueKind::object:
        return std::string("ObjectProperty");
    case ContainerValueKind::soft_path:
        return std::string("SoftObjectProperty");
    case ContainerValueKind::structure:
        return std::string("StructProperty");
    default:
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Unknown container schema kind"));
    }
}

std::uint32_t child_arity(ContainerValueKind kind) noexcept {
    if (kind == ContainerValueKind::array || kind == ContainerValueKind::set ||
        kind == ContainerValueKind::optional)
        return 1U;
    if (kind == ContainerValueKind::map)
        return 2U;
    return 0U;
}

/** Compiles one flat pre-order public schema step and its children. */
ValueResult<TypeSpec> compile_public_step(std::span<const ContainerSchemaStep> steps,
                                          std::size_t& cursor, std::size_t depth) {
    if (cursor >= steps.size()) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Container schema is truncated"));
    }
    if (depth > GDefaultMaxContainerDepth) {
        return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                               "Container nesting exceeds supported depth"));
    }
    const ContainerSchemaStep step = steps[cursor++];
    if ((step.flags & ~GAllowedStepFlags) != 0U) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Unknown container schema flag"));
    }
    ContainerValueKind kind = step.kind;
    std::string_view explicit_name;
    std::uint32_t resolved_flags = step.flags;
    if (step.type_name != nullptr) {
        explicit_name = step.type_name;
        const ValueResult<ContainerValueKind> derived = kind_from_type_name(explicit_name);
        if (!derived) {
            return std::unexpected(derived.error());
        }
        if (kind != ContainerValueKind::unset && kind != *derived &&
            !(kind == ContainerValueKind::object && is_soft_path_type_name(explicit_name))) {
            return std::unexpected(container_error(
                ErrorCategory::invalid_argument, "Schema kind does not match explicit type name"));
        }
        if (kind == ContainerValueKind::unset) {
            kind = *derived;
        }
        if (explicit_name == "OptionProperty") {
            resolved_flags |= GStepFlagLegacyOptionProperty;
        }
    }
    if (!is_known_kind(kind)) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Unknown container schema kind"));
    }
    TypeSpec type;
    type.kind = kind;
    type.flags = resolved_flags;
    type.struct_codec = step.struct_codec;
    type.legacy_tag_present = step.legacy_tag_present;
    type.legacy_property_name = step.legacy_property_name;
    type.legacy_type_name = step.legacy_type_name;
    type.legacy_inner_type_name = step.legacy_inner_type_name;
    type.legacy_value_type_name = step.legacy_value_type_name;
    type.legacy_struct_name = step.legacy_struct_name;
    type.legacy_enum_name = step.legacy_enum_name;
    type.legacy_has_property_guid = step.legacy_has_property_guid;
    type.legacy_property_guid = step.legacy_property_guid;
    type.legacy_has_struct_guid = step.legacy_has_struct_guid;
    type.legacy_struct_guid = step.legacy_struct_guid;
    if (kind == ContainerValueKind::numeric) {
        NumericKind numeric_kind = step.numeric_kind;
        if (explicit_name.size() > 0U) {
            const NumericType* named = numeric_type(explicit_name);
            if (named == nullptr) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Explicit type name is not numeric"));
            }
            if (numeric_kind != NumericKind::none && numeric_kind != named->kind) {
                return std::unexpected(container_error(
                    ErrorCategory::invalid_argument, "Numeric kind does not match explicit name"));
            }
            numeric_kind = named->kind;
        }
        if (numeric_type(numeric_kind) == nullptr) {
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument, "Unknown numeric leaf kind"));
        }
        type.numeric_kind = numeric_kind;
    } else if (step.numeric_kind != NumericKind::none) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Non-numeric schema step has a numeric kind"));
    }
    if ((type.flags & GStepFlagByteEnum) != 0U && kind != ContainerValueKind::byte) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Byte enum flag requires ByteProperty"));
    }
    if ((type.flags & (GStepFlagOverrideRecord | GStepFlagOverrideOmitShadowed)) != 0U &&
        kind != ContainerValueKind::array && kind != ContainerValueKind::map) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Override record flags require Array or Map"));
    }
    if ((type.flags & GStepFlagOverrideOmitShadowed) != 0U &&
        (type.flags & GStepFlagOverrideRecord) == 0U) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Omit-shadowed requires override record mode"));
    }
    if ((type.flags & GStepFlagLegacyInnerTag) != 0U && kind != ContainerValueKind::array &&
        kind != ContainerValueKind::optional) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Legacy inner tag flag requires Array or Optional"));
    }
    if ((type.flags & GStepFlagLegacyOptionProperty) != 0U &&
        (kind != ContainerValueKind::optional || (type.flags & GStepFlagLegacyInnerTag) != 0U)) {
        return std::unexpected(container_error(
            ErrorCategory::invalid_argument,
            "Legacy OptionProperty flag requires OptionalProperty without an inner tag"));
    }
    if (explicit_name.size() > 0U) {
        type.type_name = std::string(explicit_name);
    } else {
        const ValueResult<std::string> canonical =
            canonical_type_name(kind, type.numeric_kind, type.flags);
        if (!canonical) {
            return std::unexpected(canonical.error());
        }
        type.type_name = *canonical;
    }
    const std::uint32_t arity = child_arity(kind);
    for (std::uint32_t index = 0U; index < arity; ++index) {
        ValueResult<TypeSpec> child = compile_public_step(steps, cursor, depth + 1U);
        if (!child) {
            return std::unexpected(child.error());
        }
        type.children.push_back(std::move(*child));
    }
    if ((type.flags & GStepFlagLegacyInnerTag) != 0U && kind == ContainerValueKind::array &&
        (type.children.empty() || type.children[0].kind != ContainerValueKind::structure)) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument,
                            "Legacy array inner tag requires StructProperty elements"));
    }
    return type;
}

/** Compiles one TypeNameNode tree (modern complete type tree). */
ValueResult<TypeSpec> compile_tag_node(const TypeNameNode& node, std::size_t depth,
                                       const ContainerStructCodec* struct_codec) {
    if (depth > GDefaultMaxContainerDepth) {
        return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                               "Container nesting exceeds supported depth"));
    }
    if (node.name.number != 0) {
        return std::unexpected(container_error(ErrorCategory::malformed_property,
                                               "Container type name has a numeric suffix"));
    }
    const ValueResult<ContainerValueKind> kind = kind_from_type_name(node.name_text);
    if (!kind) {
        return std::unexpected(kind.error());
    }
    TypeSpec type;
    type.kind = *kind;
    type.type_name = node.name_text;
    if (type.kind == ContainerValueKind::structure) {
        if (node.children.size() > 2U) {
            return std::unexpected(
                container_error(ErrorCategory::malformed_property,
                                "StructProperty type tree has too many children"));
        }
        if (struct_codec != nullptr)
            type.struct_codec = *struct_codec;
        return type;
    }
    if (type.kind == ContainerValueKind::byte) {
        if (node.children.size() > 1U) {
            return std::unexpected(container_error(ErrorCategory::malformed_property,
                                                   "ByteProperty type tree has too many children"));
        }
        if (node.children.size() == 1U) {
            type.flags |= GStepFlagByteEnum;
            type.enum_type_path = render_type_node_name(node.children.front());
        }
        return type;
    }
    if (type.kind == ContainerValueKind::enum_value) {
        if (node.children.size() > 2U) {
            return std::unexpected(container_error(ErrorCategory::malformed_property,
                                                   "EnumProperty type tree has too many children"));
        }
        if (!node.children.empty()) {
            type.enum_type_path = render_type_node_name(node.children.front());
        }
        return type;
    }
    if (type.kind == ContainerValueKind::numeric) {
        const NumericType* numeric = numeric_type(node.name_text);
        if (numeric == nullptr) {
            return std::unexpected(container_error(ErrorCategory::malformed_property,
                                                   "Unknown numeric container leaf type"));
        }
        type.numeric_kind = numeric->kind;
    }
    const std::uint32_t arity = child_arity(type.kind);
    if (node.children.size() != arity) {
        return std::unexpected(container_error(ErrorCategory::malformed_property,
                                               "Container type tree has an invalid child count"));
    }
    for (const TypeNameNode& child : node.children) {
        ValueResult<TypeSpec> compiled = compile_tag_node(child, depth + 1U, struct_codec);
        if (!compiled) {
            return std::unexpected(compiled.error());
        }
        type.children.push_back(std::move(*compiled));
    }
    return type;
}

Status build_node(const TypeSpec& type, std::span<const ContainerNodeValue> nodes,
                  std::size_t& cursor, Value& out) {
    if (cursor >= nodes.size()) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Container value is missing a node"));
    }
    const ContainerNodeValue& node = nodes[cursor++];
    if (node.kind != type.kind) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Container value node kind does not match schema"));
    }
    out.kind = type.kind;
    out.flags = node.flags;
    out.member_flags = node.member_flags;
    if (is_container_kind(type.kind)) {
        const std::uint32_t allowed_root_flags =
            type.kind == ContainerValueKind::map
                ? (GValueFlagMapReplaceSentinel | GValueFlagOverrideDelta)
                : (type.kind == ContainerValueKind::array ? GValueFlagOverrideDelta : 0U);
        if ((node.flags & ~allowed_root_flags) != 0U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Container node has invalid flags"));
        }
        if ((node.flags & GValueFlagOverrideDelta) != 0U &&
            (type.flags & GStepFlagOverrideRecord) == 0U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Delta flag requires override record mode"));
        }
        if ((node.flags & GValueFlagMapReplaceSentinel) != 0U &&
            (type.flags & GStepFlagOverrideRecord) != 0U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Map sentinel and override mode are exclusive"));
        }
        for (std::uint32_t child_index = 0U; child_index < node.child_count; ++child_index) {
            if (type.kind == ContainerValueKind::map) {
                if (cursor >= nodes.size()) {
                    return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                           "Map value is missing a child"));
                }
                const ContainerNodeValue& direct = nodes[cursor];
                if (direct.kind == ContainerValueKind::map_pair) {
                    const ContainerNodeValue pair_node = nodes[cursor++];
                    std::size_t pair_cursor = cursor;
                    if (pair_node.child_count != 2U || pair_node.flags != 0U) {
                        return std::unexpected(
                            container_error(ErrorCategory::invalid_argument,
                                            "Map pair must have two children and no own flags"));
                    }
                    const bool override_mode = (type.flags & GStepFlagOverrideRecord) != 0U;
                    const bool delta = (node.flags & GValueFlagOverrideDelta) != 0U;
                    if (!override_mode) {
                        if (pair_node.member_flags != 0U) {
                            return std::unexpected(
                                container_error(ErrorCategory::invalid_argument,
                                                "Standard map pair cannot carry membership flags"));
                        }
                    } else if (!delta) {
                        if (pair_node.member_flags != 0U) {
                            return std::unexpected(
                                container_error(ErrorCategory::invalid_argument,
                                                "Replacement map pair cannot carry delta flags"));
                        }
                    } else {
                        const std::uint32_t pair_flags = pair_node.member_flags;
                        const bool is_modified = pair_flags == GValueFlagOverrideModified;
                        const bool is_shadowed = pair_flags == GValueFlagOverrideShadowed;
                        const bool is_added = pair_flags == GValueFlagOverrideAdded;
                        if (!is_modified && !is_shadowed && !is_added) {
                            return std::unexpected(container_error(
                                ErrorCategory::invalid_argument,
                                "Delta map pair needs one modified/shadowed/added flag"));
                        }
                    }
                    Value pair;
                    pair.kind = ContainerValueKind::map_pair;
                    pair.member_flags = pair_node.member_flags;
                    pair.children.resize(2U);
                    Status key_status =
                        build_node(type.children[0], nodes, pair_cursor, pair.children[0]);
                    if (!key_status) {
                        return key_status;
                    }
                    Status value_status =
                        build_node(type.children[1], nodes, pair_cursor, pair.children[1]);
                    if (!value_status) {
                        return value_status;
                    }
                    if (pair.children[0].member_flags != 0U ||
                        pair.children[1].member_flags != 0U) {
                        return std::unexpected(container_error(
                            ErrorCategory::invalid_argument,
                            "Map pair key and value cannot carry membership flags"));
                    }
                    cursor = pair_cursor;
                    out.children.push_back(std::move(pair));
                    continue;
                }
                const bool override_mode = (type.flags & GStepFlagOverrideRecord) != 0U;
                const bool delta = (node.flags & GValueFlagOverrideDelta) != 0U;
                const std::uint32_t override_removed_flags =
                    static_cast<std::uint32_t>(GValueFlagMapRemoval) |
                    static_cast<std::uint32_t>(GValueFlagOverrideRemoved);
                const std::uint32_t standard_removed_flags =
                    static_cast<std::uint32_t>(GValueFlagMapRemoval);
                const std::uint32_t required_flags =
                    override_mode ? (delta ? override_removed_flags : 0U) : standard_removed_flags;
                if (override_mode && !delta) {
                    return std::unexpected(
                        container_error(ErrorCategory::invalid_argument,
                                        "Replacement override map cannot contain removal keys"));
                }
                if (direct.member_flags != required_flags) {
                    return std::unexpected(
                        container_error(ErrorCategory::invalid_argument,
                                        "Map removal key has invalid membership flags"));
                }
                if ((node.flags & GValueFlagMapReplaceSentinel) != 0U) {
                    return std::unexpected(
                        container_error(ErrorCategory::invalid_argument,
                                        "Map replacement sentinel cannot have removal keys"));
                }
                Value key;
                Status status = build_node(type.children[0], nodes, cursor, key);
                if (!status) {
                    return status;
                }
                key.member_flags = direct.member_flags;
                out.children.push_back(std::move(key));
                continue;
            }
            if (type.kind == ContainerValueKind::array) {
                if (cursor >= nodes.size()) {
                    return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                           "Array value is missing a child"));
                }
                const std::uint32_t child_member_flags = nodes[cursor].member_flags;
                const bool override_mode = (type.flags & GStepFlagOverrideRecord) != 0U;
                const bool delta = (node.flags & GValueFlagOverrideDelta) != 0U;
                if (!override_mode) {
                    if (child_member_flags != 0U) {
                        return std::unexpected(container_error(
                            ErrorCategory::invalid_argument,
                            "Standard array element cannot carry membership flags"));
                    }
                } else if (!delta) {
                    if (child_member_flags != 0U) {
                        return std::unexpected(
                            container_error(ErrorCategory::invalid_argument,
                                            "Replacement array element cannot carry delta flags"));
                    }
                } else {
                    const bool valid = (child_member_flags == GValueFlagOverrideRemoved) ||
                                       (child_member_flags == GValueFlagOverrideModified) ||
                                       (child_member_flags == GValueFlagOverrideShadowed) ||
                                       (child_member_flags == GValueFlagOverrideAdded);
                    if (!valid) {
                        return std::unexpected(
                            container_error(ErrorCategory::invalid_argument,
                                            "Delta array element needs one delta section flag"));
                    }
                }
                Value child;
                Status status = build_node(type.children[0], nodes, cursor, child);
                if (!status) {
                    return status;
                }
                child.member_flags = child_member_flags;
                out.children.push_back(std::move(child));
                continue;
            }
            if (type.kind == ContainerValueKind::set) {
                if (cursor >= nodes.size()) {
                    return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                           "Set value is missing a child"));
                }
                const std::uint32_t child_member_flags = nodes[cursor].member_flags;
                if (child_member_flags != 0U && child_member_flags != GValueFlagSetRemoval) {
                    return std::unexpected(
                        container_error(ErrorCategory::invalid_argument,
                                        "Set element has invalid membership flags"));
                }
                Value child;
                Status status = build_node(type.children[0], nodes, cursor, child);
                if (!status) {
                    return status;
                }
                child.member_flags = child_member_flags;
                out.children.push_back(std::move(child));
                continue;
            }
            if (type.kind == ContainerValueKind::optional) {
                if (node.child_count > 1U) {
                    return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                           "Optional requires zero or one child"));
                }
                if (cursor >= nodes.size()) {
                    return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                           "Optional value is missing a child"));
                }
                Value child;
                Status status = build_node(type.children[0], nodes, cursor, child);
                if (!status) {
                    return status;
                }
                if (child.member_flags != 0U) {
                    return std::unexpected(
                        container_error(ErrorCategory::invalid_argument,
                                        "Optional child cannot carry membership flags"));
                }
                out.children.push_back(std::move(child));
                continue;
            }
        }
        return {};
    }
    if (node.child_count != 0U || node.flags != 0U) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Leaf node cannot carry children or own flags"));
    }
    switch (type.kind) {
    case ContainerValueKind::numeric:
        if (node.numeric.kind != type.numeric_kind) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Numeric value kind does not match schema"));
        }
        out.numeric = node.numeric;
        return {};
    case ContainerValueKind::boolean:
        if (node.boolean > 1U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Nested BoolProperty must be zero or one"));
        }
        out.boolean = node.boolean;
        return {};
    case ContainerValueKind::byte:
        if ((type.flags & GStepFlagByteEnum) != 0U) {
            out.name = node.name;
        } else {
            out.byte = node.byte;
        }
        return {};
    case ContainerValueKind::name:
    case ContainerValueKind::enum_value:
        out.name = node.name;
        return {};
    case ContainerValueKind::fstring:
        if (node.fstring.empty()) {
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument, "Missing FString value"));
        }
        out.fstring = node.fstring;
        return {};
    case ContainerValueKind::object:
        out.package_index = node.package_index;
        return {};
    case ContainerValueKind::structure:
        if (!node.struct_data.empty() && node.struct_data.data() == nullptr) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Struct element bytes are missing"));
        }
        out.struct_data = node.struct_data;
        out.struct_context = node.struct_context;
        return {};
    case ContainerValueKind::soft_path:
        if (!node.soft_path_sub_path.empty() && node.soft_path_sub_path.data() == nullptr) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Soft path subpath bytes are missing"));
        }
        out.soft_path_table_index = node.soft_path_table_index;
        out.soft_path_package_name = node.soft_path_package_name;
        out.soft_path_asset_name = node.soft_path_asset_name;
        out.soft_path_sub_path = node.soft_path_sub_path;
        return {};
    default:
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Unhandled container leaf kind"));
    }
}

} // namespace

Context make_context(const Package* package, bool swapped, const Limits* override_limits) {
    Context context;
    context.package = package;
    context.swapped = swapped;
    if (override_limits != nullptr) {
        context.limits = *override_limits;
        return context;
    }
    if (package != nullptr) {
        const std::size_t configured_depth = effective_max_nesting_depth(package->limits);
        if (configured_depth < context.limits.max_depth)
            context.limits.max_depth = configured_depth;
        const std::size_t configured_nodes = effective_max_value_nodes(package->limits);
        if (configured_nodes < context.limits.max_nodes)
            context.limits.max_nodes = configured_nodes;
        if (package->limits.max_container_elements < context.limits.max_container_elements)
            context.limits.max_container_elements = package->limits.max_container_elements;
    }
    return context;
}

bool schema_needs_package(const TypeSpec& type) noexcept {
    switch (type.kind) {
    case ContainerValueKind::name:
    case ContainerValueKind::enum_value:
    case ContainerValueKind::object:
    case ContainerValueKind::soft_path:
        return true;
    case ContainerValueKind::fstring:
    case ContainerValueKind::numeric:
    case ContainerValueKind::boolean:
    case ContainerValueKind::byte:
    case ContainerValueKind::structure:
        break;
    default:
        break;
    }
    if (type.kind == ContainerValueKind::array || type.kind == ContainerValueKind::optional) {
        if ((type.flags & (GStepFlagLegacyInnerTag | GStepFlagLegacyOptionProperty)) != 0U)
            return true;
    }
    if (type.kind == ContainerValueKind::array || type.kind == ContainerValueKind::map) {
        if ((type.flags & (GStepFlagOverrideRecord | GStepFlagOverrideOmitShadowed)) != 0U)
            return true;
    }
    for (const TypeSpec& child : type.children) {
        if (schema_needs_package(child))
            return true;
    }
    return false;
}

ValueResult<TypeSpec> compile_public_schema(std::span<const ContainerSchemaStep> steps) {
    if (steps.empty()) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Container schema is empty"));
    }
    std::size_t cursor = 0U;
    ValueResult<TypeSpec> root = compile_public_step(steps, cursor, 0U);
    if (!root) {
        return std::unexpected(root.error());
    }
    if (cursor != steps.size()) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Extra container schema steps"));
    }
    if (!is_container_kind(root->kind)) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Root schema must be a container"));
    }
    return root;
}

ValueResult<TypeSpec> compile_tag_schema(const TypeNameNode& root,
                                         const ContainerStructCodec* struct_codec) {
    ValueResult<TypeSpec> compiled = compile_tag_node(root, 0U, struct_codec);
    if (!compiled) {
        return std::unexpected(compiled.error());
    }
    if (!is_container_kind(compiled->kind)) {
        return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                               "Selected property is not a container"));
    }
    return compiled;
}

Status build_value_prefix(const TypeSpec& type, std::span<const ContainerNodeValue> nodes,
                          Value& out, std::size_t& consumed) {
    std::size_t cursor = 0U;
    Status build = build_node(type, nodes, cursor, out);
    if (!build) {
        return build;
    }
    consumed = cursor;
    return {};
}

Status build_value_from_nodes(const TypeSpec& type, std::span<const ContainerNodeValue> nodes,
                              Value& out) {
    std::size_t consumed = 0U;
    Status build = build_value_prefix(type, nodes, out, consumed);
    if (!build) {
        return build;
    }
    if (consumed != nodes.size()) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Extra container value nodes"));
    }
    return {};
}

} // namespace libuasset::container_detail
