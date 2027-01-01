// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "core/versioning.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"
#include "objects/native_object.h"
#include "package/package.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"

namespace libuasset {
namespace native_wire {

/** NET function flag controlling the optional RepOffset field. */
inline constexpr std::uint32_t GFunctionFlagNet = 0x00000040U;
/** Serialized byte size of one FName reference. */
inline constexpr std::size_t GNameRefBytes = 8U;
/** Serialized byte size of one uint32 or int32 field. */
inline constexpr std::size_t GUint32Bytes = 4U;
/** Serialized byte size of one bool32 field. */
inline constexpr std::size_t GBool32Bytes = 4U;
/** Minimum serialized byte size of one signed count. */
inline constexpr std::size_t GCountMinimumBytes = GUint32Bytes;
/** Minimum serialized byte size of one FuncMap entry. */
inline constexpr std::uint64_t GFuncMapEntryMinimumBytes = GNameRefBytes + GUint32Bytes;
/** Minimum interface entry size: class ref, pointer offset and bool32. */
inline constexpr std::uint64_t GInterfaceEntryMinimumBytes =
    GUint32Bytes + GUint32Bytes + GBool32Bytes;
/** Serialized byte offset of a lazy marker GUID after its bool32 prefix. */
inline constexpr std::uint64_t GLazyMarkerGuidOffsetBytes = GBool32Bytes;
/** Number of int32 values in the UFunction duplication-only integer group. */
inline constexpr std::size_t GDuplicateFieldIntegerCount = 3U;

/** Tests whether the UE5 UStruct base layout is supported by the archive. */
template <SerializationArchive Archive>
bool ue5_struct_base_supported(const Archive& archive) noexcept {
    return archive.ue5_at_least(ue5_version::kInitial);
}

/** Tests whether the archive requests the legacy pre-FProperties schema layout. */
template <SerializationArchive Archive> bool legacy_schema_layout(const Archive& archive) noexcept {
    const std::optional<std::int32_t> core_version = archive.custom_version(kCoreObjectVersionKey);
    return core_version.has_value() && *core_version < custom_version::kCoreFProperties;
}

/** Tests whether legacy UField::Next and single-reference Children framing apply. */
template <SerializationArchive Archive>
bool legacy_u_field_next_layout(const Archive& archive) noexcept {
    const std::optional<std::int32_t> framework_version =
        archive.custom_version(kFrameworkObjectVersionKey);
    return framework_version.has_value() &&
           *framework_version < custom_version::kFrameworkRemoveUFieldNext;
}

/** Tests whether legacy UProperty BlueprintReplicationCondition is loaded for this archive. */
template <SerializationArchive Archive>
bool legacy_property_rep_condition_loaded(const Archive& archive) noexcept {
    const std::optional<std::int32_t> release_version =
        archive.custom_version(kReleaseObjectVersionKey);
    return release_version.has_value() &&
           *release_version >= custom_version::kReleasePropertiesSerializeRepCondition;
}

/** Tests whether UFunction event-graph fields are serialized at this version. */
template <SerializationArchive Archive>
bool function_uses_event_graph(const Archive& archive) noexcept {
    return archive.ue4_at_least(ue4_version::kSerializeBlueprintEventGraphFastCallsInUFunction);
}

/** Tests whether UFunction flags request the serialized RepOffset field. */
inline bool function_has_rep_offset(std::uint32_t function_flags) noexcept {
    return (function_flags & GFunctionFlagNet) != 0U;
}

/** Tests whether UClass interface entries are serialized at this version. */
template <SerializationArchive Archive>
bool class_uses_interfaces(const Archive& archive) noexcept {
    return archive.ue4_at_least(ue4_version::kSerializeInterfacesAfterLinking);
}

/** Tests whether UClass bCooked is serialized at this version. */
template <SerializationArchive Archive>
bool class_uses_cooked_flag(const Archive& archive) noexcept {
    return archive.ue4_at_least(ue4_version::kAddedCookedToUClass);
}

/** Resolver context configuring shared archive reference callbacks. */
struct ReferenceResolverContext {
    /** Package supplying name and package-index tables. */
    const Package* package = nullptr;
    /** True when callbacks validate encoder snapshot references. */
    bool saving = false;
};

/**
 * Validates one native schema/object NameRef through archive callbacks.
 *
 * @param context ReferenceResolverContext pointer supplied by the archive.
 * @param reference Name reference to validate.
 * @param field Logical field name.
 * @param section Section name used in diagnostics.
 * @param offset Byte offset associated with the reference.
 * @return Empty Status or a validation Error.
 */
inline Status validate_name_reference(void* context, const NameRef& reference,
                                      std::string_view field, const char* section,
                                      std::uint64_t offset) {
    const ReferenceResolverContext* resolver =
        static_cast<const ReferenceResolverContext*>(context);
    if (resolver == nullptr || resolver->package == nullptr) {
        return {};
    }
    if (resolver->saving) {
        if (!resolver->package->names.is_valid_index(reference.index)) {
            Error error = make_error(ErrorCategory::malformed_property,
                                     std::string(field) + " FName index is out of range", section);
            error.path = std::string(field);
            error.limit = "valid-name-index";
            return std::unexpected(error);
        }
        return {};
    }
    const Status valid =
        resolver->package->names.validate_reference(reference, resolver->package->limits);
    if (!valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " name index is out of range",
                                          section, offset));
    }
    return {};
}

