// SPDX-License-Identifier: MPL-2.0

#include "world/world_actor_native.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <string>

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "world/class_ancestry.h"
#include "world/world_native_decode.h"
#include "world/world_package_reference.h"
#include "world/world_prefix_layout.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "world-actor-native";
constexpr std::uint32_t GActorNativeFlagLocalBit = 0x20U;
constexpr const char* GActorClassPath = "/Script/Engine.Actor";
constexpr const char* GComponentClassPath = "/Script/Engine.ActorComponent";
constexpr const char* GWorldSettingsClassPath = "/Script/Engine.WorldSettings";
constexpr std::size_t GSimpleMemberReferenceBytes = 28U;
constexpr std::size_t GActorInstanceGuidWords = 8U;

Error native_error(ErrorCategory category, std::string message, const char* path = nullptr) {
    Error error = make_error(category, std::move(message), GSection);
    if (path != nullptr) {
        error.path = path;
    }
    return error;
}

Status require_derived_class(const Package& package, std::uint32_t export_index,
                             const char* base_path) {
    if (export_index >= package.exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ClassAncestryResult result =
        resolve_export_class_ancestry(package, nullptr, export_index, base_path, nullptr);
    if (result.error.category != ErrorCategory::none) {
        return std::unexpected(result.error);
    }
    if (result.state != ClassAncestryState::confirmed_compatible) {
        return std::unexpected(native_error(ErrorCategory::unsupported_operation,
                                            "Export class is not the expected native class",
                                            "Export.Class"));
    }
    return {};
}

Status read_ref_array(BinaryReader& reader, const Package& package, const char* label,
                      const char* path, std::vector<std::int32_t>& out) {
    out.clear();
    std::int32_t count = 0;
    if (!reader.read_i32(count)) {
        return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                            std::string(label) + " count is truncated", path));
    }
    const std::size_t max_entries =
        bounded_limit(effective_max_entries(package.limits), world_prefix_layout::GMaxLevelRefs);
    if (count < 0 || static_cast<std::uint64_t>(count) > max_entries) {
        return std::unexpected(bounded_limit_error(ErrorCategory::malformed_structure,
                                                   std::string(label) + " count is invalid",
                                                   GSection, path, max_entries));
    }
    if (static_cast<std::uint64_t>(count) * 4U > reader.remaining()) {
        return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                            std::string(label) + " array is truncated", path));
    }
    out.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        std::int32_t ref = 0;
        if (!reader.read_i32(ref)) {
            return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                                std::string(label) + " reference is truncated",
                                                path));
        }
        const Status valid = validate_world_package_reference(package, ref, label, GSection, path,
                                                              "valid-package-index");
        if (!valid) {
            return valid;
        }
        out.push_back(ref);
    }
    return {};
}

Status validate_ref_array(const Package& package, std::span<const std::int32_t> refs,
                          const char* label, const char* path) {
    const std::size_t max_entries =
        bounded_limit(effective_max_entries(package.limits), world_prefix_layout::GMaxLevelRefs);
    if (refs.size() > max_entries ||
        refs.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(bounded_limit_error(ErrorCategory::malformed_structure,
                                                   std::string(label) + " exceeds limits", GSection,
                                                   path, max_entries));
    }
    for (const std::int32_t ref : refs) {
        const Status valid = validate_world_package_reference(package, ref, label, GSection, path,
                                                              "valid-package-index");
        if (!valid) {
            return valid;
        }
    }
    return {};
}

void write_ref_array(BinaryWriter& writer, std::span<const std::int32_t> refs) {
    writer.write_i32(static_cast<std::int32_t>(refs.size()));
    for (const std::int32_t ref : refs) {
        writer.write_i32(ref);
    }
}

Status validate_fstring(const FString& value, const ParseLimits& limits, const char* path) {
    if (value.stored_character_units() > limits.max_string_characters) {
        return std::unexpected(
            native_error(ErrorCategory::malformed_property, "FString exceeds string limits", path));
    }
    return {};
}

std::uint64_t script_start(const ExportEntry& entry) {
    return entry.has_script_offsets && entry.script_serialization_start_offset > 0
               ? static_cast<std::uint64_t>(entry.script_serialization_start_offset)
               : 0U;
}

} // namespace

