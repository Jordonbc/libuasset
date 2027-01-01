// SPDX-License-Identifier: MPL-2.0

#include "schema/schema_list_legacy.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/versioning.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"
#include "schema/schema_list_wire.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "legacy-property";

Error malformed(std::string message, std::uint64_t offset) {
    return make_error(ErrorCategory::malformed_property, std::move(message), GSection, offset);
}

Error unsupported(std::string message, std::uint64_t offset) {
    return make_error(ErrorCategory::unsupported_operation, std::move(message), GSection, offset);
}

bool framework_next_present(const Package& package) noexcept {
    const std::optional<std::int32_t> version =
        package.summary.custom_versions.version(kFrameworkObjectVersionKey);
    return version.has_value() && *version < custom_version::kFrameworkRemoveUFieldNext;
}

bool release_rep_condition_present(const Package& package) noexcept {
    const std::optional<std::int32_t> version =
        package.summary.custom_versions.version(kReleaseObjectVersionKey);
    return version.has_value() &&
           *version >= custom_version::kReleasePropertiesSerializeRepCondition;
}

bool enum_gate_open(const Package& package) noexcept {
    const std::optional<std::int32_t> version =
        package.summary.custom_versions.version(kCoreObjectVersionKey);
    return !version.has_value() || *version >= custom_version::kCoreEnumProperties;
}

Status validate_ref(const Package& package, std::int32_t value, const char* field,
                    std::uint64_t offset) {
    const PackageIndexClassification classification = classify_package_index_for(package, value);
    if (!classification.valid) {
        return std::unexpected(
            malformed(std::string(field) + " package index is out of range", offset));
    }
    return {};
}

Status read_ref(const Package& package, BinaryReader& reader, std::int32_t& value,
                const char* field) {
    const std::uint64_t offset = reader.position();
    const Status status = reader.read_i32(value);
    if (!status) {
        return std::unexpected(malformed(std::string(field) + " is truncated", offset));
    }
    return validate_ref(package, value, field, offset);
}

Status write_ref(const Package& package, BinaryWriter& writer, std::int32_t value,
                 const char* field) {
    const std::uint64_t offset = writer.size();
    const Status valid = validate_ref(package, value, field, offset);
    if (!valid) {
        return valid;
    }
    writer.write_i32(value);
    return {};
}

Status read_name(const Package& package, BinaryReader& reader, NameRef& value, const char* field) {
    const std::uint64_t offset = reader.position();
    const Status status = reader.read_name_ref(value);
    if (!status) {
        return std::unexpected(malformed(std::string(field) + " is truncated", offset));
    }
    const Status valid = package.names.validate_reference(value, package.limits);
    if (!valid) {
        return std::unexpected(
            malformed(std::string(field) + " name index is out of range", offset));
    }
    return {};
}

Status write_name(const Package& package, BinaryWriter& writer, const NameRef& value,
                  const char* field) {
    const std::uint64_t offset = writer.size();
    if (!package.names.is_valid_index(value.index) || value.number < 0) {
        return std::unexpected(
            malformed(std::string(field) + " name index is out of range", offset));
    }
    writer.write_name_ref(value);
    return {};
}

