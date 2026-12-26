#include "property/property_values_detail.h"

#include <limits>
#include <string>
#include <string_view>

namespace libuasset::value_detail {
namespace {

constexpr const char* GContainerSection = "property-container";
constexpr std::int32_t GReplaceMapSentinel = -1;
constexpr std::uint64_t GMinElementWire = 1U;
constexpr std::uint64_t GMinMapPairWire = GMinElementWire * 2U;

/** Builds a container diagnostic with structured path and limit context. */
Error container_error(ErrorCategory category, std::string message, std::uint64_t offset,
                      std::string path, std::string limit) {
    return make_error(category, std::move(message), GContainerSection, offset, std::move(path),
                      std::move(limit));
}

/** True for fixed/leaf property type names that cannot have child type nodes. */
bool is_plain_leaf_type(std::string_view name) noexcept {
    static constexpr std::string_view GLeafTypes[] = {"Int8Property",
                                                      "Int16Property",
                                                      "IntProperty",
                                                      "Int64Property",
                                                      "UInt16Property",
                                                      "UInt32Property",
                                                      "UInt64Property",
                                                      "FloatProperty",
                                                      "DoubleProperty",
                                                      "BoolProperty",
                                                      "NameProperty",
                                                      "StrProperty",
                                                      "Utf8StrProperty",
                                                      "AnsiStrProperty",
                                                      "TextProperty",
                                                      "ObjectProperty",
                                                      "ClassProperty",
                                                      "InterfaceProperty",
                                                      "WeakObjectProperty",
                                                      "LazyObjectProperty",
                                                      "SoftObjectProperty",
                                                      "SoftClassProperty",
                                                      "AssetObjectProperty",
                                                      "DelegateProperty",
                                                      "MulticastInlineDelegateProperty",
                                                      "MulticastSparseDelegateProperty",
                                                      "FieldPathProperty"};
    for (const std::string_view leaf : GLeafTypes) {
        if (name == leaf) {
            return true;
        }
    }
    return false;
}

/** Rejects malformed container/struct/enum child shapes before fallback. */
Status validate_type_shape(const PropertyTypeSpec& type, std::uint64_t offset, std::size_t depth,
                           const ParseLimits& limits) {
    if (depth > effective_max_nesting_depth(limits)) {
        return std::unexpected(
            container_error(ErrorCategory::malformed_property,
                            "Container type tree nesting exceeds the depth limit", offset,
                            "container.type", "maximum-depth"));
    }
    if (type.name == "ArrayProperty" || type.name == "SetProperty" ||
        type.name == "OptionalProperty") {
        if (type.children.size() != 1U && !(type.legacy && type.children.empty())) {
            return std::unexpected(container_error(ErrorCategory::malformed_property,
                                                   "Container type tree must have one child type",
                                                   offset, "container.type", "children=1"));
        }
    } else if (type.name == "MapProperty") {
        if (type.children.size() != 2U && !(type.legacy && type.children.empty())) {
            return std::unexpected(container_error(ErrorCategory::malformed_property,
                                                   "Map type tree must have two child types",
                                                   offset, "container.type", "children=2"));
        }
    } else if (type.name == "ByteProperty") {
        if (type.children.size() > 1U) {
            return std::unexpected(container_error(ErrorCategory::malformed_property,
                                                   "ByteProperty type tree has too many children",
                                                   offset, "container.type", "children<=1"));
        }
        if (type.children.size() == 1U) {
            const Status path = validate_enum_type_path(type.children.front(), offset);
            if (!path) {
                return path;
            }
        }
    } else if (type.name == "EnumProperty") {
        if (!type.legacy) {
            if (type.children.size() != 2U) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_property,
                               "EnumProperty type tree does not have two children",
                               GContainerSection, offset));
            }
            const Status path = validate_enum_type_path(type.children[0], offset);
            if (!path) {
                return path;
            }
            if (!is_enum_underlying_type(type.children[1])) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_property,
                               "EnumProperty underlying type tree child is not an integral type",
                               GContainerSection, offset));
            }
        } else {
            if (type.children.size() > 2U) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "Legacy EnumProperty has too many type children",
                                                  GContainerSection, offset));
            }
            if (type.children.size() == 2U && !is_enum_underlying_type(type.children[1])) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_property,
                               "EnumProperty underlying type tree child is not an integral type",
                               GContainerSection, offset));
            }
        }
    } else if (type.name == "StructProperty") {
        if (type.children.size() > 2U || (!type.legacy && type.children.empty())) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "StructProperty type tree must have one or two "
                                              "child types",
                                              GContainerSection, offset));
        }
    } else if (is_plain_leaf_type(type.name) && !type.children.empty()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Leaf property type tree must not have child types",
                                          GContainerSection, offset));
    }
    for (const PropertyTypeSpec& child : type.children) {
        const Status validated = validate_type_shape(child, offset, depth + 1U, limits);
        if (!validated) {
            return validated;
        }
    }
    return {};
}

