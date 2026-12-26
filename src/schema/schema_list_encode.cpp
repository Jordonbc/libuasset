#include "schema/schema_list.h"
#include <libuasset/advanced/package/name_types.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "format/binary_io.h"
#include "package/package_tables.h"
#include "schema/schema_registry.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "schema-list";
constexpr std::uint64_t GMaxSchemaNodes = 65536ULL;
constexpr std::size_t GMaxNestingDepth = 64U;
constexpr std::int32_t GMinArrayDim = 1;

/**
 * Maps a public property kind to its exact serialized field type FName.
 */
struct PropertyKindEntry {
    /** Decoded property kind. */
    uasset_schema_property_kind kind;
    /** Core field type FName text. */
    std::string_view name;
};

constexpr PropertyKindEntry GPropertyKindNames[] = {
    {UASSET_SCHEMA_PROPERTY_INT8, "Int8Property"},
    {UASSET_SCHEMA_PROPERTY_INT16, "Int16Property"},
    {UASSET_SCHEMA_PROPERTY_INT32, "IntProperty"},
    {UASSET_SCHEMA_PROPERTY_INT64, "Int64Property"},
    {UASSET_SCHEMA_PROPERTY_UINT16, "UInt16Property"},
    {UASSET_SCHEMA_PROPERTY_UINT32, "UInt32Property"},
    {UASSET_SCHEMA_PROPERTY_UINT64, "UInt64Property"},
    {UASSET_SCHEMA_PROPERTY_FLOAT, "FloatProperty"},
    {UASSET_SCHEMA_PROPERTY_DOUBLE, "DoubleProperty"},
    {UASSET_SCHEMA_PROPERTY_BOOL, "BoolProperty"},
    {UASSET_SCHEMA_PROPERTY_BYTE, "ByteProperty"},
    {UASSET_SCHEMA_PROPERTY_ENUM, "EnumProperty"},
    {UASSET_SCHEMA_PROPERTY_NAME, "NameProperty"},
    {UASSET_SCHEMA_PROPERTY_STR, "StrProperty"},
    {UASSET_SCHEMA_PROPERTY_UTF8STR, "Utf8StrProperty"},
    {UASSET_SCHEMA_PROPERTY_ANSISTR, "AnsiStrProperty"},
    {UASSET_SCHEMA_PROPERTY_TEXT, "TextProperty"},
    {UASSET_SCHEMA_PROPERTY_OBJECT, "ObjectProperty"},
    {UASSET_SCHEMA_PROPERTY_WEAK_OBJECT, "WeakObjectProperty"},
    {UASSET_SCHEMA_PROPERTY_LAZY_OBJECT, "LazyObjectProperty"},
    {UASSET_SCHEMA_PROPERTY_INTERFACE, "InterfaceProperty"},
    {UASSET_SCHEMA_PROPERTY_CLASS, "ClassProperty"},
    {UASSET_SCHEMA_PROPERTY_SOFT_OBJECT, "SoftObjectProperty"},
    {UASSET_SCHEMA_PROPERTY_SOFT_CLASS, "SoftClassProperty"},
    {UASSET_SCHEMA_PROPERTY_STRUCT, "StructProperty"},
    {UASSET_SCHEMA_PROPERTY_ARRAY, "ArrayProperty"},
    {UASSET_SCHEMA_PROPERTY_SET, "SetProperty"},
    {UASSET_SCHEMA_PROPERTY_OPTIONAL, "OptionalProperty"},
    {UASSET_SCHEMA_PROPERTY_MAP, "MapProperty"},
    {UASSET_SCHEMA_PROPERTY_DELEGATE, "DelegateProperty"},
    {UASSET_SCHEMA_PROPERTY_MULTICAST_INLINE_DELEGATE, "MulticastInlineDelegateProperty"},
    {UASSET_SCHEMA_PROPERTY_MULTICAST_SPARSE_DELEGATE, "MulticastSparseDelegateProperty"},
    {UASSET_SCHEMA_PROPERTY_FIELDPATH, "FieldPathProperty"},
    {UASSET_SCHEMA_PROPERTY_VERSE_CLASS, "VerseClassProperty"},
    {UASSET_SCHEMA_PROPERTY_VERSE_STRING, "VerseStringProperty"},
    {UASSET_SCHEMA_PROPERTY_VERSE_DYNAMIC, "VerseDynamicProperty"},
    {UASSET_SCHEMA_PROPERTY_VERSE_CELL, "VCellProperty"},
    {UASSET_SCHEMA_PROPERTY_VERSE_VALUE, "VValueProperty"},
    {UASSET_SCHEMA_PROPERTY_VERSE_REST_VALUE, "VRestValueProperty"}};