const LegacyPropertyClassSpec GLegacyClasses[] = {
    {"UInt8Property", "Int8Property", GSchemaPropertyInt8, LegacyPropertyExtras::none, false},
    {"UInt16Property", "Int16Property", GSchemaPropertyInt16, LegacyPropertyExtras::none, false},
    {"UIntProperty", "IntProperty", GSchemaPropertyInt32, LegacyPropertyExtras::none, false},
    {"UInt64Property", "Int64Property", GSchemaPropertyInt64, LegacyPropertyExtras::none, false},
    {"UUInt16Property", "UInt16Property", GSchemaPropertyUInt16, LegacyPropertyExtras::none, false},
    {"UUInt32Property", "UInt32Property", GSchemaPropertyUInt32, LegacyPropertyExtras::none, false},
    {"UUInt64Property", "UInt64Property", GSchemaPropertyUInt64, LegacyPropertyExtras::none, false},
    {"UFloatProperty", "FloatProperty", GSchemaPropertyFloat, LegacyPropertyExtras::none, false},
    {"UDoubleProperty", "DoubleProperty", GSchemaPropertyDouble, LegacyPropertyExtras::none, false},
    {"UNameProperty", "NameProperty", GSchemaPropertyName, LegacyPropertyExtras::none, false},
    {"UStrProperty", "StrProperty", GSchemaPropertyStr, LegacyPropertyExtras::none, false},
    {"UTextProperty", "TextProperty", GSchemaPropertyText, LegacyPropertyExtras::none, false},
    {"UNumericProperty", "NumericProperty", GSchemaPropertyUnknown, LegacyPropertyExtras::none,
     false},
    {"UByteProperty", "ByteProperty", GSchemaPropertyByte, LegacyPropertyExtras::primary_ref,
     false},
    {"UEnumProperty", "EnumProperty", GSchemaPropertyEnum, LegacyPropertyExtras::enum_ref_nested,
     true},
    {"UBoolProperty", "BoolProperty", GSchemaPropertyBool, LegacyPropertyExtras::bool_two_bytes,
     false},
    {"UObjectPropertyBase", "ObjectProperty", GSchemaPropertyObject,
     LegacyPropertyExtras::primary_ref, false},
    {"UObjectProperty", "ObjectProperty", GSchemaPropertyObject, LegacyPropertyExtras::primary_ref,
     false},
    {"UWeakObjectProperty", "WeakObjectProperty", GSchemaPropertyWeakObject,
     LegacyPropertyExtras::primary_ref, false},
    {"ULazyObjectProperty", "LazyObjectProperty", GSchemaPropertyLazyObject,
     LegacyPropertyExtras::primary_ref, false},
    {"USoftObjectProperty", "SoftObjectProperty", GSchemaPropertySoftObject,
     LegacyPropertyExtras::primary_ref, false},
    {"UClassProperty", "ClassProperty", GSchemaPropertyClass, LegacyPropertyExtras::class_refs,
     false},
    {"USoftClassProperty", "SoftClassProperty", GSchemaPropertySoftClass,
     LegacyPropertyExtras::class_refs, false},
    {"UInterfaceProperty", "InterfaceProperty", GSchemaPropertyInterface,
     LegacyPropertyExtras::primary_ref, false},
    {"UStructProperty", "StructProperty", GSchemaPropertyStruct, LegacyPropertyExtras::primary_ref,
     false},
    {"UArrayProperty", "ArrayProperty", GSchemaPropertyArray, LegacyPropertyExtras::primary_ref,
     false},
    {"USetProperty", "SetProperty", GSchemaPropertySet, LegacyPropertyExtras::primary_ref, false},
    {"UMapProperty", "MapProperty", GSchemaPropertyMap, LegacyPropertyExtras::map_key_value, false},
    {"UDelegateProperty", "DelegateProperty", GSchemaPropertyDelegate,
     LegacyPropertyExtras::primary_ref, false},
    {"UMulticastDelegateProperty", "MulticastDelegateProperty", GSchemaPropertyUnknown,
     LegacyPropertyExtras::primary_ref, false},
    {"UMulticastInlineDelegateProperty", "MulticastInlineDelegateProperty",
     GSchemaPropertyMulticastInlineDelegate, LegacyPropertyExtras::primary_ref, false},
    {"UMulticastSparseDelegateProperty", "MulticastSparseDelegateProperty",
     GSchemaPropertyMulticastSparseDelegate, LegacyPropertyExtras::primary_ref, false},
};

} // namespace

const LegacyPropertyClassSpec* legacy_property_class_by_name(std::string_view class_name) noexcept {
    for (const LegacyPropertyClassSpec& spec : GLegacyClasses) {
        if (spec.class_name == class_name) {
            return &spec;
        }
    }
    return nullptr;
}

bool legacy_property_schema_gate(const Package& package) noexcept {
    const std::optional<std::int32_t> core_version =
        package.summary.custom_versions.version(kCoreObjectVersionKey);
    return core_version.has_value() && *core_version < custom_version::kCoreFProperties;
}

bool legacy_u_field_next_gate(const Package& package) noexcept {
    return framework_next_present(package);
}

bool legacy_property_rep_condition_gate(const Package& package) noexcept {
    return release_rep_condition_present(package);
}

NameRef find_legacy_schema_name(const Package& package, std::string_view text) noexcept {
    for (std::size_t index = 0U; index < package.names.size(); ++index) {
        const NameEntry* entry = package.names.get(static_cast<std::int32_t>(index));
        if (entry == nullptr) {
            continue;
        }
        const std::string candidate = entry->name.to_utf8();
        if (candidate == text) {
            return NameRef{static_cast<std::int32_t>(index), 0};
        }
    }
    return NameRef{};
}