/** True when a container schema can be decoded without schema guessing. */
bool type_supported(const PropertyTypeSpec& type) {
    if (type.name == "ArrayProperty" || type.name == "SetProperty" ||
        type.name == "OptionalProperty") {
        if (type.children.size() != 1U) {
            return false;
        }
        if (type.name == "OptionalProperty" && type.legacy) {
            // The legacy optional inner property tag supplies the actual inner
            // type (including enum/byte distinction); the outer tag only names
            // the declared inner type for conversion and display.
            return true;
        }
        return type_supported(type.children[0]);
    }
    if (type.name == "MapProperty") {
        if (type.children.size() != 2U) {
            return false;
        }
        return type_supported(type.children[0]) && type_supported(type.children[1]);
    }
    if (type.name == "StructProperty") {
        if (type.children.empty() || type.children.size() > 2U) {
            return type.legacy;
        }
        return true;
    }
    if (type.name == "ByteProperty") {
        if (type.legacy && type.children.empty()) {
            return false;
        }
        return type.children.size() <= 1U;
    }
    if (type.name == "EnumProperty") {
        if (!type.children.empty() && type.children.size() != 2U) {
            return false;
        }
        return type.legacy || type.children.size() == 2U;
    }
    if (is_plain_leaf_type(type.name)) {
        return type.children.empty();
    }
    return false;
}

/** Reads a signed container count and validates it against remaining bytes. */
ValueResult<std::int32_t> read_count(DecodeState& state, BinaryReader& reader,
                                     std::uint64_t base_offset, std::uint64_t min_element_bytes,
                                     bool allow_replace) {
    const std::uint64_t offset = base_offset + reader.position();
    std::int32_t count = 0;
    const Status read = reader.read_i32(count);
    if (!read) {
        Error error = normalize_value_error(read.error());
        error.path = "container.count";
        error.limit = "int32";
        return std::unexpected(std::move(error));
    }
    if (count == GReplaceMapSentinel && allow_replace) {
        return count;
    }
    if (count < 0) {
        return std::unexpected(container_error(ErrorCategory::malformed_property,
                                               "Container count is negative", offset,
                                               "container.count", "minimum=0"));
    }
    const std::uint64_t unsigned_count = static_cast<std::uint64_t>(count);
    if (unsigned_count > state.limits.max_container_elements) {
        return std::unexpected(container_error(
            ErrorCategory::malformed_property, "Container count exceeds configured limits", offset,
            "container.count", "maximum=" + std::to_string(state.limits.max_container_elements)));
    }
    if (min_element_bytes > 0U && unsigned_count > reader.remaining() / min_element_bytes) {
        return std::unexpected(container_error(ErrorCategory::malformed_property,
                                               "Container count exceeds remaining bytes", offset,
                                               "container.count", "remaining-bytes"));
    }
    return count;
}