/** Looks up the exact type FName for a built-in property kind. */
std::string_view kind_type_name(uasset_schema_property_kind kind) noexcept {
    for (const PropertyKindEntry& entry : GPropertyKindNames) {
        if (entry.kind == kind) {
            return entry.name;
        }
    }
    return {};
}

/**
 * Encodes one validated schema node snapshot into wire bytes.
 */
class SchemaEncoder {
  public:
    /**
     * Constructs an encoder over a validated node vector with package byte order.
     */
    SchemaEncoder(const Package& package, const std::vector<SchemaNodeRecord>& nodes)
        : writer_(package.byte_swapped), package_(package), nodes_(nodes), limits_(package.limits) {
    }

    /**
     * Encodes the complete property list and returns its bytes.
     */
    ValueResult<std::vector<std::uint8_t>> encode() {
        if (nodes_.empty() || nodes_[0].info.kind != UASSET_SCHEMA_ROOT ||
            nodes_[0].info.role != ROOT) {
            return fail("Schema snapshot has no valid root node");
        }
        if (nodes_[0].info.kind != UASSET_SCHEMA_ROOT) {
            return fail("Schema root node has an invalid kind");
        }
        if (nodes_[0].info.role != ROOT) {
            return fail("Schema root node has an invalid role");
        }
        if (static_cast<std::uint64_t>(nodes_.size()) > GMaxSchemaNodes) {
            return fail("Schema node count exceeds limit");
        }
        const std::uint32_t property_count = nodes_[0].info.property_count;
        if (property_count != nodes_[0].info.child_count) {
            return fail("Schema root property_count disagrees with child_count");
        }
        if (property_count > limits_.max_section_entries || property_count > GMaxSchemaNodes) {
            return fail("Schema property_count exceeds configured limit");
        }
        write_i32(static_cast<std::int32_t>(property_count));
        std::uint32_t child = nodes_[0].info.first_child;
        std::uint32_t seen = 0U;
        while (child != UASSET_SCHEMA_NO_INDEX) {
            if (child >= nodes_.size() || seen >= property_count) {
                return fail("Schema property chain is invalid or cyclic");
            }
            const uasset_schema_node_info info = nodes_[child].info;
            if (info.parent_index != 0U || info.kind != UASSET_SCHEMA_FIELD || info.role != PROPERTY) {
                return fail("Schema top-level node has invalid kind, role or parent");
            }
            const Status field = encode_field(child, PROPERTY, 1U, false);
            if (!field) {
                return std::unexpected(field.error());
            }
            child = info.next_sibling;
            ++seen;
        }
        if (seen != property_count) {
            return fail("Schema property chain length disagrees with property_count");
        }
        return writer_.take_bytes();
    }

  private:
    /** Builds a malformed-property error with schema section context. */
    Error error(const std::string& message) const {
        return make_error(ErrorCategory::malformed_property, message, GSection, writer_.size());
    }

    /** Returns an unexpected error for message. */
    std::unexpected<Error> fail(const std::string& message) const {
        return std::unexpected(error(message));
    }

    /** Appends an int32 in package byte order. */
    void write_i32(std::int32_t value) {
        writer_.write_i32(value);
    }

