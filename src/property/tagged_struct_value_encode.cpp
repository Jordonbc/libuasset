// SPDX-License-Identifier: MPL-2.0

#include "property/tagged_struct_value_encode.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package_tables.h"
#include "property/modern_container_field_wire.h"
#include "property/numeric_scalar_codec.h"
#include "property/tagged_stream_writer.h"

namespace libuasset::tagged_struct_detail {
namespace {

constexpr const char* GSection = "tagged-struct-writer";
constexpr std::size_t GMaxDepth = GMaxTaggedStructDepth;
constexpr std::size_t GMaxFields = GMaxTaggedStructFields;
constexpr std::size_t GMaxBytes = GMaxTaggedStructBytes;
constexpr std::size_t GNameBytes = 8U;
constexpr std::size_t GNodeBytes = 12U;

static_assert(GMaxBytes < static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()));

using FieldIdentity = std::tuple<std::string, std::int32_t, std::int32_t>;

Error tagged_error(ErrorCategory category, const char* message) {
    return make_error(category, message, GSection);
}

Error with_section(Error error) {
    error.section = GSection;
    return error;
}

bool is_object_family(std::string_view name) noexcept {
    return name == "ObjectProperty" || name == "ClassProperty" || name == "WeakObjectProperty" ||
           name == "LazyObjectProperty" || name == "InterfaceProperty";
}

TypeNameNode type_node(NameRef name, std::int32_t child_count) {
    TypeNameNode node;
    node.name = name;
    node.inner_count = child_count;
    node.children.reserve(child_count > 0 ? static_cast<std::size_t>(child_count) : 0U);
    return node;
}

/** Builds a recursive type-name tree from the prefix-order typed container nodes. */
TypeNameNode container_type_tree(std::span<const container_detail::ModernContainerTypeNode> nodes,
                                 std::size_t& cursor) {
    TypeNameNode result = type_node(nodes[cursor].name, nodes[cursor].inner_count);
    ++cursor;
    for (std::int32_t i = 0; i < result.inner_count; ++i) {
        result.children.push_back(container_type_tree(nodes, cursor));
    }
    return result;
}

/** Validates caller data before each append and emits one temporary stream.
 * Recursive nested payloads are appended once, and each nested tag's Size slot
 * is backpatched through the shared property-tag writer. */
class Encoder {
  public:
    Encoder(const Package& package, NameRef none)
        : package(package),
          max_depth(bounded_limit(effective_max_nesting_depth(package.limits), GMaxDepth)),
          max_fields(bounded_limit(effective_max_value_nodes(package.limits), GMaxFields)),
          context{&this->package, nullptr}, terminator(none) {}

    Status fields(std::span<const ValueField> input, std::size_t depth) {
        if (depth > max_depth)
            return std::unexpected(bounded_limit_error(ErrorCategory::invalid_argument,
                                                       "Tagged struct exceeds nesting limit",
                                                       GSection, "struct.depth", max_depth));
        if (input.size() > max_fields - used_fields)
            return std::unexpected(bounded_limit_error(ErrorCategory::invalid_argument,
                                                       "Tagged struct exceeds field limit",
                                                       GSection, "struct.fields", max_fields));
        if (!input.empty() && input.data() == nullptr)
            return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                "Missing tagged struct field records"));

