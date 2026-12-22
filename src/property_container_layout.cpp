#include "property_container_layout.h"

#include <array>
#include <string_view>
#include <utility>

#include "numeric_types.h"

namespace libuasset {
namespace {

constexpr const char* GContainerSection = "container-value";
constexpr std::size_t GContainerMaxDepth = 32U;
constexpr std::uint32_t GContainerMaxNodes = 1U << 16;
constexpr std::size_t GCountWidth = sizeof(std::int32_t);
constexpr std::size_t GPairArity = 2U;
constexpr std::int32_t GReplaceMap = -1;
constexpr std::uint32_t GRootSchemaIndex = 0U;

using c_api_detail::NumericType;

/** One previously verified schema node and minimum possible wire size. */
struct SchemaNode {
    lu_container_node_kind kind;
    const NumericType* scalar;
    std::array<std::uint32_t, GPairArity> children;
    std::size_t minimum_bytes;
};

/** Points to the last added child so linking siblings does not store raw pointers. */
struct ParentLink {
    std::uint32_t index = LU_CONTAINER_NO_INDEX;
    std::uint32_t last_child = LU_CONTAINER_NO_INDEX;
};

/** Converts a known type-tree node into a bounded, width-checked schema. */
Status compile_schema(const TypeNameNode& type, bool is_root, std::size_t depth,
                      std::vector<SchemaNode>& schema) {
    if (depth > GContainerMaxDepth) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Container nesting exceeds supported depth",
                                          GContainerSection));
    }

    const std::string_view name = type.name_text;
    const NumericType* scalar = nullptr;
    lu_container_node_kind kind = LU_CONTAINER_NUMERIC;
    std::size_t arity = 0U;
    std::size_t minimum_bytes = GCountWidth;
    if (name == "ArrayProperty") {
        kind = LU_CONTAINER_ARRAY;
        arity = 1U;
    } else if (name == "SetProperty") {
        kind = LU_CONTAINER_SET;
        arity = 1U;
        minimum_bytes += GCountWidth;
    } else if (name == "MapProperty") {
        kind = LU_CONTAINER_MAP;
        arity = GPairArity;
        minimum_bytes += GCountWidth;
    } else if (name == "OptionalProperty") {
        kind = LU_CONTAINER_OPTIONAL;
        arity = 1U;
    } else if (!is_root) {
        scalar = c_api_detail::numeric_type(name);
        if (scalar != nullptr) {
            minimum_bytes = scalar->width;
        }
    }
    if (type.name.number != 0 || (kind == LU_CONTAINER_NUMERIC && scalar == nullptr)) {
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
        const Status status = compile_schema(type.children[i], false, depth + 1U, schema);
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
                 const std::vector<SchemaNode>& schema)
        : reader_(bytes, swapped), schema_(schema) {}

    /** Returns exactly one complete layout, rejecting even one trailing byte. */
    ValueResult<std::vector<lu_container_node_info>> read() {
        ParentLink root;
        const Status status = read_value(GRootSchemaIndex, LU_CONTAINER_ROOT, true, root);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (!reader_.at_end()) {
            return std::unexpected(malformed("Unexpected bytes after the container value"));
        }
        return std::move(nodes_);
    }

