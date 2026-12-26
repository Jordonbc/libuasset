#include <libuasset/advanced/property/tagged_struct_writer.h>
#include <libuasset/advanced/package/name_types.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <set>
#include <string>
#include <tuple>

#include "api/common/c_api_tagged_internal.h"
#include "core/numeric_types.h"
#include "core/parse_limits.h"
#include "package/package_tables.h"
#include "property/modern_container_field_wire.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "tagged-struct-writer";
constexpr size_t GMaxDepth = 64;
constexpr size_t GMaxFields = 1U << 16;
constexpr size_t GMaxBytes = 16U << 20;
constexpr size_t GNameBytes = 8;
constexpr size_t GNodeBytes = 12;
constexpr size_t GTagFixedBytes = GNameBytes + sizeof(int32_t) + sizeof(uint8_t);
constexpr uint8_t GArrayIndex = 0x01;
constexpr uint8_t GPropertyGuid = 0x02;
constexpr uint8_t GBoolTrue = 0x10;

static_assert(GMaxBytes < static_cast<size_t>(std::numeric_limits<int32_t>::max()));

// Adding a typed descriptor pointer must not change existing C field layouts.
union PriorFieldStorage {
    uasset_numeric_value numeric;
    uint8_t boolean;
    uasset_name_ref name_value;
    uasset_tagged_struct_children children;
};
using FieldStorage = decltype(uasset_tagged_struct_field::value);
static_assert(sizeof(FieldStorage) == sizeof(PriorFieldStorage));
static_assert(alignof(FieldStorage) == alignof(PriorFieldStorage));

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

NameRef internal_name(uasset_name_ref name) noexcept {
    return {name.index, name.number};
}

bool existing_name(const Package& package, uasset_name_ref name) noexcept {
    return package.names.get(name.index) != nullptr;
}

bool metadata_name(const Package& package, uasset_name_ref name) {
    if (name.number < 0 || !existing_name(package, name) ||
        package.names.is_none(internal_name(name)))
        return false;
    const ValueResult<std::string> text = package.names.resolve_utf8({name.index, 0});
    return text && !text->empty() && text->find('\0') == std::string::npos;
}

bool matches(const Package& package, uasset_name_ref name, std::string_view text) {
    if (name.number != 0 || !metadata_name(package, name))
        return false;
    const ValueResult<std::string> stored = package.names.resolve_utf8(internal_name(name));
    return stored && *stored == text;
}

bool type_guid_name(const Package& package, uasset_name_ref name) {
    if (name.number != 0 || !metadata_name(package, name))
        return false;
    const ValueResult<std::string> stored = package.names.resolve_utf8(internal_name(name));
    if (!stored || stored->size() != 32)
        return false;
    bool nonzero = false;
    for (const char c : *stored) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return false;
        nonzero |= c != '0';
    }
    return nonzero;
}

char ascii_lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

using FieldIdentity = std::tuple<std::string, int32_t, int32_t>;

bool is_object_family(std::string_view name) noexcept {
    return name == "ObjectProperty" || name == "ClassProperty" || name == "WeakObjectProperty" ||
           name == "LazyObjectProperty" || name == "InterfaceProperty";
}

/** Validates caller data before each append. A single temporary byte buffer
 * holds the entire tree, so recursively nested payloads are not copied at
 * each level; each tag's known Size slot is patched in place. */
class Encoder {
  public:
    Encoder(const uasset_package& handle, NameRef none, uasset_error* out_error)
        : package_handle(handle), package(handle.package),
          max_depth(bounded_limit(effective_max_nesting_depth(handle.package.limits), GMaxDepth)),
          max_fields(bounded_limit(effective_max_value_nodes(handle.package.limits), GMaxFields)),
          writer(package.byte_swapped), terminator(none), error(out_error) {}

