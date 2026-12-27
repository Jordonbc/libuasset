// SPDX-License-Identifier: MPL-2.0

#include "schema/schema_list.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "format/binary_io.h"
#include "package/package_tables.h"
#include "schema/schema_registry.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "schema-list";
constexpr std::uint64_t kMaxSchemaNodes = 65536ULL;
constexpr std::size_t kMaxNestingDepth = 64U;
constexpr std::size_t kNameRefBytes = 8U;
constexpr std::size_t kUint32Bytes = 4U;
constexpr std::size_t kFieldBasePrefixBytes = kNameRefBytes + kUint32Bytes + kUint32Bytes;
constexpr std::size_t kFPropertyBaseBytes = 27U;
constexpr std::size_t kMinFieldEntryBytes =
    kNameRefBytes + kFieldBasePrefixBytes + kFPropertyBaseBytes;
constexpr std::size_t kMinMetadataPairBytes = kNameRefBytes + kUint32Bytes;
constexpr std::uint32_t kMinArrayDim = 1U;
constexpr std::uint32_t kMinElementSize = 0U;

/**
 * Maps one serialized field type FName string to its public property kind.
 */
struct PropertyTypeEntry {
    /** Serialized type FName text. */
    std::string_view name;
    /** Decoded property kind. */
    SchemaPropertyKind kind;
};

constexpr PropertyTypeEntry kPropertyTypes[] = {
    {"Int8Property", GSchemaPropertyInt8},
    {"Int16Property", GSchemaPropertyInt16},
    {"IntProperty", GSchemaPropertyInt32},
    {"Int64Property", GSchemaPropertyInt64},
    {"UInt16Property", GSchemaPropertyUInt16},
    {"UInt32Property", GSchemaPropertyUInt32},
    {"UInt64Property", GSchemaPropertyUInt64},
    {"FloatProperty", GSchemaPropertyFloat},
    {"DoubleProperty", GSchemaPropertyDouble},
    {"BoolProperty", GSchemaPropertyBool},
    {"ByteProperty", GSchemaPropertyByte},
    {"EnumProperty", GSchemaPropertyEnum},
    {"NameProperty", GSchemaPropertyName},
    {"StrProperty", GSchemaPropertyStr},
    {"Utf8StrProperty", GSchemaPropertyUtf8Str},
    {"AnsiStrProperty", GSchemaPropertyAnsiStr},
    {"TextProperty", GSchemaPropertyText},
    {"ObjectProperty", GSchemaPropertyObject},
    {"WeakObjectProperty", GSchemaPropertyWeakObject},
    {"LazyObjectProperty", GSchemaPropertyLazyObject},
    {"InterfaceProperty", GSchemaPropertyInterface},
    {"ClassProperty", GSchemaPropertyClass},
    {"SoftObjectProperty", GSchemaPropertySoftObject},
    {"SoftClassProperty", GSchemaPropertySoftClass},
    {"StructProperty", GSchemaPropertyStruct},
    {"ArrayProperty", GSchemaPropertyArray},
    {"SetProperty", GSchemaPropertySet},
    {"OptionalProperty", GSchemaPropertyOptional},
    {"MapProperty", GSchemaPropertyMap},
    {"DelegateProperty", GSchemaPropertyDelegate},
    {"MulticastInlineDelegateProperty", GSchemaPropertyMulticastInlineDelegate},
    {"MulticastSparseDelegateProperty", GSchemaPropertyMulticastSparseDelegate},
    {"FieldPathProperty", GSchemaPropertyFieldPath},
    {"VerseClassProperty", GSchemaPropertyVerseClass},
    {"VerseStringProperty", GSchemaPropertyVerseString},
    {"VerseDynamicProperty", GSchemaPropertyVerseDynamic},
    {"VCellProperty", GSchemaPropertyVerseCell},
    {"VValueProperty", GSchemaPropertyVerseValue},
    {"VRestValueProperty", GSchemaPropertyVerseRestValue},
};

/**
 * Parser for one self-delimiting schema property list.
 */
class SchemaParser {
  public:
    /**
     * Constructs a parser over caller-provided bytes using package byte order.
     */
    SchemaParser(const Package& package, std::span<const std::uint8_t> data,
                 const SchemaRegistry* registry)
        : reader_(data, package.byte_swapped), package_(package), limits_(package.limits),
          registry_(registry) {}