ValueResult<ActorNativeDecoded>
decode_actor_native(const Package& package, std::uint32_t export_index, std::uint32_t flags) {
    if ((flags & ~GActorNativeFlagKnownFlags) != 0U) {
        return std::unexpected(native_error(ErrorCategory::invalid_argument,
                                            "AActor native flag bits are invalid", "Actor.Flags"));
    }
    const Status cls = require_derived_class(package, export_index, GActorClassPath);
    if (!cls) {
        return std::unexpected(cls.error());
    }
    if ((flags & GActorNativeFlagMigratingRemoteObjects) != 0U) {
        return std::unexpected(
            native_error(ErrorCategory::unsupported_operation,
                         "AActor remote-object migration block is not normal package payload",
                         "Actor.RemoteObjectMigration"));
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(
            native_error(ErrorCategory::malformed_structure, "Export payload is unavailable"));
    }
    const ExportEntry& entry = package.exports[export_index];
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    ActorNativeDecoded decoded;
    const bool pie = (flags & GActorNativeFlagPieDuplicate) != 0U;
    const std::uint64_t pre_super = script_start(entry);
    if (pre_super > 0U) {
        if (!pie) {
            return std::unexpected(
                native_error(ErrorCategory::malformed_structure,
                             "AActor has unexpected pre-Super bytes without the PIE-duplicate gate",
                             "Actor.PreSuper"));
        }
        if (pre_super > payload.size()) {
            return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                                "AActor script start exceeds payload",
                                                "Actor.PreSuper"));
        }
        BinaryReader pre_reader(payload.first(static_cast<std::size_t>(pre_super)),
                                package.byte_swapped);
        Status status = read_ref_array(pre_reader, package, "AActor OwnedComponents",
                                       "Actor.OwnedComponents", decoded.pre_super_owned_components);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (pre_reader.remaining() != 0U) {
            return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                                "AActor pre-Super block has trailing bytes",
                                                "Actor.PreSuper"));
        }
        decoded.has_pre_super_owned_components = true;
    } else if (pie) {
        decoded.has_pre_super_owned_components = true;
    }
    std::uint64_t native_start = 0U;
    const Status located = locate_object_native_start(package, entry, payload, true, native_start);
    if (!located) {
        return std::unexpected(located.error());
    }
    if ((flags & GActorNativeFlagPersistentArchive) != 0U) {
        const std::optional<std::int32_t> special =
            package.summary.custom_versions.version(kUe5SpecialProjectStreamObjectVersionKey);
        if (special.has_value() &&
            *special >= custom_version::kUe5SpecialProjectSerializeActorLabelInCookedBuilds) {
            decoded.has_cooked_label = true;
            BinaryReader reader(payload, package.byte_swapped);
            if (!reader.seek(native_start)) {
                return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                                    "AActor native offset is invalid"));
            }
            if (!reader.read_bool32(decoded.is_cooked)) {
                return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                                    "AActor bIsCooked is truncated",
                                                    "Actor.CookedLabel"));
            }
            if (decoded.is_cooked) {
                const ValueResult<FString> label = reader.read_fstring(package.limits);
                if (!label) {
                    return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                                        "AActor ActorLabel FString is truncated",
                                                        "Actor.ActorLabel"));
                }
                decoded.actor_label = label->to_utf8();
            }
            native_start = reader.position();
        }
    }
    const bool cooked = (flags & (GActorNativeFlagCookedSave | GActorNativeFlagCookedLoad)) != 0U;
    const std::optional<std::int32_t> fortnite =
        package.summary.custom_versions.version(kFortniteMainBranchObjectVersionKey);
    if (cooked && fortnite.has_value() &&
        *fortnite >= custom_version::kFortniteMainLevelInstanceStaticLightingSupport) {
        decoded.has_actor_instance_guid = true;
        BinaryReader reader(payload, package.byte_swapped);
        if (!reader.seek(native_start)) {
            return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                                "AActor native offset is invalid"));
        }
        for (std::uint32_t guid_index = 0U; guid_index < 2U; ++guid_index) {
            Guid guid{};
            if (!reader.read_guid(guid)) {
                return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                                    "AActor FActorInstanceGuid is truncated",
                                                    "Actor.ActorInstanceGuid"));
            }
            decoded.actor_instance_guid_words[guid_index * 4U] = guid.a;
            decoded.actor_instance_guid_words[guid_index * 4U + 1U] = guid.b;
            decoded.actor_instance_guid_words[guid_index * 4U + 2U] = guid.c;
            decoded.actor_instance_guid_words[guid_index * 4U + 3U] = guid.d;
        }
        native_start = reader.position();
    }
    decoded.opaque_tail.assign(payload.begin() + static_cast<std::ptrdiff_t>(native_start),
                               payload.end());
    (void)versions;
    return decoded;
}