    /** Appends a validated FName reference. */
    Status write_name(uasset_name_ref reference, const char* field) {
        const NameRef internal{reference.index, reference.number};
        if (package_.names.get(internal.index) == nullptr) {
            return std::unexpected(error(std::string(field) + " FName index is out of range"));
        }
        writer_.write_name_ref(internal);
        return {};
    }

    /** Collects direct child indices, verifying parent links, counts and order. */
    Status collect_children(std::uint32_t index, std::vector<std::uint32_t>& out) {
        if (index >= nodes_.size()) {
            return std::unexpected(error("Schema node index is out of range"));
        }
        const uasset_schema_node_info info = nodes_[index].info;
        if (info.child_count > nodes_.size()) {
            return std::unexpected(error("Schema child_count exceeds node count"));
        }
        out.clear();
        out.reserve(info.child_count);
        std::uint32_t child = info.first_child;
        if (info.child_count == 0U && child != UASSET_SCHEMA_NO_INDEX) {
            return std::unexpected(error("Schema node has first_child with zero child_count"));
        }
        while (child != UASSET_SCHEMA_NO_INDEX) {
            if (child >= nodes_.size() || out.size() >= info.child_count) {
                return std::unexpected(error("Schema child chain is invalid or cyclic"));
            }
            const uasset_schema_node_info child_info = nodes_[child].info;
            if (child_info.parent_index != index) {
                return std::unexpected(error("Schema child parent_index mismatch"));
            }
            out.push_back(child);
            child = child_info.next_sibling;
        }
        if (out.size() != info.child_count) {
            return std::unexpected(error("Schema child chain length disagrees with child_count"));
        }
        return {};
    }

    /** Verifies the type FName matches the decoded property kind. */
    Status validate_type_name(const uasset_schema_node_info& info, std::string_view expected) const {
        if (package_.names.get(info.type_name.index) == nullptr) {
            return std::unexpected(error("Schema field type FName index is out of range"));
        }
        const ValueResult<std::string> text =
            package_.names.resolve_utf8({info.type_name.index, info.type_name.number});
        if (!text || *text != expected) {
            return std::unexpected(error("Schema field type FName disagrees with property kind"));
        }
        return {};
    }

    /** Writes one serialized field entry (type FName plus body) recursively. */
    Status encode_field(std::uint32_t index, std::uint32_t role, std::size_t depth,
                        bool allow_none) {
        const std::size_t max_depth = limits_.max_nesting_depth < GMaxNestingDepth
                                          ? limits_.max_nesting_depth
                                          : GMaxNestingDepth;
        if (depth > max_depth) {
            return std::unexpected(error("Schema nesting depth exceeds configured limit"));
        }
        if (index >= nodes_.size()) {
            return std::unexpected(error("Schema field index is out of range"));
        }
        const uasset_schema_node_info info = nodes_[index].info;
        if (info.kind != UASSET_SCHEMA_FIELD) {
            return std::unexpected(error("Schema node has an invalid kind"));
        }
        if (info.role != role) {
            return std::unexpected(error("Schema field has an invalid role"));
        }
        if (info.property_kind > UASSET_SCHEMA_PROPERTY_VERSE_REST_VALUE) {
            return std::unexpected(error("Unknown schema property kind"));
        }
        if (nodes_[index].external_field) {
            if (info.property_kind != UASSET_SCHEMA_PROPERTY_UNKNOWN) {
                return std::unexpected(error("External field carries a built-in property kind"));
            }
            if (package_.names.get(info.type_name.index) == nullptr ||
                package_.names.is_none({info.type_name.index, info.type_name.number}) ||
                info.type_name.number != 0) {
                return std::unexpected(error("External field type FName is invalid"));
            }
            const Status name_status = write_name(info.type_name, "field type");
            if (!name_status) {
                return name_status;
            }
            return encode_field_body(index, UASSET_SCHEMA_PROPERTY_UNKNOWN, depth);
        }
        const uasset_schema_property_kind kind =
            static_cast<uasset_schema_property_kind>(info.property_kind);
        if (kind == UASSET_SCHEMA_PROPERTY_UNKNOWN) {
            if (!allow_none ||
                !package_.names.is_none({info.type_name.index, info.type_name.number}) ||
                info.child_count != 0U) {
                return std::unexpected(error("Null nested field has invalid content"));
            }
            if (info.has_metadata != 0U || info.has_object_ref != 0U ||
                info.has_secondary_object_ref != 0U || info.has_bool_layout != 0U ||
                info.has_verse_flags != 0U || info.has_field_path_property_class != 0U) {
                return std::unexpected(error("Null nested field carries body metadata"));
            }
            return write_name(info.type_name, "field type");
        }
        const std::string_view type_name = kind_type_name(kind);
        if (type_name.empty()) {
            return std::unexpected(error("Unknown schema property kind"));
        }
        const Status type_status = validate_type_name(info, type_name);
        if (!type_status) {
            return type_status;
        }
        const Status name_status = write_name(info.type_name, "field type");
        if (!name_status) {
            return name_status;
        }
        return encode_field_body(index, kind, depth);
    }

