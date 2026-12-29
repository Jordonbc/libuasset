// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "core/error.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"
#include "schema/schema_list.h"
#include "schema/schema_registry.h"

namespace libuasset {
namespace schema_wire {

/** Logical section recorded on schema-list wire errors. */
inline constexpr const char* GSection = "schema-list";
/** Maximum number of nodes accepted in one schema list. */
inline constexpr std::uint64_t GMaxSchemaNodes = 65536ULL;
/** Root node budget contribution. */
inline constexpr std::uint64_t GRootNodeCount = 1U;
/** Maximum permitted schema nesting depth. */
inline constexpr std::size_t GMaxNestingDepth = 64U;
/** Serialized byte size of one NameRef. */
inline constexpr std::size_t GNameRefBytes = 8U;
/** Serialized byte size of one uint32 word. */
inline constexpr std::size_t GUint32Bytes = 4U;
/** Serialized byte size of the FField base prefix before metadata pairs. */
inline constexpr std::size_t GFieldBasePrefixBytes = GNameRefBytes + GUint32Bytes + GUint32Bytes;
/** Serialized byte size of the fixed FProperty base fields. */
inline constexpr std::size_t GFPropertyBaseBytes = 27U;
/** Minimum serialized bytes for one field entry. */
inline constexpr std::size_t GMinFieldEntryBytes =
    GNameRefBytes + GFieldBasePrefixBytes + GFPropertyBaseBytes;
/** Minimum serialized bytes for one metadata key/value pair. */
inline constexpr std::size_t GMinMetadataPairBytes = GNameRefBytes + GUint32Bytes;
/** Minimum valid ArrayDim value. */
inline constexpr std::int32_t GMinArrayDim = 1;
/** Minimum valid ElementSize value. */
inline constexpr std::int32_t GMinElementSize = 0;

/** One serialized field type FName and its property kind. */
struct PropertyTypeEntry {
    /** Serialized type FName text. */
    std::string_view name;
    /** Decoded property kind. */
    SchemaPropertyKind kind;
};

/** Single authoritative mapping between property kind and field type FName. */
inline constexpr PropertyTypeEntry GPropertyTypes[] = {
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

/** Shared wire shape of a property kind's trailing extras block. */
enum class ExtrasShape : std::uint32_t {
    /** No type-specific extras. */
    none = 0U,
    /** One primary package reference. */
    primary_ref,
    /** Primary package reference plus nested underlying field. */
    enum_ref_nested,
    /** Six BoolProperty layout bytes. */
    bool_layout,
    /** Primary and secondary package references. */
    class_refs,
    /** One nested inner field. */
    nested_inner,
    /** Nested key and value fields. */
    map_key_value,
    /** Primary package reference for delegate signatures. */
    delegate_ref,
    /** FieldPathProperty PropertyClass FName. */
    field_path_name,
    /** VerseClassProperty references and boolean flags. */
    verse_class,
};

/**
 * Looks up the property kind for an exact serialized type FName.
 *
 * @param name Serialized field type name.
 * @return Decoded property kind when built in, otherwise nullopt.
 */
inline std::optional<SchemaPropertyKind> kind_from_type_name(std::string_view name) noexcept {
    for (const PropertyTypeEntry& entry : GPropertyTypes) {
        if (entry.name == name) {
            return entry.kind;
        }
    }
    return std::nullopt;
}

/**
 * Looks up the exact serialized type FName for a property kind.
 *
 * @param kind Property kind to map.
 * @return Type FName text, or an empty view when unknown.
 */
inline std::string_view type_name_from_kind(SchemaPropertyKind kind) noexcept {
    for (const PropertyTypeEntry& entry : GPropertyTypes) {
        if (entry.kind == kind) {
            return entry.name;
        }
    }
    return {};
}

/**
 * Classifies a built-in property kind into its trailing wire shape.
 *
 * @param kind Property kind to classify.
 * @return Trailing extras wire shape.
 */
inline ExtrasShape extras_shape(SchemaPropertyKind kind) noexcept {
    switch (kind) {
    case GSchemaPropertyByte:
        return ExtrasShape::primary_ref;
    case GSchemaPropertyEnum:
        return ExtrasShape::enum_ref_nested;
    case GSchemaPropertyBool:
        return ExtrasShape::bool_layout;
    case GSchemaPropertyObject:
    case GSchemaPropertyWeakObject:
    case GSchemaPropertyLazyObject:
    case GSchemaPropertyInterface:
    case GSchemaPropertySoftObject:
    case GSchemaPropertyStruct:
        return ExtrasShape::primary_ref;
    case GSchemaPropertyClass:
    case GSchemaPropertySoftClass:
        return ExtrasShape::class_refs;
    case GSchemaPropertyArray:
    case GSchemaPropertySet:
    case GSchemaPropertyOptional:
    case GSchemaPropertyVerseString:
        return ExtrasShape::nested_inner;
    case GSchemaPropertyMap:
        return ExtrasShape::map_key_value;
    case GSchemaPropertyDelegate:
    case GSchemaPropertyMulticastInlineDelegate:
    case GSchemaPropertyMulticastSparseDelegate:
        return ExtrasShape::delegate_ref;
    case GSchemaPropertyFieldPath:
        return ExtrasShape::field_path_name;
    case GSchemaPropertyVerseClass:
        return ExtrasShape::verse_class;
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
    case GSchemaPropertyUnknown:
        return ExtrasShape::none;
    default:
        return ExtrasShape::none;
    }
}

/**
 * Builds a schema-list malformed-property error at an explicit offset.
 *
 * @param message Error message text.
 * @param offset Byte offset associated with the failure.
 * @return Error carrying malformed_property category and schema section.
 */
inline Error schema_error(const std::string& message, std::uint64_t offset) {
    return make_error(ErrorCategory::malformed_property, message, GSection, offset);
}

/**
 * Wraps a failed reader Status with field-name and offset context.
 *
 * @param field Logical field name.
 * @param status Failed reader Status.
 * @param fallback_offset Offset used when the source error has none.
 * @return Empty Status on success or a field-prefixed schema Error.
 */
inline Status wrap_status(const char* field, const Status& status, std::uint64_t fallback_offset) {
    if (status) {
        return {};
    }
    const std::uint64_t offset =
        status.error().has_offset ? status.error().offset : fallback_offset;
    return std::unexpected(
        schema_error(std::string(field) + ": " + status.error().message, offset));
}

/** Shared FField prefix wire fields before metadata pairs. */
struct FFieldPrefixWire {
    /** Field NamePrivate FName. */
    NameRef name{};
    /** FField FlagsPrivateDummy value. */
    std::uint32_t flags_dummy = 0U;
    /** Metadata map presence flag. */
    bool has_metadata = false;
};

/** Shared fixed FProperty base wire fields after metadata pairs. */
struct FPropertyBaseWire {
    /** Static array dimension count. */
    std::int32_t array_dim = 0;
    /** Serialized element size. */
    std::int32_t element_size = 0;
    /** PropertyFlags bitmask. */
    std::uint64_t property_flags = 0U;
    /** DefaultRepIndex compatibility field. */
    std::uint16_t default_rep_index = 0U;
    /** RepNotifyFunc FName. */
    NameRef rep_notify_func{};
    /** BlueprintReplicationCondition byte. */
    std::uint8_t blueprint_replication_condition = 0U;
};

/** Shared BoolProperty six-byte layout block. */
struct BoolLayoutWire {
    /** BoolProperty FieldSize byte. */
    std::uint8_t field_size = 0U;
    /** BoolProperty ByteOffset byte. */
    std::uint8_t byte_offset = 0U;
    /** BoolProperty ByteMask byte. */
    std::uint8_t byte_mask = 0U;
    /** BoolProperty FieldMask byte. */
    std::uint8_t field_mask = 0U;
    /** BoolProperty BoolSize byte. */
    std::uint8_t bool_size = 0U;
    /** BoolProperty NativeBool byte. */
    std::uint8_t native_bool = 0U;
};

/** Metadata entry data supplied by the encoder during save. */
struct MetadataSaveEntry {
    /** Metadata key FName. */
    NameRef key{};
    /** Decoded FString wire form when available. */
    const FString* wire_value = nullptr;
    /** Decoded text used to synthesize an ANSI FString when wire form is absent. */
    const std::string* text_value = nullptr;
};

/**
 * Serializes the schema-list header property count.
 *
 * Load performs the decoder's count and remaining-input bounds checks; save
 * writes the validated count supplied by the encoder.
 *
 * @tparam Archive Shared archive direction.
 * @param archive Archive to read from or write to.
 * @param property_count In/out top-level property count.
 * @return Empty Status or a schema-list Error.
 */
template <SerializationArchive Archive>
Status serialize_header_property_count(Archive& archive, std::int32_t& property_count) {
    const std::uint64_t count_offset = archive.position();
    const Status status = archive.i32(property_count);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status("PropertyCount", status, count_offset);
        }
        return status;
    }
    if constexpr (Archive::is_loading) {
        if (property_count < 0) {
            return std::unexpected(schema_error("PropertyCount is negative", 0U));
        }
        const std::uint64_t count = static_cast<std::uint64_t>(property_count);
        if (count > archive.limits().max_section_entries || count > GMaxSchemaNodes) {
            return std::unexpected(
                schema_error("PropertyCount exceeds configured limit", GUint32Bytes));
        }
        if (count > archive.remaining() / GMinFieldEntryBytes) {
            return std::unexpected(
                schema_error("PropertyCount exceeds remaining input", GUint32Bytes));
        }
        if (count + GRootNodeCount > GMaxSchemaNodes) {
            return std::unexpected(schema_error("Schema node budget exceeded", GUint32Bytes));
        }
    }
    return {};
}

/**
 * Serializes one schema FName field with direction-specific validation.
 *
 * Load reads then invokes hooks.validate_name with the field start offset;
 * save invokes hooks.validate_name before writing the reference.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param value In/out NameRef value.
 * @param field Logical field name.
 * @param hooks Direction hooks.
 * @return Empty Status or a schema-list Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_name_ref_field(Archive& archive, NameRef& value, const char* field, Hooks& hooks) {
    const std::uint64_t offset = archive.position();
    if constexpr (!Archive::is_loading) {
        const Status valid = hooks.validate_name(value, field, offset);
        if (!valid) {
            return valid;
        }
    }
    const Status status = archive.name_ref(value);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status(field, status, offset);
        }
        return status;
    }
    if constexpr (Archive::is_loading) {
        return hooks.validate_name(value, field, offset);
    }
    return {};
}

/**
 * Serializes one schema package-index field with direction-specific validation.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param value In/out signed package index.
 * @param field Logical field name.
 * @param hooks Direction hooks.
 * @return Empty Status or a schema-list Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_package_ref_field(Archive& archive, std::int32_t& value, const char* field,
                                   Hooks& hooks) {
    const std::uint64_t offset = archive.position();
    if constexpr (!Archive::is_loading) {
        const Status valid = hooks.validate_package_ref(value, field, offset);
        if (!valid) {
            return valid;
        }
    }
    const Status status = archive.i32(value);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status(field, status, offset);
        }
        return status;
    }
    if constexpr (Archive::is_loading) {
        return hooks.validate_package_ref(value, field, offset);
    }
    return {};
}

/**
 * Serializes the FField base prefix in wire order.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param wire In/out FField prefix fields.
 * @param hooks Direction hooks.
 * @return Empty Status or a schema-list Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_ffield_prefix(Archive& archive, FFieldPrefixWire& wire, Hooks& hooks) {
    if constexpr (!Archive::is_loading) {
        const Status prepare = hooks.prepare_field_prefix(archive.position());
        if (!prepare) {
            return prepare;
        }
    }
    Status status = serialize_name_ref_field(archive, wire.name, "field NamePrivate", hooks);
    if (!status) {
        return status;
    }
    const std::uint64_t flags_offset = archive.position();
    status = archive.u32(wire.flags_dummy);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status("FField FlagsPrivateDummy", status, flags_offset);
        }
        return status;
    }
    const std::uint64_t metadata_offset = archive.position();
    status = archive.bool32(wire.has_metadata);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status("metadata presence", status, metadata_offset);
        }
        return status;
    }
    return {};
}

/**
 * Serializes the metadata map (count and FName/FString pairs) in wire order.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param hooks Direction hooks supplying count and entry callbacks.
 * @return Empty Status or a schema-list Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_metadata_map(Archive& archive, Hooks& hooks) {
    std::int32_t pair_count = 0;
    const std::uint64_t count_offset = archive.position();
    if constexpr (!Archive::is_loading) {
        const Status prepare = hooks.prepare_metadata_save(pair_count, count_offset);
        if (!prepare) {
            return prepare;
        }
    }
    Status status = archive.i32(pair_count);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status("metadata pair count", status, count_offset);
        }
        return status;
    }
    if constexpr (Archive::is_loading) {
        const Status valid = hooks.validate_metadata_count(pair_count, count_offset);
        if (!valid) {
            return valid;
        }
    }
    for (std::int32_t index = 0; index < pair_count; ++index) {
        const std::uint64_t entry_offset = archive.position();
        NameRef key{};
        MetadataSaveEntry entry{};
        if constexpr (!Archive::is_loading) {
            const Status prepare = hooks.prepare_metadata_entry(index, entry, entry_offset);
            if (!prepare) {
                return prepare;
            }
            key = entry.key;
        }
        status = serialize_name_ref_field(archive, key, "metadata key", hooks);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            FString wire_value;
            status = archive.fstring(wire_value);
            if (!status) {
                return wrap_status("metadata value", status, archive.position());
            }
            const Status record =
                hooks.record_metadata_entry(key, wire_value, entry_offset, archive.position());
            if (!record) {
                return record;
            }
        } else {
            const FString* value = entry.wire_value;
            FString converted;
            if (value == nullptr) {
                converted.encoding = FString::Encoding::ansi;
                if (entry.text_value != nullptr) {
                    converted.ansi.assign(entry.text_value->begin(), entry.text_value->end());
                }
                value = &converted;
            }
            status = archive.fstring(*value);
            if (!status) {
                return std::unexpected(
                    schema_error("Metadata FString encoding failed", archive.position()));
            }
        }
    }
    return {};
}

/**
 * Serializes the fixed FProperty base fields in wire order.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param wire In/out FProperty base fields.
 * @param hooks Direction hooks.
 * @return Empty Status or a schema-list Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_fproperty_base(Archive& archive, FPropertyBaseWire& wire, Hooks& hooks) {
    const std::uint64_t block_offset = archive.position();
    if constexpr (!Archive::is_loading) {
        if (wire.array_dim < GMinArrayDim) {
            return std::unexpected(schema_error("ArrayDim must be at least 1", block_offset));
        }
        if (wire.element_size < GMinElementSize) {
            return std::unexpected(schema_error("ElementSize is negative", block_offset));
        }
    }
    const std::uint64_t array_offset = archive.position();
    Status status = archive.i32(wire.array_dim);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status("ArrayDim", status, array_offset);
        }
        return status;
    }
    if constexpr (Archive::is_loading) {
        if (wire.array_dim < GMinArrayDim) {
            return std::unexpected(schema_error("ArrayDim must be at least 1", array_offset));
        }
    }
    const std::uint64_t element_offset = archive.position();
    status = archive.i32(wire.element_size);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status("ElementSize", status, element_offset);
        }
        return status;
    }
    if constexpr (Archive::is_loading) {
        if (wire.element_size < GMinElementSize) {
            return std::unexpected(schema_error("ElementSize is negative", element_offset));
        }
    }
    const std::uint64_t flags_offset = archive.position();
    status = archive.u64(wire.property_flags);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status("PropertyFlags", status, flags_offset);
        }
        return status;
    }
    const std::uint64_t rep_index_offset = archive.position();
    status = archive.u16(wire.default_rep_index);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status("DefaultRepIndex", status, rep_index_offset);
        }
        return status;
    }
    status = serialize_name_ref_field(archive, wire.rep_notify_func, "RepNotifyFunc", hooks);
    if (!status) {
        return status;
    }
    const std::uint64_t condition_offset = archive.position();
    status = archive.u8(wire.blueprint_replication_condition);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status("BlueprintReplicationCondition", status, condition_offset);
        }
        return status;
    }
    return {};
}

/**
 * Serializes BoolProperty's six layout bytes.
 *
 * @tparam Archive Shared archive direction.
 * @param archive Archive to read from or write to.
 * @param wire In/out BoolProperty layout bytes.
 * @return Empty Status or a schema-list Error.
 */
template <SerializationArchive Archive>
Status serialize_bool_layout(Archive& archive, BoolLayoutWire& wire) {
    struct FieldSpec {
        const char* name;
        std::uint8_t* value;
    };
    FieldSpec fields[] = {
        {"BoolProperty FieldSize", &wire.field_size},
        {"BoolProperty ByteOffset", &wire.byte_offset},
        {"BoolProperty ByteMask", &wire.byte_mask},
        {"BoolProperty FieldMask", &wire.field_mask},
        {"BoolProperty BoolSize", &wire.bool_size},
        {"BoolProperty NativeBool", &wire.native_bool},
    };
    for (const FieldSpec& field : fields) {
        const std::uint64_t offset = archive.position();
        const Status status = archive.u8(*field.value);
        if (!status) {
            if constexpr (Archive::is_loading) {
                return wrap_status(field.name, status, offset);
            }
            return status;
        }
    }
    return {};
}

/**
 * Serializes VerseClassProperty's two trailing boolean flags.
 *
 * @tparam Archive Shared archive direction.
 * @param archive Archive to read from or write to.
 * @param requires_concrete In/out bRequiresConcrete flag.
 * @param requires_castable In/out bRequiresCastable flag.
 * @return Empty Status or a schema-list Error.
 */
template <SerializationArchive Archive>
Status serialize_verse_flags(Archive& archive, bool& requires_concrete, bool& requires_castable) {
    const std::uint64_t concrete_offset = archive.position();
    Status status = archive.bool32(requires_concrete);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status("VerseClassProperty bRequiresConcrete", status, concrete_offset);
        }
        return status;
    }
    const std::uint64_t castable_offset = archive.position();
    status = archive.bool32(requires_castable);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return wrap_status("VerseClassProperty bRequiresCastable", status, castable_offset);
        }
        return status;
    }
    return {};
}

} // namespace schema_wire
} // namespace libuasset