ValueResult<std::vector<std::uint8_t>> encode_actor_native(const Package& package,
                                                           const ActorNativeEncodeInput& input) {
    if ((input.flags & ~GActorNativeFlagKnownFlags) != 0U) {
        return std::unexpected(native_error(ErrorCategory::invalid_argument,
                                            "AActor native flag bits are invalid", "Actor.Flags"));
    }
    if ((input.flags & GActorNativeFlagMigratingRemoteObjects) != 0U) {
        return std::unexpected(
            native_error(ErrorCategory::unsupported_operation,
                         "AActor remote-object migration block is not normal package payload",
                         "Actor.RemoteObjectMigration"));
    }
    const bool pie = (input.flags & GActorNativeFlagPieDuplicate) != 0U;
    if (!pie && !input.pre_super_owned_components.empty()) {
        return std::unexpected(
            native_error(ErrorCategory::invalid_argument,
                         "AActor pre-Super owned components require the PIE-duplicate gate",
                         "Actor.OwnedComponents"));
    }
    const Status refs =
        validate_ref_array(package, input.pre_super_owned_components,
                           "AActor OwnedComponents reference", "Actor.OwnedComponents");
    if (!refs) {
        return std::unexpected(refs.error());
    }
    const bool persistent = (input.flags & GActorNativeFlagPersistentArchive) != 0U;
    const std::optional<std::int32_t> special =
        package.summary.custom_versions.version(kUe5SpecialProjectStreamObjectVersionKey);
    const bool label_gate =
        persistent && special.has_value() &&
        *special >= custom_version::kUe5SpecialProjectSerializeActorLabelInCookedBuilds;
    if ((input.has_cooked_label || input.is_cooked ||
         (input.actor_label != nullptr && !input.actor_label->is_semantically_empty())) &&
        !label_gate) {
        return std::unexpected(native_error(ErrorCategory::unsupported_version,
                                            "AActor cooked ActorLabel requires the persistent "
                                            "SerializeActorLabelInCookedBuilds gate",
                                            "Actor.CookedLabel"));
    }
    if (input.is_cooked && input.actor_label == nullptr) {
        return std::unexpected(native_error(ErrorCategory::invalid_argument,
                                            "AActor cooked ActorLabel is required",
                                            "Actor.ActorLabel"));
    }
    if (input.actor_label != nullptr) {
        const Status valid =
            validate_fstring(*input.actor_label, package.limits, "Actor.ActorLabel");
        if (!valid) {
            return std::unexpected(valid.error());
        }
    }
    const bool cooked =
        (input.flags & (GActorNativeFlagCookedSave | GActorNativeFlagCookedLoad)) != 0U;
    const std::optional<std::int32_t> fortnite =
        package.summary.custom_versions.version(kFortniteMainBranchObjectVersionKey);
    const bool guid_gate =
        cooked && fortnite.has_value() &&
        *fortnite >= custom_version::kFortniteMainLevelInstanceStaticLightingSupport;
    if (input.has_actor_instance_guid && !guid_gate) {
        return std::unexpected(native_error(ErrorCategory::unsupported_version,
                                            "AActor FActorInstanceGuid requires cooked archive and "
                                            "FM >= LevelInstanceStaticLightingSupport",
                                            "Actor.ActorInstanceGuid"));
    }
    if (guid_gate && !input.has_actor_instance_guid) {
        return std::unexpected(native_error(ErrorCategory::invalid_argument,
                                            "AActor FActorInstanceGuid is required by the gate",
                                            "Actor.ActorInstanceGuid"));
    }
    BinaryWriter writer(package.byte_swapped);
    if (pie) {
        write_ref_array(writer, input.pre_super_owned_components);
    }
    for (const std::uint8_t byte : input.super_bytes) {
        writer.write_u8(byte);
    }
    if (label_gate) {
        writer.write_bool32(input.is_cooked);
        if (input.is_cooked) {
            (void)writer.write_fstring(*input.actor_label);
        }
    }
    if (guid_gate) {
        for (std::uint32_t guid_index = 0U; guid_index < 2U; ++guid_index) {
            const std::size_t offset = guid_index * 4U;
            const Guid guid{input.actor_instance_guid_words[offset],
                            input.actor_instance_guid_words[offset + 1U],
                            input.actor_instance_guid_words[offset + 2U],
                            input.actor_instance_guid_words[offset + 3U]};
            writer.write_guid(guid);
        }
    }
    for (const std::uint8_t byte : input.opaque_tail) {
        writer.write_u8(byte);
    }
    (void)GActorInstanceGuidWords;
    return writer.take_bytes();
}