    /** Writes FField base, metadata map, FProperty base and type extras. */
    Status encode_field_body(std::uint32_t index, uasset_schema_property_kind kind, std::size_t depth) {
        const uasset_schema_node_info info = nodes_[index].info;
        if (info.has_metadata > 1U || info.has_bool_layout > 1U || info.has_verse_flags > 1U ||
            info.verse_requires_concrete > 1U || info.verse_requires_castable > 1U) {
            return std::unexpected(error("Schema boolean field is not 0 or 1"));
        }
        const Status name_status = write_name(info.name, "field NamePrivate");
        if (!name_status) {
            return name_status;
        }
        writer_.write_u32(info.field_flags_dummy);
        writer_.write_bool32(info.has_metadata != 0U);
        std::vector<std::uint32_t> children;
        const Status collected = collect_children(index, children);
        if (!collected) {
            return collected;
        }
        std::vector<std::uint32_t> metadata;
        std::vector<std::uint32_t> fields;
        for (const std::uint32_t child : children) {
            const uasset_schema_node_info child_info = nodes_[child].info;
            if (child_info.kind == UASSET_SCHEMA_METADATA) {
                if (!fields.empty()) {
                    return std::unexpected(error("Metadata node appears after nested fields"));
                }
                metadata.push_back(child);
            } else if (child_info.kind == UASSET_SCHEMA_FIELD) {
                fields.push_back(child);
            } else {
                return std::unexpected(error("Schema child has invalid node kind"));
            }
        }
        if (!metadata.empty() && info.has_metadata == 0U) {
            return std::unexpected(error("Metadata nodes present without presence flag"));
        }
        if (info.has_metadata != 0U) {
            const Status meta = encode_metadata(index, metadata);
            if (!meta) {
                return meta;
            }
        }
        if (info.array_dim < GMinArrayDim) {
            return std::unexpected(error("ArrayDim must be at least 1"));
        }
        if (info.element_size < 0) {
            return std::unexpected(error("ElementSize is negative"));
        }
        write_i32(info.array_dim);
        write_i32(info.element_size);
        writer_.write_u64(info.property_flags);
        writer_.write_u16(info.default_rep_index);
        const Status rep_status = write_name(info.rep_notify_func, "RepNotifyFunc");
        if (!rep_status) {
            return rep_status;
        }
        writer_.write_u8(info.blueprint_replication_condition);
        if (nodes_[index].external_field) {
            return encode_external_extras(index, fields, depth);
        }
        return encode_extras(index, kind, fields, depth);
    }