/** Creates and attaches a named override section container node. */
ValueResult<std::uint32_t> create_section_node(DecodeState& state, std::uint32_t parent,
                                               std::uint32_t kind, std::uint32_t role,
                                               std::string_view name, std::string_view type_name) {
    const ValueResult<std::uint32_t> node = state.create_node(parent, kind, role, 0);
    if (!node) {
        return std::unexpected(node.error());
    }
    Status status = state.set_text(state.doc.nodes[*node].property_name_text, name);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = state.set_type_text(*node, type_name);
    if (!status) {
        return std::unexpected(status.error());
    }
    state.attach_child(parent, *node);
    return *node;
}

/** Decodes one bare element and attaches it to parent. */
Status decode_element(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                      const PropertyTypeSpec& spec, std::uint32_t parent, std::uint32_t role,
                      std::size_t depth) {
    const ValueResult<std::uint32_t> child = decode_typed_value(
        state, reader, base_offset, spec, parent, role, depth + 1U, true, nullptr);
    if (!child) {
        return std::unexpected(child.error());
    }
    state.attach_child(parent, *child);
    return {};
}

/** Decodes a count-prefixed element array used by override record sections. */
Status decode_section_elements(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                               const PropertyTypeSpec& spec, std::uint32_t parent,
                               std::uint32_t role, std::string_view name, std::size_t depth) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::int32_t> count =
        read_count(state, reader, base_offset, GMinElementWire, false);
    if (!count) {
        return std::unexpected(count.error());
    }
    const ValueResult<std::uint32_t> section =
        create_section_node(state, parent, UASSET_VALUE_ARRAY, role, name, "Array");
    if (!section) {
        return std::unexpected(section.error());
    }
    state.doc.nodes[*section].element_count = static_cast<std::uint64_t>(*count);
    for (std::int32_t index = 0; index < *count; ++index) {
        const Status element = decode_element(state, reader, base_offset, spec, *section,
                                              UASSET_VALUE_ROLE_ELEMENT, depth);
        if (!element) {
            return element;
        }
    }
    state.finish_value(*section, start, base_offset + reader.position() - start);
    return {};
}

/** Decodes one override-mode map pair section. */
Status decode_map_pair_section(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                               const PropertyTypeSpec& key_type, const PropertyTypeSpec& value_type,
                               std::uint32_t parent, std::uint32_t role, std::string_view name,
                               std::uint64_t min_pair_bytes, std::size_t depth) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::int32_t> count =
        read_count(state, reader, base_offset, min_pair_bytes, false);
    if (!count) {
        return std::unexpected(count.error());
    }
    const ValueResult<std::uint32_t> section =
        create_section_node(state, parent, UASSET_VALUE_MAP, role, name, "Map");
    if (!section) {
        return std::unexpected(section.error());
    }
    state.doc.nodes[*section].element_count = static_cast<std::uint64_t>(*count);
    for (std::int32_t index = 0; index < *count; ++index) {
        const std::uint64_t pair_start = base_offset + reader.position();
        const ValueResult<std::uint32_t> pair =
            state.create_node(*section, UASSET_VALUE_MAP_PAIR, UASSET_VALUE_ROLE_MAP_ENTRY, 0);
        if (!pair) {
            return std::unexpected(pair.error());
        }
        const Status key = decode_element(state, reader, base_offset, key_type, *pair,
                                          UASSET_VALUE_ROLE_MAP_KEY, depth);
        if (!key) {
            return key;
        }
        const Status value = decode_element(state, reader, base_offset, value_type, *pair,
                                            UASSET_VALUE_ROLE_MAP_VALUE, depth);
        if (!value) {
            return value;
        }
        state.finish_value(*pair, pair_start, base_offset + reader.position() - pair_start);
        state.attach_child(*section, *pair);
    }
    state.finish_value(*section, start, base_offset + reader.position() - start);
    return {};
}