ValueResult<ComponentNativeDecoded> decode_actor_component_native(const Package& package,
                                                                  std::uint32_t export_index,
                                                                  std::uint32_t flags) {
    if ((flags & ~GComponentNativeFlagKnownFlags) != 0U) {
        return std::unexpected(native_error(ErrorCategory::invalid_argument,
                                            "UActorComponent native flag bits are invalid",
                                            "ActorComponent.Flags"));
    }
    const Status cls = require_derived_class(package, export_index, GComponentClassPath);
    if (!cls) {
        return std::unexpected(cls.error());
    }
    if ((flags & GComponentNativeFlagMigratingRemoteObjects) != 0U) {
        return std::unexpected(native_error(
            ErrorCategory::unsupported_operation,
            "UActorComponent remote-object migration block is not normal package payload",
            "ActorComponent.RemoteObjectMigration"));
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(
            native_error(ErrorCategory::malformed_structure, "Export payload is unavailable"));
    }
    const ExportEntry& entry = package.exports[export_index];
    if (script_start(entry) != 0U) {
        return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                            "UActorComponent has unexpected pre-Super bytes",
                                            "ActorComponent.PreSuper"));
    }
    std::uint64_t native_start = 0U;
    const Status located = locate_object_native_start(package, entry, payload, true, native_start);
    if (!located) {
        return std::unexpected(located.error());
    }
    ComponentNativeDecoded decoded;
    BinaryReader reader(payload, package.byte_swapped);
    if (!reader.seek(native_start)) {
        return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                            "UActorComponent native offset is invalid"));
    }
    const std::optional<std::int32_t> release =
        package.summary.custom_versions.version(kFortniteReleaseBranchCustomObjectVersionKey);
    if (release.has_value() &&
        *release >=
            custom_version::kFortniteReleaseActorComponentUcsModifiedPropertiesSparseStorage) {
        decoded.has_ucs_modified_properties = true;
        std::int32_t count = 0;
        if (!reader.read_i32(count)) {
            return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                                "UCSModifiedProperties count is truncated",
                                                "ActorComponent.UCSModifiedProperties"));
        }
        const std::size_t max_entries = bounded_limit(effective_max_entries(package.limits),
                                                      world_prefix_layout::GMaxLevelRefs);
        if (count < 0 || static_cast<std::uint64_t>(count) > max_entries) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::malformed_structure, "UCSModifiedProperties count is invalid",
                GSection, "ActorComponent.UCSModifiedProperties", max_entries));
        }
        if (static_cast<std::uint64_t>(count) * GSimpleMemberReferenceBytes > reader.remaining()) {
            return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                                "UCSModifiedProperties array is truncated",
                                                "ActorComponent.UCSModifiedProperties"));
        }
        decoded.ucs_modified_properties.reserve(static_cast<std::size_t>(count));
        for (std::int32_t index = 0; index < count; ++index) {
            SimpleMemberReference entry_ref;
            Guid guid{};
            if (!reader.read_i32(entry_ref.member_parent) ||
                !reader.read_name_ref(entry_ref.member_name) || !reader.read_guid(guid)) {
                return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                                    "FSimpleMemberReference is truncated",
                                                    "ActorComponent.UCSModifiedProperties"));
            }
            entry_ref.member_guid_words = {guid.a, guid.b, guid.c, guid.d};
            const Status parent_valid = validate_world_package_reference(
                package, entry_ref.member_parent, "FSimpleMemberReference MemberParent", GSection,
                "ActorComponent.UCSModifiedProperties", "valid-package-index");
            if (!parent_valid) {
                return std::unexpected(parent_valid.error());
            }
            const Status name_valid =
                package.names.validate_reference(entry_ref.member_name, package.limits);
            if (!name_valid) {
                return std::unexpected(name_valid.error());
            }
            decoded.ucs_modified_properties.push_back(entry_ref);
        }
    }
    decoded.opaque_tail.assign(payload.begin() + static_cast<std::ptrdiff_t>(reader.position()),
                               payload.end());
    return decoded;
}

