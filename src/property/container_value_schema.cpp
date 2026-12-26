#include "property/container_value_encode.h"

#include <algorithm>
#include <cstring>
#include <string_view>
#include <utility>

#include "core/numeric_types.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "property/properties.h"

namespace libuasset::container_detail {
namespace {

using c_api_detail::numeric_type;

constexpr std::uint32_t GAllowedStepFlags =
    UASSET_TYPED_CONTAINER_STEP_BYTE_ENUM | UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD |
    UASSET_TYPED_CONTAINER_STEP_OVERRIDE_OMIT_SHADOWED | UASSET_TYPED_CONTAINER_STEP_LEGACY_INNER_TAG;

bool is_container_kind(std::uint32_t kind) noexcept {
    return kind == UASSET_TYPED_CONTAINER_ARRAY || kind == UASSET_TYPED_CONTAINER_SET ||
           kind == UASSET_TYPED_CONTAINER_MAP || kind == UASSET_TYPED_CONTAINER_OPTIONAL;
}

bool is_known_kind(std::uint32_t kind) noexcept {
    return kind >= UASSET_TYPED_CONTAINER_NUMERIC && kind <= UASSET_TYPED_CONTAINER_STRUCT;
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
ValueResult<std::uint32_t> kind_from_type_name(std::string_view name) {
    if (name == "ArrayProperty")
        return UASSET_TYPED_CONTAINER_ARRAY;
    if (name == "SetProperty")
        return UASSET_TYPED_CONTAINER_SET;
    if (name == "MapProperty")
        return UASSET_TYPED_CONTAINER_MAP;
    if (name == "OptionalProperty")
        return UASSET_TYPED_CONTAINER_OPTIONAL;
    if (name == "OptionProperty") {
        return std::unexpected(
            container_error(ErrorCategory::unsupported_operation,
                            "OptionProperty layout is not specified for writing"));
    }
    if (name == "BoolProperty")
        return UASSET_TYPED_CONTAINER_BOOL;
    if (name == "NameProperty")
        return UASSET_TYPED_CONTAINER_NAME;
    if (name == "StrProperty")
        return UASSET_TYPED_CONTAINER_FSTRING;
    if (name == "ByteProperty")
        return UASSET_TYPED_CONTAINER_BYTE;
    if (name == "EnumProperty")
        return UASSET_TYPED_CONTAINER_ENUM;
    if (is_object_type_name(name))
        return UASSET_TYPED_CONTAINER_OBJECT;
    if (is_soft_path_type_name(name))
        return UASSET_TYPED_CONTAINER_SOFT_PATH;
    if (name == "StructProperty")
        return UASSET_TYPED_CONTAINER_STRUCT;
    if (numeric_type(name) != nullptr)
        return UASSET_TYPED_CONTAINER_NUMERIC;
    return std::unexpected(
        container_error(ErrorCategory::unsupported_operation, "Unsupported container leaf type"));
}

/** Returns the canonical type name for one kind, rejecting ambiguous combos. */
ValueResult<std::string> canonical_type_name(std::uint32_t kind, std::uint32_t numeric_kind,
                                             std::uint32_t flags) {
    switch (kind) {
    case UASSET_TYPED_CONTAINER_NUMERIC: {
        const c_api_detail::NumericType* type = numeric_type(numeric_kind);
        if (type == nullptr) {
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument, "Unknown numeric leaf kind"));
        }
        return std::string(type->name);
    }
    case UASSET_TYPED_CONTAINER_ARRAY:
        return std::string("ArrayProperty");
    case UASSET_TYPED_CONTAINER_SET:
        return std::string("SetProperty");
    case UASSET_TYPED_CONTAINER_MAP:
        return std::string("MapProperty");
    case UASSET_TYPED_CONTAINER_OPTIONAL:
        return std::string("OptionalProperty");
    case UASSET_TYPED_CONTAINER_BOOL:
        return std::string("BoolProperty");
    case UASSET_TYPED_CONTAINER_NAME:
        return std::string("NameProperty");
    case UASSET_TYPED_CONTAINER_FSTRING:
        return std::string("StrProperty");
    case UASSET_TYPED_CONTAINER_BYTE:
        return std::string((flags & UASSET_TYPED_CONTAINER_STEP_BYTE_ENUM) != 0U ? "ByteProperty"
                                                                             : "ByteProperty");
    case UASSET_TYPED_CONTAINER_ENUM:
        return std::string("EnumProperty");
    case UASSET_TYPED_CONTAINER_OBJECT:
        return std::string("ObjectProperty");
    case UASSET_TYPED_CONTAINER_SOFT_PATH:
        return std::string("SoftObjectProperty");
    case UASSET_TYPED_CONTAINER_STRUCT:
        return std::string("StructProperty");
    default:
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Unknown container schema kind"));
    }
}

std::uint32_t child_arity(std::uint32_t kind) noexcept {
    if (kind == UASSET_TYPED_CONTAINER_ARRAY || kind == UASSET_TYPED_CONTAINER_SET ||
        kind == UASSET_TYPED_CONTAINER_OPTIONAL)
        return 1U;
    if (kind == UASSET_TYPED_CONTAINER_MAP)
        return 2U;
    return 0U;
}

/** Compiles one flat pre-order public schema step and its children. */
ValueResult<TypeSpec> compile_public_step(std::span<const uasset_typed_container_schema_step> steps,
                                          std::size_t& cursor, std::size_t depth) {
    if (cursor >= steps.size()) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Container schema is truncated"));
    }
    if (depth > GDefaultMaxContainerDepth) {
        return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                               "Container nesting exceeds supported depth"));
    }
    const uasset_typed_container_schema_step step = steps[cursor++];
    if ((step.flags & ~GAllowedStepFlags) != 0U) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Unknown container schema flag"));
    }
    std::uint32_t kind = step.kind;
    std::string_view explicit_name;
    if (step.type_name != nullptr) {
        explicit_name = step.type_name;
        const ValueResult<std::uint32_t> derived = kind_from_type_name(explicit_name);
        if (!derived) {
            return std::unexpected(derived.error());
        }
        if (kind != 0U && kind != *derived &&
            !(kind == UASSET_TYPED_CONTAINER_OBJECT && is_soft_path_type_name(explicit_name))) {
            return std::unexpected(container_error(
                ErrorCategory::invalid_argument, "Schema kind does not match explicit type name"));
        }
        if (kind == 0U) {
            kind = *derived;
        }
    }
    if (!is_known_kind(kind)) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Unknown container schema kind"));
    }
    TypeSpec type;
    type.kind = kind;
    type.flags = step.flags;
    type.struct_codec = step.struct_codec;
    type.legacy_tag = step.legacy_tag;
    if (kind == UASSET_TYPED_CONTAINER_NUMERIC) {
        std::uint32_t numeric_kind = step.numeric_kind;
        if (explicit_name.size() > 0U) {
            const c_api_detail::NumericType* named = numeric_type(explicit_name);
            if (named == nullptr) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Explicit type name is not numeric"));
            }
            if (numeric_kind != 0U && numeric_kind != named->kind) {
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
    } else if (step.numeric_kind != 0U) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Non-numeric schema step has a numeric kind"));
    }
    if ((type.flags & UASSET_TYPED_CONTAINER_STEP_BYTE_ENUM) != 0U && kind != UASSET_TYPED_CONTAINER_BYTE) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Byte enum flag requires ByteProperty"));
    }
    if ((type.flags & (UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD |
                       UASSET_TYPED_CONTAINER_STEP_OVERRIDE_OMIT_SHADOWED)) != 0U &&
        kind != UASSET_TYPED_CONTAINER_ARRAY && kind != UASSET_TYPED_CONTAINER_MAP) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Override record flags require Array or Map"));
    }
    if ((type.flags & UASSET_TYPED_CONTAINER_STEP_OVERRIDE_OMIT_SHADOWED) != 0U &&
        (type.flags & UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD) == 0U) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Omit-shadowed requires override record mode"));
    }
    if ((type.flags & UASSET_TYPED_CONTAINER_STEP_LEGACY_INNER_TAG) != 0U &&
        kind != UASSET_TYPED_CONTAINER_ARRAY && kind != UASSET_TYPED_CONTAINER_OPTIONAL) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Legacy inner tag flag requires Array or Optional"));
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
    if ((type.flags & UASSET_TYPED_CONTAINER_STEP_LEGACY_INNER_TAG) != 0U &&
        kind == UASSET_TYPED_CONTAINER_ARRAY &&
        (type.children.empty() || type.children[0].kind != UASSET_TYPED_CONTAINER_STRUCT)) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument,
                            "Legacy array inner tag requires StructProperty elements"));
    }
    return type;
}