    uasset_status fields(const uasset_tagged_struct_field* input, size_t count, size_t depth) {
        if (depth > max_depth)
            return set_error(error, bounded_limit_error(ErrorCategory::invalid_argument,
                                                        "Tagged struct exceeds nesting limit",
                                                        GSection, "struct.depth", max_depth));
        if (count > max_fields - used_fields)
            return set_error(error, bounded_limit_error(ErrorCategory::invalid_argument,
                                                        "Tagged struct exceeds field limit",
                                                        GSection, "struct.fields", max_fields));
        if (count != 0 && input == nullptr)
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing tagged struct field records");

        std::set<FieldIdentity> seen;
        for (size_t i = 0; i < count; ++i) {
            const uasset_status status = emit(input[i], depth, seen);
            if (status != UASSET_OK)
                return status;
        }
        if (!within_budget(GNameBytes))
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Tagged struct exceeds byte limit");
        writer.write_name_ref(terminator);
        return UASSET_OK;
    }

    [[nodiscard]] std::span<const uint8_t> bytes() const noexcept {
        return writer.view();
    }

  private:
    /** Validates and emits either one field or a fixed-size static array. */
    uasset_status emit(const uasset_tagged_struct_field& field, size_t depth,
                   std::set<FieldIdentity>& seen) {
        if (field.kind != UASSET_TAGGED_STRUCT_FIELD_STATIC_ARRAY)
            return emit_one(field, depth, seen);
        const uasset_tagged_struct_static_array* array = field.value.static_array;
        if (array == nullptr || array->elements == nullptr || array->element_count == 0 ||
            array->first_array_index < 0)
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid static array descriptor");
        if (array->element_count > max_fields - used_fields)
            return set_error(error, bounded_limit_error(ErrorCategory::invalid_argument,
                                                        "Tagged struct exceeds field limit",
                                                        GSection, "struct.fields", max_fields));
        for (size_t i = 0; i < array->element_count; ++i) {
            uasset_tagged_struct_field element = array->elements[i];
            if (element.kind == UASSET_TAGGED_STRUCT_FIELD_STATIC_ARRAY)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Nested static array descriptors are not allowed");
            if (element.array_index != 0 || element.property_guid_words != nullptr ||
                element.name.index != field.name.index ||
                element.name.number != field.name.number ||
                element.type_name.index != field.type_name.index ||
                element.type_name.number != field.type_name.number ||
                element.kind != array->elements[0].kind)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Static array elements must share identity, kind and metadata");
            element.array_index = array->first_array_index + static_cast<int32_t>(i);
            const uasset_status status = emit_one(element, depth, seen);
            if (status != UASSET_OK)
                return status;
        }
        return UASSET_OK;
    }

    /** Validates and emits one field record. */
    uasset_status emit_one(const uasset_tagged_struct_field& field, size_t depth,
                       std::set<FieldIdentity>& seen) {
        if (used_fields >= max_fields)
            return set_error(error, bounded_limit_error(ErrorCategory::invalid_argument,
                                                        "Tagged struct exceeds field limit",
                                                        GSection, "struct.fields", max_fields));
        ++used_fields;
        if (!metadata_name(package, field.name) || field.array_index < 0)
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid field FName or array index");
        ValueResult<std::string> text = package.names.resolve_utf8({field.name.index, 0});
        if (!text || text->empty())
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Field name must not be empty");
        std::ranges::transform(*text, text->begin(), ascii_lower);
        if (!seen.emplace(std::move(*text), field.name.number, field.array_index).second)
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Duplicate field and array occurrence");
        return one(field, depth);
    }

    bool within_budget(size_t additional) const noexcept {
        return writer.size() <= GMaxBytes && additional <= GMaxBytes - writer.size();
    }

    void type_node(uasset_name_ref name, int32_t child_count) {
        writer.write_name_ref(internal_name(name));
        writer.write_i32(child_count);
    }

