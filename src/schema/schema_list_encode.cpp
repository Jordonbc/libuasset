// SPDX-License-Identifier: MPL-2.0

#include "schema/schema_list.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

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
 * Encodes one validated schema node snapshot into wire bytes.
 */
class SchemaEncoder {
  public:
    /**
     * Constructs an encoder over a validated node vector with package byte order.
     */
    SchemaEncoder(const Package& package, const std::vector<SchemaNodeRecord>& nodes)
        : writer_(package.byte_swapped),
          context_(package.summary.versions, package.summary.custom_versions, package.limits),
          archive_(writer_, context_), package_(package), nodes_(nodes), limits_(package.limits) {}

    /**
     * Encodes the complete property list and returns its bytes.
     */
    ValueResult<std::vector<std::uint8_t>> encode() {
        if (nodes_.empty() || nodes_[0].info.kind != GSchemaKindRoot ||
            nodes_[0].info.role != GSchemaRoleRoot) {
            return fail("Schema snapshot has no valid root node");
        }
        if (nodes_[0].info.kind != GSchemaKindRoot) {
            return fail("Schema root node has an invalid kind");
        }
        if (nodes_[0].info.role != GSchemaRoleRoot) {
            return fail("Schema root node has an invalid role");
        }
        if (static_cast<std::uint64_t>(nodes_.size()) > schema_wire::GMaxSchemaNodes) {
            return fail("Schema node count exceeds limit");
        }
        const std::uint32_t property_count = nodes_[0].info.property_count;
        if (property_count != nodes_[0].info.child_count) {
            return fail("Schema root property_count disagrees with child_count");
        }
        if (property_count > limits_.max_section_entries ||
            property_count > schema_wire::GMaxSchemaNodes) {
            return fail("Schema property_count exceeds configured limit");
        }
        std::int32_t header_count = static_cast<std::int32_t>(property_count);
        const Status header_status =
            schema_wire::serialize_header_property_count(archive_, header_count);
        if (!header_status) {
            return std::unexpected(header_status.error());
        }
        std::uint32_t child = nodes_[0].info.first_child;
        std::uint32_t seen = 0U;
        while (child != GSchemaNoIndex) {
            if (child >= nodes_.size() || seen >= property_count) {
                return fail("Schema property chain is invalid or cyclic");
            }
            const SchemaNodeDescriptor info = nodes_[child].info;
            if (info.parent_index != 0U || info.kind != GSchemaKindField ||
                info.role != GSchemaRoleProperty) {
                return fail("Schema top-level node has invalid kind, role or parent");
            }
            const Status field = encode_field(child, GSchemaRoleProperty, 1U, false);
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

    /** Builds a malformed-property error with schema section context. */
    Error error(const std::string& message) const {
        return schema_wire::schema_error(message, archive_.position());
    }

    /** Returns an unexpected error for message. */
    std::unexpected<Error> fail(const std::string& message) const {
        return std::unexpected(error(message));
    }

    /** Validates an FName reference before writing it. */
    Status validate_name(const NameRef& reference, const char* field, std::uint64_t offset) const {
        if (!package_.names.is_valid_index(reference.index)) {
            return std::unexpected(schema_wire::schema_error(
                std::string(field) + " FName index is out of range", offset));
        }
        return {};
    }

    /** Validates a package index before writing it. */
    Status validate_package_ref(std::int32_t value, const char* field, std::uint64_t offset) const {
        const PackageIndexClassification classification =
            classify_package_index_for(package_, value);
        if (!classification.valid) {
            return std::unexpected(schema_wire::schema_error(
                std::string(field) + " package index is out of range", offset));
        }
        return {};
    }

    /** Per-field hook adapter used by shared schema wire layout blocks. */
    struct FieldHooks {
        /** Owning encoder. */
        SchemaEncoder& encoder;
        /** Current field node index. */
        std::uint32_t field_index = 0U;
        /** Current field descriptor snapshot. */
        const SchemaNodeDescriptor& info;
        /** Collected metadata child indices during metadata save. */
        const std::vector<std::uint32_t>* metadata = nullptr;

        /** Forwards FName validation to the encoder. */
        Status validate_name(const NameRef& reference, const char* field, std::uint64_t offset) {
            return encoder.validate_name(reference, field, offset);
        }
        /** Forwards package-index validation to the encoder. */
        Status validate_package_ref(std::int32_t value, const char* field, std::uint64_t offset) {
            return encoder.validate_package_ref(value, field, offset);
        }
        /** Validates node boolean fields before writing the FField prefix. */
        Status prepare_field_prefix(std::uint64_t offset) {
            if (info.has_metadata > 1U || info.has_bool_layout > 1U || info.has_verse_flags > 1U ||
                info.verse_requires_concrete > 1U || info.verse_requires_castable > 1U) {
                return std::unexpected(
                    schema_wire::schema_error("Schema boolean field is not 0 or 1", offset));
            }
            return {};
        }
        /** Validates and sizes the metadata pair count before writing it. */
        Status prepare_metadata_save(std::int32_t& pair_count, std::uint64_t offset) {
            const std::size_t count = metadata == nullptr ? 0U : metadata->size();
            if (count > encoder.limits_.max_metadata_entries ||
                static_cast<std::uint64_t>(count) > schema_wire::GMaxSchemaNodes) {
                return std::unexpected(schema_wire::schema_error(
                    "Metadata pair count exceeds configured limit", offset));
            }
            pair_count = static_cast<std::int32_t>(count);
            return {};
        }
        /** Validates one metadata child and supplies its key and string value. */
        Status prepare_metadata_entry(std::int32_t index, schema_wire::MetadataSaveEntry& entry,
                                      std::uint64_t offset) {
            if (metadata == nullptr || index < 0 ||
                static_cast<std::size_t>(index) >= metadata->size()) {
                return std::unexpected(
                    schema_wire::schema_error("Metadata node has an invalid kind", offset));
            }
            const std::uint32_t child = (*metadata)[static_cast<std::size_t>(index)];
            const SchemaNodeDescriptor meta = encoder.nodes_[child].info;
            if (meta.kind != GSchemaKindMetadata) {
                return std::unexpected(
                    schema_wire::schema_error("Metadata node has an invalid kind", offset));
            }
            if (meta.role != GSchemaRoleMetadata || meta.parent_index != field_index) {
                return std::unexpected(schema_wire::schema_error(
                    "Invalid metadata node in field metadata map", offset));
            }
            entry.key = meta.name;
            const SchemaNodeRecord& record = encoder.nodes_[child];
            if (record.has_metadata_wire) {
                entry.wire_value = &record.metadata_wire;
            } else {
                entry.text_value = &record.metadata_value;
            }
            return {};
        }
    };

  private:
    /** Collects direct child indices, verifying parent links, counts and order. */
    Status collect_children(std::uint32_t index, std::vector<std::uint32_t>& out) {
        if (index >= nodes_.size()) {
            return std::unexpected(error("Schema node index is out of range"));
        }
        const SchemaNodeDescriptor info = nodes_[index].info;
        if (info.child_count > nodes_.size()) {
            return std::unexpected(error("Schema child_count exceeds node count"));
        }
        out.clear();
        out.reserve(info.child_count);
        std::uint32_t child = info.first_child;
        if (info.child_count == 0U && child != GSchemaNoIndex) {
            return std::unexpected(error("Schema node has first_child with zero child_count"));
        }
        while (child != GSchemaNoIndex) {
            if (child >= nodes_.size() || out.size() >= info.child_count) {
                return std::unexpected(error("Schema child chain is invalid or cyclic"));
            }
            const SchemaNodeDescriptor child_info = nodes_[child].info;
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
    Status validate_type_name(const SchemaNodeDescriptor& info, std::string_view expected) const {
        if (!package_.names.is_valid_index(info.type_name.index)) {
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
        const std::size_t max_depth = limits_.max_nesting_depth < schema_wire::GMaxNestingDepth
                                          ? limits_.max_nesting_depth
                                          : schema_wire::GMaxNestingDepth;
        if (depth > max_depth) {
            return std::unexpected(error("Schema nesting depth exceeds configured limit"));
        }
        if (index >= nodes_.size()) {
            return std::unexpected(error("Schema field index is out of range"));
        }
        const SchemaNodeDescriptor info = nodes_[index].info;
        FieldHooks hooks{*this, index, info, nullptr};
        if (info.kind != GSchemaKindField) {
            return std::unexpected(error("Schema node has an invalid kind"));
        }
        if (info.role != role) {
            return std::unexpected(error("Schema field has an invalid role"));
        }
        if (info.property_kind > GSchemaPropertyVerseRestValue) {
            return std::unexpected(error("Unknown schema property kind"));
        }
        if (nodes_[index].external_field) {
            if (info.property_kind != GSchemaPropertyUnknown) {
                return std::unexpected(error("External field carries a built-in property kind"));
            }
            if (!package_.names.is_valid_index(info.type_name.index) ||
                package_.names.is_none({info.type_name.index, info.type_name.number}) ||
                info.type_name.number != 0) {
                return std::unexpected(error("External field type FName is invalid"));
            }
            NameRef type_ref = info.type_name;
            const Status name_status =
                schema_wire::serialize_name_ref_field(archive_, type_ref, "field type", hooks);
            if (!name_status) {
                return name_status;
            }
            return encode_field_body(index, GSchemaPropertyUnknown, depth);
        }
        const SchemaPropertyKind kind = static_cast<SchemaPropertyKind>(info.property_kind);
        if (kind == GSchemaPropertyUnknown) {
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
            NameRef type_ref = info.type_name;
            return schema_wire::serialize_name_ref_field(archive_, type_ref, "field type", hooks);
        }
        const std::string_view type_name = schema_wire::type_name_from_kind(kind);
        if (type_name.empty()) {
            return std::unexpected(error("Unknown schema property kind"));
        }
        const Status type_status = validate_type_name(info, type_name);
        if (!type_status) {
            return type_status;
        }
        NameRef type_ref = info.type_name;
        const Status name_status =
            schema_wire::serialize_name_ref_field(archive_, type_ref, "field type", hooks);
        if (!name_status) {
            return name_status;
        }
        return encode_field_body(index, kind, depth);
    }

    /** Writes FField base, metadata map, FProperty base and type extras. */
    Status encode_field_body(std::uint32_t index, SchemaPropertyKind kind, std::size_t depth) {
        const SchemaNodeDescriptor info = nodes_[index].info;
        FieldHooks hooks{*this, index, info, nullptr};
        schema_wire::FFieldPrefixWire prefix{};
        prefix.name = info.name;
        prefix.flags_dummy = info.field_flags_dummy;
        prefix.has_metadata = info.has_metadata != 0U;
        Status status = schema_wire::serialize_ffield_prefix(archive_, prefix, hooks);
        if (!status) {
            return status;
        }
        std::vector<std::uint32_t> children;
        const Status collected = collect_children(index, children);
        if (!collected) {
            return collected;
        }
        std::vector<std::uint32_t> metadata;
        std::vector<std::uint32_t> fields;
        for (const std::uint32_t child : children) {
            const SchemaNodeDescriptor child_info = nodes_[child].info;
            if (child_info.kind == GSchemaKindMetadata) {
                if (!fields.empty()) {
                    return std::unexpected(error("Metadata node appears after nested fields"));
                }
                metadata.push_back(child);
            } else if (child_info.kind == GSchemaKindField) {
                fields.push_back(child);
            } else {
                return std::unexpected(error("Schema child has invalid node kind"));
            }
        }
        if (!metadata.empty() && info.has_metadata == 0U) {
            return std::unexpected(error("Metadata nodes present without presence flag"));
        }
        if (info.has_metadata != 0U) {
            hooks.metadata = &metadata;
            status = schema_wire::serialize_metadata_map(archive_, hooks);
            if (!status) {
                return status;
            }
        }
        schema_wire::FPropertyBaseWire base{};
        base.array_dim = info.array_dim;
        base.element_size = info.element_size;
        base.property_flags = info.property_flags;
        base.default_rep_index = info.default_rep_index;
        base.rep_notify_func = info.rep_notify_func;
        base.blueprint_replication_condition = info.blueprint_replication_condition;
        status = schema_wire::serialize_fproperty_base(archive_, base, hooks);
        if (!status) {
            return status;
        }
        if (nodes_[index].external_field) {
            return encode_external_extras(index, fields, depth, hooks);
        }
        return encode_extras(index, kind, fields, depth, hooks);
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
                                  const std::vector<std::uint32_t>& fields, std::size_t depth,
                                  FieldHooks& hooks) {
        const std::vector<SchemaExtraRecord>& extras = nodes_[field_index].external_extras;
        std::size_t cursor = 0U;
        for (const SchemaExtraRecord& extra : extras) {
            if (extra.kind < SchemaExtraKind::uint8 || extra.kind > SchemaExtraKind::nested_field) {
                return std::unexpected(error("Unsupported external extra kind"));
            }
            switch (extra.kind) {
            case SchemaExtraKind::uint8:
                if (!fits_unsigned(extra.unsigned_value, 8U)) {
                    return std::unexpected(error("External uint8 extra overflows"));
                }
                if (const Status status =
                        archive_.u8(static_cast<std::uint8_t>(extra.unsigned_value));
                    !status) {
                    return status;
                }
                break;
            case SchemaExtraKind::int16:
                if (!fits_signed(extra.signed_value, 16U)) {
                    return std::unexpected(error("External int16 extra overflows"));
                }
                if (const Status status =
                        archive_.i16(static_cast<std::int16_t>(extra.signed_value));
                    !status) {
                    return status;
                }
                break;
            case SchemaExtraKind::uint16:
                if (!fits_unsigned(extra.unsigned_value, 16U)) {
                    return std::unexpected(error("External uint16 extra overflows"));
                }
                if (const Status status =
                        archive_.u16(static_cast<std::uint16_t>(extra.unsigned_value));
                    !status) {
                    return status;
                }
                break;
            case SchemaExtraKind::int32:
                if (!fits_signed(extra.signed_value, 32U)) {
                    return std::unexpected(error("External int32 extra overflows"));
                }
                if (const Status status =
                        archive_.i32(static_cast<std::int32_t>(extra.signed_value));
                    !status) {
                    return status;
                }
                break;
            case SchemaExtraKind::uint32:
                if (!fits_unsigned(extra.unsigned_value, 32U)) {
                    return std::unexpected(error("External uint32 extra overflows"));
                }
                if (const Status status =
                        archive_.u32(static_cast<std::uint32_t>(extra.unsigned_value));
                    !status) {
                    return status;
                }
                break;
            case SchemaExtraKind::int64:
                if (const Status status = archive_.i64(extra.signed_value); !status) {
                    return status;
                }
                break;
            case SchemaExtraKind::uint64:
                if (const Status status = archive_.u64(extra.unsigned_value); !status) {
                    return status;
                }
                break;
            case SchemaExtraKind::float32:
                if (const Status status = archive_.f32(static_cast<float>(extra.floating_value));
                    !status) {
                    return status;
                }
                break;
            case SchemaExtraKind::float64:
                if (const Status status = archive_.f64(extra.floating_value); !status) {
                    return status;
                }
                break;
            case SchemaExtraKind::bool32:
                if (const Status status = archive_.bool32(extra.bool_value); !status) {
                    return status;
                }
                break;
            case SchemaExtraKind::fname: {
                if (!extra.has_name) {
                    return std::unexpected(error("External FName extra is missing"));
                }
                NameRef name{extra.name.index, extra.name.number};
                const Status name_status = schema_wire::serialize_name_ref_field(
                    archive_, name, "external extra FName", hooks);
                if (!name_status) {
                    return name_status;
                }
                break;
            }
            case SchemaExtraKind::package_ref: {
                if (extra.has_package_ref == 0U) {
                    return std::unexpected(error("External package reference extra is missing"));
                }
                const PackageIndexClassification classification =
                    classify_package_index_for(package_, extra.package_ref);
                if (!classification.valid) {
                    return std::unexpected(error("External package index is out of range"));
                }
                if (const Status status = archive_.i32(extra.package_ref); !status) {
                    return status;
                }
                break;
            }
            case SchemaExtraKind::nested_field: {
                std::uint32_t child = 0U;
                const Status nested =
                    take_nested_field(field_index, extra.role, fields, cursor, child);
                if (!nested) {
                    return nested;
                }
                if (extra.child_node_index != GSchemaNoIndex && extra.child_node_index != child) {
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
        const SchemaNodeDescriptor info = nodes_[index].info;
        if (info.parent_index != parent || info.role != role || info.kind != GSchemaKindField) {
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
    Status encode_extras(std::uint32_t field_index, SchemaPropertyKind kind,
                         const std::vector<std::uint32_t>& fields, std::size_t depth,
                         FieldHooks& hooks) {
        const SchemaNodeDescriptor info = nodes_[field_index].info;
        std::size_t cursor = 0U;
        const auto finish = [&]() -> Status {
            if (cursor != fields.size()) {
                return std::unexpected(error("Unexpected nested field for schema property"));
            }
            return {};
        };
        switch (schema_wire::extras_shape(kind)) {
        case schema_wire::ExtrasShape::primary_ref: {
            const char* field = "Object-family package index";
            switch (kind) {
            case GSchemaPropertyByte:
                field = "ByteProperty Enum";
                break;
            case GSchemaPropertyEnum:
                field = "EnumProperty Enum";
                break;
            default:
                break;
            }
            const Status primary = encode_primary_ref(info, field, hooks);
            if (!primary) {
                return primary;
            }
            return finish();
        }
        case schema_wire::ExtrasShape::enum_ref_nested: {
            const Status primary = encode_primary_ref(info, "EnumProperty Enum", hooks);
            if (!primary) {
                return primary;
            }
            const Status nested =
                encode_nested(field_index, GSchemaRoleUnderlying, fields, cursor, depth);
            if (!nested) {
                return nested;
            }
            return finish();
        }
        case schema_wire::ExtrasShape::bool_layout: {
            if (info.has_bool_layout == 0U) {
                return std::unexpected(error("BoolProperty lacks its layout bytes"));
            }
            schema_wire::BoolLayoutWire wire{};
            wire.field_size = info.bool_field_size;
            wire.byte_offset = info.bool_byte_offset;
            wire.byte_mask = info.bool_byte_mask;
            wire.field_mask = info.bool_field_mask;
            wire.bool_size = info.bool_bool_size;
            wire.native_bool = info.bool_native_bool;
            const Status layout_status = schema_wire::serialize_bool_layout(archive_, wire);
            if (!layout_status) {
                return layout_status;
            }
            return finish();
        }
        case schema_wire::ExtrasShape::class_refs: {
            const Status primary = encode_primary_ref(info, "PropertyClass", hooks);
            if (!primary) {
                return primary;
            }
            const Status secondary = encode_secondary_ref(info, "MetaClass", hooks);
            if (!secondary) {
                return secondary;
            }
            return finish();
        }
        case schema_wire::ExtrasShape::nested_inner: {
            const Status nested =
                encode_nested(field_index, GSchemaRoleInner, fields, cursor, depth);
            if (!nested) {
                return nested;
            }
            return finish();
        }
        case schema_wire::ExtrasShape::map_key_value: {
            const Status key = encode_nested(field_index, GSchemaRoleKey, fields, cursor, depth);
            if (!key) {
                return key;
            }
            const Status value =
                encode_nested(field_index, GSchemaRoleValue, fields, cursor, depth);
            if (!value) {
                return value;
            }
            return finish();
        }
        case schema_wire::ExtrasShape::delegate_ref: {
            const Status primary = encode_primary_ref(info, "Delegate SignatureFunction", hooks);
            if (!primary) {
                return primary;
            }
            return finish();
        }
        case schema_wire::ExtrasShape::field_path_name: {
            if (info.has_field_path_property_class == 0U) {
                return std::unexpected(error("FieldPathProperty lacks its PropertyClass FName"));
            }
            NameRef property_class = info.field_path_property_class;
            const Status name_status = schema_wire::serialize_name_ref_field(
                archive_, property_class, "FieldPathProperty PropertyClass", hooks);
            if (!name_status) {
                return name_status;
            }
            return finish();
        }
        case schema_wire::ExtrasShape::verse_class: {
            const Status primary = encode_primary_ref(info, "PropertyClass", hooks);
            if (!primary) {
                return primary;
            }
            const Status secondary = encode_secondary_ref(info, "MetaClass", hooks);
            if (!secondary) {
                return secondary;
            }
            if (info.has_verse_flags == 0U) {
                return std::unexpected(error("VerseClassProperty lacks its boolean flags"));
            }
            bool requires_concrete = info.verse_requires_concrete != 0U;
            bool requires_castable = info.verse_requires_castable != 0U;
            const Status flags_status =
                schema_wire::serialize_verse_flags(archive_, requires_concrete, requires_castable);
            if (!flags_status) {
                return flags_status;
            }
            return finish();
        }
        case schema_wire::ExtrasShape::none:
            return finish();
        default:
            return std::unexpected(error("Unsupported schema property kind"));
        }
    }

    /** Writes a validated package index extra. */
    Status write_package_ref(std::uint32_t has_value, std::int32_t value, const char* field,
                             FieldHooks& hooks) {
        if (has_value == 0U) {
            return std::unexpected(error(std::string(field) + " is missing its package index"));
        }
        std::int32_t raw = value;
        return schema_wire::serialize_package_ref_field(archive_, raw, field, hooks);
    }

    /** Writes a primary package index extra. */
    Status encode_primary_ref(const SchemaNodeDescriptor& info, const char* field,
                              FieldHooks& hooks) {
        return write_package_ref(info.has_object_ref, info.object_ref, field, hooks);
    }

    /** Writes a secondary package index extra. */
    Status encode_secondary_ref(const SchemaNodeDescriptor& info, const char* field,
                                FieldHooks& hooks) {
        return write_package_ref(info.has_secondary_object_ref, info.secondary_object_ref, field,
                                 hooks);
    }

    BinaryWriter writer_;
    SerializationContext context_;
    SaveArchive archive_;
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