/** Compiles one TypeNameNode tree (modern complete type tree). */
ValueResult<TypeSpec> compile_tag_node(const TypeNameNode& node, std::size_t depth,
                                       const uasset_typed_container_struct_codec* struct_codec) {
    if (depth > GDefaultMaxContainerDepth) {
        return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                               "Container nesting exceeds supported depth"));
    }
    if (node.name.number != 0) {
        return std::unexpected(container_error(ErrorCategory::malformed_property,
                                               "Container type name has a numeric suffix"));
    }
    const ValueResult<std::uint32_t> kind = kind_from_type_name(node.name_text);
    if (!kind) {
        return std::unexpected(kind.error());
    }
    TypeSpec type;
    type.kind = *kind;
    type.type_name = node.name_text;
    if (type.kind == UASSET_TYPED_CONTAINER_STRUCT) {
        if (node.children.size() > 2U) {
            return std::unexpected(
                container_error(ErrorCategory::malformed_property,
                                "StructProperty type tree has too many children"));
        }
        type.struct_codec = struct_codec;
        return type;
    }
    if (type.kind == UASSET_TYPED_CONTAINER_BYTE) {
        if (node.children.size() > 1U) {
            return std::unexpected(container_error(ErrorCategory::malformed_property,
                                                   "ByteProperty type tree has too many children"));
        }
        if (node.children.size() == 1U) {
            type.flags |= UASSET_TYPED_CONTAINER_STEP_BYTE_ENUM;
        }
        return type;
    }
    if (type.kind == UASSET_TYPED_CONTAINER_ENUM) {
        if (node.children.size() > 2U) {
            return std::unexpected(container_error(ErrorCategory::malformed_property,
                                                   "EnumProperty type tree has too many children"));
        }
        return type;
    }
    if (type.kind == UASSET_TYPED_CONTAINER_NUMERIC) {
        const c_api_detail::NumericType* numeric = numeric_type(node.name_text);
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

Status build_node(const TypeSpec& type, std::span<const uasset_typed_container_node> nodes,
                  std::size_t& cursor, Value& out) {
    if (cursor >= nodes.size()) {
        return std::unexpected(
            container_error(ErrorCategory::invalid_argument, "Container value is missing a node"));
    }
    const uasset_typed_container_node& node = nodes[cursor++];
    if (node.kind != type.kind) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Container value node kind does not match schema"));
    }
    out.kind = type.kind;
    out.flags = node.flags;
    out.member_flags = node.member_flags;
    if (is_container_kind(type.kind)) {
        const std::uint32_t map_root_flags =
            static_cast<std::uint32_t>(UASSET_TYPED_CONTAINER_NODE_MAP_REPLACE_SENTINEL) |
            static_cast<std::uint32_t>(UASSET_TYPED_CONTAINER_NODE_OVERRIDE_DELTA);
        const std::uint32_t array_root_flags =
            static_cast<std::uint32_t>(UASSET_TYPED_CONTAINER_NODE_OVERRIDE_DELTA);
        const std::uint32_t allowed_root_flags =
            type.kind == UASSET_TYPED_CONTAINER_MAP
                ? map_root_flags
                : (type.kind == UASSET_TYPED_CONTAINER_ARRAY ? array_root_flags : 0U);
        if ((node.flags & ~allowed_root_flags) != 0U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Container node has invalid flags"));
        }
        if ((node.flags & UASSET_TYPED_CONTAINER_NODE_OVERRIDE_DELTA) != 0U &&
            (type.flags & UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD) == 0U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Delta flag requires override record mode"));
        }
        if ((node.flags & UASSET_TYPED_CONTAINER_NODE_MAP_REPLACE_SENTINEL) != 0U &&
            (type.flags & UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD) != 0U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Map sentinel and override mode are exclusive"));
        }
        for (std::uint32_t child_index = 0U; child_index < node.child_count; ++child_index) {
            if (type.kind == UASSET_TYPED_CONTAINER_MAP) {
                if (cursor >= nodes.size()) {
                    return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                           "Map value is missing a child"));
                }
                const uasset_typed_container_node& direct = nodes[cursor];
                if (direct.kind == UASSET_TYPED_CONTAINER_MAP_PAIR) {
                    const uasset_typed_container_node pair_node = nodes[cursor++];
                    std::size_t pair_cursor = cursor;
                    if (pair_node.child_count != 2U || pair_node.flags != 0U) {
                        return std::unexpected(
                            container_error(ErrorCategory::invalid_argument,
                                            "Map pair must have two children and no own flags"));
                    }
                    const bool override_mode =
                        (type.flags & UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD) != 0U;
                    const bool delta = (node.flags & UASSET_TYPED_CONTAINER_NODE_OVERRIDE_DELTA) != 0U;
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
                        const bool is_modified =
                            pair_flags == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_MODIFIED;
                        const bool is_shadowed =
                            pair_flags == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_SHADOWED;
                        const bool is_added = pair_flags == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_ADDED;
                        if (!is_modified && !is_shadowed && !is_added) {
                            return std::unexpected(container_error(
                                ErrorCategory::invalid_argument,
                                "Delta map pair needs one modified/shadowed/added flag"));
                        }
                    }
                    Value pair;
                    pair.kind = UASSET_TYPED_CONTAINER_MAP_PAIR;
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
                const bool override_mode =
                    (type.flags & UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD) != 0U;
                const bool delta = (node.flags & UASSET_TYPED_CONTAINER_NODE_OVERRIDE_DELTA) != 0U;
                const std::uint32_t override_removed_flags =
                    static_cast<std::uint32_t>(UASSET_TYPED_CONTAINER_NODE_MAP_REMOVAL) |
                    static_cast<std::uint32_t>(UASSET_TYPED_CONTAINER_NODE_OVERRIDE_REMOVED);
                const std::uint32_t standard_removed_flags =
                    static_cast<std::uint32_t>(UASSET_TYPED_CONTAINER_NODE_MAP_REMOVAL);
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
                if ((node.flags & UASSET_TYPED_CONTAINER_NODE_MAP_REPLACE_SENTINEL) != 0U) {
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
            if (type.kind == UASSET_TYPED_CONTAINER_ARRAY) {
                if (cursor >= nodes.size()) {
                    return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                           "Array value is missing a child"));
                }
                const std::uint32_t child_member_flags = nodes[cursor].member_flags;
                const bool override_mode =
                    (type.flags & UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD) != 0U;
                const bool delta = (node.flags & UASSET_TYPED_CONTAINER_NODE_OVERRIDE_DELTA) != 0U;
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
                    const bool valid =
                        (child_member_flags == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_REMOVED) ||
                        (child_member_flags == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_MODIFIED) ||
                        (child_member_flags == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_SHADOWED) ||
                        (child_member_flags == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_ADDED);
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
            if (type.kind == UASSET_TYPED_CONTAINER_SET) {
                if (cursor >= nodes.size()) {
                    return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                           "Set value is missing a child"));
                }
                const std::uint32_t child_member_flags = nodes[cursor].member_flags;
                if (child_member_flags != 0U &&
                    child_member_flags != UASSET_TYPED_CONTAINER_NODE_SET_REMOVAL) {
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
            if (type.kind == UASSET_TYPED_CONTAINER_OPTIONAL) {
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
    case UASSET_TYPED_CONTAINER_NUMERIC:
        if (node.value.numeric.kind != type.numeric_kind) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Numeric value kind does not match schema"));
        }
        out.numeric = node.value.numeric;
        return {};
    case UASSET_TYPED_CONTAINER_BOOL:
        if (node.value.boolean > 1U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Nested BoolProperty must be zero or one"));
        }
        out.boolean = node.value.boolean;
        return {};
    case UASSET_TYPED_CONTAINER_BYTE:
        if ((type.flags & UASSET_TYPED_CONTAINER_STEP_BYTE_ENUM) != 0U) {
            out.name = {node.value.name.index, node.value.name.number};
        } else {
            out.byte = node.value.byte;
        }
        return {};
    case UASSET_TYPED_CONTAINER_NAME:
    case UASSET_TYPED_CONTAINER_ENUM:
        out.name = {node.value.name.index, node.value.name.number};
        return {};
    case UASSET_TYPED_CONTAINER_FSTRING:
        if (node.value.fstring == nullptr) {
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument, "Missing FString value"));
        }
        out.fstring = node.value.fstring;
        return {};
    case UASSET_TYPED_CONTAINER_OBJECT:
        out.package_index = node.value.package_index;
        return {};
    case UASSET_TYPED_CONTAINER_STRUCT:
        if (node.value.structure.size > 0U && node.value.structure.data == nullptr) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Struct element bytes are missing"));
        }
        out.structure = &node.value.structure;
        return {};
    case UASSET_TYPED_CONTAINER_SOFT_PATH:
        if (node.value.soft_path.sub_path_length > 0U && node.value.soft_path.sub_path == nullptr) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Soft path subpath bytes are missing"));
        }
        out.soft_path = &node.value.soft_path;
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
    case UASSET_TYPED_CONTAINER_NAME:
    case UASSET_TYPED_CONTAINER_ENUM:
    case UASSET_TYPED_CONTAINER_OBJECT:
    case UASSET_TYPED_CONTAINER_SOFT_PATH:
        return true;
    case UASSET_TYPED_CONTAINER_FSTRING:
    case UASSET_TYPED_CONTAINER_NUMERIC:
    case UASSET_TYPED_CONTAINER_BOOL:
    case UASSET_TYPED_CONTAINER_BYTE:
    case UASSET_TYPED_CONTAINER_STRUCT:
        break;
    default:
        break;
    }
    if (type.kind == UASSET_TYPED_CONTAINER_ARRAY || type.kind == UASSET_TYPED_CONTAINER_OPTIONAL) {
        if ((type.flags & UASSET_TYPED_CONTAINER_STEP_LEGACY_INNER_TAG) != 0U)
            return true;
    }
    if (type.kind == UASSET_TYPED_CONTAINER_ARRAY || type.kind == UASSET_TYPED_CONTAINER_MAP) {
        if ((type.flags & (UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD |
                           UASSET_TYPED_CONTAINER_STEP_OVERRIDE_OMIT_SHADOWED)) != 0U)
            return true;
    }
    for (const TypeSpec& child : type.children) {
        if (schema_needs_package(child))
            return true;
    }
    return false;
}

ValueResult<TypeSpec> compile_public_schema(std::span<const uasset_typed_container_schema_step> steps) {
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
                                         const uasset_typed_container_struct_codec* struct_codec) {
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

Status build_value_prefix(const TypeSpec& type, std::span<const uasset_typed_container_node> nodes,
                          Value& out, std::size_t& consumed) {
    std::size_t cursor = 0U;
    Status build = build_node(type, nodes, cursor, out);
    if (!build) {
        return build;
    }
    consumed = cursor;
    return {};
}

Status build_value_from_nodes(const TypeSpec& type, std::span<const uasset_typed_container_node> nodes,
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