    /**
     * Parses the whole schema property list and returns its node array.
     */
    ValueResult<ParsedSchemaList> parse() {
        std::int32_t property_count = 0;
        const Status count_status = read_i32(property_count, "PropertyCount");
        if (!count_status) {
            return std::unexpected(count_status.error());
        }
        if (property_count < 0) {
            return std::unexpected(malformed_error("PropertyCount is negative", 0U));
        }
        const std::uint64_t count = static_cast<std::uint64_t>(property_count);
        if (count > limits_.max_section_entries || count > kMaxSchemaNodes) {
            return std::unexpected(
                malformed_error("PropertyCount exceeds configured limit", kUint32Bytes));
        }
        if (count > reader_.remaining() / kMinFieldEntryBytes) {
            return std::unexpected(
                malformed_error("PropertyCount exceeds remaining input", kUint32Bytes));
        }
        if (count + 1U > kMaxSchemaNodes) {
            return std::unexpected(malformed_error("Schema node budget exceeded", kUint32Bytes));
        }

        SchemaNodeDescriptor root{};
        root.kind = GSchemaKindRoot;
        root.role = GSchemaRoleRoot;
        root.property_kind = GSchemaPropertyUnknown;
        root.byte_offset = 0U;
        root.property_count = static_cast<std::uint32_t>(property_count);
        std::uint32_t root_index = 0U;
        const Status root_status = add_node(GSchemaNoIndex, root, root_index);
        if (!root_status) {
            return std::unexpected(root_status.error());
        }

        for (std::int32_t index = 0; index < property_count; ++index) {
            std::uint32_t field_index = 0U;
            const Status field_status =
                parse_field(root_index, GSchemaRoleProperty, 1U, false, field_index);
            if (!field_status) {
                return std::unexpected(field_status.error());
            }
        }

        const std::uint64_t consumed = reader_.position();
        nodes_[root_index].info.byte_size = consumed;
        ParsedSchemaList result;
        result.nodes = std::move(nodes_);
        result.consumed = static_cast<std::size_t>(consumed);
        return result;
    }

  private:
    /** Builds a malformed-property Error with schema section context. */
    Error malformed_error(const std::string& message, std::uint64_t offset) const {
        return make_error(ErrorCategory::malformed_property, message, GSection, offset);
    }

    /** Wraps a BinaryReader Status as a schema malformed-property Status. */
    Status wrap_status(const Status& status, const char* field) const {
        if (status) {
            return {};
        }
        const Error& source = status.error();
        const std::uint64_t offset = source.has_offset ? source.offset : reader_.position();
        return std::unexpected(malformed_error(std::string(field) + ": " + source.message, offset));
    }

    /** Reads a uint8 and maps failures to malformed_property. */
    Status read_u8(std::uint8_t& out, const char* field) {
        return wrap_status(reader_.read_u8(out), field);
    }

    /** Reads a uint16 and maps failures to malformed_property. */
    Status read_u16(std::uint16_t& out, const char* field) {
        return wrap_status(reader_.read_u16(out), field);
    }

    /** Reads a uint32 and maps failures to malformed_property. */
    Status read_u32(std::uint32_t& out, const char* field) {
        return wrap_status(reader_.read_u32(out), field);
    }

    /** Reads an int32 and maps failures to malformed_property. */
    Status read_i32(std::int32_t& out, const char* field) {
        return wrap_status(reader_.read_i32(out), field);
    }

    /** Reads a uint64 and maps failures to malformed_property. */
    Status read_u64(std::uint64_t& out, const char* field) {
        return wrap_status(reader_.read_u64(out), field);
    }

    /** Reads a strict 32-bit archive boolean (0/1 only). */
    Status read_bool32(bool& out, const char* field) {
        return wrap_status(reader_.read_bool32(out), field);
    }

    /** Reads an FName reference and maps failures to malformed_property. */
    Status read_name_ref(NameRef& out, const char* field) {
        return wrap_status(reader_.read_name_ref(out), field);
    }

    /** Reads an FString and maps failures to malformed_property. */
    ValueResult<FString> read_fstring(const char* field) {
        ValueResult<FString> value = reader_.read_fstring(limits_);
        if (!value) {
            const Error& source = value.error();
            const std::uint64_t offset = source.has_offset ? source.offset : reader_.position();
            return std::unexpected(
                malformed_error(std::string(field) + ": " + source.message, offset));
        }
        return value;
    }