/**
 * Validates one native package index through archive callbacks.
 *
 * @param context ReferenceResolverContext pointer supplied by the archive.
 * @param index Package index to validate.
 * @param field Logical field name.
 * @param section Section name used in diagnostics.
 * @param offset Byte offset associated with the reference.
 * @return Empty Status or a validation Error.
 */
inline Status validate_package_index_reference(void* context, std::int32_t index,
                                               std::string_view field, const char* section,
                                               std::uint64_t offset) {
    const ReferenceResolverContext* resolver =
        static_cast<const ReferenceResolverContext*>(context);
    if (resolver == nullptr || resolver->package == nullptr) {
        return {};
    }
    const PackageIndexClassification classification =
        classify_package_index_for(*resolver->package, index);
    if (classification.valid) {
        return {};
    }
    if (resolver->saving) {
        Error error = make_error(ErrorCategory::malformed_property,
                                 std::string(field) + " package index is out of range", section);
        error.path = std::string(field);
        error.limit = "valid-package-index";
        return std::unexpected(error);
    }
    Error error =
        make_error(ErrorCategory::malformed_property,
                   std::string(field) + " package index is out of range", section, offset);
    error.path = std::string(field);
    return std::unexpected(error);
}

/** Decoded lazy-object marker wire fields. */
struct LazyMarkerWire {
    /** True when a nonzero GUID follows the boolean marker. */
    bool present = false;
    /** Optional lazy GUID value. */
    Guid guid{};
};