        std::set<FieldIdentity> seen;
        for (const ValueField& field : input) {
            const Status status = emit(field, depth, seen);
            if (!status)
                return status;
        }
        if (!within_budget(GNameBytes))
            return std::unexpected(
                tagged_error(ErrorCategory::invalid_argument, "Tagged struct exceeds byte limit"));
        BinaryWriter writer(package.byte_swapped);
        writer.write_name_ref(terminator);
        out.insert(out.end(), writer.view().begin(), writer.view().end());
        return {};
    }

    [[nodiscard]] std::vector<std::uint8_t> take() && noexcept {
        return std::move(out);
    }

  private:
    /** Validates and emits either one field or a fixed-size static array. */
    Status emit(const ValueField& field, std::size_t depth, std::set<FieldIdentity>& seen) {
        if (field.kind != FieldKind::static_array)
            return emit_one(field, depth, seen);
        const ValueStaticArray& array = field.static_array;
        if (!array.valid || array.elements.empty() || array.first_array_index < 0)
            return std::unexpected(
                tagged_error(ErrorCategory::invalid_argument, "Invalid static array descriptor"));
        if (array.elements.size() > max_fields - used_fields)
            return std::unexpected(bounded_limit_error(ErrorCategory::invalid_argument,
                                                       "Tagged struct exceeds field limit",
                                                       GSection, "struct.fields", max_fields));
        std::vector<ValueField> elements = array.elements;
        for (std::size_t i = 0; i < elements.size(); ++i) {
            ValueField& element = elements[i];
            if (element.kind == FieldKind::static_array)
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument,
                                 "Nested static array descriptors are not allowed"));
            if (element.array_index != 0 || element.property_guid_words != nullptr ||
                element.name.index != field.name.index ||
                element.name.number != field.name.number ||
                element.type_name.index != field.type_name.index ||
                element.type_name.number != field.type_name.number ||
                element.kind != array.elements[0].kind)
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument,
                                 "Static array elements must share identity, kind and metadata"));
            element.array_index = array.first_array_index + static_cast<std::int32_t>(i);
            ++used_fields;
            const Status recorded = record_field(element, seen);
            if (!recorded)
                return recorded;
            const Status status = one(element, depth);
            if (!status)
                return status;
        }
        return {};
    }

    /** Validates and emits one field record. */
    Status emit_one(const ValueField& field, std::size_t depth, std::set<FieldIdentity>& seen) {
        if (used_fields >= max_fields)
            return std::unexpected(bounded_limit_error(ErrorCategory::invalid_argument,
                                                       "Tagged struct exceeds field limit",
                                                       GSection, "struct.fields", max_fields));
        ++used_fields;
        const Status recorded = record_field(field, seen);
        if (!recorded)
            return recorded;
        return one(field, depth);
    }

    /** Checks field identity and duplicate occurrence within one list. */
    Status record_field(const ValueField& field, std::set<FieldIdentity>& seen) {
        if (!metadata_name(package, field.name) || field.array_index < 0)
            return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                "Invalid field FName or array index"));
        ValueResult<std::string> text = package.names.resolve_utf8({field.name.index, 0});
        if (!text || text->empty())
            return std::unexpected(
                tagged_error(ErrorCategory::invalid_argument, "Field name must not be empty"));
        ascii_lower(*text);
        if (!seen.emplace(std::move(*text), field.name.number, field.array_index).second)
            return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                "Duplicate field and array occurrence"));
        return {};
    }

    bool within_budget(std::size_t additional) const noexcept {
        return out.size() <= GMaxBytes && additional <= GMaxBytes - out.size();
    }

    /** Validates the full typed field before adding it to the enclosing stream budget. */
    Status prepare_container(const ValueField& field, std::size_t depth, std::size_t extra,
                             container_detail::ModernContainerFieldWire& wire) {
        const std::size_t remaining_types = max_depth - depth + 1U;
        const std::size_t remaining_nodes = max_fields - used_fields;
        if (!field.container || field.container->schema.size() < 2U ||
            field.container->nodes.empty() ||
            field.container->schema.size() != field.container->type_names.size()) {
            return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                "Missing typed container field descriptor"));
        }
        const std::size_t tag_fixed_bytes =
            GNameBytes + sizeof(std::int32_t) + sizeof(std::uint8_t);
        if (field.container->schema.size() > remaining_types ||
            field.container->nodes.size() > remaining_nodes ||
            !within_budget(tag_fixed_bytes + extra)) {
            return std::unexpected(
                bounded_limit_error(ErrorCategory::unsupported_operation,
                                    "Typed container field exceeds the enclosing struct budget",
                                    GSection, "container.nodes", remaining_nodes));
        }

        const NameRef root = field.container->type_names[0];
        if (root.index != field.type_name.index || root.number != field.type_name.number)
            return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                "Container root type FName disagrees with field"));
        const std::size_t tag_wire_bytes =
            tag_fixed_bytes + field.container->schema.size() * GNodeBytes + extra;
        const std::size_t remaining_wire = GMaxBytes - out.size() - tag_wire_bytes;
        const ValueResult<container_detail::ModernContainerFieldWire> prepared =
            container_detail::prepare_modern_container_field(
                package, field.container->schema, field.container->type_names,
                field.container->nodes, {remaining_types, remaining_nodes, remaining_wire});
        if (!prepared)
            return std::unexpected(with_section(prepared.error()));
        wire = std::move(*prepared);
        used_fields += field.container->nodes.size();
        return {};
    }

    Status one(const ValueField& field, std::size_t depth) {
        std::array<uint8_t, sizeof(uint64_t)> scalar{};
        std::size_t value_bytes = 0U;
        const ValueChildren* nested = nullptr;
        container_detail::ModernContainerFieldWire container;
        std::vector<uint8_t> variable_bytes;
        std::span<const uint8_t> value;
        const std::size_t extra = (field.array_index != 0 ? sizeof(int32_t) : 0U) +
                                  (field.property_guid_words ? 4U * sizeof(uint32_t) : 0U);
        PropertyTagDescriptor descriptor{};
        descriptor.name = field.name;
        descriptor.has_array_index = field.array_index != 0;
        descriptor.array_index = field.array_index;
        descriptor.has_property_guid = field.property_guid_words != nullptr;
        switch (field.kind) {
        case FieldKind::numeric: {
            const NumericType* type = numeric_type(field.numeric.kind);
            if (!type || !matches(package, field.type_name, type->name))
                return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                    "Numeric field does not match its type FName"));
            value_bytes = type->width;
            const Status status =
                encode_numeric_scalar(*type, package.byte_swapped, field.numeric,
                                      std::span<std::uint8_t>(scalar).first(value_bytes));
            if (!status)
                return std::unexpected(with_section(status.error()));
            descriptor.type_tree = type_node(field.type_name, 0);
            value = std::span<const uint8_t>(scalar).first(value_bytes);
            break;
        }
        case FieldKind::boolean:
            if (!matches(package, field.type_name, "BoolProperty") || field.boolean > 1)
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument, "Invalid plain BoolProperty"));
            descriptor.bool_true = field.boolean != 0U;
            descriptor.type_tree = type_node(field.type_name, 0);
            break;
        case FieldKind::name:
            if (!matches(package, field.type_name, "NameProperty") ||
                !name_exists(package, field.name_value))
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument, "Invalid plain NameProperty"));
            value_bytes = GNameBytes;
            variable_bytes.resize(GNameBytes);
            {
                BinaryWriter name_writer(package.byte_swapped);
                name_writer.write_name_ref(field.name_value);
                std::memcpy(variable_bytes.data(), name_writer.view().data(), GNameBytes);
            }
            descriptor.type_tree = type_node(field.type_name, 0);
            value = variable_bytes;
            break;
        case FieldKind::structure: {
            if (!matches(package, field.type_name, "StructProperty"))
                return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                    "Nested field requires StructProperty"));
            nested = &field.children;
            if (!metadata_name(package, nested->struct_name) || nested->outers.empty() ||
                nested->outers.size() > max_depth ||
                (nested->type_guid && !type_guid_name(package, *nested->type_guid)))
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument,
                                 "Invalid explicit struct identity or type GUID"));
            for (const NameRef outer : nested->outers)
                if (!metadata_name(package, outer))
                    return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                        "Invalid explicit struct outer path"));
            if (depth == max_depth ||
                std::find(active.begin(), active.begin() + static_cast<ptrdiff_t>(depth),
                          field.identity) != active.begin() + static_cast<ptrdiff_t>(depth))
                return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                    "Recursive struct cycle or nesting limit"));
            descriptor.type_tree = type_node(field.type_name, nested->type_guid ? 2 : 1);
            descriptor.type_tree.children.push_back(
                type_node(nested->struct_name, static_cast<std::int32_t>(nested->outers.size())));
            for (const NameRef outer : nested->outers)
                descriptor.type_tree.children[0].children.push_back(type_node(outer, 0));
            if (nested->type_guid)
                descriptor.type_tree.children.push_back(type_node(*nested->type_guid, 0));
            break;
        }
        case FieldKind::container: {
            const Status status = prepare_container(field, depth, extra, container);
            if (!status)
                return status;
            value = container.value();
            value_bytes = value.size();
            std::size_t cursor = 0U;
            descriptor.type_tree = container_type_tree(container.type, cursor);
            break;
        }
        case FieldKind::byte:
            if (!matches(package, field.type_name, "ByteProperty"))
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument,
                                 "Plain ByteProperty field requires ByteProperty type"));
            variable_bytes.push_back(field.boolean);
            value_bytes = 1U;
            descriptor.type_tree = type_node(field.type_name, 0);
            value = variable_bytes;
            break;
        case FieldKind::enum_name: {
            const ValueEnum* enum_descriptor = field.enum_value ? &*field.enum_value : nullptr;
            if (enum_descriptor == nullptr || !name_exists(package, enum_descriptor->entry_value) ||
                !metadata_name(package, enum_descriptor->enum_path))
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument,
                                 "Enum field requires value, enum path and type"));
            const ValueResult<std::string> type_text =
                package.names.resolve_utf8({field.type_name.index, field.type_name.number});
            if (!type_text)
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument, "Enum type FName is unresolved"));
            bool enum_path_named = false;
            const bool is_enum = *type_text == "EnumProperty";
            if (is_enum) {
                const ValueResult<std::string> underlying =
                    package.names.resolve_utf8({enum_descriptor->underlying_type.index,
                                                enum_descriptor->underlying_type.number});
                enum_path_named =
                    underlying &&
                    (*underlying == "IntProperty" || *underlying == "Int8Property" ||
                     *underlying == "Int16Property" || *underlying == "Int64Property" ||
                     *underlying == "UInt16Property" || *underlying == "UInt32Property" ||
                     *underlying == "UInt64Property" || *underlying == "ByteProperty");
                descriptor.type_tree = type_node(field.type_name, 2);
            } else if (*type_text == "ByteProperty") {
                enum_path_named = true;
                descriptor.type_tree = type_node(field.type_name, 1);
            }
            if (!enum_path_named)
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument,
                                 "Enum field requires EnumProperty or ByteProperty type and path"));
            descriptor.type_tree.children.push_back(type_node(enum_descriptor->enum_path, 0));
            if (is_enum)
                descriptor.type_tree.children.push_back(
                    type_node(enum_descriptor->underlying_type, 0));
            BinaryWriter name_writer(package.byte_swapped);
            name_writer.write_name_ref(enum_descriptor->entry_value);
            variable_bytes.assign(name_writer.view().begin(), name_writer.view().end());
            value_bytes = GNameBytes;
            value = variable_bytes;
            break;
        }
        case FieldKind::object_ref: {
            const ValueResult<std::string> type_text =
                package.names.resolve_utf8({field.type_name.index, field.type_name.number});
            if (!type_text || !is_object_family(*type_text) || field.bytes.size != 4U ||
                field.bytes.data == nullptr)
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument,
                                 "Object reference field requires a four-byte package index"));
            BinaryReader reader(std::span<const uint8_t>(field.bytes.data, field.bytes.size),
                                package.byte_swapped);
            int32_t reference = 0;
            if (!reader.read_i32(reference) ||
                !classify_package_index(reference, static_cast<int32_t>(package.export_count()),
                                        static_cast<int32_t>(package.import_count()))
                     .valid)
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument,
                                 "Object reference package index is out of range"));
            value = std::span<const uint8_t>(field.bytes.data, field.bytes.size);
            value_bytes = value.size();
            descriptor.type_tree = type_node(field.type_name, 0);
            break;
        }
        case FieldKind::string: {
            if (!matches(package, field.type_name, "StrProperty"))
                return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                    "String field requires a descriptor"));
            const ValueBytes& bytes = field.bytes;
            if ((bytes.data == nullptr && bytes.size != 0U) || bytes.wide > 1U)
                return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                    "Invalid string field descriptor"));
            if (bytes.wide != 0U &&
                (bytes.size % sizeof(char16_t) != 0U ||
                 bytes.size / sizeof(char16_t) > package.limits.max_string_characters))
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument, "Invalid wide string bounds"));
            if (bytes.wide == 0U && bytes.size > package.limits.max_string_characters)
                return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                    "String exceeds character limit"));
            FString string_value;
            string_value.encoding =
                bytes.wide != 0U ? FString::Encoding::utf16 : FString::Encoding::ansi;
            string_value.encoded_as_zero_length = bytes.size == 0U;
            if (bytes.wide != 0U) {
                string_value.utf16.resize(bytes.size / sizeof(char16_t));
                for (std::size_t i = 0; i < string_value.utf16.size(); ++i) {
                    const uint16_t word = static_cast<uint16_t>(
                        bytes.data[2U * i] | static_cast<uint16_t>(bytes.data[2U * i + 1U]) << 8U);
                    const uint16_t ordered = package.byte_swapped ? std::byteswap(word) : word;
                    string_value.utf16[i] = static_cast<char16_t>(ordered);
                }
            } else if (bytes.size != 0U) {
                string_value.ansi.assign(reinterpret_cast<const char*>(bytes.data), bytes.size);
            }
            BinaryWriter text_writer(package.byte_swapped);
            if (!text_writer.write_fstring(string_value))
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument, "String field encoding failed"));
            variable_bytes.assign(text_writer.view().begin(), text_writer.view().end());
            value_bytes = variable_bytes.size();
            value = variable_bytes;
            descriptor.type_tree = type_node(field.type_name, 0);
            break;
        }
        case FieldKind::compact_string: {
            const bool utf8 = matches(package, field.type_name, "Utf8StrProperty");
            const bool ansi = matches(package, field.type_name, "AnsiStrProperty");
            if ((!utf8 && !ansi))
                return std::unexpected(tagged_error(
                    ErrorCategory::invalid_argument,
                    "Compact string field requires Utf8StrProperty or AnsiStrProperty"));
            const ValueBytes& bytes = field.bytes;
            if ((bytes.data == nullptr && bytes.size != 0U) ||
                bytes.size > package.limits.max_string_characters)
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument, "Invalid compact string bounds"));
            BinaryWriter text_writer(package.byte_swapped);
            if (!text_writer.write_compact_bytes(
                    std::string_view(reinterpret_cast<const char*>(bytes.data), bytes.size)))
                return std::unexpected(tagged_error(ErrorCategory::invalid_argument,
                                                    "Compact string encoding failed"));
            variable_bytes.assign(text_writer.view().begin(), text_writer.view().end());
            value_bytes = variable_bytes.size();
            value = variable_bytes;
            descriptor.type_tree = type_node(field.type_name, 0);
            break;
        }
        case FieldKind::soft_path:
        case FieldKind::text:
        case FieldKind::delegate:
        case FieldKind::field_path: {
            const char* required = field.kind == FieldKind::soft_path  ? "SoftObjectProperty"
                                   : field.kind == FieldKind::text     ? "TextProperty"
                                   : field.kind == FieldKind::delegate ? nullptr
                                                                       : "FieldPathProperty";
            const ValueResult<std::string> type_text =
                package.names.resolve_utf8({field.type_name.index, field.type_name.number});
            const bool type_matches =
                required != nullptr
                    ? (type_text && *type_text == required) ||
                          (field.kind == FieldKind::soft_path && type_text &&
                           *type_text == "SoftClassProperty")
                    : (type_text && (*type_text == "DelegateProperty" ||
                                     *type_text == "MulticastInlineDelegateProperty" ||
                                     *type_text == "MulticastSparseDelegateProperty"));
            if (!type_matches || (field.bytes.data == nullptr && field.bytes.size != 0U))
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument,
                                 "Composite field kind does not match its type FName"));
            value = std::span<const uint8_t>(field.bytes.data, field.bytes.size);
            value_bytes = value.size();
            descriptor.type_tree = type_node(field.type_name, 0);
            break;
        }
        default:
            return std::unexpected(tagged_error(ErrorCategory::unsupported_operation,
                                                "Unsupported tagged field encoding"));
        }
        if (const uint32_t* words = field.property_guid_words) {
            descriptor.property_guid = {words[0], words[1], words[2], words[3]};
            if (descriptor.property_guid.is_zero())
                return std::unexpected(
                    tagged_error(ErrorCategory::invalid_argument, "Property GUID must be nonzero"));
        }
        const ValueResult<PropertyTagLayout> planned = plan_property_tag(descriptor, context);
        if (!planned)
            return std::unexpected(with_section(planned.error()));
        if (!within_budget(planned->tag_size + value_bytes))
            return std::unexpected(
                tagged_error(ErrorCategory::invalid_argument, "Tagged struct exceeds byte limit"));

        const std::uint64_t tag_offset = out.size();
        const ValueResult<PropertyTagLayout> layout =
            encode_property_tag(descriptor, value_bytes, context, out);
        if (!layout)
            return std::unexpected(with_section(layout.error()));

        if (nested) {
            const std::uint64_t begin = out.size();
            active[depth] = field.identity;
            const Status status = fields(nested->fields, depth + 1U);
            active[depth] = nullptr;
            if (!status)
                return status;
            const Status sized = backpatch_property_tag_size(
                out, tag_offset, layout->size_field_offset,
                static_cast<std::uint64_t>(out.size() - begin), package.byte_swapped);
            if (!sized)
                return std::unexpected(with_section(sized.error()));
        } else if (!value.empty()) {
            out.insert(out.end(), value.begin(), value.end());
        }
        return {};
    }

    const Package& package;
    const std::size_t max_depth;
    const std::size_t max_fields;
    const PropertyTagEncodingContext context;
    const NameRef terminator;
    std::vector<std::uint8_t> out;
    std::size_t used_fields = 0U;
    std::array<const void*, GMaxDepth + 1U> active{};
};

} // namespace