    /** Validates that an FName reference indexes an existing name table entry. */
    Status validate_name(const NameRef& reference, const char* field, std::uint64_t offset) const {
        if (package_.names.get(reference.index) == nullptr) {
            return std::unexpected(
                malformed_error(std::string(field) + " FName index " +
                                    std::to_string(reference.index) + " is out of range for " +
                                    std::to_string(package_.name_count()) + " name entries",
                                offset));
        }
        return {};
    }

    /** Resolves a field type FName against the known field descriptor table. */
    SchemaPropertyKind classify_type(const NameRef& reference) const {
        if (reference.number != 0) {
            return GSchemaPropertyUnknown;
        }
        const NameEntry* entry = package_.names.get(reference.index);
        if (entry == nullptr) {
            return GSchemaPropertyUnknown;
        }
        const std::string text = entry->name.to_utf8();
        for (const PropertyTypeEntry& type : kPropertyTypes) {
            if (type.name == std::string_view(text.data(), text.size())) {
                return type.kind;
            }
        }
        return GSchemaPropertyUnknown;
    }

    /** Appends a node, initializes links and attaches it under parent. */
    Status add_node(std::uint32_t parent, SchemaNodeDescriptor info, std::uint32_t& out_index) {
        if (static_cast<std::uint64_t>(nodes_.size()) >= kMaxSchemaNodes) {
            return std::unexpected(
                malformed_error("Schema node budget exceeded", reader_.position()));
        }
        info.struct_size = static_cast<std::uint32_t>(sizeof(SchemaNodeDescriptor));
        info.parent_index = parent;
        info.first_child = GSchemaNoIndex;
        info.next_sibling = GSchemaNoIndex;
        const std::uint32_t index = static_cast<std::uint32_t>(nodes_.size());
        nodes_.push_back(SchemaNodeRecord{info, std::string(), FString{}, false, false, {}});
        last_child_.push_back(GSchemaNoIndex);
        if (parent != GSchemaNoIndex) {
            if (nodes_[parent].info.child_count == 0U) {
                nodes_[parent].info.first_child = index;
            } else {
                const std::uint32_t previous = last_child_[parent];
                nodes_[previous].info.next_sibling = index;
            }
            last_child_[parent] = index;
            nodes_[parent].info.child_count += 1U;
        }
        out_index = index;
        return {};
    }

    /** Parses one top-level or nested field entry with its type FName. */
    Status parse_field(std::uint32_t parent, std::uint32_t role, std::size_t depth, bool allow_none,
                       std::uint32_t& out_index) {
        const std::uint64_t entry_start = reader_.position();
        const std::size_t max_depth = limits_.max_nesting_depth < kMaxNestingDepth
                                          ? limits_.max_nesting_depth
                                          : kMaxNestingDepth;
        if (depth > max_depth) {
            return std::unexpected(
                malformed_error("Schema nesting depth exceeds configured limit", entry_start));
        }
        NameRef type_reference;
        Status status = read_name_ref(type_reference, "field type");
        if (!status) {
            return status;
        }
        status = validate_name(type_reference, "field type", entry_start);
        if (!status) {
            return status;
        }
        if (package_.names.is_none(type_reference)) {
            if (!allow_none) {
                return std::unexpected(
                    malformed_error("Top-level field type FName is None", entry_start));
            }
            SchemaNodeDescriptor info{};
            info.kind = GSchemaKindField;
            info.role = role;
            info.property_kind = GSchemaPropertyUnknown;
            info.type_name = type_reference;
            info.byte_offset = entry_start;
            const Status add_status = add_node(parent, info, out_index);
            if (!add_status) {
                return add_status;
            }
            nodes_[out_index].info.byte_size = reader_.position() - entry_start;
            return {};
        }
        SchemaPropertyKind kind = classify_type(type_reference);
        const ExternalFieldSpec* external = nullptr;
        if (kind == GSchemaPropertyUnknown && registry_ != nullptr && type_reference.number == 0) {
            const NameEntry* entry = package_.names.get(type_reference.index);
            if (entry != nullptr) {
                const std::string text = entry->name.to_utf8();
                external = registry_->find(text);
            }
        }
        if (kind == GSchemaPropertyUnknown && external == nullptr) {
            return std::unexpected(malformed_error("Unknown schema field type name", entry_start));
        }
        SchemaNodeDescriptor info{};
        info.kind = GSchemaKindField;
        info.role = role;
        info.property_kind = kind;
        info.type_name = type_reference;
        info.byte_offset = entry_start;
        const Status add_status = add_node(parent, info, out_index);
        if (!add_status) {
            return add_status;
        }
        const Status body_status = parse_field_body(out_index, kind, depth, external);
        if (!body_status) {
            return body_status;
        }
        nodes_[out_index].info.byte_size = reader_.position() - entry_start;
        return {};
    }

