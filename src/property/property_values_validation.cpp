#include "property/property_values_detail.h"

#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace libuasset::value_detail {
namespace {

constexpr const char* GValidationSection = "property-validation";
constexpr std::uint64_t GFnvOffset = 1469598103934665603ULL;
constexpr std::uint64_t GFnvPrime = 1099511628211ULL;

/** True when a node is synthetic framing that does not consume logical value depth. */
bool synthetic_depth_node(const DecodedValueNode& node) noexcept {
    if (node.kind == UASSET_VALUE_MAP_PAIR) {
        return true;
    }
    switch (node.role) {
    case UASSET_VALUE_ROLE_OVERRIDE_REPLACED:
    case UASSET_VALUE_ROLE_OVERRIDE_REMOVED:
    case UASSET_VALUE_ROLE_OVERRIDE_MODIFIED:
    case UASSET_VALUE_ROLE_OVERRIDE_SHADOWED:
    case UASSET_VALUE_ROLE_OVERRIDE_ADDED:
        return true;
    default:
        return false;
    }
}

/** Mixes one 64-bit value into an FNV-1a style hash. */
void hash_word(std::uint64_t& hash, std::uint64_t value) noexcept {
    for (std::size_t index = 0; index < sizeof(value); ++index) {
        hash ^= static_cast<std::uint8_t>(value >> (8U * index));
        hash *= GFnvPrime;
    }
}

/** Mixes raw bytes into an FNV-1a style hash. */
void hash_data(std::uint64_t& hash, const std::uint8_t* data, std::size_t size) noexcept {
    for (std::size_t index = 0; index < size; ++index) {
        hash ^= data[index];
        hash *= GFnvPrime;
    }
}

/** Mixes a document text span into a hash. */
void hash_span(std::uint64_t& hash, const DecodedPropertyValue& document,
               const ValueTextSpan& span) noexcept {
    if (span.offset > document.text_pool.size() ||
        span.length > document.text_pool.size() - span.offset) {
        return;
    }
    hash_data(hash, reinterpret_cast<const std::uint8_t*>(document.text_pool.data() + span.offset),
              span.length);
}

/** Compares two text spans byte-for-byte. */
bool spans_equal(const DecodedPropertyValue& document, const ValueTextSpan& left,
                 const ValueTextSpan& right) noexcept {
    if (left.length != right.length || left.offset > document.text_pool.size() ||
        right.offset > document.text_pool.size() ||
        left.length > document.text_pool.size() - left.offset ||
        right.length > document.text_pool.size() - right.offset) {
        return left.length == 0U && right.length == 0U;
    }
    if (left.length == 0U) {
        return true;
    }
    return std::memcmp(document.text_pool.data() + left.offset,
                       document.text_pool.data() + right.offset, left.length) == 0;
}

/** Compares two numeric union values exactly (including IEEE bits). */
bool numeric_equal(const uasset_numeric_value& left, const uasset_numeric_value& right) noexcept {
    if (left.kind != right.kind) {
        return false;
    }
    switch (left.kind) {
    case UASSET_NUMERIC_INT8:
        return left.value.i8 == right.value.i8;
    case UASSET_NUMERIC_INT16:
        return left.value.i16 == right.value.i16;
    case UASSET_NUMERIC_INT32:
        return left.value.i32 == right.value.i32;
    case UASSET_NUMERIC_INT64:
        return left.value.i64 == right.value.i64;
    case UASSET_NUMERIC_UINT16:
        return left.value.u16 == right.value.u16;
    case UASSET_NUMERIC_UINT32:
        return left.value.u32 == right.value.u32;
    case UASSET_NUMERIC_UINT64:
        return left.value.u64 == right.value.u64;
    case UASSET_NUMERIC_FLOAT:
        return std::memcmp(&left.value.f32, &right.value.f32, sizeof(float)) == 0;
    case UASSET_NUMERIC_DOUBLE:
        return std::memcmp(&left.value.f64, &right.value.f64, sizeof(double)) == 0;
    default:
        return false;
    }
}

/** True when two nodes have identical wire windows. */
bool wire_equal(const DecodedPropertyValue& document, const DecodedValueNode& left,
                const DecodedValueNode& right) noexcept {
    if (left.value_size != right.value_size) {
        return false;
    }
    if (left.value_offset > document.value_bytes.size() ||
        right.value_offset > document.value_bytes.size() ||
        left.value_size > document.value_bytes.size() - left.value_offset ||
        right.value_size > document.value_bytes.size() - right.value_offset) {
        return false;
    }
    if (left.value_size == 0U) {
        return true;
    }
    return std::memcmp(document.value_bytes.data() + left.value_offset,
                       document.value_bytes.data() + right.value_offset,
                       static_cast<std::size_t>(left.value_size)) == 0;
}

/** Physical bounded recursive semantic node comparison. */
bool node_equal_bounded(const DecodedPropertyValue& document, std::uint32_t left_index,
                        std::uint32_t right_index, std::size_t depth, std::size_t max_depth,
                        std::size_t physical_depth, std::size_t& remaining_nodes) {
    if (left_index == right_index) {
        return true;
    }
    if (depth > max_depth || physical_depth > GValueValidationPhysicalDepth ||
        remaining_nodes == 0U || left_index >= document.nodes.size() ||
        right_index >= document.nodes.size()) {
        return false;
    }
    --remaining_nodes;
    const DecodedValueNode& left = document.nodes[left_index];
    const DecodedValueNode& right = document.nodes[right_index];
    if (left.kind != right.kind || left.child_count != right.child_count) {
        return false;
    }
    if (left.kind != UASSET_VALUE_STRUCT && left.kind != UASSET_VALUE_ARRAY && left.kind != UASSET_VALUE_SET &&
        left.kind != UASSET_VALUE_MAP && left.kind != UASSET_VALUE_MAP_PAIR &&
        left.kind != UASSET_VALUE_OPTIONAL) {
        switch (left.kind) {
        case UASSET_VALUE_BOOL:
            return left.boolean == right.boolean;
        case UASSET_VALUE_UINT8:
            return left.byte_value == right.byte_value;
        case UASSET_VALUE_INT8:
        case UASSET_VALUE_INT16:
        case UASSET_VALUE_INT32:
        case UASSET_VALUE_INT64:
        case UASSET_VALUE_UINT16:
        case UASSET_VALUE_UINT32:
        case UASSET_VALUE_UINT64:
        case UASSET_VALUE_FLOAT:
        case UASSET_VALUE_DOUBLE:
            return numeric_equal(left.numeric, right.numeric);
        case UASSET_VALUE_FSTRING:
        case UASSET_VALUE_UTF8_STRING:
        case UASSET_VALUE_ANSI_STRING:
            return spans_equal(document, left.string_text, right.string_text);
        case UASSET_VALUE_NAME:
        case UASSET_VALUE_ENUM:
            if (left.has_name_ref || right.has_name_ref) {
                return left.has_name_ref && right.has_name_ref &&
                       left.name_ref.index == right.name_ref.index &&
                       left.name_ref.number == right.name_ref.number;
            }
            return spans_equal(document, left.name_text, right.name_text);
        default:
            if (left.has_name_ref && right.has_name_ref) {
                if (left.name_ref.index != right.name_ref.index ||
                    left.name_ref.number != right.name_ref.number) {
                    return false;
                }
            }
            return wire_equal(document, left, right);
        }
    }
    std::uint32_t left_child = left.first_child;
    std::uint32_t right_child = right.first_child;
    for (std::uint32_t index = 0; index < left.child_count; ++index) {
        if (left_child == UASSET_VALUE_NO_INDEX || right_child == UASSET_VALUE_NO_INDEX) {
            return false;
        }
        if (!node_equal_bounded(document, left_child, right_child,
                                synthetic_depth_node(document.nodes[left_child]) ? depth
                                                                                 : depth + 1U,
                                max_depth, physical_depth + 1U, remaining_nodes)) {
            return false;
        }
        left_child = document.nodes[left_child].next_sibling;
        right_child = document.nodes[right_child].next_sibling;
    }
    return true;
}

/** Compares two decoded nodes semantically without following external schemas. */
bool node_equal(const DecodedPropertyValue& document, std::uint32_t left_index,
                std::uint32_t right_index, std::size_t depth, std::size_t max_depth) {
    std::size_t remaining_nodes = GValueValidationPhysicalNodes;
    return node_equal_bounded(document, left_index, right_index, depth, max_depth, 0U,
                              remaining_nodes);
}

/** Physical bounded structural hash used only to bucket duplicate checks. */
std::uint64_t node_hash_bounded(const DecodedPropertyValue& document, std::uint32_t node_index,
                                std::size_t depth, std::size_t max_depth,
                                std::size_t physical_depth, std::size_t& remaining_nodes) {
    if (depth > max_depth || physical_depth > GValueValidationPhysicalDepth ||
        remaining_nodes == 0U || node_index >= document.nodes.size()) {
        return 0U;
    }
    --remaining_nodes;
    const DecodedValueNode& node = document.nodes[node_index];
    std::uint64_t hash = GFnvOffset;
    hash_word(hash, node.kind);
    hash_word(hash, node.child_count);
    hash_word(hash, node.boolean);
    hash_word(hash, node.byte_value);
    hash_word(hash, node.has_name_ref);
    hash_word(hash, static_cast<std::uint64_t>(node.name_ref.index));
    hash_word(hash, static_cast<std::uint64_t>(node.name_ref.number));
    hash_word(hash, node.numeric.kind);
    switch (node.numeric.kind) {
    case UASSET_NUMERIC_INT8:
        hash_word(hash, static_cast<std::uint8_t>(node.numeric.value.i8));
        break;
    case UASSET_NUMERIC_INT16:
        hash_word(hash, static_cast<std::uint16_t>(node.numeric.value.i16));
        break;
    case UASSET_NUMERIC_INT32:
        hash_word(hash, static_cast<std::uint32_t>(node.numeric.value.i32));
        break;
    case UASSET_NUMERIC_INT64:
        hash_word(hash, static_cast<std::uint64_t>(node.numeric.value.i64));
        break;
    case UASSET_NUMERIC_UINT16:
        hash_word(hash, node.numeric.value.u16);
        break;
    case UASSET_NUMERIC_UINT32:
        hash_word(hash, node.numeric.value.u32);
        break;
    case UASSET_NUMERIC_UINT64:
        hash_word(hash, node.numeric.value.u64);
        break;
    case UASSET_NUMERIC_FLOAT: {
        std::uint32_t bits = 0U;
        std::memcpy(&bits, &node.numeric.value.f32, sizeof(bits));
        hash_word(hash, bits);
        break;
    }
    case UASSET_NUMERIC_DOUBLE: {
        std::uint64_t bits = 0U;
        std::memcpy(&bits, &node.numeric.value.f64, sizeof(bits));
        hash_word(hash, bits);
        break;
    }
    default:
        break;
    }
    hash_span(hash, document, node.name_text);
    hash_span(hash, document, node.string_text);
    if ((node.kind == UASSET_VALUE_STRUCT || node.kind == UASSET_VALUE_MAP_PAIR ||
         node.kind == UASSET_VALUE_UNKNOWN) &&
        node.child_count == 0U) {
        if (node.value_offset <= document.value_bytes.size() &&
            node.value_size <= document.value_bytes.size() - node.value_offset) {
            hash_data(hash, document.value_bytes.data() + node.value_offset,
                      static_cast<std::size_t>(node.value_size));
        }
    }
    if (node.kind != UASSET_VALUE_STRUCT && node.kind != UASSET_VALUE_ARRAY && node.kind != UASSET_VALUE_SET &&
        node.kind != UASSET_VALUE_MAP && node.kind != UASSET_VALUE_MAP_PAIR &&
        node.kind != UASSET_VALUE_OPTIONAL) {
        return hash;
    }
    std::uint32_t child = node.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        const DecodedValueNode& child_node = document.nodes[child];
        hash_word(hash, node_hash_bounded(document, child,
                                          synthetic_depth_node(child_node) ? depth : depth + 1U,
                                          max_depth, physical_depth + 1U, remaining_nodes));
        child = child_node.next_sibling;
    }
    return hash;
}

