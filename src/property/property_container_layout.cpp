// SPDX-License-Identifier: MPL-2.0

#include "property/property_container_layout.h"

#include <array>
#include <string_view>
#include <utility>

#include "core/numeric_types.h"
#include "property/bool_scalar_codec.h"
#include "property/name_property_codec.h"
#include "property/numeric_scalar_codec.h"

namespace libuasset {
namespace {

constexpr const char* GContainerSection = "container-value";
constexpr std::size_t GCountWidth = sizeof(std::int32_t);
constexpr std::size_t GPairArity = 2U;
constexpr std::int32_t GReplaceMap = -1;
constexpr std::uint32_t GRootSchemaIndex = 0U;

/** One previously verified schema node and minimum possible wire size. */
struct SchemaNode {
    ContainerNodeKind kind;
    const NumericType* scalar;
    std::array<std::uint32_t, GPairArity> children;
    std::size_t minimum_bytes;
};

/** Points to the last added child so linking siblings does not store raw pointers. */
struct ParentLink {
    std::uint32_t index = GContainerNoIndex;
    std::uint32_t last_child = GContainerNoIndex;
};

/** Converts a known type-tree node into a bounded, width-checked schema. */
Status compile_schema(const TypeNameNode& type, bool is_root, bool fixed_leaves, bool allow_strings,
                      std::size_t depth, std::size_t max_depth, std::vector<SchemaNode>& schema) {
    if (depth > max_depth) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Container nesting exceeds supported depth",
                                          GContainerSection));
    }

    const std::string_view name = type.name_text;
    const NumericType* scalar = nullptr;
    ContainerNodeKind kind = ContainerNodeKind::numeric;
    std::size_t arity = 0U;
    std::size_t minimum_bytes = GCountWidth;
    if (name == "ArrayProperty") {
        kind = ContainerNodeKind::array;
        arity = 1U;
    } else if (name == "SetProperty") {
        kind = ContainerNodeKind::set;
        arity = 1U;
        minimum_bytes += GCountWidth;
    } else if (name == "MapProperty") {
        kind = ContainerNodeKind::map;
        arity = GPairArity;
        minimum_bytes += GCountWidth;
    } else if (name == "OptionalProperty") {
        kind = ContainerNodeKind::optional;
        arity = 1U;
    } else if (!is_root) {
        if (allow_strings && name == "StrProperty") {
            kind = ContainerNodeKind::fstring;
        } else if (fixed_leaves && name == "BoolProperty") {
            kind = ContainerNodeKind::boolean;
            minimum_bytes = sizeof(std::uint8_t);
        } else if (fixed_leaves && name == "NameProperty") {
            kind = ContainerNodeKind::name;
            minimum_bytes = property_detail::GNamePropertyWireBytes;
        } else {
            scalar = numeric_type(name);
            if (scalar != nullptr) {
                minimum_bytes = scalar->width;
            }
        }
    }
    if (type.name.number != 0 || (kind == ContainerNodeKind::numeric && scalar == nullptr)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Container schema contains an unsupported type",
                                          GContainerSection));
    }
    if (type.children.size() != arity) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Container type does not have its required child types",
                                          GContainerSection));
    }

    const std::size_t index = schema.size();
    schema.push_back({kind, scalar, {}, minimum_bytes});
    for (std::size_t i = 0; i < arity; ++i) {
        schema[index].children[i] = static_cast<std::uint32_t>(schema.size());
        const Status status = compile_schema(type.children[i], false, fixed_leaves, allow_strings,
                                             depth + 1U, max_depth, schema);
        if (!status) {
            return status;
        }
    }
    return {};
}

/** Standard wire reader; containers share a single node budget and cursor. */
class LayoutReader {
  public:
    /** Starts at the first byte of the outer tagged value, in package byte order. */
    LayoutReader(std::span<const std::uint8_t> bytes, bool swapped,
                 const std::vector<SchemaNode>& schema, const Package* fixed_package,
                 const ParseLimits& limits)
        : reader_(bytes, swapped), schema_(schema), fixed_package_(fixed_package), limits_(limits),
          max_nodes_(GContainerMaxNodes < effective_max_value_nodes(limits)
                         ? GContainerMaxNodes
                         : effective_max_value_nodes(limits)),
          max_container_elements_(limits.max_container_elements),
          max_value_depth_(effective_max_value_depth(limits)) {}