private:
    /** Creates an error scoped to the byte within the selected value. */
    Error malformed(const char* message) const {
        return make_error(ErrorCategory::malformed_property, message, GContainerSection,
                          reader_.position());
    }

    /** Creates a node after reserving its slot in the cumulative budget. */
    ValueResult<std::uint32_t> add_node(lu_container_node_kind kind, lu_container_node_role role,
                                       ParentLink& parent) {
        if (nodes_.size() >= GContainerMaxNodes) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Container layout exceeds the node budget",
                                              GContainerSection, reader_.position()));
        }
        const std::uint32_t index = static_cast<std::uint32_t>(nodes_.size());
        lu_container_node_info node{};
        node.struct_size = sizeof(node);
        node.kind = kind;
        node.role = role;
        node.parent_index = parent.index;
        node.first_child = LU_CONTAINER_NO_INDEX;
        node.next_sibling = LU_CONTAINER_NO_INDEX;
        node.value_offset = reader_.position();
        if (parent.index != LU_CONTAINER_NO_INDEX) {
            if (parent.last_child == LU_CONTAINER_NO_INDEX) {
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
        if (count < 0 || static_cast<std::uint32_t>(count) > reader_.remaining() / minimum_bytes) {
            return std::unexpected(malformed("Container count does not fit its remaining bytes"));
        }
        if (static_cast<std::uint32_t>(count) > GContainerMaxNodes - nodes_.size()) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Container count exceeds the remaining node budget",
                                              GContainerSection, reader_.position()));
        }
        return count;
    }

    /** Reads a non-negative count followed by consecutive values of one type. */
    Status read_sequence(std::uint32_t child, lu_container_node_role role, bool editable,
                         ParentLink& parent, bool allow_replacement = false) {
        const ValueResult<std::int32_t> count = read_count(schema_[child].minimum_bytes,
                                                          allow_replacement);
        if (!count) {
            return std::unexpected(count.error());
        }
        if (*count == GReplaceMap) {
            nodes_[parent.index].flags |= LU_CONTAINER_MAP_REPLACES_DEFAULTS;
            return {};
        }
        for (std::int32_t i = 0; i < *count; ++i) {
            const Status status = read_value(child, role, editable, parent);
            if (!status) {
                return status;
            }
        }
        return {};
    }

    /** Reads removals and stored-order entry pairs, never applying defaults. */
    Status read_map(const SchemaNode& schema, bool editable, ParentLink& parent) {
        const std::uint32_t key = schema.children[0];
        const std::uint32_t value = schema.children[1];
        const Status removals = read_sequence(key, LU_CONTAINER_MAP_REMOVAL, false, parent, true);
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
                add_node(LU_CONTAINER_MAP_PAIR, LU_CONTAINER_MAP_ENTRY, parent);
            if (!pair) {
                return std::unexpected(pair.error());
            }
            ParentLink children{*pair};
            const Status key_status = read_value(key, LU_CONTAINER_MAP_KEY, false, children);
            if (!key_status) {
                return key_status;
            }
            const Status value_status = read_value(value, LU_CONTAINER_MAP_VALUE, editable, children);
            if (!value_status) {
                return value_status;
            }
            nodes_[*pair].value_size = reader_.position() - nodes_[*pair].value_offset;
        }
        return {};
    }

    /** Reads the archive bool strictly and follows the direct inner schema only when present. */
    Status read_optional(std::uint32_t child, bool editable, ParentLink& parent) {
        bool present = false;
        if (!reader_.read_bool32(present)) {
            return std::unexpected(malformed("Optional presence must be the archive boolean 0 or 1"));
        }
        if (present) {
            nodes_[parent.index].flags |= LU_CONTAINER_OPTIONAL_PRESENT;
            return read_value(child, LU_CONTAINER_OPTIONAL_VALUE, editable, parent);
        }
        return {};
    }

    /** Consumes a validated-width numeric leaf without applying conversion. */
    Status read_numeric(const NumericType& type, bool editable, std::uint32_t index) {
        const ValueResult<std::span<const std::uint8_t>> encoded = reader_.read_span(type.width);
        if (!encoded ||
            lu_numeric_decode(type.kind, reader_.byte_swapped(), encoded->data(), encoded->size(),
                              &nodes_[index].numeric, nullptr) != LU_OK) {
            return std::unexpected(malformed("Truncated or invalid numeric container leaf"));
        }
        if (editable) {
            nodes_[index].flags |= LU_CONTAINER_NUMERIC_EDITABLE;
        }
        return {};
    }

    /** Dispatches only grammar-validated types; inherited identity restrictions never relax. */
    Status read_value(std::uint32_t schema_index, lu_container_node_role role, bool editable,
                      ParentLink& parent) {
        const SchemaNode& schema = schema_[schema_index];
        const ValueResult<std::uint32_t> index = add_node(schema.kind, role, parent);
        if (!index) {
            return std::unexpected(index.error());
        }
        ParentLink children{*index};
        Status result;
        switch (schema.kind) {
        case LU_CONTAINER_NUMERIC:
            result = read_numeric(*schema.scalar, editable, *index);
            break;
        case LU_CONTAINER_ARRAY:
            result = read_sequence(schema.children[0], LU_CONTAINER_ARRAY_ELEMENT, editable, children);
            break;
        case LU_CONTAINER_SET:
            result = read_sequence(schema.children[0], LU_CONTAINER_SET_REMOVAL, false, children);
            if (result) {
                result = read_sequence(schema.children[0], LU_CONTAINER_SET_ELEMENT, false, children);
            }
            break;
        case LU_CONTAINER_MAP:
            result = read_map(schema, editable, children);
            break;
        case LU_CONTAINER_OPTIONAL:
            result = read_optional(schema.children[0], editable, children);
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
    std::vector<lu_container_node_info> nodes_;
};

} // namespace

ValueResult<std::vector<lu_container_node_info>>
read_numeric_container_layout(const TypeNameNode& root, std::span<const std::uint8_t> value,
                              bool byte_swapped) {
    if (value.size() > GMaxNumericContainerValueBytes) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Container value exceeds the supported byte budget",
                                          GContainerSection));
    }
    std::vector<SchemaNode> schema;
    const Status status = compile_schema(root, true, 0U, schema);
    if (!status) {
        return std::unexpected(status.error());
    }
    return LayoutReader(value, byte_swapped, schema).read();
}

} // namespace libuasset