    /** Parses FField base, metadata map, FProperty base and type extras. */
    Status parse_field_body(std::uint32_t field_index, SchemaPropertyKind kind, std::size_t depth,
                            const ExternalFieldSpec* external) {
        const std::uint64_t name_offset = reader_.position();
        NameRef field_name;
        Status status = read_name_ref(field_name, "field NamePrivate");
        if (!status) {
            return status;
        }
        status = validate_name(field_name, "field NamePrivate", name_offset);
        if (!status) {
            return status;
        }
        nodes_[field_index].info.name = field_name;

        std::uint32_t flags_dummy = 0U;
        status = read_u32(flags_dummy, "FField FlagsPrivateDummy");
        if (!status) {
            return status;
        }
        nodes_[field_index].info.field_flags_dummy = flags_dummy;
        bool has_metadata = false;
        status = read_bool32(has_metadata, "metadata presence");
        if (!status) {
            return status;
        }
        nodes_[field_index].info.has_metadata = has_metadata ? 1U : 0U;
        if (has_metadata) {
            status = parse_metadata(field_index);
            if (!status) {
                return status;
            }
        }

        const std::uint64_t array_dim_offset = reader_.position();
        std::int32_t array_dim = 0;
        status = read_i32(array_dim, "ArrayDim");
        if (!status) {
            return status;
        }
        if (array_dim < static_cast<std::int32_t>(kMinArrayDim)) {
            return std::unexpected(
                malformed_error("ArrayDim must be at least 1", array_dim_offset));
        }
        nodes_[field_index].info.array_dim = array_dim;

        const std::uint64_t element_size_offset = reader_.position();
        std::int32_t element_size = 0;
        status = read_i32(element_size, "ElementSize");
        if (!status) {
            return status;
        }
        if (element_size < static_cast<std::int32_t>(kMinElementSize)) {
            return std::unexpected(malformed_error("ElementSize is negative", element_size_offset));
        }
        nodes_[field_index].info.element_size = element_size;

        std::uint64_t property_flags = 0U;
        status = read_u64(property_flags, "PropertyFlags");
        if (!status) {
            return status;
        }
        nodes_[field_index].info.property_flags = property_flags;

        std::uint16_t default_rep_index = 0U;
        status = read_u16(default_rep_index, "DefaultRepIndex");
        if (!status) {
            return status;
        }
        nodes_[field_index].info.default_rep_index = default_rep_index;

        const std::uint64_t rep_notify_offset = reader_.position();
        NameRef rep_notify;
        status = read_name_ref(rep_notify, "RepNotifyFunc");
        if (!status) {
            return status;
        }
        status = validate_name(rep_notify, "RepNotifyFunc", rep_notify_offset);
        if (!status) {
            return status;
        }
        nodes_[field_index].info.rep_notify_func = rep_notify;

        std::uint8_t replication_condition = 0U;
        status = read_u8(replication_condition, "BlueprintReplicationCondition");
        if (!status) {
            return status;
        }
        nodes_[field_index].info.blueprint_replication_condition = replication_condition;
        if (external != nullptr) {
            return parse_registered_extras(field_index, *external, depth);
        }
        return parse_extras(field_index, kind, depth);
    }