    /** Returns exactly one complete layout, rejecting even one trailing byte. */
    ValueResult<ContainerLayout> read() {
        ParentLink root;
        const Status status = read_value(GRootSchemaIndex, ContainerNodeRole::root, true, root, 0U);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (!reader_.at_end()) {
            return std::unexpected(malformed("Unexpected bytes after the container value"));
        }
        return ContainerLayout{std::move(nodes_), std::move(strings_), string_wire_bytes_};
    }

  private:
    /** Creates an error scoped to the byte within the selected value. */
    Error malformed(const char* message) const {
        return make_error(ErrorCategory::malformed_property, message, GContainerSection,
                          reader_.position());
    }

    /** Creates a node after reserving its slot in the cumulative budget. */
    ValueResult<std::uint32_t> add_node(ContainerNodeKind kind, ContainerNodeRole role,
                                        ParentLink& parent) {
        if (nodes_.size() >= max_nodes_) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Container layout exceeds the node budget",
                                              GContainerSection, reader_.position()));
        }
        const std::uint32_t index = static_cast<std::uint32_t>(nodes_.size());
        ContainerNode node{};
        node.kind = kind;
        node.role = role;
        node.parent_index = parent.index;
        node.first_child = GContainerNoIndex;
        node.next_sibling = GContainerNoIndex;
        node.value_offset = reader_.position();
        if (parent.index != GContainerNoIndex) {
            if (parent.last_child == GContainerNoIndex) {
                nodes_[parent.index].first_child = index;
            } else {
                nodes_[parent.last_child].next_sibling = index;
            }
            ++nodes_[parent.index].child_count;
            parent.last_child = index;
        }
        nodes_.push_back(node);
        return index;
    }

    /** Checks a signed archive count before reading records or allocating. */
    ValueResult<std::int32_t> read_count(std::size_t minimum_bytes, bool allow_replacement) {
        std::int32_t count = 0;
        if (!reader_.read_i32(count)) {
            return std::unexpected(malformed("Truncated container record count"));
        }
        if (allow_replacement && count == GReplaceMap) {
            return count;
        }
        if (count < 0) {
            return std::unexpected(malformed("Container count is negative"));
        }
        const std::uint64_t unsigned_count = static_cast<std::uint64_t>(count);
        if (unsigned_count > max_container_elements_) {
            return std::unexpected(malformed("Container count exceeds configured element limit"));
        }
        if (unsigned_count > reader_.remaining() / minimum_bytes) {
            return std::unexpected(malformed("Container count does not fit its remaining bytes"));
        }
        if (unsigned_count > max_nodes_ - nodes_.size()) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Container count exceeds the remaining node budget",
                                              GContainerSection, reader_.position()));
        }
        return count;
    }

    /** Reads a non-negative count followed by consecutive values of one type. */
    Status read_sequence(std::uint32_t child, ContainerNodeRole role, bool editable,
                         ParentLink& parent, std::size_t depth, bool allow_replacement = false) {
        const ValueResult<std::int32_t> count =
            read_count(schema_[child].minimum_bytes, allow_replacement);
        if (!count) {
            return std::unexpected(count.error());
        }
        if (*count == GReplaceMap) {
            nodes_[parent.index].flags |=
                static_cast<std::uint32_t>(ContainerNodeFlag::map_replaces_defaults);
            return {};
        }
        for (std::int32_t i = 0; i < *count; ++i) {
            const Status status = read_value(child, role, editable, parent, depth + 1U);
            if (!status) {
                return status;
            }
        }
        return {};
    }

    /** Reads removals and stored-order entry pairs, never applying defaults. */
    Status read_map(const SchemaNode& schema, bool editable, ParentLink& parent,
                    std::size_t depth) {
        const std::uint32_t key = schema.children[0];
        const std::uint32_t value = schema.children[1];
        const Status removals =
            read_sequence(key, ContainerNodeRole::map_removal, false, parent, depth, true);
        if (!removals) {
            return removals;
        }
        const ValueResult<std::int32_t> count =
            read_count(schema_[key].minimum_bytes + schema_[value].minimum_bytes, false);
        if (!count) {
            return std::unexpected(count.error());
        }
        for (std::int32_t i = 0; i < *count; ++i) {
            const ValueResult<std::uint32_t> pair =
                add_node(ContainerNodeKind::map_pair, ContainerNodeRole::map_entry, parent);
            if (!pair) {
                return std::unexpected(pair.error());
            }
            ParentLink children{*pair};
            const Status key_status =
                read_value(key, ContainerNodeRole::map_key, false, children, depth + 1U);
            if (!key_status) {
                return key_status;
            }
            const Status value_status =
                read_value(value, ContainerNodeRole::map_value, editable, children, depth + 1U);
            if (!value_status) {
                return value_status;
            }
            nodes_[*pair].value_size = reader_.position() - nodes_[*pair].value_offset;
        }
        return {};
    }

    /** Reads the archive bool strictly and follows the direct inner schema only when present. */
    Status read_optional(std::uint32_t child, bool editable, ParentLink& parent,
                         std::size_t depth) {
        bool present = false;
        if (!reader_.read_bool32(present)) {
            return std::unexpected(
                malformed("Optional presence must be the archive boolean 0 or 1"));
        }
        if (present) {
            nodes_[parent.index].flags |=
                static_cast<std::uint32_t>(ContainerNodeFlag::optional_present);
            return read_value(child, ContainerNodeRole::optional_value, editable, parent,
                              depth + 1U);
        }
        return {};
    }

    /** Reads one directly encoded scalar; bool never consumes tag bits or presence words. */
    Status read_leaf(const SchemaNode& schema, bool editable, std::uint32_t index) {
        const ValueResult<std::span<const std::uint8_t>> encoded =
            reader_.read_span(schema.minimum_bytes);
        if (!encoded) {
            return std::unexpected(malformed("Truncated fixed container leaf"));
        }
        ContainerLeaf& leaf = nodes_[index].leaf;
        leaf.kind = schema.kind;
        switch (schema.kind) {
        case ContainerNodeKind::numeric: {
            const ValueResult<NumericValue> decoded =
                decode_numeric_scalar(*schema.scalar, reader_.byte_swapped(), *encoded);
            if (!decoded) {
                return std::unexpected(malformed("Invalid numeric container leaf"));
            }
            leaf.numeric = *decoded;
            break;
        }
        case ContainerNodeKind::boolean: {
            const ValueResult<std::uint8_t> decoded = decode_bool_scalar(*encoded);
            if (!decoded) {
                return std::unexpected(malformed("Nested BoolProperty must be one byte 0 or 1"));
            }
            leaf.boolean = *decoded;
            break;
        }
        case ContainerNodeKind::name: {
            if (fixed_package_ == nullptr) {
                return std::unexpected(
                    malformed("Nested NameProperty has no validated name table"));
            }
            const ValueResult<NameRef> name =
                property_detail::read_bare_name_property(*fixed_package_, *encoded);
            if (!name) {
                return std::unexpected(malformed("Nested NameProperty is not a valid FName"));
            }
            leaf.name = *name;
            break;
        }
        default:
            return std::unexpected(malformed("Unexpected fixed leaf kind"));
        }
        if (editable) {
            nodes_[index].flags |= static_cast<std::uint32_t>(ContainerNodeFlag::leaf_editable);
        }
        return {};
    }

    /** Validates one bounded raw FString and retains only its form and unit count. */
    Status read_string(bool editable, std::uint32_t index) {
        if (strings_.size() >= GContainerMaxStrings) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Container FString count exceeds the entry budget",
                                              GContainerSection, reader_.position()));
        }

        const std::uint64_t start = reader_.position();
        // The existing primitive independently bounds each transient decoded value
        // and checks its final terminator. Only a complete validated value is counted.
        const ValueResult<FString> parsed = reader_.read_fstring(limits_);
        if (!parsed) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              parsed.error().message, GContainerSection, start));
        }
        const std::uint64_t encoded_size = reader_.position() - start;
        if (encoded_size > GContainerMaxStringWire - string_wire_bytes_) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Aggregate container FString bytes exceed the budget",
                                              GContainerSection, start));
        }
        string_wire_bytes_ += encoded_size;
        const ContainerStringForm form = parsed->encoded_as_zero_length ? ContainerStringForm::empty
                                         : parsed->is_wide()            ? ContainerStringForm::utf16
                                                                        : ContainerStringForm::ansi;
        const std::size_t units = parsed->is_wide() ? parsed->utf16.size() : parsed->ansi.size();
        strings_.push_back({index, form, units});
        if (editable) {
            nodes_[index].flags |= static_cast<std::uint32_t>(ContainerNodeFlag::leaf_editable);
        }
        return {};
    }

    /** Dispatches only grammar-validated types; inherited identity restrictions never relax. */
    Status read_value(std::uint32_t schema_index, ContainerNodeRole role, bool editable,
                      ParentLink& parent, std::size_t depth) {
        if (depth > max_value_depth_) {
            return std::unexpected(malformed("Container value nesting exceeds the depth limit"));
        }
        const SchemaNode& schema = schema_[schema_index];
        const ValueResult<std::uint32_t> index = add_node(schema.kind, role, parent);
        if (!index) {
            return std::unexpected(index.error());
        }
        ParentLink children{*index};
        Status result;
        switch (schema.kind) {
        case ContainerNodeKind::numeric:
        case ContainerNodeKind::boolean:
        case ContainerNodeKind::name:
            result = read_leaf(schema, editable, *index);
            break;
        case ContainerNodeKind::fstring:
            result = read_string(editable, *index);
            break;
        case ContainerNodeKind::array:
            result = read_sequence(schema.children[0], ContainerNodeRole::array_element, editable,
                                   children, depth);
            break;
        case ContainerNodeKind::set:
            result = read_sequence(schema.children[0], ContainerNodeRole::set_removal, false,
                                   children, depth);
            if (result) {
                result = read_sequence(schema.children[0], ContainerNodeRole::set_element, false,
                                       children, depth);
            }
            break;
        case ContainerNodeKind::map:
            result = read_map(schema, editable, children, depth);
            break;
        case ContainerNodeKind::optional:
            result = read_optional(schema.children[0], editable, children, depth);
            break;
        default:
            return std::unexpected(malformed("Unexpected container node kind"));
        }
        if (result) {
            nodes_[*index].value_size = reader_.position() - nodes_[*index].value_offset;
        }
        return result;
    }

    BinaryReader reader_;
    const std::vector<SchemaNode>& schema_;
    const Package* fixed_package_;
    ParseLimits limits_;
    std::size_t max_nodes_ = GContainerMaxNodes;
    std::uint64_t max_container_elements_ = 0U;
    std::size_t max_value_depth_ = 0U;
    std::vector<ContainerNode> nodes_;
    std::vector<ContainerStringSlot> strings_;
    std::uint64_t string_wire_bytes_ = 0U;
};

} // namespace

ValueResult<ContainerLayout> read_container_layout(const TypeNameNode& root,
                                                   std::span<const std::uint8_t> value,
                                                   bool byte_swapped, const Package* fixed_package,
                                                   bool allow_strings,
                                                   const ParseLimits* limits_override) {
    if (value.size() > GMaxNumericContainerValueBytes) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Container value exceeds the supported byte budget",
                                          GContainerSection));
    }
    std::vector<SchemaNode> schema;
    const ParseLimits limits =
        limits_override != nullptr
            ? *limits_override
            : (fixed_package != nullptr ? fixed_package->limits : ParseLimits{});
    const std::size_t configured_depth = effective_max_nesting_depth(limits);
    const std::size_t max_depth =
        configured_depth < GContainerMaxDepth ? configured_depth : GContainerMaxDepth;
    const Status status =
        compile_schema(root, true, fixed_package != nullptr, allow_strings, 0U, max_depth, schema);
    if (!status) {
        return std::unexpected(status.error());
    }
    return LayoutReader(value, byte_swapped, schema, fixed_package, limits).read();
}

} // namespace libuasset