/** Decodes an override-mode ArrayProperty record. */
ValueResult<std::uint32_t> decode_override_array(DecodeState& state, BinaryReader& reader,
                                                 std::uint64_t base_offset,
                                                 const PropertyTypeSpec& inner,
                                                 std::uint32_t parent, std::uint32_t role,
                                                 std::size_t depth) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, UASSET_VALUE_ARRAY, role, UASSET_VALUE_FLAG_OVERRIDE_RECORD);
    if (!created) {
        return std::unexpected(created.error());
    }
    const std::uint32_t root = *created;
    const ValueResult<std::int32_t> replaced =
        read_count(state, reader, base_offset, GMinElementWire, true);
    if (!replaced) {
        return std::unexpected(replaced.error());
    }
    if (*replaced >= 0) {
        const std::uint64_t section_start = base_offset + reader.position();
        const ValueResult<std::uint32_t> section = create_section_node(
            state, root, UASSET_VALUE_ARRAY, UASSET_VALUE_ROLE_OVERRIDE_REPLACED, "Replaced", "Array");
        if (!section) {
            return std::unexpected(section.error());
        }
        state.doc.nodes[*section].element_count = static_cast<std::uint64_t>(*replaced);
        for (std::int32_t index = 0; index < *replaced; ++index) {
            const Status element = decode_element(state, reader, base_offset, inner, *section,
                                                  UASSET_VALUE_ROLE_ELEMENT, depth);
            if (!element) {
                return std::unexpected(element.error());
            }
        }
        state.finish_value(*section, section_start,
                           base_offset + reader.position() - section_start);
        state.finish_value(root, start, base_offset + reader.position() - start);
        return root;
    }
    Status status = decode_section_elements(state, reader, base_offset, inner, root,
                                            UASSET_VALUE_ROLE_OVERRIDE_REMOVED, "Removed", depth);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = decode_section_elements(state, reader, base_offset, inner, root,
                                     UASSET_VALUE_ROLE_OVERRIDE_MODIFIED, "Modified", depth);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (state.versions.ue5_at_least(ue5_version::kOsSubObjectShadowSerialization)) {
        status = decode_section_elements(state, reader, base_offset, inner, root,
                                         UASSET_VALUE_ROLE_OVERRIDE_SHADOWED, "Shadowed", depth);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    status = decode_section_elements(state, reader, base_offset, inner, root,
                                     UASSET_VALUE_ROLE_OVERRIDE_ADDED, "Added", depth);
    if (!status) {
        return std::unexpected(status.error());
    }
    state.finish_value(root, start, base_offset + reader.position() - start);
    return root;
}

/** Decodes an override-mode MapProperty record. */
ValueResult<std::uint32_t>
decode_override_map(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                    const PropertyTypeSpec& key_type, const PropertyTypeSpec& value_type,
                    std::uint32_t parent, std::uint32_t role, std::size_t depth) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, UASSET_VALUE_MAP, role, UASSET_VALUE_FLAG_OVERRIDE_RECORD);
    if (!created) {
        return std::unexpected(created.error());
    }
    const std::uint32_t root = *created;
    const ValueResult<std::int32_t> replaced =
        read_count(state, reader, base_offset, GMinMapPairWire, true);
    if (!replaced) {
        return std::unexpected(replaced.error());
    }
    if (*replaced >= 0) {
        const std::uint64_t section_start = base_offset + reader.position();
        const ValueResult<std::uint32_t> section = create_section_node(
            state, root, UASSET_VALUE_MAP, UASSET_VALUE_ROLE_OVERRIDE_REPLACED, "Replaced", "Map");
        if (!section) {
            return std::unexpected(section.error());
        }
        state.doc.nodes[*section].element_count = static_cast<std::uint64_t>(*replaced);
        for (std::int32_t index = 0; index < *replaced; ++index) {
            const std::uint64_t pair_start = base_offset + reader.position();
            const ValueResult<std::uint32_t> pair =
                state.create_node(*section, UASSET_VALUE_MAP_PAIR, UASSET_VALUE_ROLE_MAP_ENTRY, 0);
            if (!pair) {
                return std::unexpected(pair.error());
            }
            const Status key = decode_element(state, reader, base_offset, key_type, *pair,
                                              UASSET_VALUE_ROLE_MAP_KEY, depth);
            if (!key) {
                return std::unexpected(key.error());
            }
            const Status value = decode_element(state, reader, base_offset, value_type, *pair,
                                                UASSET_VALUE_ROLE_MAP_VALUE, depth);
            if (!value) {
                return std::unexpected(value.error());
            }
            state.finish_value(*pair, pair_start, base_offset + reader.position() - pair_start);
            state.attach_child(*section, *pair);
        }
        state.finish_value(*section, section_start,
                           base_offset + reader.position() - section_start);
        state.finish_value(root, start, base_offset + reader.position() - start);
        return root;
    }
    Status status = decode_section_elements(state, reader, base_offset, key_type, root,
                                            UASSET_VALUE_ROLE_OVERRIDE_REMOVED, "Removed", depth);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = decode_map_pair_section(state, reader, base_offset, key_type, value_type, root,
                                     UASSET_VALUE_ROLE_OVERRIDE_MODIFIED, "Modified", GMinMapPairWire,
                                     depth);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (state.versions.ue5_at_least(ue5_version::kOsSubObjectShadowSerialization)) {
        status = decode_map_pair_section(state, reader, base_offset, key_type, value_type, root,
                                         UASSET_VALUE_ROLE_OVERRIDE_SHADOWED, "Shadowed",
                                         GMinMapPairWire, depth);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    status = decode_map_pair_section(state, reader, base_offset, key_type, value_type, root,
                                     UASSET_VALUE_ROLE_OVERRIDE_ADDED, "Added", GMinMapPairWire, depth);
    if (!status) {
        return std::unexpected(status.error());
    }
    state.finish_value(root, start, base_offset + reader.position() - start);
    return root;
}