/** Computes a bounded structural hash used only to bucket duplicate checks. */
std::uint64_t node_hash(const DecodedPropertyValue& document, std::uint32_t node_index,
                        std::size_t depth, std::size_t max_depth) {
    std::size_t remaining_nodes = GValueValidationPhysicalNodes;
    return node_hash_bounded(document, node_index, depth, max_depth, 0U, remaining_nodes);
}

/** Emits one semantic warning at a value offset. */
void warn(DecodeState& state, const char* message, std::uint64_t offset) {
    state.diagnostics.warning(ErrorCategory::malformed_property, message, GValidationSection, true,
                              offset);
}

/** Reports duplicate map keys among map entries and among removal keys. */
void validate_map(DecodeState& state, std::uint32_t map_index) {
    const DecodedPropertyValue& document = state.doc;
    std::vector<std::uint32_t> keys;
    std::uint32_t child = document.nodes[map_index].first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        const DecodedValueNode& node = document.nodes[child];
        if (node.role == UASSET_VALUE_ROLE_MAP_REMOVAL) {
            keys.push_back(child);
        } else if (node.role == UASSET_VALUE_ROLE_MAP_ENTRY && node.first_child != UASSET_VALUE_NO_INDEX) {
            keys.push_back(node.first_child);
        }
        child = node.next_sibling;
    }
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> buckets;
    for (const std::uint32_t key_index : keys) {
        const std::uint64_t hash =
            node_hash(document, key_index, 0U, effective_max_value_depth(state.limits));
        std::vector<std::uint32_t>& bucket = buckets[hash];
        bool duplicate = false;
        for (const std::uint32_t previous : bucket) {
            if (node_equal(document, previous, key_index, 0U,
                           effective_max_value_depth(state.limits))) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            warn(state, "Duplicate map key detected in container value",
                 document.nodes[key_index].value_offset);
        }
        bucket.push_back(key_index);
    }
}