    /** Parses declarative extras for a registry-provided external field type. */
    Status parse_registered_extras(std::uint32_t field_index, const ExternalFieldSpec& spec,
                                   std::size_t depth) {
        // Nested field parsing appends nodes and updates the live node's
        // child links/counts; keep a detached copy only for extra-carried
        // reference fields and merge those back without clobbering children.
        ExternalFieldExtraResult result;
        const auto nest = [this, field_index, depth](std::uint32_t role,
                                                     std::uint32_t& child_index) -> Status {
            return parse_field(field_index, role, depth + 1U, true, child_index);
        };
        const Status status =
            parse_external_field_extras(reader_, package_, limits_, spec, result, nest);
        if (!status) {
            return status;
        }
        nodes_[field_index].info.object_ref = result.object_ref;
        nodes_[field_index].info.has_object_ref = result.has_object_ref;
        nodes_[field_index].info.secondary_object_ref = result.secondary_object_ref;
        nodes_[field_index].info.has_secondary_object_ref = result.has_secondary_object_ref;
        nodes_[field_index].external_extras = std::move(result.extras);
        nodes_[field_index].external_field = true;
        return {};
    }

    /** Parses metadata map pair count and ordered FName/FString pairs. */
    Status parse_metadata(std::uint32_t field_index) {
        std::int32_t pair_count = 0;
        Status status = read_i32(pair_count, "metadata pair count");
        if (!status) {
            return status;
        }
        if (pair_count < 0) {
            return std::unexpected(malformed_error("Metadata pair count is negative",
                                                   reader_.position() - kUint32Bytes));
        }
        const std::uint64_t count = static_cast<std::uint64_t>(pair_count);
        if (count > limits_.max_metadata_entries) {
            return std::unexpected(malformed_error("Metadata pair count exceeds configured limit",
                                                   reader_.position() - kUint32Bytes));
        }
        if (count > reader_.remaining() / kMinMetadataPairBytes) {
            return std::unexpected(malformed_error("Metadata pair count exceeds remaining input",
                                                   reader_.position() - kUint32Bytes));
        }
        if (static_cast<std::uint64_t>(nodes_.size()) + count > kMaxSchemaNodes) {
            return std::unexpected(
                malformed_error("Schema node budget exceeded", reader_.position() - kUint32Bytes));
        }
        for (std::int32_t index = 0; index < pair_count; ++index) {
            const std::uint64_t pair_start = reader_.position();
            NameRef key;
            status = read_name_ref(key, "metadata key");
            if (!status) {
                return status;
            }
            status = validate_name(key, "metadata key", pair_start);
            if (!status) {
                return status;
            }
            ValueResult<FString> value = read_fstring("metadata value");
            if (!value) {
                return std::unexpected(value.error());
            }
            FString wire_value = *value;
            std::string text = wire_value.to_utf8();
            const std::uint64_t pair_end = reader_.position();
            SchemaNodeDescriptor info{};
            info.kind = GSchemaKindMetadata;
            info.role = GSchemaRoleMetadata;
            info.property_kind = GSchemaPropertyUnknown;
            info.name = key;
            info.byte_offset = pair_start;
            info.byte_size = pair_end - pair_start;
            std::uint32_t metadata_index = 0U;
            const Status add_status = add_node(field_index, info, metadata_index);
            if (!add_status) {
                return add_status;
            }
            nodes_[metadata_index].metadata_value = std::move(text);
            nodes_[metadata_index].metadata_wire = std::move(wire_value);
            nodes_[metadata_index].has_metadata_wire = true;
        }
        return {};
    }

    /** Reads and validates a raw package index. */
    Status read_validated_object_ref(std::int32_t& out, const char* field) {
        const std::uint64_t offset = reader_.position();
        Status status = read_i32(out, field);
        if (!status) {
            return status;
        }
        const PackageIndexClassification classification =
            classify_package_index(out, static_cast<std::int32_t>(package_.export_count()),
                                   static_cast<std::int32_t>(package_.import_count()));
        if (!classification.valid) {
            return std::unexpected(malformed_error(
                std::string(field) + " package index " + std::to_string(out) +
                    " is out of range for " + std::to_string(package_.export_count()) +
                    " exports and " + std::to_string(package_.import_count()) + " imports",
                offset));
        }
        return {};
    }

    /** Reads an object ref, validates it and stores it as primary object_ref. */
    Status set_primary_object_ref(std::uint32_t field_index, const char* field) {
        std::int32_t raw = 0;
        const Status status = read_validated_object_ref(raw, field);
        if (!status) {
            return status;
        }
        nodes_[field_index].info.object_ref = raw;
        nodes_[field_index].info.has_object_ref = 1U;
        return {};
    }