/**
 * Serializes the lazy-object marker (bool32 plus optional nonzero GUID).
 *
 * The marker's bool32 and optional GUID appear in one ordered transfer shared
 * by load and save. Hooks map load diagnostics and validate save-only GUID
 * zero rejection at the original point in the sequence.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param marker In/out marker fields.
 * @param hooks Direction hooks.
 * @return Empty Status or a malformed/invalid-argument Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_lazy_marker(Archive& archive, LazyMarkerWire& marker, Hooks& hooks) {
    const std::uint64_t start = archive.position();
    const Status bool_status = archive.bool32(marker.present);
    if (!bool_status) {
        return hooks.marker_bool_failed(bool_status, start);
    }
    if (!marker.present) {
        return {};
    }
    const std::uint64_t guid_offset = start + GLazyMarkerGuidOffsetBytes;
    const Status check_status = hooks.before_marker_guid(marker, guid_offset);
    if (!check_status) {
        return check_status;
    }
    const Status guid_status = archive.guid(marker.guid);
    if (!guid_status) {
        return hooks.marker_guid_failed(guid_status, guid_offset);
    }
    return hooks.after_marker_guid(marker, guid_offset);
}

/**
 * Serializes a signed native count and validates it against limits and input.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param count In/out count value.
 * @param min_bytes Minimum serialized bytes per entry.
 * @param field Logical field name.
 * @param hooks Direction hooks.
 * @return Empty Status or a malformed_property Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_native_count(Archive& archive, std::int32_t& count, std::uint64_t min_bytes,
                              const char* field, Hooks& hooks) {
    const std::uint64_t offset = archive.position();
    const Status status = archive.i32(count);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              std::string(field) + " is truncated", hooks.section,
                                              offset));
        }
        return status;
    }
    if constexpr (Archive::is_loading) {
        if (count < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              std::string(field) + " is negative", hooks.section,
                                              offset));
        }
        const std::uint64_t unsigned_count = static_cast<std::uint64_t>(count);
        if (unsigned_count > archive.limits().max_section_entries) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              std::string(field) + " exceeds configured limits",
                                              hooks.section, offset));
        }
        if (min_bytes != 0U && unsigned_count > archive.remaining() / min_bytes) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              std::string(field) + " exceeds remaining bytes",
                                              hooks.section, offset));
        }
    }
    return {};
}

/**
 * Serializes one package-index field with shared validation callbacks.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param value In/out package index.
 * @param field Logical field name.
 * @param hooks Direction hooks.
 * @return Empty Status or a malformed_property Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_package_ref(Archive& archive, std::int32_t& value, const char* field,
                             Hooks& hooks) {
    const std::uint64_t offset = archive.position();
    if constexpr (!Archive::is_loading) {
        const Status valid = archive.validate_package_index(value, field, hooks.section, offset);
        if (!valid) {
            return valid;
        }
    }
    const Status status = archive.i32(value);
    if (!status) {
        if constexpr (Archive::is_loading) {
            Error error = make_error(ErrorCategory::malformed_property,
                                     std::string(field) + " is truncated", hooks.section, offset);
            error.path = field;
            return std::unexpected(error);
        }
        return status;
    }
    if constexpr (Archive::is_loading) {
        return archive.validate_package_index(value, field, hooks.section, offset);
    }
    return {};
}

/**
 * Serializes one FName field with shared validation callbacks.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param value In/out NameRef.
 * @param field Logical field name.
 * @param hooks Direction hooks.
 * @return Empty Status or a malformed_property Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_name_field(Archive& archive, NameRef& value, const char* field, Hooks& hooks) {
    const std::uint64_t offset = archive.position();
    if constexpr (!Archive::is_loading) {
        const Status valid = archive.validate_name_ref(value, field, hooks.section, offset);
        if (!valid) {
            return valid;
        }
    }
    const Status status = archive.name_ref(value);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              std::string(field) + " is truncated", hooks.section,
                                              offset));
        }
        return status;
    }
    if constexpr (Archive::is_loading) {
        return archive.validate_name_ref(value, field, hooks.section, offset);
    }
    return {};
}

/**
 * Serializes one strict bool32 field.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param value In/out boolean value.
 * @param field Logical field name.
 * @param hooks Direction hooks.
 * @return Empty Status or a malformed_property Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_bool_field(Archive& archive, bool& value, const char* field, Hooks& hooks) {
    const std::uint64_t offset = archive.position();
    const Status status = archive.bool32(value);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              std::string(field) + " is malformed", hooks.section,
                                              offset));
        }
        return status;
    }
    return {};
}

/**
 * Serializes one uint32 field with a caller-specific load truncation message.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param value In/out uint32 value.
 * @param truncated_message Exact load truncation message.
 * @param hooks Direction hooks.
 * @return Empty Status or a malformed_property Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_u32_field(Archive& archive, std::uint32_t& value, const char* truncated_message,
                           Hooks& hooks) {
    const std::uint64_t offset = archive.position();
    const Status status = archive.u32(value);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(make_error(ErrorCategory::malformed_property, truncated_message,
                                              hooks.section, offset));
        }
        return status;
    }
    return {};
}

/**
 * Serializes one int16 field with a caller-specific load truncation message.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param value In/out int16 value.
 * @param truncated_message Exact load truncation message.
 * @param hooks Direction hooks.
 * @return Empty Status or a malformed_property Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_i16_field(Archive& archive, std::int16_t& value, const char* truncated_message,
                           Hooks& hooks) {
    const std::uint64_t offset = archive.position();
    const Status status = archive.i16(value);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(make_error(ErrorCategory::malformed_property, truncated_message,
                                              hooks.section, offset));
        }
        return status;
    }
    return {};
}

/**
 * Serializes one int32 field with a caller-specific load truncation message.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param value In/out int32 value.
 * @param truncated_message Exact load truncation message.
 * @param hooks Direction hooks.
 * @return Empty Status or a malformed_property Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_i32_field(Archive& archive, std::int32_t& value, const char* truncated_message,
                           Hooks& hooks) {
    const std::uint64_t offset = archive.position();
    const Status status = archive.i32(value);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(make_error(ErrorCategory::malformed_property, truncated_message,
                                              hooks.section, offset));
        }
        return status;
    }
    return {};
}

/**
 * Serializes a fixed ordered group of int32 values.
 *
 * Load reports one truncation error at the start offset of the group, matching
 * the original grouped UFunction duplicate-field transfer.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param values Span of int32 values to transfer in order.
 * @param truncated_message Exact load truncation message.
 * @param hooks Direction hooks.
 * @return Empty Status or a malformed_property Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_i32_group(Archive& archive, std::span<std::int32_t> values,
                           const char* truncated_message, Hooks& hooks) {
    const std::uint64_t offset = archive.position();
    for (std::int32_t& value : values) {
        const Status status = archive.i32(value);
        if (!status) {
            if constexpr (Archive::is_loading) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  truncated_message, hooks.section, offset));
            }
            return status;
        }
    }
    return {};
}

/** Shared ordered UStruct script size and bytecode wire fields. */
struct ScriptSectionWire {
    /** ScriptBytecodeSize value. */
    std::int32_t bytecode_size = 0;
    /** SerializedScriptSize value and byte count. */
    std::int32_t serialized_size = 0;
    /** Bytecode bytes supplied by the snapshot on save. */
    std::span<const std::uint8_t> save_bytes;
    /** Bytecode output vector filled on load. */
    std::vector<std::uint8_t>* load_bytes = nullptr;
};