Status decode_legacy_property_body(const Package& package, BinaryReader& reader,
                                   const LegacyPropertyClassSpec& spec,
                                   LegacyPropertyBaseInfo& base, SchemaNodeRecord& field,
                                   std::vector<LegacyPropertyChildRef>& children) {
    const std::uint64_t start = reader.position();
    field = SchemaNodeRecord{};
    field.info.kind = GSchemaKindField;
    field.info.role = GSchemaRoleProperty;
    field.info.property_kind = spec.property_kind;
    field.info.byte_offset = start;
    field.legacy_property = true;
    field.legacy_class_name = std::string(spec.class_name);
    field.info.type_name = find_legacy_schema_name(package, spec.descriptor_name);
    field.info.has_metadata = 0U;

    if (spec.enum_property && !enum_gate_open(package)) {
        return std::unexpected(unsupported(
            "Legacy UEnumProperty requires FCoreObjectVersion EnumProperties >= 2", start));
    }

    base = LegacyPropertyBaseInfo{};
    if (framework_next_present(package)) {
        if (const Status status = read_ref(package, reader, base.next, "UField Next"); !status) {
            return status;
        }
        base.has_next = true;
        field.legacy_has_next = true;
        field.legacy_next = base.next;
    }

    const std::uint64_t array_offset = reader.position();
    if (!reader.read_i32(base.array_dim)) {
        return std::unexpected(malformed("Legacy UProperty ArrayDim is truncated", array_offset));
    }
    if (base.array_dim < 1) {
        return std::unexpected(
            malformed("Legacy UProperty ArrayDim must be at least 1", array_offset));
    }
    field.info.array_dim = base.array_dim;

    const std::uint64_t flags_offset = reader.position();
    if (!reader.read_u64(base.property_flags)) {
        return std::unexpected(
            malformed("Legacy UProperty PropertyFlags is truncated", flags_offset));
    }
    field.info.property_flags = base.property_flags;

    if (const Status status =
            read_name(package, reader, base.rep_notify_func, "Legacy RepNotifyFunc");
        !status) {
        return status;
    }
    field.info.rep_notify_func = base.rep_notify_func;

    if (release_rep_condition_present(package)) {
        const std::uint64_t condition_offset = reader.position();
        if (!reader.read_u8(base.blueprint_replication_condition)) {
            return std::unexpected(malformed(
                "Legacy UProperty BlueprintReplicationCondition is truncated", condition_offset));
        }
        base.has_blueprint_condition = true;
        field.info.blueprint_replication_condition = base.blueprint_replication_condition;
    }

    const auto read_primary = [&](const char* name) -> Status {
        if (const Status status = read_ref(package, reader, field.info.object_ref, name); !status) {
            return status;
        }
        field.info.has_object_ref = 1U;
        return {};
    };
    const auto read_secondary = [&](const char* name) -> Status {
        if (const Status status = read_ref(package, reader, field.info.secondary_object_ref, name);
            !status) {
            return status;
        }
        field.info.has_secondary_object_ref = 1U;
        return {};
    };

    switch (spec.extras) {
    case LegacyPropertyExtras::none:
        break;
    case LegacyPropertyExtras::primary_ref:
        if (const Status status = read_primary("Legacy UProperty primary object"); !status) {
            return status;
        }
        break;
    case LegacyPropertyExtras::enum_ref_nested:
        if (const Status status = read_primary("Legacy UEnumProperty Enum"); !status) {
            return status;
        }
        if (const Status status = read_secondary("Legacy UEnumProperty UnderlyingProp"); !status) {
            return status;
        }
        if (field.info.secondary_object_ref != 0) {
            children.push_back({GSchemaRoleUnderlying, field.info.secondary_object_ref});
        }
        break;
    case LegacyPropertyExtras::bool_two_bytes: {
        const std::uint64_t bool_offset = reader.position();
        std::uint8_t bool_size = 0U;
        std::uint8_t native_bool = 0U;
        if (!reader.read_u8(bool_size) || !reader.read_u8(native_bool)) {
            return std::unexpected(
                malformed("Legacy UBoolProperty layout bytes are truncated", bool_offset));
        }
        // Legacy UBoolProperty stores only BoolSize/NativeBool; derive the
        // deprecated bitmask fields used by the modern schema snapshot.
        field.info.bool_bool_size = bool_size;
        field.info.bool_native_bool = native_bool;
        field.info.bool_field_size = native_bool != 0U ? 1U : bool_size;
        field.info.bool_byte_offset = 0U;
        field.info.bool_byte_mask = 1U;
        field.info.bool_field_mask = 1U;
        field.info.has_bool_layout = 1U;
        break;
    }
    case LegacyPropertyExtras::class_refs:
        if (const Status status = read_primary("Legacy UClassProperty PropertyClass"); !status) {
            return status;
        }
        if (const Status status = read_secondary("Legacy UClassProperty MetaClass"); !status) {
            return status;
        }
        break;
    case LegacyPropertyExtras::map_key_value:
        if (const Status status = read_primary("Legacy UMapProperty KeyProp"); !status) {
            return status;
        }
        if (const Status status = read_secondary("Legacy UMapProperty ValueProp"); !status) {
            return status;
        }
        if (field.info.object_ref != 0) {
            children.push_back({GSchemaRoleKey, field.info.object_ref});
        }
        if (field.info.secondary_object_ref != 0) {
            children.push_back({GSchemaRoleValue, field.info.secondary_object_ref});
        }
        break;
    }

    if (spec.property_kind == GSchemaPropertyArray || spec.property_kind == GSchemaPropertySet) {
        if (field.info.object_ref != 0) {
            children.push_back({GSchemaRoleInner, field.info.object_ref});
        }
    }
    if (spec.extras == LegacyPropertyExtras::primary_ref && field.info.has_object_ref != 0U &&
        (spec.property_kind == GSchemaPropertyArray || spec.property_kind == GSchemaPropertySet)) {
        // Child ref already appended above.
    }

    field.info.byte_size = reader.position() - start;
    return {};
}