    /** Validates the full typed field before adding it to the enclosing stream budget. */
    uasset_status prepare_container(const uasset_tagged_struct_field& field, size_t depth, size_t extra,
                                ModernContainerFieldWire& wire) {
        const uasset_tagged_struct_container* descriptor = field.value.container;
        const size_t remaining_types = max_depth - depth + 1U;
        const size_t remaining_nodes = max_fields - used_fields;
        if (!descriptor || !descriptor->schema || !descriptor->type_names || !descriptor->nodes ||
            descriptor->schema_count < 2U || descriptor->node_count == 0U) {
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                        "Missing typed container field descriptor");
        }
        if (descriptor->schema_count > remaining_types ||
            descriptor->node_count > remaining_nodes || !within_budget(GTagFixedBytes + extra)) {
            return set_error(error, bounded_limit_error(
                                        ErrorCategory::unsupported_operation,
                                        "Typed container field exceeds the enclosing struct budget",
                                        GSection, "container.nodes", remaining_nodes));
        }

        const uasset_name_ref root = descriptor->type_names[0];
        if (root.index != field.type_name.index || root.number != field.type_name.number)
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                        "Container root type FName disagrees with field");
        const size_t remaining_wire =
            GMaxBytes - static_cast<size_t>(writer.size()) - GTagFixedBytes - extra;
        const uasset_status status = prepare_modern_container_field(
            package_handle, {descriptor->schema, descriptor->schema_count},
            {descriptor->type_names, descriptor->schema_count},
            {descriptor->nodes, descriptor->node_count},
            {remaining_types, remaining_nodes, remaining_wire}, wire, error);
        if (status == UASSET_OK)
            used_fields += descriptor->node_count;
        return status;
    }

    uasset_status one(const uasset_tagged_struct_field& field, size_t depth) {
        std::array<uint8_t, sizeof(uint64_t)> scalar{};
        size_t value_bytes = 0;
        const uasset_tagged_struct_children* nested = nullptr;
        size_t type_nodes = 1;
        ModernContainerFieldWire container;
        std::vector<uint8_t> variable_bytes;
        const uasset_tagged_struct_enum* enum_descriptor = nullptr;
        uint8_t flags = 0;
        const size_t extra = (field.array_index != 0 ? sizeof(int32_t) : 0U) +
                             (field.property_guid_words ? 4U * sizeof(uint32_t) : 0U);
        switch (field.kind) {
        case UASSET_TAGGED_STRUCT_FIELD_NUMERIC: {
            const NumericType* type = numeric_type(field.value.numeric.kind);
            if (!type || !matches(package, field.type_name, type->name))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Numeric field does not match its type FName");
            value_bytes = type->width;
            const uasset_status status =
                uasset_numeric_encode(&field.value.numeric, static_cast<uint8_t>(package.byte_swapped),
                                  scalar.data(), value_bytes, error);
            if (status != UASSET_OK)
                return status;
            break;
        }
        case UASSET_TAGGED_STRUCT_FIELD_BOOL:
            if (!matches(package, field.type_name, "BoolProperty") || field.value.boolean > 1)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid plain BoolProperty");
            flags |= field.value.boolean != 0 ? GBoolTrue : 0;
            break;
        case UASSET_TAGGED_STRUCT_FIELD_NAME:
            if (!matches(package, field.type_name, "NameProperty") ||
                !existing_name(package, field.value.name_value))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid plain NameProperty");
            value_bytes = GNameBytes;
            break;
        case UASSET_TAGGED_STRUCT_FIELD_STRUCT: {
            if (!matches(package, field.type_name, "StructProperty"))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Nested field requires StructProperty");
            nested = &field.value.children;
            if (!metadata_name(package, nested->struct_name) || nested->outer_count == 0 ||
                nested->outer_count > max_depth || nested->outers == nullptr ||
                (nested->type_guid && !type_guid_name(package, *nested->type_guid)))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid explicit struct identity or type GUID");
            for (size_t i = 0; i < nested->outer_count; ++i)
                if (!metadata_name(package, nested->outers[i]))
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Invalid explicit struct outer path");
            type_nodes = 2 + nested->outer_count + (nested->type_guid ? 1 : 0);
            if (depth == max_depth ||
                std::find(active.begin(), active.begin() + static_cast<ptrdiff_t>(depth), &field) !=
                    active.begin() + static_cast<ptrdiff_t>(depth))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Recursive struct cycle or nesting limit");
            break;
        }
        case UASSET_TAGGED_STRUCT_FIELD_CONTAINER: {
            const uasset_status status = prepare_container(field, depth, extra, container);
            if (status != UASSET_OK)
                return status;
            value_bytes = container.size;
            type_nodes = container.type.size();
            break;
        }
        case UASSET_TAGGED_STRUCT_FIELD_BYTE:
            if (!matches(package, field.type_name, "ByteProperty"))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Plain ByteProperty field requires ByteProperty type");
            variable_bytes.push_back(field.value.boolean);
            value_bytes = 1U;
            break;
        case UASSET_TAGGED_STRUCT_FIELD_ENUM_NAME: {
            const uasset_tagged_struct_enum* descriptor = field.value.enum_value;
            enum_descriptor = descriptor;
            if (descriptor == nullptr || !existing_name(package, descriptor->entry_value) ||
                !metadata_name(package, descriptor->enum_path))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Enum field requires value, enum path and type");
            const ValueResult<std::string> type_text =
                package.names.resolve_utf8({field.type_name.index, field.type_name.number});
            if (!type_text)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Enum type FName is unresolved");
            bool enum_path_named = false;
            if (*type_text == "EnumProperty") {
                const ValueResult<std::string> underlying = package.names.resolve_utf8(
                    {descriptor->underlying_type.index, descriptor->underlying_type.number});
                enum_path_named =
                    underlying &&
                    (*underlying == "IntProperty" || *underlying == "Int8Property" ||
                     *underlying == "Int16Property" || *underlying == "Int64Property" ||
                     *underlying == "UInt16Property" || *underlying == "UInt32Property" ||
                     *underlying == "UInt64Property" || *underlying == "ByteProperty");
                if (enum_path_named)
                    type_nodes = 3;
            } else if (*type_text == "ByteProperty") {
                type_nodes = 2;
                enum_path_named = true;
            }
            if (!enum_path_named)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Enum field requires EnumProperty or ByteProperty type and path");
            BinaryWriter name_writer(package.byte_swapped);
            name_writer.write_name_ref(internal_name(descriptor->entry_value));
            variable_bytes.assign(name_writer.view().begin(), name_writer.view().end());
            value_bytes = GNameBytes;
            break;
        }
        case UASSET_TAGGED_STRUCT_FIELD_OBJECT_REF: {
            const ValueResult<std::string> type_text =
                package.names.resolve_utf8({field.type_name.index, field.type_name.number});
            if (!type_text || !is_object_family(*type_text) || field.value.bytes == nullptr ||
                field.value.bytes->size != 4U || field.value.bytes->data == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object reference field requires a four-byte package index");
            BinaryReader reader(
                std::span<const uint8_t>(field.value.bytes->data, field.value.bytes->size),
                package.byte_swapped);
            int32_t reference = 0;
            if (!reader.read_i32(reference) ||
                !classify_package_index(reference, static_cast<int32_t>(package.export_count()),
                                        static_cast<int32_t>(package.import_count()))
                     .valid)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object reference package index is out of range");
            variable_bytes.assign(field.value.bytes->data,
                                  field.value.bytes->data + field.value.bytes->size);
            value_bytes = 4;
            break;
        }
        case UASSET_TAGGED_STRUCT_FIELD_STRING: {
            if (!matches(package, field.type_name, "StrProperty") || field.value.bytes == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "String field requires a descriptor");
            const uasset_tagged_struct_bytes& bytes = *field.value.bytes;
            if ((bytes.data == nullptr && bytes.size != 0U) || bytes.wide > 1U)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid string field descriptor");
            if (bytes.wide != 0U &&
                (bytes.size % sizeof(char16_t) != 0U ||
                 bytes.size / sizeof(char16_t) > package.limits.max_string_characters))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid wide string bounds");
            if (bytes.wide == 0U && bytes.size > package.limits.max_string_characters)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "String exceeds character limit");
            FString value;
            value.encoding = bytes.wide != 0U ? FString::Encoding::utf16 : FString::Encoding::ansi;
            value.encoded_as_zero_length = bytes.size == 0U;
            if (bytes.wide != 0U) {
                value.utf16.resize(bytes.size / sizeof(char16_t));
                for (size_t i = 0; i < value.utf16.size(); ++i) {
                    const uint16_t word = static_cast<uint16_t>(
                        bytes.data[2U * i] | static_cast<uint16_t>(bytes.data[2U * i + 1U]) << 8U);
                    const uint16_t ordered = package.byte_swapped ? std::byteswap(word) : word;
                    value.utf16[i] = static_cast<char16_t>(ordered);
                }
            } else {
                value.ansi.assign(reinterpret_cast<const char*>(bytes.data), bytes.size);
            }
            BinaryWriter text_writer(package.byte_swapped);
            if (!text_writer.write_fstring(value))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "String field encoding failed");
            variable_bytes.assign(text_writer.view().begin(), text_writer.view().end());
            value_bytes = variable_bytes.size();
            break;
        }
        case UASSET_TAGGED_STRUCT_FIELD_COMPACT_STRING: {
            const bool utf8 = matches(package, field.type_name, "Utf8StrProperty");
            const bool ansi = matches(package, field.type_name, "AnsiStrProperty");
            if ((!utf8 && !ansi) || field.value.bytes == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Compact string field requires Utf8StrProperty or AnsiStrProperty");
            const uasset_tagged_struct_bytes& bytes = *field.value.bytes;
            if ((bytes.data == nullptr && bytes.size != 0U) ||
                bytes.size > package.limits.max_string_characters)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid compact string bounds");
            BinaryWriter text_writer(package.byte_swapped);
            if (!text_writer.write_compact_bytes(
                    std::string_view(reinterpret_cast<const char*>(bytes.data), bytes.size)))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Compact string encoding failed");
            variable_bytes.assign(text_writer.view().begin(), text_writer.view().end());
            value_bytes = variable_bytes.size();
            break;
        }
        case UASSET_TAGGED_STRUCT_FIELD_SOFT_PATH:
        case UASSET_TAGGED_STRUCT_FIELD_TEXT:
        case UASSET_TAGGED_STRUCT_FIELD_DELEGATE:
        case UASSET_TAGGED_STRUCT_FIELD_FIELD_PATH: {
            const char* required =
                field.kind == UASSET_TAGGED_STRUCT_FIELD_SOFT_PATH  ? "SoftObjectProperty"
                : field.kind == UASSET_TAGGED_STRUCT_FIELD_TEXT     ? "TextProperty"
                : field.kind == UASSET_TAGGED_STRUCT_FIELD_DELEGATE ? nullptr
                                                                : "FieldPathProperty";
            const ValueResult<std::string> type_text =
                package.names.resolve_utf8({field.type_name.index, field.type_name.number});
            const bool type_matches =
                required != nullptr
                    ? (type_text && *type_text == required) ||
                          (field.kind == UASSET_TAGGED_STRUCT_FIELD_SOFT_PATH && type_text &&
                           *type_text == "SoftClassProperty")
                    : (type_text && (*type_text == "DelegateProperty" ||
                                     *type_text == "MulticastInlineDelegateProperty" ||
                                     *type_text == "MulticastSparseDelegateProperty"));
            if (!type_matches || field.value.bytes == nullptr ||
                (field.value.bytes->data == nullptr && field.value.bytes->size != 0U))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Composite field kind does not match its type FName");
            variable_bytes.assign(field.value.bytes->data,
                                  field.value.bytes->data + field.value.bytes->size);
            value_bytes = variable_bytes.size();
            break;
        }
        default:
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION, "Unsupported tagged field encoding");
        }
        if (field.array_index != 0)
            flags |= GArrayIndex;
        Guid property_guid;
        if (const uint32_t* words = field.property_guid_words) {
            property_guid = {words[0], words[1], words[2], words[3]};
            if (property_guid.is_zero())
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Property GUID must be nonzero");
            flags |= GPropertyGuid;
        }
        if (!within_budget(GTagFixedBytes + GNodeBytes * type_nodes + extra + value_bytes))
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Tagged struct exceeds byte limit");

        writer.write_name_ref(internal_name(field.name));
        if (nested) {
            type_node(field.type_name, nested->type_guid ? 2 : 1);
            type_node(nested->struct_name, static_cast<int32_t>(nested->outer_count));
            for (size_t i = 0; i < nested->outer_count; ++i)
                type_node(nested->outers[i], 0);
            if (nested->type_guid)
                type_node(*nested->type_guid, 0);
        } else if (!container.type.empty()) {
            for (const ModernContainerTypeNode& type : container.type) {
                writer.write_name_ref(type.name);
                writer.write_i32(type.inner_count);
            }
        } else if (enum_descriptor != nullptr) {
            const bool is_enum = matches(package, field.type_name, "EnumProperty");
            type_node(field.type_name, is_enum ? 2 : 1);
            writer.write_name_ref(internal_name(enum_descriptor->enum_path));
            writer.write_i32(0);
            if (is_enum) {
                writer.write_name_ref(internal_name(enum_descriptor->underlying_type));
                writer.write_i32(0);
            }
        } else {
            type_node(field.type_name, 0);
        }

        const uint64_t size_position = writer.size();
        writer.write_i32(static_cast<int32_t>(value_bytes));
        writer.write_u8(flags);
        if (field.array_index != 0)
            writer.write_i32(field.array_index);
        if (field.property_guid_words)
            writer.write_guid(property_guid);

        if (nested) {
            const uint64_t begin = writer.size();
            active[depth] = &field;
            const uasset_status status = fields(nested->fields, nested->field_count, depth + 1);
            active[depth] = nullptr;
            if (status != UASSET_OK)
                return status;
            const Status sized =
                writer.patch_i32(size_position, static_cast<int32_t>(writer.size() - begin));
            if (!sized)
                return set_error(error, sized.error());
        } else if (field.kind == UASSET_TAGGED_STRUCT_FIELD_NAME) {
            writer.write_name_ref(internal_name(field.value.name_value));
        } else if (!variable_bytes.empty()) {
            writer.write_bytes(variable_bytes);
        } else if (!container.type.empty()) {
            writer.write_bytes(container.value());
        } else if (value_bytes != 0) {
            writer.write_bytes(std::span<const uint8_t>(scalar).first(value_bytes));
        }
        return UASSET_OK;
    }

    const uasset_package& package_handle;
    const Package& package;
    const size_t max_depth;
    const size_t max_fields;
    BinaryWriter writer;
    const NameRef terminator;
    uasset_error* const error;
    size_t used_fields = 0;
    std::array<const uasset_tagged_struct_field*, GMaxDepth + 1> active{};
};

} // namespace