/**
 * Serializes the UStruct script size fields and bytecode bytes.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param wire In/out script section fields.
 * @param hooks Direction hooks.
 * @return Empty Status or a malformed_property/invalid_argument Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status serialize_script_section(Archive& archive, ScriptSectionWire& wire, Hooks& hooks) {
    const std::uint64_t sizes_offset = archive.position();
    if constexpr (!Archive::is_loading) {
        const Status prepare = hooks.prepare_script_section(archive, wire, sizes_offset);
        if (!prepare) {
            return prepare;
        }
    }
    Status status = archive.i32(wire.bytecode_size);
    if (status) {
        status = archive.i32(wire.serialized_size);
    }
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Truncated UStruct script size fields", hooks.section,
                                              sizes_offset));
        }
        return status;
    }
    if constexpr (Archive::is_loading) {
        if (wire.bytecode_size < 0 || wire.serialized_size < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "UStruct script size field is negative",
                                              hooks.section, sizes_offset));
        }
        const std::uint64_t unsigned_serialized = static_cast<std::uint64_t>(wire.serialized_size);
        if (unsigned_serialized > archive.remaining()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "UStruct script bytecode exceeds payload",
                                              hooks.section, archive.position()));
        }
        std::span<const std::uint8_t> bytes;
        const Status byte_status = archive.bytes(bytes, unsigned_serialized);
        if (!byte_status) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Truncated UStruct script bytecode", hooks.section,
                                              archive.position()));
        }
        if (wire.load_bytes != nullptr) {
            wire.load_bytes->assign(bytes.begin(), bytes.end());
        }
        return {};
    } else {
        return archive.bytes(wire.save_bytes);
    }
}

/**
 * Serializes UStruct/UObject base fields in wire order.
 *
 * Covers SuperStruct, Children count and references, embedded schema list,
 * and script sizes plus bytecode bytes. Direction hooks supply validation and
 * snapshot/gate behavior; the transfer order has one shared definition.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Info Mutable NativeObjectInfo on load or const on save.
 * @tparam Children Mutable child vector on load or const on save.
 * @tparam Bytecode Mutable bytecode vector on load or const on save.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param info In/out object summary fields.
 * @param children In/out child package references.
 * @param bytecode In/out bytecode bytes.
 * @param hooks Direction hooks.
 * @return Empty Status or an Error.
 */