/** Reports duplicate set elements among removal and added element groups. */
void validate_set(DecodeState& state, std::uint32_t set_index) {
    const DecodedPropertyValue& document = state.doc;
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> buckets;
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> removal_buckets;
    std::uint32_t child = document.nodes[set_index].first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        const DecodedValueNode& node = document.nodes[child];
        std::unordered_map<std::uint64_t, std::vector<std::uint32_t>>* table = nullptr;
        if (node.role == UASSET_VALUE_ROLE_SET_ELEMENT) {
            table = &buckets;
        } else if (node.role == UASSET_VALUE_ROLE_SET_REMOVAL) {
            table = &removal_buckets;
        }
        if (table != nullptr) {
            const std::uint64_t hash =
                node_hash(document, child, 0U, effective_max_value_depth(state.limits));
            std::vector<std::uint32_t>& bucket = (*table)[hash];
            bool duplicate = false;
            for (const std::uint32_t previous : bucket) {
                if (node_equal(document, previous, child, 0U,
                               effective_max_value_depth(state.limits))) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) {
                warn(state, "Duplicate set element detected in container value", node.value_offset);
            }
            bucket.push_back(child);
        }
        child = node.next_sibling;
    }
}

/** Reports duplicate field names inside a decoded struct node. */
void validate_struct_fields(DecodeState& state, std::uint32_t struct_index) {
    const DecodedPropertyValue& document = state.doc;
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> buckets;
    std::uint32_t child = document.nodes[struct_index].first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        const DecodedValueNode& node = document.nodes[child];
        if (node.has_property_name) {
            std::uint64_t hash = GFnvOffset;
            hash_word(hash, static_cast<std::uint64_t>(node.property_name.index));
            hash_word(hash, static_cast<std::uint64_t>(node.property_name.number));
            hash_word(hash,
                      static_cast<std::uint64_t>(node.has_array_index ? node.array_index : 0));
            std::vector<std::uint32_t>& bucket = buckets[hash];
            bool duplicate = false;
            for (const std::uint32_t previous : bucket) {
                const DecodedValueNode& other = document.nodes[previous];
                if (other.property_name.index == node.property_name.index &&
                    other.property_name.number == node.property_name.number &&
                    (other.has_array_index ? other.array_index : 0) ==
                        (node.has_array_index ? node.array_index : 0)) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) {
                warn(state, "Duplicate struct field identity detected in tagged struct value",
                     node.value_offset);
            }
            bucket.push_back(child);
        }
        child = node.next_sibling;
    }
}