    /** Reads, validates and stores a secondary object ref (for example MetaClass). */
    Status set_secondary_object_ref(std::uint32_t field_index, const char* field) {
        std::int32_t raw = 0;
        const Status status = read_validated_object_ref(raw, field);
        if (!status) {
            return status;
        }
        nodes_[field_index].info.secondary_object_ref = raw;
        nodes_[field_index].info.has_secondary_object_ref = 1U;
        return {};
    }

    /** Parses BoolProperty's six one-byte layout fields. */
    Status parse_bool_layout(std::uint32_t field_index) {
        std::uint8_t field_size = 0U;
        Status status = read_u8(field_size, "BoolProperty FieldSize");
        if (!status) {
            return status;
        }
        std::uint8_t byte_offset = 0U;
        status = read_u8(byte_offset, "BoolProperty ByteOffset");
        if (!status) {
            return status;
        }
        std::uint8_t byte_mask = 0U;
        status = read_u8(byte_mask, "BoolProperty ByteMask");
        if (!status) {
            return status;
        }
        std::uint8_t field_mask = 0U;
        status = read_u8(field_mask, "BoolProperty FieldMask");
        if (!status) {
            return status;
        }
        std::uint8_t bool_size = 0U;
        status = read_u8(bool_size, "BoolProperty BoolSize");
        if (!status) {
            return status;
        }
        std::uint8_t native_bool = 0U;
        status = read_u8(native_bool, "BoolProperty NativeBool");
        if (!status) {
            return status;
        }
        nodes_[field_index].info.bool_field_size = field_size;
        nodes_[field_index].info.bool_byte_offset = byte_offset;
        nodes_[field_index].info.bool_byte_mask = byte_mask;
        nodes_[field_index].info.bool_field_mask = field_mask;
        nodes_[field_index].info.bool_bool_size = bool_size;
        nodes_[field_index].info.bool_native_bool = native_bool;
        nodes_[field_index].info.has_bool_layout = 1U;
        return {};
    }

    /** Parses ClassProperty/SoftClassProperty/VerseClassProperty extras. */
    Status parse_class_extras(std::uint32_t field_index, bool verse) {
        Status status = set_primary_object_ref(field_index, "PropertyClass");
        if (!status) {
            return status;
        }
        status = set_secondary_object_ref(field_index, "MetaClass");
        if (!status) {
            return status;
        }
        if (!verse) {
            return {};
        }
        bool requires_concrete = false;
        status = read_bool32(requires_concrete, "VerseClassProperty bRequiresConcrete");
        if (!status) {
            return status;
        }
        bool requires_castable = false;
        status = read_bool32(requires_castable, "VerseClassProperty bRequiresCastable");
        if (!status) {
            return status;
        }
        nodes_[field_index].info.verse_requires_concrete =
            static_cast<std::uint8_t>(requires_concrete ? 1U : 0U);
        nodes_[field_index].info.verse_requires_castable =
            static_cast<std::uint8_t>(requires_castable ? 1U : 0U);
        nodes_[field_index].info.has_verse_flags = 1U;
        return {};
    }

    /** Parses FieldPathProperty's trailing PropertyClass FName. */
    Status parse_field_path_class(std::uint32_t field_index) {
        const std::uint64_t offset = reader_.position();
        NameRef property_class;
        Status status = read_name_ref(property_class, "FieldPathProperty PropertyClass");
        if (!status) {
            return status;
        }
        status = validate_name(property_class, "FieldPathProperty PropertyClass", offset);
        if (!status) {
            return status;
        }
        nodes_[field_index].info.field_path_property_class = property_class;
        nodes_[field_index].info.has_field_path_property_class = 1U;
        return {};
    }

    /** Parses nested SerializeSingleField children with a given role. */
    Status parse_nested_field(std::uint32_t field_index, std::uint32_t role, std::size_t depth) {
        std::uint32_t child_index = 0U;
        return parse_field(field_index, role, depth + 1U, true, child_index);
    }