    /** Writes metadata pairs in the stored sibling order. */
    Status encode_metadata(std::uint32_t field_index, const std::vector<std::uint32_t>& metadata) {
        if (metadata.size() > limits_.max_metadata_entries ||
            static_cast<std::uint64_t>(metadata.size()) > GMaxSchemaNodes) {
            return std::unexpected(error("Metadata pair count exceeds configured limit"));
        }
        write_i32(static_cast<std::int32_t>(metadata.size()));
        for (const std::uint32_t child : metadata) {
            const uasset_schema_node_info meta = nodes_[child].info;
            if (meta.kind != UASSET_SCHEMA_METADATA) {
                return std::unexpected(error("Metadata node has an invalid kind"));
            }
            if (meta.role != METADATA || meta.parent_index != field_index) {
                return std::unexpected(error("Invalid metadata node in field metadata map"));
            }
            const Status key_status = write_name(meta.name, "metadata key");
            if (!key_status) {
                return key_status;
            }
            const SchemaNodeRecord& record = nodes_[child];
            if (record.has_metadata_wire) {
                const Status str_status = writer_.write_fstring(record.metadata_wire);
                if (!str_status) {
                    return std::unexpected(error("Metadata FString encoding failed"));
                }
            } else {
                FString value;
                value.encoding = FString::Encoding::ansi;
                value.ansi.assign(record.metadata_value.begin(), record.metadata_value.end());
                const Status str_status = writer_.write_fstring(value);
                if (!str_status) {
                    return std::unexpected(error("Metadata FString encoding failed"));
                }
            }
        }
        return {};
    }

    /** Verifies an unsigned value fits its declared wire width. */
    static bool fits_unsigned(std::uint64_t value, unsigned bits) noexcept {
        return bits >= 64U || value <= ((std::uint64_t{1} << bits) - 1U);
    }

    /** Verifies a signed value fits its declared wire width. */
    static bool fits_signed(std::int64_t value, unsigned bits) noexcept {
        if (bits >= 64U) {
            return true;
        }
        const std::int64_t maximum = (std::int64_t{1} << (bits - 1U)) - 1;
        const std::int64_t minimum = -(std::int64_t{1} << (bits - 1U));
        return value >= minimum && value <= maximum;
    }