/** Decodes a standard ArrayProperty record. */
ValueResult<std::uint32_t> decode_array(DecodeState& state, BinaryReader& reader,
                                        std::uint64_t base_offset, const PropertyTypeSpec& type,
                                        std::uint32_t parent, std::uint32_t role, std::size_t depth,
                                        const TaggedPropertyTag* source_tag) {
    if (type.children.size() != 1U) {
        if (type.legacy && type.children.empty()) {
            return std::unexpected(container_error(
                ErrorCategory::schema_unresolved, "Legacy ArrayProperty inner type requires schema",
                base_offset + reader.position(), "container.type", "legacy-inner-type-required"));
        }
        return std::unexpected(container_error(
            ErrorCategory::malformed_property, "ArrayProperty type tree must have one child type",
            base_offset + reader.position(), "container.type", "children=1"));
    }
    const PropertyTypeSpec& inner = type.children.front();
    const bool override_mode = source_tag != nullptr && source_tag->has_overridable_information &&
                               source_tag->experimental_overridable_logic;
    if (override_mode) {
        return decode_override_array(state, reader, base_offset, inner, parent, role, depth);
    }
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::int32_t> count =
        read_count(state, reader, base_offset, GMinElementWire, false);
    if (!count) {
        return std::unexpected(count.error());
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, UASSET_VALUE_ARRAY, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    state.doc.nodes[*created].element_count = static_cast<std::uint64_t>(*count);
    const bool legacy_inner_tag =
        !state.versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName) &&
        state.versions.ue4_at_least(ue4_version::kInnerArrayTagInfo) &&
        inner.name == "StructProperty";
    if (legacy_inner_tag) {
        Diagnostics diagnostics;
        ValueResult<TaggedPropertyTag> inner_tag = parse_single_legacy_property_tag(
            reader, state.versions, state.package.names, state.limits, diagnostics);
        if (!inner_tag) {
            return std::unexpected(normalize_value_error(inner_tag.error()));
        }
        state.diagnostics.merge(diagnostics);
        if (inner_tag->root_type_name != "StructProperty") {
            return std::unexpected(
                make_error(ErrorCategory::malformed_property,
                           "Legacy array inner tag does not describe a StructProperty",
                           GContainerSection, base_offset + reader.position()));
        }
        const ValueResult<PropertyTypeSpec> inner_type =
            build_property_type_spec(state.package, *inner_tag);
        if (!inner_type) {
            return std::unexpected(inner_type.error());
        }
        if (!inner_tag->has_value_bytes || inner_tag->value_size > reader.remaining()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Legacy array inner tag size exceeds value region",
                                              GContainerSection, base_offset + reader.position()));
        }
        const std::uint64_t elements_offset = base_offset + reader.position();
        ValueResult<BinaryReader> elements = reader.subreader(inner_tag->value_size);
        if (!elements) {
            return std::unexpected(normalize_value_error(elements.error()));
        }
        for (std::int32_t index = 0; index < *count; ++index) {
            const Status element = decode_element(state, *elements, elements_offset, *inner_type,
                                                  *created, UASSET_VALUE_ROLE_ELEMENT, depth);
            if (!element) {
                return std::unexpected(element.error());
            }
        }
        if (!elements->at_end()) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_property,
                           "Legacy array inner tag has bytes after its declared elements",
                           GContainerSection, elements_offset + elements->position()));
        }
        state.finish_value(*created, start, base_offset + reader.position() - start);
        return *created;
    }
    for (std::int32_t index = 0; index < *count; ++index) {
        const Status element = decode_element(state, reader, base_offset, inner, *created,
                                              UASSET_VALUE_ROLE_ELEMENT, depth);
        if (!element) {
            return std::unexpected(element.error());
        }
    }
    state.finish_value(*created, start, base_offset + reader.position() - start);
    return *created;
}