template <SerializationArchive Archive, typename Info, typename Children, typename Bytecode,
          typename Hooks>
Status serialize_uobject_struct_base(Archive& archive, Info& info, Children& children,
                                     Bytecode& bytecode, Hooks& hooks) {
    if (!ue5_struct_base_supported(archive)) {
        return hooks.pre_ue5_struct_base_error();
    }
    if (legacy_u_field_next_layout(archive)) {
        std::int32_t next = 0;
        if constexpr (!Archive::is_loading) {
            next = info.has_legacy_field_next ? info.legacy_field_next : 0;
        }
        const Status next_status = serialize_package_ref(archive, next, "UField Next", hooks);
        if (!next_status) {
            return next_status;
        }
        if constexpr (Archive::is_loading) {
            info.has_legacy_field_next = true;
            info.legacy_field_next = next;
        }
    }
    std::int32_t super_struct = 0;
    if constexpr (!Archive::is_loading) {
        super_struct = info.super_struct;
    }
    Status status = serialize_package_ref(archive, super_struct, "UStruct SuperStruct", hooks);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        info.super_struct = super_struct;
    }

    if (legacy_u_field_next_layout(archive)) {
        std::int32_t head = 0;
        if constexpr (!Archive::is_loading) {
            if (info.has_legacy_children_head) {
                head = info.legacy_children_head;
            } else if (!children.empty()) {
                head = children[0];
            }
        }
        status = serialize_package_ref(archive, head, "UStruct Children head", hooks);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            info.has_legacy_children_head = true;
            info.legacy_children_head = head;
            if (head != 0) {
                children.push_back(head);
            }
            info.child_count = static_cast<std::uint32_t>(children.size());
        }
    } else {
        std::int32_t child_count = 0;
        if constexpr (!Archive::is_loading) {
            status = hooks.validate_children_save(info, children, archive.position());
            if (!status) {
                return status;
            }
            child_count = static_cast<std::int32_t>(children.size());
        }
        status = serialize_native_count(archive, child_count, GCountMinimumBytes,
                                        "UStruct Children count", hooks);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            children.reserve(static_cast<std::size_t>(child_count));
        }
        for (std::int32_t index = 0; index < child_count; ++index) {
            std::int32_t reference = 0;
            if constexpr (!Archive::is_loading) {
                reference = children[static_cast<std::size_t>(index)];
            }
            status = serialize_package_ref(archive, reference, "UStruct Children reference", hooks);
            if (!status) {
                return status;
            }
            if constexpr (Archive::is_loading) {
                children.push_back(reference);
            }
        }
        if constexpr (Archive::is_loading) {
            info.child_count = static_cast<std::uint32_t>(children.size());
        }
    }

    status = hooks.serialize_schema(archive, info);
    if (!status) {
        return status;
    }

    ScriptSectionWire script{};
    if constexpr (Archive::is_loading) {
        script.load_bytes = &bytecode;
    } else {
        script.save_bytes = std::span<const std::uint8_t>(bytecode.data(), bytecode.size());
    }
    status = serialize_script_section(archive, script, hooks);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        info.has_script_bytecode = true;
        info.script_bytecode_size = static_cast<std::uint32_t>(script.bytecode_size);
        info.serialized_script_size = static_cast<std::uint32_t>(script.serialized_size);
    }
    return {};
}