    /** Writes extras for a registered external field type from decoded records. */
    Status encode_external_extras(std::uint32_t field_index,
                                  const std::vector<std::uint32_t>& fields, std::size_t depth) {
        const std::vector<uasset_schema_extra_info>& extras = nodes_[field_index].external_extras;
        std::size_t cursor = 0U;
        for (const uasset_schema_extra_info& extra : extras) {
            if (extra.kind < UASSET_SCHEMA_EXTRA_UINT8 || extra.kind > UASSET_SCHEMA_EXTRA_NESTED_FIELD) {
                return std::unexpected(error("Unsupported external extra kind"));
            }
            switch (static_cast<uasset_schema_extra_kind>(extra.kind)) {
            case UASSET_SCHEMA_EXTRA_UINT8:
                if (!fits_unsigned(extra.unsigned_value, 8U)) {
                    return std::unexpected(error("External uint8 extra overflows"));
                }
                writer_.write_u8(static_cast<std::uint8_t>(extra.unsigned_value));
                break;
            case UASSET_SCHEMA_EXTRA_INT16:
                if (!fits_signed(extra.signed_value, 16U)) {
                    return std::unexpected(error("External int16 extra overflows"));
                }
                writer_.write_i16(static_cast<std::int16_t>(extra.signed_value));
                break;
            case UASSET_SCHEMA_EXTRA_UINT16:
                if (!fits_unsigned(extra.unsigned_value, 16U)) {
                    return std::unexpected(error("External uint16 extra overflows"));
                }
                writer_.write_u16(static_cast<std::uint16_t>(extra.unsigned_value));
                break;
            case UASSET_SCHEMA_EXTRA_INT32:
                if (!fits_signed(extra.signed_value, 32U)) {
                    return std::unexpected(error("External int32 extra overflows"));
                }
                writer_.write_i32(static_cast<std::int32_t>(extra.signed_value));
                break;
            case UASSET_SCHEMA_EXTRA_UINT32:
                if (!fits_unsigned(extra.unsigned_value, 32U)) {
                    return std::unexpected(error("External uint32 extra overflows"));
                }
                writer_.write_u32(static_cast<std::uint32_t>(extra.unsigned_value));
                break;
            case UASSET_SCHEMA_EXTRA_INT64:
                writer_.write_i64(extra.signed_value);
                break;
            case UASSET_SCHEMA_EXTRA_UINT64:
                writer_.write_u64(extra.unsigned_value);
                break;
            case UASSET_SCHEMA_EXTRA_FLOAT32:
                writer_.write_f32(static_cast<float>(extra.floating_value));
                break;
            case UASSET_SCHEMA_EXTRA_FLOAT64:
                writer_.write_f64(extra.floating_value);
                break;
            case UASSET_SCHEMA_EXTRA_BOOL32:
                if (extra.bool_value > 1U) {
                    return std::unexpected(error("External bool extra is not a boolean"));
                }
                writer_.write_bool32(extra.bool_value != 0U);
                break;
            case UASSET_SCHEMA_EXTRA_FNAME: {
                if (extra.has_name == 0U) {
                    return std::unexpected(error("External FName extra is missing"));
                }
                const Status name_status = write_name(extra.name, "external extra FName");
                if (!name_status) {
                    return name_status;
                }
                break;
            }
            case UASSET_SCHEMA_EXTRA_PACKAGE_REF: {
                if (extra.has_package_ref == 0U) {
                    return std::unexpected(error("External package reference extra is missing"));
                }
                const PackageIndexClassification classification = classify_package_index(
                    extra.package_ref, static_cast<std::int32_t>(package_.export_count()),
                    static_cast<std::int32_t>(package_.import_count()));
                if (!classification.valid) {
                    return std::unexpected(error("External package index is out of range"));
                }
                writer_.write_i32(extra.package_ref);
                break;
            }
            case UASSET_SCHEMA_EXTRA_NESTED_FIELD: {
                std::uint32_t child = 0U;
                const Status nested =
                    take_nested_field(field_index, extra.role, fields, cursor, child);
                if (!nested) {
                    return nested;
                }
                if (extra.child_node_index != UASSET_SCHEMA_NO_INDEX &&
                    extra.child_node_index != child) {
                    return std::unexpected(error("External nested extra child index disagrees"));
                }
                const Status encoded = encode_field(child, extra.role, depth + 1U, true);
                if (!encoded) {
                    return encoded;
                }
                break;
            }
            default:
                return std::unexpected(error("Unsupported external extra kind"));
            }
        }
        if (cursor != fields.size()) {
            return std::unexpected(error("Unexpected nested field for external schema field"));
        }
        return {};
    }

    /** Picks the next nested child and checks its role. */
    Status take_nested_field(std::uint32_t parent, std::uint32_t role,
                             const std::vector<std::uint32_t>& fields, std::size_t& cursor,
                             std::uint32_t& out) {
        if (cursor >= fields.size()) {
            return std::unexpected(error("Missing nested SerializeSingleField child"));
        }
        const std::uint32_t index = fields[cursor];
        const uasset_schema_node_info info = nodes_[index].info;
        if (info.parent_index != parent || info.role != role || info.kind != UASSET_SCHEMA_FIELD) {
            return std::unexpected(error("Nested field has unexpected role or parent"));
        }
        ++cursor;
        out = index;
        return {};
    }

    /** Encodes a nested SerializeSingleField child at the cursor. */
    Status encode_nested(std::uint32_t parent, std::uint32_t role,
                         const std::vector<std::uint32_t>& fields, std::size_t& cursor,
                         std::size_t depth) {
        std::uint32_t child = 0U;
        const Status taken = take_nested_field(parent, role, fields, cursor, child);
        if (!taken) {
            return taken;
        }
        return encode_field(child, role, depth + 1U, true);
    }