/** Decodes a SetProperty removal/presence pair of element arrays. */
ValueResult<std::uint32_t> decode_set(DecodeState& state, BinaryReader& reader,
                                      std::uint64_t base_offset, const PropertyTypeSpec& type,
                                      std::uint32_t parent, std::uint32_t role, std::size_t depth) {
    if (type.children.size() != 1U) {
        if (type.legacy && type.children.empty()) {
            return std::unexpected(container_error(
                ErrorCategory::schema_unresolved, "Legacy SetProperty element type requires schema",
                base_offset + reader.position(), "container.type", "legacy-element-type-required"));
        }
        return std::unexpected(container_error(
            ErrorCategory::malformed_property, "SetProperty type tree must have one child type",
            base_offset + reader.position(), "container.type", "children=1"));
    }
    const PropertyTypeSpec& element = type.children.front();
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::int32_t> removals =
        read_count(state, reader, base_offset, GMinElementWire, false);
    if (!removals) {
        return std::unexpected(removals.error());
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, UASSET_VALUE_SET, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    for (std::int32_t index = 0; index < *removals; ++index) {
        const Status child = decode_element(state, reader, base_offset, element, *created,
                                            UASSET_VALUE_ROLE_SET_REMOVAL, depth);
        if (!child) {
            return std::unexpected(child.error());
        }
    }
    const ValueResult<std::int32_t> elements =
        read_count(state, reader, base_offset, GMinElementWire, false);
    if (!elements) {
        return std::unexpected(elements.error());
    }
    state.doc.nodes[*created].element_count = static_cast<std::uint64_t>(*elements);
    for (std::int32_t index = 0; index < *elements; ++index) {
        const Status child = decode_element(state, reader, base_offset, element, *created,
                                            UASSET_VALUE_ROLE_SET_ELEMENT, depth);
        if (!child) {
            return std::unexpected(child.error());
        }
    }
    state.finish_value(*created, start, base_offset + reader.position() - start);
    return *created;
}

/** Decodes a standard MapProperty record. */
ValueResult<std::uint32_t> decode_map(DecodeState& state, BinaryReader& reader,
                                      std::uint64_t base_offset, const PropertyTypeSpec& type,
                                      std::uint32_t parent, std::uint32_t role, std::size_t depth,
                                      const TaggedPropertyTag* source_tag) {
    if (type.children.size() != 2U) {
        if (type.legacy && type.children.empty()) {
            return std::unexpected(container_error(
                ErrorCategory::schema_unresolved,
                "Legacy MapProperty key/value types require schema",
                base_offset + reader.position(), "container.type", "legacy-key-value-required"));
        }
        return std::unexpected(container_error(
            ErrorCategory::malformed_property, "MapProperty type tree must have two child types",
            base_offset + reader.position(), "container.type", "children=2"));
    }
    const PropertyTypeSpec& key_type = type.children[0];
    const PropertyTypeSpec& value_type = type.children[1];
    const bool override_mode = source_tag != nullptr && source_tag->has_overridable_information &&
                               source_tag->experimental_overridable_logic;
    if (override_mode) {
        return decode_override_map(state, reader, base_offset, key_type, value_type, parent, role,
                                   depth);
    }
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::int32_t> removals =
        read_count(state, reader, base_offset, GMinElementWire, true);
    if (!removals) {
        return std::unexpected(removals.error());
    }
    const std::uint32_t flags =
        *removals == GReplaceMapSentinel
            ? static_cast<std::uint32_t>(UASSET_VALUE_FLAG_MAP_REPLACES_DEFAULTS)
            : 0U;
    const ValueResult<std::uint32_t> created = state.create_node(parent, UASSET_VALUE_MAP, role, flags);
    if (!created) {
        return std::unexpected(created.error());
    }
    if (*removals >= 0) {
        for (std::int32_t index = 0; index < *removals; ++index) {
            const Status child = decode_element(state, reader, base_offset, key_type, *created,
                                                UASSET_VALUE_ROLE_MAP_REMOVAL, depth);
            if (!child) {
                return std::unexpected(child.error());
            }
        }
    }
    const ValueResult<std::int32_t> entries =
        read_count(state, reader, base_offset, GMinMapPairWire, false);
    if (!entries) {
        return std::unexpected(entries.error());
    }
    state.doc.nodes[*created].element_count = static_cast<std::uint64_t>(*entries);
    for (std::int32_t index = 0; index < *entries; ++index) {
        const std::uint64_t pair_start = base_offset + reader.position();
        const ValueResult<std::uint32_t> pair =
            state.create_node(*created, UASSET_VALUE_MAP_PAIR, UASSET_VALUE_ROLE_MAP_ENTRY, 0);
        if (!pair) {
            return std::unexpected(pair.error());
        }
        const Status key = decode_element(state, reader, base_offset, key_type, *pair,
                                          UASSET_VALUE_ROLE_MAP_KEY, depth);
        if (!key) {
            return std::unexpected(key.error());
        }
        const Status value = decode_element(state, reader, base_offset, value_type, *pair,
                                            UASSET_VALUE_ROLE_MAP_VALUE, depth);
        if (!value) {
            return std::unexpected(value.error());
        }
        state.finish_value(*pair, pair_start, base_offset + reader.position() - pair_start);
        state.attach_child(*created, *pair);
    }
    state.finish_value(*created, start, base_offset + reader.position() - start);
    return *created;
}

} // namespace