/**
 * Serializes UFunction-specific fields after the UStruct base.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Info Mutable NativeObjectInfo on load or const on save.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param info In/out function summary fields.
 * @param duplicate_archive True when duplication-only fields are serialized.
 * @param hooks Direction hooks.
 * @return Empty Status or an Error.
 */
template <SerializationArchive Archive, typename Info, typename Hooks>
Status serialize_function_fields(Archive& archive, Info& info, bool duplicate_archive,
                                 Hooks& hooks) {
    std::uint32_t function_flags = 0U;
    if constexpr (!Archive::is_loading) {
        Status status = hooks.prepare_function_flags(info, archive.position());
        if (!status) {
            return status;
        }
        function_flags = info.function_flags;
    }
    Status status =
        serialize_u32_field(archive, function_flags, "UFunction FunctionFlags is truncated", hooks);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        info.has_function_flags = true;
        info.function_flags = function_flags;
    }

    if (function_has_rep_offset(function_flags)) {
        std::int16_t rep_offset = 0;
        if constexpr (!Archive::is_loading) {
            status = hooks.prepare_rep_offset(info, archive.position());
            if (!status) {
                return status;
            }
            rep_offset = info.rep_offset;
        }
        status =
            serialize_i16_field(archive, rep_offset, "UFunction RepOffset is truncated", hooks);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            info.has_rep_offset = true;
            info.rep_offset = rep_offset;
        }
    } else {
        if constexpr (!Archive::is_loading) {
            status = hooks.reject_unexpected_rep_offset(info, archive.position());
            if (!status) {
                return status;
            }
        }
    }

    if (function_uses_event_graph(archive)) {
        std::int32_t event_function = 0;
        if constexpr (!Archive::is_loading) {
            status = hooks.prepare_event_graph(info, archive.position());
            if (!status) {
                return status;
            }
            event_function = info.event_graph_function;
        }
        status =
            serialize_package_ref(archive, event_function, "UFunction EventGraphFunction", hooks);
        if (!status) {
            return status;
        }
        std::int32_t call_offset = 0;
        if constexpr (!Archive::is_loading) {
            call_offset = info.event_graph_call_offset;
        }
        status = serialize_i32_field(archive, call_offset,
                                     "UFunction EventGraphCallOffset is truncated", hooks);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            info.has_event_graph = true;
            info.event_graph_function = event_function;
            info.event_graph_call_offset = call_offset;
        }
    } else {
        if constexpr (!Archive::is_loading) {
            status = hooks.reject_unexpected_event_graph(info, archive.position());
            if (!status) {
                return status;
            }
        }
    }

    if (duplicate_archive) {
        if constexpr (!Archive::is_loading) {
            status = hooks.prepare_duplicate_fields(info, archive.position());
            if (!status) {
                return status;
            }
        }
        std::array<std::int32_t, GDuplicateFieldIntegerCount> duplicate_values{};
        if constexpr (!Archive::is_loading) {
            duplicate_values = {info.num_parms, info.parms_size, info.return_value_offset};
        }
        status =
            serialize_i32_group(archive, std::span<std::int32_t>(duplicate_values),
                                "UFunction duplication-only integer fields are truncated", hooks);
        if (!status) {
            return status;
        }
        std::int32_t first_property = 0;
        if constexpr (!Archive::is_loading) {
            first_property = info.first_property_to_init;
        }
        status =
            serialize_package_ref(archive, first_property, "UFunction FirstPropertyToInit", hooks);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            info.num_parms = duplicate_values[0];
            info.parms_size = duplicate_values[1];
            info.return_value_offset = duplicate_values[2];
            info.first_property_to_init = first_property;
            info.has_duplicate_fields = true;
        }
    } else {
        if constexpr (!Archive::is_loading) {
            status = hooks.reject_unexpected_duplicate_fields(info, archive.position());
            if (!status) {
                return status;
            }
        }
    }
    return {};
}