Status encode_legacy_property_body(const Package& package, BinaryWriter& writer,
                                   const SchemaNodeRecord& field,
                                   const LegacyPropertyBaseInfo& base,
                                   const LegacyPropertyClassSpec& spec) {
    if (spec.enum_property && !enum_gate_open(package)) {
        return std::unexpected(unsupported(
            "Legacy UEnumProperty requires FCoreObjectVersion EnumProperties >= 2", writer.size()));
    }
    if (!field.legacy_property || field.legacy_class_name != spec.class_name) {
        return std::unexpected(
            malformed("Legacy UProperty schema node class mismatch", writer.size()));
    }
    if (framework_next_present(package)) {
        const std::int32_t next =
            field.legacy_has_next ? field.legacy_next : (base.has_next ? base.next : 0);
        if (const Status status = write_ref(package, writer, next, "UField Next"); !status) {
            return status;
        }
    }
    if (field.info.array_dim < 1) {
        return std::unexpected(
            malformed("Legacy UProperty ArrayDim must be at least 1", writer.size()));
    }
    writer.write_i32(field.info.array_dim);
    writer.write_u64(field.info.property_flags);
    if (const Status status =
            write_name(package, writer, field.info.rep_notify_func, "Legacy RepNotifyFunc");
        !status) {
        return status;
    }
    // Saving always emits the condition byte per specification 13.2 section 4.4.
    writer.write_u8(field.info.blueprint_replication_condition);

    const auto write_primary = [&](const char* name) -> Status {
        if (field.info.has_object_ref == 0U) {
            return std::unexpected(
                malformed(std::string(name) + " is missing its package index", writer.size()));
        }
        return write_ref(package, writer, field.info.object_ref, name);
    };
    const auto write_secondary = [&](const char* name) -> Status {
        if (field.info.has_secondary_object_ref == 0U) {
            return std::unexpected(
                malformed(std::string(name) + " is missing its package index", writer.size()));
        }
        return write_ref(package, writer, field.info.secondary_object_ref, name);
    };

    switch (spec.extras) {
    case LegacyPropertyExtras::none:
        break;
    case LegacyPropertyExtras::primary_ref:
        return write_primary("Legacy UProperty primary object");
    case LegacyPropertyExtras::enum_ref_nested:
        if (const Status status = write_primary("Legacy UEnumProperty Enum"); !status) {
            return status;
        }
        return write_secondary("Legacy UEnumProperty UnderlyingProp");
    case LegacyPropertyExtras::bool_two_bytes: {
        const std::uint8_t bool_size =
            field.info.has_bool_layout != 0U ? field.info.bool_bool_size : 1U;
        const std::uint8_t native_bool =
            field.info.has_bool_layout != 0U ? field.info.bool_native_bool : 0U;
        writer.write_u8(bool_size);
        writer.write_u8(native_bool);
        break;
    }
    case LegacyPropertyExtras::class_refs:
        if (const Status status = write_primary("Legacy UClassProperty PropertyClass"); !status) {
            return status;
        }
        return write_secondary("Legacy UClassProperty MetaClass");
    case LegacyPropertyExtras::map_key_value:
        if (const Status status = write_primary("Legacy UMapProperty KeyProp"); !status) {
            return status;
        }
        return write_secondary("Legacy UMapProperty ValueProp");
    }
    return {};
}

} // namespace libuasset