ValueResult<std::vector<std::uint8_t>>
encode_actor_component_native(const Package& package, const ComponentNativeEncodeInput& input) {
    if ((input.flags & ~GComponentNativeFlagKnownFlags) != 0U) {
        return std::unexpected(native_error(ErrorCategory::invalid_argument,
                                            "UActorComponent native flag bits are invalid",
                                            "ActorComponent.Flags"));
    }
    if ((input.flags & GComponentNativeFlagMigratingRemoteObjects) != 0U) {
        return std::unexpected(native_error(
            ErrorCategory::unsupported_operation,
            "UActorComponent remote-object migration block is not normal package payload",
            "ActorComponent.RemoteObjectMigration"));
    }
    const std::optional<std::int32_t> release =
        package.summary.custom_versions.version(kFortniteReleaseBranchCustomObjectVersionKey);
    const bool gate =
        release.has_value() &&
        *release >=
            custom_version::kFortniteReleaseActorComponentUcsModifiedPropertiesSparseStorage;
    if (input.has_ucs_modified_properties && !gate) {
        return std::unexpected(
            native_error(ErrorCategory::unsupported_version,
                         "UCSModifiedProperties requires FortniteRelease sparse-storage gate",
                         "ActorComponent.UCSModifiedProperties"));
    }
    if (!gate && !input.ucs_modified_properties.empty()) {
        return std::unexpected(native_error(
            ErrorCategory::unsupported_version,
            "UCSModifiedProperties entries require FortniteRelease sparse-storage gate",
            "ActorComponent.UCSModifiedProperties"));
    }
    BinaryWriter writer(package.byte_swapped);
    for (const std::uint8_t byte : input.super_bytes) {
        writer.write_u8(byte);
    }
    if (gate) {
        writer.write_i32(static_cast<std::int32_t>(input.ucs_modified_properties.size()));
        for (const SimpleMemberReference& entry : input.ucs_modified_properties) {
            const Status parent_valid = validate_world_package_reference(
                package, entry.member_parent, "FSimpleMemberReference MemberParent", GSection,
                "ActorComponent.UCSModifiedProperties", "valid-package-index");
            if (!parent_valid) {
                return std::unexpected(parent_valid.error());
            }
            const Status name_valid =
                package.names.validate_reference(entry.member_name, package.limits);
            if (!name_valid) {
                return std::unexpected(name_valid.error());
            }
            writer.write_i32(entry.member_parent);
            writer.write_name_ref(entry.member_name);
            writer.write_guid(Guid{entry.member_guid_words[0], entry.member_guid_words[1],
                                   entry.member_guid_words[2], entry.member_guid_words[3]});
        }
    }
    for (const std::uint8_t byte : input.opaque_tail) {
        writer.write_u8(byte);
    }
    return writer.take_bytes();
}

ValueResult<WorldSettingsNativeDecoded> decode_world_settings_native(const Package& package,
                                                                     std::uint32_t export_index) {
    const Status cls = require_derived_class(package, export_index, GWorldSettingsClassPath);
    if (!cls) {
        return std::unexpected(cls.error());
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(
            native_error(ErrorCategory::malformed_structure, "Export payload is unavailable"));
    }
    const ExportEntry& entry = package.exports[export_index];
    if (script_start(entry) != 0U) {
        return std::unexpected(native_error(ErrorCategory::malformed_structure,
                                            "AWorldSettings has unexpected pre-Super bytes",
                                            "WorldSettings.PreSuper"));
    }
    std::uint64_t native_start = 0U;
    const Status located = locate_object_native_start(package, entry, payload, true, native_start);
    if (!located) {
        return std::unexpected(located.error());
    }
    if (native_start != payload.size()) {
        return std::unexpected(
            native_error(ErrorCategory::malformed_structure,
                         "AWorldSettings has unexpected native field bytes after UObject Super",
                         "WorldSettings.NativeFields"));
    }
    WorldSettingsNativeDecoded decoded;
    const std::optional<std::int32_t> release =
        package.summary.custom_versions.version(kReleaseObjectVersionKey);
    if (release.has_value()) {
        decoded.has_release_version = true;
        decoded.release_version = *release;
        decoded.fixup_convert_hlod_screen_size =
            *release < custom_version::kReleaseConvertHlodScreenSize;
    }
    const std::optional<std::int32_t> enterprise =
        package.summary.custom_versions.version(kEnterpriseObjectVersionKey);
    if (enterprise.has_value()) {
        decoded.has_enterprise_version = true;
        decoded.enterprise_version = *enterprise;
        decoded.fixup_bookmark_extensibility =
            *enterprise < custom_version::kEnterpriseBookmarkExtensibilityUpgrade;
    }
    const std::optional<std::int32_t> world_setting =
        package.summary.custom_versions.version(kWorldSettingVersionKey);
    if (world_setting.has_value()) {
        decoded.has_world_setting_version = true;
        decoded.world_setting_version = *world_setting;
        decoded.fixup_deprecated_hierarchical_lod =
            *world_setting < custom_version::kWorldSettingDeprecatedEnableHierarchicalLodSystem;
    }
    return decoded;
}

ValueResult<std::vector<std::uint8_t>> encode_world_settings_native(const Package& package) {
    // AWorldSettings::Serialize is fixups-only; no native field bytes are emitted.
    (void)package;
    return std::vector<std::uint8_t>{};
}

} // namespace libuasset