bool name_exists(const Package& package, NameRef name) noexcept {
    return package.names.get(name.index) != nullptr;
}

bool metadata_name(const Package& package, NameRef name) {
    if (name.number < 0 || !name_exists(package, name) || package.names.is_none(name))
        return false;
    const ValueResult<std::string> text = package.names.resolve_utf8({name.index, 0});
    return text && !text->empty() && text->find('\0') == std::string::npos;
}

bool matches(const Package& package, NameRef name, std::string_view text) {
    if (name.number != 0 || !metadata_name(package, name))
        return false;
    const ValueResult<std::string> stored = package.names.resolve_utf8({name.index, 0});
    return stored && *stored == text;
}

bool type_guid_name(const Package& package, NameRef name) {
    if (name.number != 0 || !metadata_name(package, name))
        return false;
    const ValueResult<std::string> stored = package.names.resolve_utf8({name.index, 0});
    if (!stored || stored->size() != 32U)
        return false;
    bool nonzero = false;
    for (const char c : *stored) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return false;
        nonzero |= c != '0';
    }
    return nonzero;
}

void ascii_lower(std::string& text) noexcept {
    std::ranges::transform(text, text.begin(), [](char c) noexcept {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
    });
}

ValueResult<std::vector<std::uint8_t>>
encode_tagged_struct_value(const Package& package, NameRef terminator,
                           std::span<const ValueField> fields) {
    Encoder encoder(package, terminator);
    const Status status = encoder.fields(fields, 0U);
    if (!status)
        return std::unexpected(status.error());
    return std::move(encoder).take();
}

} // namespace libuasset::tagged_struct_detail
