// SPDX-License-Identifier: MPL-2.0

#include "schema/schema_list.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"
#include "schema/schema_list_wire.h"
#include "schema/schema_registry.h"

namespace libuasset {
namespace {

constexpr const char* GSection = schema_wire::GSection;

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
        : reader_(data, package.byte_swapped),
          context_(package.summary.versions, package.summary.custom_versions, package.limits),
          archive_(reader_, context_), package_(package), limits_(package.limits),
          registry_(registry) {}

    /**
     * Parses the whole schema property list and returns its node array.
     */
    ValueResult<ParsedSchemaList> parse() {
        std::int32_t property_count = 0;
        const Status count_status =
            schema_wire::serialize_header_property_count(archive_, property_count);
        if (!count_status) {
            return std::unexpected(count_status.error());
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

        const std::uint64_t consumed = archive_.position();
        nodes_[root_index].info.byte_size = consumed;
        ParsedSchemaList result;
        result.nodes = std::move(nodes_);
        result.consumed = static_cast<std::size_t>(consumed);
        return result;
    }

    /** Builds a malformed-property Error with schema section context. */
    Error malformed_error(const std::string& message, std::uint64_t offset) const {
        return schema_wire::schema_error(message, offset);
    }

    /** Validates that an FName reference indexes an existing name table entry. */
    Status validate_name(const NameRef& reference, const char* field, std::uint64_t offset) const {
        if (!package_.names.is_valid_index(reference.index)) {
            return std::unexpected(
                malformed_error(std::string(field) + " FName index " +
                                    std::to_string(reference.index) + " is out of range for " +
                                    std::to_string(package_.name_count()) + " name entries",
                                offset));
        }
        return {};
    }

    /** Validates a package index read by a shared layout block. */
    Status validate_package_ref(std::int32_t value, const char* field, std::uint64_t offset) const {
        const PackageIndexClassification classification =
            classify_package_index_for(package_, value);
        if (!classification.valid) {
            return std::unexpected(malformed_error(
                std::string(field) + " package index " + std::to_string(value) +
                    " is out of range for " + std::to_string(package_.export_count()) +
                    " exports and " + std::to_string(package_.import_count()) + " imports",
                offset));
        }
        return {};
    }

    /** Validates a metadata pair count read by the shared metadata layout. */
    Status validate_metadata_count(std::int32_t pair_count, std::uint64_t count_offset) {
        if (pair_count < 0) {
            return std::unexpected(
                malformed_error("Metadata pair count is negative", count_offset));
        }
        const std::uint64_t count = static_cast<std::uint64_t>(pair_count);
        if (count > limits_.max_metadata_entries) {
            return std::unexpected(
                malformed_error("Metadata pair count exceeds configured limit", count_offset));
        }
        if (count > archive_.remaining() / schema_wire::GMinMetadataPairBytes) {
            return std::unexpected(
                malformed_error("Metadata pair count exceeds remaining input", count_offset));
        }
        if (static_cast<std::uint64_t>(nodes_.size()) + count > schema_wire::GMaxSchemaNodes) {
            return std::unexpected(malformed_error("Schema node budget exceeded", count_offset));
        }
        return {};
    }

    /** Appends one decoded metadata node to the field's child chain. */
    Status record_metadata_entry(const NameRef& key, const FString& value, std::uint64_t pair_start,
                                 std::uint64_t pair_end) {
        FString wire_value = value;
        std::string text = wire_value.to_utf8();
        SchemaNodeDescriptor info{};
        info.kind = GSchemaKindMetadata;
        info.role = GSchemaRoleMetadata;
        info.property_kind = GSchemaPropertyUnknown;
        info.name = key;
        info.byte_offset = pair_start;
        info.byte_size = pair_end - pair_start;
        std::uint32_t metadata_index = 0U;
        const Status add_status = add_node(metadata_field_index_, info, metadata_index);
        if (!add_status) {
            return add_status;
        }
        nodes_[metadata_index].metadata_value = std::move(text);
        nodes_[metadata_index].metadata_wire = std::move(wire_value);
        nodes_[metadata_index].has_metadata_wire = true;
        return {};
    }

  private:
    /** Resolves a field type FName against the shared field descriptor table. */
    SchemaPropertyKind classify_type(const NameRef& reference) const {
        if (reference.number != 0) {
            return GSchemaPropertyUnknown;
        }
        const NameEntry* entry = package_.names.get(reference.index);
        if (entry == nullptr) {
            return GSchemaPropertyUnknown;
        }
        const std::string text = entry->name.to_utf8();
        const std::optional<SchemaPropertyKind> kind =
            schema_wire::kind_from_type_name(std::string_view(text.data(), text.size()));
        return kind.has_value() ? *kind : GSchemaPropertyUnknown;
    }

    /** Appends a node, initializes links and attaches it under parent. */
    Status add_node(std::uint32_t parent, SchemaNodeDescriptor info, std::uint32_t& out_index) {
        if (static_cast<std::uint64_t>(nodes_.size()) >= schema_wire::GMaxSchemaNodes) {
            return std::unexpected(
                malformed_error("Schema node budget exceeded", archive_.position()));
        }
        info.struct_size = static_cast<std::uint32_t>(sizeof(SchemaNodeDescriptor));
        info.parent_index = parent;
        info.first_child = GSchemaNoIndex;
        info.next_sibling = GSchemaNoIndex;
        const std::uint32_t index = static_cast<std::uint32_t>(nodes_.size());
        nodes_.push_back(SchemaNodeRecord{
            info, std::string(), FString{}, false, false, {}, false, std::string(), false, 0});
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
        const std::uint64_t entry_start = archive_.position();
        const std::size_t max_depth = limits_.max_nesting_depth < schema_wire::GMaxNestingDepth
                                          ? limits_.max_nesting_depth
                                          : schema_wire::GMaxNestingDepth;
        if (depth > max_depth) {
            return std::unexpected(
                malformed_error("Schema nesting depth exceeds configured limit", entry_start));
        }
        NameRef type_reference;
        Status status =
            schema_wire::serialize_name_ref_field(archive_, type_reference, "field type", *this);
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
            nodes_[out_index].info.byte_size = archive_.position() - entry_start;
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
        nodes_[out_index].info.byte_size = archive_.position() - entry_start;
        return {};
    }

    /** Parses FField base, metadata map, FProperty base and type extras. */
    Status parse_field_body(std::uint32_t field_index, SchemaPropertyKind kind, std::size_t depth,
                            const ExternalFieldSpec* external) {
        schema_wire::FFieldPrefixWire prefix{};
        Status status = schema_wire::serialize_ffield_prefix(archive_, prefix, *this);
        if (!status) {
            return status;
        }
        nodes_[field_index].info.name = prefix.name;
        nodes_[field_index].info.field_flags_dummy = prefix.flags_dummy;
        nodes_[field_index].info.has_metadata = prefix.has_metadata ? 1U : 0U;
        if (prefix.has_metadata) {
            metadata_field_index_ = field_index;
            status = schema_wire::serialize_metadata_map(archive_, *this);
            if (!status) {
                return status;
            }
        }

        schema_wire::FPropertyBaseWire base{};
        status = schema_wire::serialize_fproperty_base(archive_, base, *this);
        if (!status) {
            return status;
        }
        nodes_[field_index].info.array_dim = base.array_dim;
        nodes_[field_index].info.element_size = base.element_size;
        nodes_[field_index].info.property_flags = base.property_flags;
        nodes_[field_index].info.default_rep_index = base.default_rep_index;
        nodes_[field_index].info.rep_notify_func = base.rep_notify_func;
        nodes_[field_index].info.blueprint_replication_condition =
            base.blueprint_replication_condition;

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
            parse_external_field_extras(archive_.reader(), package_, limits_, spec, result, nest);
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

    /** Reads an object ref, validates it and stores it as primary object_ref. */
    Status set_primary_object_ref(std::uint32_t field_index, const char* field) {
        std::int32_t raw = 0;
        const Status status = schema_wire::serialize_package_ref_field(archive_, raw, field, *this);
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
        const Status status = schema_wire::serialize_package_ref_field(archive_, raw, field, *this);
        if (!status) {
            return status;
        }
        nodes_[field_index].info.secondary_object_ref = raw;
        nodes_[field_index].info.has_secondary_object_ref = 1U;
        return {};
    }

    /** Parses BoolProperty's six one-byte layout fields. */
    Status parse_bool_layout(std::uint32_t field_index) {
        schema_wire::BoolLayoutWire wire{};
        const Status status = schema_wire::serialize_bool_layout(archive_, wire);
        if (!status) {
            return status;
        }
        nodes_[field_index].info.bool_field_size = wire.field_size;
        nodes_[field_index].info.bool_byte_offset = wire.byte_offset;
        nodes_[field_index].info.bool_byte_mask = wire.byte_mask;
        nodes_[field_index].info.bool_field_mask = wire.field_mask;
        nodes_[field_index].info.bool_bool_size = wire.bool_size;
        nodes_[field_index].info.bool_native_bool = wire.native_bool;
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
        bool requires_castable = false;
        status = schema_wire::serialize_verse_flags(archive_, requires_concrete, requires_castable);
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
        NameRef property_class{};
        const Status status = schema_wire::serialize_name_ref_field(
            archive_, property_class, "FieldPathProperty PropertyClass", *this);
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
        switch (schema_wire::extras_shape(kind)) {
        case schema_wire::ExtrasShape::primary_ref: {
            const char* field = "ObjectProperty PropertyClass";
            switch (kind) {
            case GSchemaPropertyByte:
                field = "ByteProperty Enum";
                break;
            case GSchemaPropertyObject:
                field = "ObjectProperty PropertyClass";
                break;
            case GSchemaPropertyWeakObject:
                field = "WeakObjectProperty PropertyClass";
                break;
            case GSchemaPropertyLazyObject:
                field = "LazyObjectProperty PropertyClass";
                break;
            case GSchemaPropertyInterface:
                field = "InterfaceProperty InterfaceClass";
                break;
            case GSchemaPropertySoftObject:
                field = "SoftObjectProperty PropertyClass";
                break;
            case GSchemaPropertyStruct:
                field = "StructProperty Struct";
                break;
            default:
                break;
            }
            return set_primary_object_ref(field_index, field);
        }
        case schema_wire::ExtrasShape::enum_ref_nested: {
            Status status = set_primary_object_ref(field_index, "EnumProperty Enum");
            if (!status) {
                return status;
            }
            return parse_nested_field(field_index, GSchemaRoleUnderlying, depth);
        }
        case schema_wire::ExtrasShape::bool_layout:
            return parse_bool_layout(field_index);
        case schema_wire::ExtrasShape::class_refs:
            return parse_class_extras(field_index, false);
        case schema_wire::ExtrasShape::nested_inner:
            return parse_nested_field(field_index, GSchemaRoleInner, depth);
        case schema_wire::ExtrasShape::map_key_value: {
            Status status = parse_nested_field(field_index, GSchemaRoleKey, depth);
            if (!status) {
                return status;
            }
            return parse_nested_field(field_index, GSchemaRoleValue, depth);
        }
        case schema_wire::ExtrasShape::delegate_ref: {
            const char* field = "DelegateProperty SignatureFunction";
            if (kind == GSchemaPropertyMulticastInlineDelegate) {
                field = "MulticastInlineDelegateProperty SignatureFunction";
            } else if (kind == GSchemaPropertyMulticastSparseDelegate) {
                field = "MulticastSparseDelegateProperty SignatureFunction";
            }
            return set_primary_object_ref(field_index, field);
        }
        case schema_wire::ExtrasShape::field_path_name:
            return parse_field_path_class(field_index);
        case schema_wire::ExtrasShape::verse_class:
            return parse_class_extras(field_index, true);
        case schema_wire::ExtrasShape::none:
        default:
            return {};
        }
    }

    BinaryReader reader_;
    SerializationContext context_;
    LoadArchive archive_;
    const Package& package_;
    ParseLimits limits_;
    const SchemaRegistry* registry_ = nullptr;
    std::vector<SchemaNodeRecord> nodes_;
    std::vector<std::uint32_t> last_child_;
    std::uint32_t metadata_field_index_ = GSchemaNoIndex;
};

} // namespace

bool is_builtin_schema_property_type(std::string_view name) noexcept {
    return schema_wire::kind_from_type_name(name).has_value();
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