    /** Writes concrete type-specific extras after the FProperty base. */
    Status encode_extras(std::uint32_t field_index, uasset_schema_property_kind kind,
                         const std::vector<std::uint32_t>& fields, std::size_t depth) {
        const uasset_schema_node_info info = nodes_[field_index].info;
        std::size_t cursor = 0U;
        const auto finish = [&]() -> Status {
            if (cursor != fields.size()) {
                return std::unexpected(error("Unexpected nested field for schema property"));
            }
            return {};
        };
        switch (kind) {
        case UASSET_SCHEMA_PROPERTY_BYTE: {
            const Status primary = encode_primary_ref(info, "ByteProperty Enum");
            if (!primary) {
                return primary;
            }
            return finish();
        }
        case UASSET_SCHEMA_PROPERTY_ENUM: {
            const Status primary = encode_primary_ref(info, "EnumProperty Enum");
            if (!primary) {
                return primary;
            }
            const Status nested = encode_nested(field_index, UNDERLYING, fields, cursor, depth);
            if (!nested) {
                return nested;
            }
            return finish();
        }
        case UASSET_SCHEMA_PROPERTY_BOOL: {
            if (info.has_bool_layout == 0U) {
                return std::unexpected(error("BoolProperty lacks its layout bytes"));
            }
            writer_.write_u8(info.bool_field_size);
            writer_.write_u8(info.bool_byte_offset);
            writer_.write_u8(info.bool_byte_mask);
            writer_.write_u8(info.bool_field_mask);
            writer_.write_u8(info.bool_bool_size);
            writer_.write_u8(info.bool_native_bool);
            return finish();
        }
        case UASSET_SCHEMA_PROPERTY_OBJECT:
        case UASSET_SCHEMA_PROPERTY_WEAK_OBJECT:
        case UASSET_SCHEMA_PROPERTY_LAZY_OBJECT:
        case UASSET_SCHEMA_PROPERTY_INTERFACE:
        case UASSET_SCHEMA_PROPERTY_SOFT_OBJECT:
        case UASSET_SCHEMA_PROPERTY_STRUCT: {
            const Status primary = encode_primary_ref(info, "Object-family package index");
            if (!primary) {
                return primary;
            }
            return finish();
        }
        case UASSET_SCHEMA_PROPERTY_CLASS:
        case UASSET_SCHEMA_PROPERTY_SOFT_CLASS: {
            const Status primary = encode_primary_ref(info, "PropertyClass");
            if (!primary) {
                return primary;
            }
            const Status secondary = encode_secondary_ref(info, "MetaClass");
            if (!secondary) {
                return secondary;
            }
            return finish();
        }
        case UASSET_SCHEMA_PROPERTY_ARRAY:
        case UASSET_SCHEMA_PROPERTY_SET:
        case UASSET_SCHEMA_PROPERTY_OPTIONAL:
        case UASSET_SCHEMA_PROPERTY_VERSE_STRING: {
            const Status nested = encode_nested(field_index, INNER, fields, cursor, depth);
            if (!nested) {
                return nested;
            }
            return finish();
        }
        case UASSET_SCHEMA_PROPERTY_MAP: {
            const Status key = encode_nested(field_index, KEY, fields, cursor, depth);
            if (!key) {
                return key;
            }
            const Status value = encode_nested(field_index, VALUE, fields, cursor, depth);
            if (!value) {
                return value;
            }
            return finish();
        }
        case UASSET_SCHEMA_PROPERTY_DELEGATE:
        case UASSET_SCHEMA_PROPERTY_MULTICAST_INLINE_DELEGATE:
        case UASSET_SCHEMA_PROPERTY_MULTICAST_SPARSE_DELEGATE: {
            const Status primary = encode_primary_ref(info, "Delegate SignatureFunction");
            if (!primary) {
                return primary;
            }
            return finish();
        }
        case UASSET_SCHEMA_PROPERTY_FIELDPATH: {
            if (info.has_field_path_property_class == 0U) {
                return std::unexpected(error("FieldPathProperty lacks its PropertyClass FName"));
            }
            const Status name_status =
                write_name(info.field_path_property_class, "FieldPathProperty PropertyClass");
            if (!name_status) {
                return name_status;
            }
            return finish();
        }
        case UASSET_SCHEMA_PROPERTY_VERSE_CLASS: {
            const Status primary = encode_primary_ref(info, "PropertyClass");
            if (!primary) {
                return primary;
            }
            const Status secondary = encode_secondary_ref(info, "MetaClass");
            if (!secondary) {
                return secondary;
            }
            if (info.has_verse_flags == 0U) {
                return std::unexpected(error("VerseClassProperty lacks its boolean flags"));
            }
            writer_.write_bool32(info.verse_requires_concrete != 0U);
            writer_.write_bool32(info.verse_requires_castable != 0U);
            return finish();
        }
        case UASSET_SCHEMA_PROPERTY_INT8:
        case UASSET_SCHEMA_PROPERTY_INT16:
        case UASSET_SCHEMA_PROPERTY_INT32:
        case UASSET_SCHEMA_PROPERTY_INT64:
        case UASSET_SCHEMA_PROPERTY_UINT16:
        case UASSET_SCHEMA_PROPERTY_UINT32:
        case UASSET_SCHEMA_PROPERTY_UINT64:
        case UASSET_SCHEMA_PROPERTY_FLOAT:
        case UASSET_SCHEMA_PROPERTY_DOUBLE:
        case UASSET_SCHEMA_PROPERTY_NAME:
        case UASSET_SCHEMA_PROPERTY_STR:
        case UASSET_SCHEMA_PROPERTY_UTF8STR:
        case UASSET_SCHEMA_PROPERTY_ANSISTR:
        case UASSET_SCHEMA_PROPERTY_TEXT:
        case UASSET_SCHEMA_PROPERTY_VERSE_DYNAMIC:
        case UASSET_SCHEMA_PROPERTY_VERSE_CELL:
        case UASSET_SCHEMA_PROPERTY_VERSE_VALUE:
        case UASSET_SCHEMA_PROPERTY_VERSE_REST_VALUE:
            return finish();
        default:
            return std::unexpected(error("Unsupported schema property kind"));
        }
    }