/**
 * Serializes UClass-specific fields after the UStruct base.
 *
 * @tparam Archive Shared archive direction.
 * @tparam Info Mutable NativeObjectInfo on load or const on save.
 * @tparam FuncMap Mutable FuncMap vector on load or const on save.
 * @tparam Interfaces Mutable interface vector on load or const on save.
 * @tparam Hooks Direction hooks.
 * @param archive Archive to read from or write to.
 * @param info In/out class summary fields.
 * @param func_map In/out FuncMap entries.
 * @param interfaces In/out interface entries.
 * @param dummy_name In/out trailing dummy FName.
 * @param hooks Direction hooks.
 * @return Empty Status or an Error.
 */
template <SerializationArchive Archive, typename Info, typename FuncMap, typename Interfaces,
          typename Hooks>
Status serialize_class_fields(Archive& archive, Info& info, FuncMap& func_map,
                              Interfaces& interfaces, NameRef& dummy_name, Hooks& hooks) {
    std::int32_t function_count = 0;
    if constexpr (!Archive::is_loading) {
        Status status = hooks.validate_func_map_save(info, func_map, archive.position());
        if (!status) {
            return status;
        }
        function_count = static_cast<std::int32_t>(func_map.size());
    }
    Status status = serialize_native_count(archive, function_count, GFuncMapEntryMinimumBytes,
                                           "UClass FuncMap count", hooks);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        func_map.reserve(static_cast<std::size_t>(function_count));
    }
    for (std::int32_t index = 0; index < function_count; ++index) {
        NameRef function_name{};
        std::int32_t function_ref = 0;
        if constexpr (!Archive::is_loading) {
            function_name = func_map[static_cast<std::size_t>(index)].name;
            function_ref = func_map[static_cast<std::size_t>(index)].function_ref;
        }
        status = serialize_name_field(archive, function_name, "UClass FuncMap name", hooks);
        if (!status) {
            return status;
        }
        status = serialize_package_ref(archive, function_ref, "UClass FuncMap function reference",
                                       hooks);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            func_map.push_back({function_name, function_ref});
        }
    }
    if constexpr (Archive::is_loading) {
        info.func_map_count = static_cast<std::uint32_t>(func_map.size());
    }

    std::uint32_t class_flags = 0U;
    if constexpr (!Archive::is_loading) {
        class_flags = info.class_flags;
    }
    status = serialize_u32_field(archive, class_flags, "UClass ClassFlags is truncated", hooks);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        info.class_flags = class_flags;
    }

    std::int32_t class_within = 0;
    if constexpr (!Archive::is_loading) {
        class_within = info.class_within;
    }
    status = serialize_package_ref(archive, class_within, "UClass ClassWithin", hooks);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        info.class_within = class_within;
    }

    NameRef config_name{};
    if constexpr (!Archive::is_loading) {
        config_name = info.class_config_name;
    }
    status = serialize_name_field(archive, config_name, "UClass ClassConfigName", hooks);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        info.class_config_name = config_name;
    }

    if (class_uses_interfaces(archive)) {
        std::int32_t interface_count = 0;
        if constexpr (!Archive::is_loading) {
            status = hooks.validate_interfaces_save(info, interfaces, archive.position());
            if (!status) {
                return status;
            }
            interface_count = static_cast<std::int32_t>(interfaces.size());
        }
        status = serialize_native_count(archive, interface_count, GInterfaceEntryMinimumBytes,
                                        "UClass Interfaces count", hooks);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            interfaces.reserve(static_cast<std::size_t>(interface_count));
        }
        for (std::int32_t index = 0; index < interface_count; ++index) {
            NativeObjectInterfaceEntry entry{};
            if constexpr (!Archive::is_loading) {
                entry = interfaces[static_cast<std::size_t>(index)];
            }
            status = serialize_package_ref(archive, entry.interface_class_ref,
                                           "UClass interface class", hooks);
            if (!status) {
                return status;
            }
            status = serialize_i32_field(archive, entry.pointer_offset,
                                         "UClass interface pointer offset is truncated", hooks);
            if (!status) {
                return status;
            }
            bool implemented = false;
            if constexpr (!Archive::is_loading) {
                implemented = entry.implemented_by_k2;
            }
            status = serialize_bool_field(archive, implemented, "UClass interface bImplementedByK2",
                                          hooks);
            if (!status) {
                return status;
            }
            if constexpr (Archive::is_loading) {
                entry.implemented_by_k2 = implemented;
                interfaces.push_back(entry);
            }
        }
    } else {
        if constexpr (!Archive::is_loading) {
            status = hooks.reject_interfaces_before_gate(info, interfaces, archive.position());
            if (!status) {
                return status;
            }
        }
    }
    if constexpr (Archive::is_loading) {
        info.interface_count = static_cast<std::uint32_t>(interfaces.size());
    }

    if constexpr (!Archive::is_loading) {
        status = hooks.require_class_generated_by(info, archive.position());
        if (!status) {
            return status;
        }
    }
    std::int32_t generated_by = 0;
    if constexpr (!Archive::is_loading) {
        generated_by = info.class_generated_by;
    }
    status = serialize_package_ref(archive, generated_by, "UClass ClassGeneratedBy", hooks);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        info.class_generated_by = generated_by;
        info.has_class_generated_by = true;
    }

    if constexpr (!Archive::is_loading) {
        status = hooks.require_deprecated_force_script_order(info, archive.position());
        if (!status) {
            return status;
        }
    }
    bool deprecated_flag = false;
    if constexpr (!Archive::is_loading) {
        deprecated_flag = info.deprecated_force_script_order;
    }
    status =
        serialize_bool_field(archive, deprecated_flag, "UClass bDeprecatedForceScriptOrder", hooks);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        info.has_deprecated_force_script_order = true;
        info.deprecated_force_script_order = deprecated_flag;
    }

    status = serialize_name_field(archive, dummy_name, "UClass dummy FName", hooks);
    if (!status) {
        return status;
    }

    if (class_uses_cooked_flag(archive)) {
        if constexpr (!Archive::is_loading) {
            status = hooks.require_is_cooked(info, archive.position());
            if (!status) {
                return status;
            }
        }
        bool cooked = false;
        if constexpr (!Archive::is_loading) {
            cooked = info.is_cooked;
        }
        status = serialize_bool_field(archive, cooked, "UClass bCooked", hooks);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            info.has_is_cooked = true;
            info.is_cooked = cooked;
        }
    } else {
        if constexpr (!Archive::is_loading) {
            status = hooks.reject_is_cooked_before_gate(info, archive.position());
            if (!status) {
                return status;
            }
        }
    }

    if constexpr (!Archive::is_loading) {
        status = hooks.require_class_default_object(info, archive.position());
        if (!status) {
            return status;
        }
    }
    std::int32_t default_object = 0;
    if constexpr (!Archive::is_loading) {
        default_object = info.class_default_object;
    }
    status = serialize_package_ref(archive, default_object, "UClass ClassDefaultObject", hooks);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        info.class_default_object = default_object;
        info.has_class_default_object = true;
        info.has_cdo_body = archive.remaining() != 0U;
    }
    return {};
}

} // namespace native_wire
} // namespace libuasset