/** Recursively checks container/struct nodes for semantic duplicates. */
void validate_subtree(DecodeState& state, std::uint32_t node_index, std::size_t depth,
                      std::size_t physical_depth, std::size_t& remaining_nodes) {
    if (depth > effective_max_value_depth(state.limits) ||
        physical_depth > GValueValidationPhysicalDepth || remaining_nodes == 0U ||
        node_index >= state.doc.nodes.size()) {
        return;
    }
    --remaining_nodes;
    const DecodedValueNode& node = state.doc.nodes[node_index];
    if (node.kind == UASSET_VALUE_MAP) {
        validate_map(state, node_index);
    } else if (node.kind == UASSET_VALUE_SET) {
        validate_set(state, node_index);
    } else if (node.kind == UASSET_VALUE_STRUCT) {
        validate_struct_fields(state, node_index);
    }
    std::uint32_t child = node.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        const DecodedValueNode& child_node = state.doc.nodes[child];
        const std::uint32_t next = child_node.next_sibling;
        validate_subtree(state, child, synthetic_depth_node(child_node) ? depth : depth + 1U,
                         physical_depth + 1U, remaining_nodes);
        child = next;
    }
}

} // namespace

void validate_decoded_value(DecodeState& state, std::uint32_t root_index) {
    std::size_t remaining_nodes = GValueValidationPhysicalNodes;
    validate_subtree(state, root_index, 0U, 0U, remaining_nodes);
}

} // namespace libuasset::value_detail