ValueResult<std::uint32_t>
decode_container_value(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                       const PropertyTypeSpec& type, std::uint32_t parent, std::uint32_t role,
                       std::size_t depth, const TaggedPropertyTag* source_tag) {
    const Status shape =
        validate_type_shape(type, base_offset + reader.position(), 0U, state.limits);
    if (!shape) {
        return std::unexpected(shape.error());
    }
    if (!type_supported(type)) {
        return std::unexpected(container_error(
            ErrorCategory::schema_unresolved, "Container type tree contains an unsupported type",
            base_offset + reader.position(), "container.type", "supported-child-types"));
    }
    if (type.name == "ArrayProperty") {
        return decode_array(state, reader, base_offset, type, parent, role, depth, source_tag);
    }
    if (type.name == "SetProperty") {
        return decode_set(state, reader, base_offset, type, parent, role, depth);
    }
    if (type.name == "MapProperty") {
        return decode_map(state, reader, base_offset, type, parent, role, depth, source_tag);
    }
    if (type.name == "OptionalProperty") {
        return decode_optional_value(state, reader, base_offset, type, parent, role, depth);
    }
    return std::unexpected(
        container_error(ErrorCategory::schema_unresolved, "Unsupported container property type",
                        base_offset + reader.position(), "container.type",
                        "ArrayProperty|SetProperty|MapProperty|OptionalProperty"));
}

} // namespace libuasset::value_detail