    /** Writes a primary package index extra. */
    Status encode_primary_ref(const uasset_schema_node_info& info, const char* field) {
        if (info.has_object_ref == 0U) {
            return std::unexpected(error(std::string(field) + " is missing its package index"));
        }
        const PackageIndexClassification classification = classify_package_index(
            info.object_ref, static_cast<std::int32_t>(package_.export_count()),
            static_cast<std::int32_t>(package_.import_count()));
        if (!classification.valid) {
            return std::unexpected(error(std::string(field) + " package index is out of range"));
        }
        writer_.write_i32(info.object_ref);
        return {};
    }

    /** Writes a secondary package index extra. */
    Status encode_secondary_ref(const uasset_schema_node_info& info, const char* field) {
        if (info.has_secondary_object_ref == 0U) {
            return std::unexpected(error(std::string(field) + " is missing its package index"));
        }
        const PackageIndexClassification classification = classify_package_index(
            info.secondary_object_ref, static_cast<std::int32_t>(package_.export_count()),
            static_cast<std::int32_t>(package_.import_count()));
        if (!classification.valid) {
            return std::unexpected(error(std::string(field) + " package index is out of range"));
        }
        writer_.write_i32(info.secondary_object_ref);
        return {};
    }

    BinaryWriter writer_;
    const Package& package_;
    const std::vector<SchemaNodeRecord>& nodes_;
    ParseLimits limits_;
};

} // namespace

ValueResult<std::vector<std::uint8_t>>
encode_schema_list(const Package& package, const std::vector<SchemaNodeRecord>& nodes,
                   bool editor_metadata) {
    if (!editor_metadata) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Schema list encoding requires the editor metadata block",
                                          GSection));
    }
    if (package.summary.is_filter_editor_only()) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Filtered packages do not contain the schema metadata block", GSection));
    }
    SchemaEncoder encoder(package, nodes);
    return encoder.encode();
}

} // namespace libuasset