    /** Parses concrete type-specific field extras after the FProperty base. */
    Status parse_extras(std::uint32_t field_index, SchemaPropertyKind kind, std::size_t depth) {
        switch (kind) {
        case GSchemaPropertyByte:
            return set_primary_object_ref(field_index, "ByteProperty Enum");
        case GSchemaPropertyEnum: {
            Status status = set_primary_object_ref(field_index, "EnumProperty Enum");
            if (!status) {
                return status;
            }
            return parse_nested_field(field_index, GSchemaRoleUnderlying, depth);
        }
        case GSchemaPropertyBool:
            return parse_bool_layout(field_index);
        case GSchemaPropertyObject:
            return set_primary_object_ref(field_index, "ObjectProperty PropertyClass");
        case GSchemaPropertyWeakObject:
            return set_primary_object_ref(field_index, "WeakObjectProperty PropertyClass");
        case GSchemaPropertyLazyObject:
            return set_primary_object_ref(field_index, "LazyObjectProperty PropertyClass");
        case GSchemaPropertyInterface:
            return set_primary_object_ref(field_index, "InterfaceProperty InterfaceClass");
        case GSchemaPropertyClass:
        case GSchemaPropertySoftClass:
            return parse_class_extras(field_index, false);
        case GSchemaPropertySoftObject:
            return set_primary_object_ref(field_index, "SoftObjectProperty PropertyClass");
        case GSchemaPropertyStruct:
            return set_primary_object_ref(field_index, "StructProperty Struct");
        case GSchemaPropertyArray:
            return parse_nested_field(field_index, GSchemaRoleInner, depth);
        case GSchemaPropertySet:
            return parse_nested_field(field_index, GSchemaRoleInner, depth);
        case GSchemaPropertyOptional:
            return parse_nested_field(field_index, GSchemaRoleInner, depth);
        case GSchemaPropertyMap: {
            Status status = parse_nested_field(field_index, GSchemaRoleKey, depth);
            if (!status) {
                return status;
            }
            return parse_nested_field(field_index, GSchemaRoleValue, depth);
        }
        case GSchemaPropertyDelegate:
            return set_primary_object_ref(field_index, "DelegateProperty SignatureFunction");
        case GSchemaPropertyMulticastInlineDelegate:
            return set_primary_object_ref(field_index,
                                          "MulticastInlineDelegateProperty SignatureFunction");
        case GSchemaPropertyMulticastSparseDelegate:
            return set_primary_object_ref(field_index,
                                          "MulticastSparseDelegateProperty SignatureFunction");
        case GSchemaPropertyFieldPath:
            return parse_field_path_class(field_index);
        case GSchemaPropertyVerseClass:
            return parse_class_extras(field_index, true);
        case GSchemaPropertyVerseString:
            return parse_nested_field(field_index, GSchemaRoleInner, depth);
        case GSchemaPropertyInt8:
        case GSchemaPropertyInt16:
        case GSchemaPropertyInt32:
        case GSchemaPropertyInt64:
        case GSchemaPropertyUInt16:
        case GSchemaPropertyUInt32:
        case GSchemaPropertyUInt64:
        case GSchemaPropertyFloat:
        case GSchemaPropertyDouble:
        case GSchemaPropertyName:
        case GSchemaPropertyStr:
        case GSchemaPropertyUtf8Str:
        case GSchemaPropertyAnsiStr:
        case GSchemaPropertyText:
        case GSchemaPropertyVerseDynamic:
        case GSchemaPropertyVerseCell:
        case GSchemaPropertyVerseValue:
        case GSchemaPropertyVerseRestValue:
            return {};
        default:
            return {};
        }
    }

    BinaryReader reader_;
    const Package& package_;
    ParseLimits limits_;
    const SchemaRegistry* registry_ = nullptr;
    std::vector<SchemaNodeRecord> nodes_;
    std::vector<std::uint32_t> last_child_;
};

} // namespace

bool is_builtin_schema_property_type(std::string_view name) noexcept {
    for (const PropertyTypeEntry& type : kPropertyTypes) {
        if (type.name == name) {
            return true;
        }
    }
    return false;
}

ValueResult<ParsedSchemaList> decode_schema_list(const Package& package,
                                                 std::span<const std::uint8_t> data,
                                                 bool editor_metadata,
                                                 const SchemaRegistry* registry) {
    if (!editor_metadata) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Schema list decoding requires the editor metadata block",
                                          GSection));
    }
    if (package.summary.is_filter_editor_only()) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Filtered packages do not contain the schema metadata block", GSection));
    }
    const std::optional<std::int32_t> core_version =
        package.summary.custom_versions.version(kCoreObjectVersionKey);
    if (core_version.has_value() && *core_version < custom_version::kCoreFProperties) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "Legacy pre-FProperties UStruct schema layout is unsupported", GSection));
    }
    SchemaParser parser(package, data, registry);
    return parser.parse();
}

} // namespace libuasset