uasset_status uasset_package_encode_tagged_struct_value(const uasset_package* package, uasset_name_ref term_none,
                                                const uasset_tagged_struct_field* fields,
                                                size_t field_count, uint8_t** out_data,
                                                size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !out_data || !out_size)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing package or output");
            if (!package->package.summary.versions.ue5_at_least(
                    ue5_version::kPropertyTagCompleteTypeName))
                return fail(error, UASSET_ERROR_UNSUPPORTED_VERSION,
                            "Tagged struct writer requires complete-type property tags");
            if ((package->package.summary.package_flags & package_flags::kForbiddenMask) != 0)
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Tagged struct writer requires a versioned editor package");
            if (!package->package.names.is_none(internal_name(term_none)))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Terminator must be an exact None FName");

            Encoder encoder(*package, internal_name(term_none), error);
            const uasset_status status = encoder.fields(fields, field_count, 0);
            if (status != UASSET_OK)
                return status;
            const std::span<const uint8_t> bytes = encoder.bytes();
            uint8_t* output = static_cast<uint8_t*>(std::malloc(bytes.size()));
            if (!output)
                return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate tagged struct bytes");
            std::memcpy(output, bytes.data(), bytes.size());
            *out_data = output;
            *out_size = bytes.size();
            return UASSET_OK;
        },
        GSection, "Unexpected tagged struct encoding failure");
}
