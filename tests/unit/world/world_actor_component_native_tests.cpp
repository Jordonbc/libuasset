// SPDX-License-Identifier: MPL-2.0

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "world/world_actor_native.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using namespace libuasset;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE = 1,
    N_PACKAGE = 2,
    N_CLASS = 3,
    N_ENGINE = 4,
    N_ACTOR = 5,
    N_ACTOR_COMPONENT = 6,
    N_WORLD_SETTINGS = 7,
    N_EXPORT = 8,
    N_EXTRA = 9,
};

Package make_package(bool swapped) {
    Package package;
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = 1018;
    const char* const names[] = {
        "None",  "/Script/CoreUObject", "Package",       "Class",  "/Script/Engine",
        "Actor", "ActorComponent",      "WorldSettings", "Export", "Extra"};
    for (const char* name : names) {
        NameEntry entry;
        entry.name = FString::from_ascii(name);
        package.names.push_back(std::move(entry));
    }
    auto add_import = [&](std::uint32_t class_name, std::uint32_t object_name, std::int32_t outer) {
        ImportEntry import;
        import.class_package = {static_cast<std::int32_t>(N_CORE), 0};
        import.class_name = {static_cast<std::int32_t>(class_name), 0};
        import.object_name = {static_cast<std::int32_t>(object_name), 0};
        import.outer_index = outer;
        package.imports.push_back(import);
    };
    // Package "/Script/Engine" as object "/Script/Engine"; class objects outered to it.
    add_import(N_PACKAGE, N_ENGINE, 0);
    add_import(N_CLASS, N_ACTOR, -1);
    add_import(N_PACKAGE, N_ENGINE, 0);
    add_import(N_CLASS, N_ACTOR_COMPONENT, -3);
    add_import(N_PACKAGE, N_ENGINE, 0);
    add_import(N_CLASS, N_WORLD_SETTINGS, -5);
    return package;
}

void add_export(Package& package, std::int32_t class_index, std::vector<std::uint8_t> payload,
                std::int64_t script_start, std::int64_t script_end) {
    ExportEntry entry;
    entry.class_index = class_index;
    entry.object_name = {static_cast<std::int32_t>(N_EXPORT), 0};
    entry.outer_index = 0;
    entry.serial_offset = 0;
    entry.serial_size = static_cast<std::int64_t>(payload.size());
    entry.has_script_offsets = true;
    entry.script_serialization_start_offset = script_start;
    entry.script_serialization_end_offset = script_end;
    package.exports.push_back(entry);
    package.export_payload_overrides.emplace_back(std::move(payload));
}

void test_actor_native_round_trip() {
    for (const bool swapped : {false, true}) {
        Package package = make_package(swapped);
        package.summary.custom_versions.set(
            kUe5SpecialProjectStreamObjectVersionKey,
            custom_version::kUe5SpecialProjectSerializeActorLabelInCookedBuilds);
        package.summary.custom_versions.set(
            kFortniteMainBranchObjectVersionKey,
            custom_version::kFortniteMainLevelInstanceStaticLightingSupport);
        ActorNativeEncodeInput input;
        input.flags = GActorNativeFlagPieDuplicate | GActorNativeFlagPersistentArchive |
                      GActorNativeFlagCookedSave;
        const std::int32_t owned[2] = {-2, 0};
        input.pre_super_owned_components = owned;
        const std::vector<std::uint8_t> super = {1U, 2U, 3U, 4U, 0U, 0U, 0U, 0U};
        input.super_bytes = super;
        input.has_cooked_label = true;
        input.is_cooked = true;
        const FString label = FString::from_ascii("MyActor");
        input.actor_label = &label;
        input.has_actor_instance_guid = true;
        for (std::size_t index = 0U; index < 8U; ++index) {
            input.actor_instance_guid_words[index] = static_cast<std::uint32_t>(index + 0x10U);
        }
        const std::vector<std::uint8_t> tail = {0xABU, 0xCDU};
        input.opaque_tail = tail;
        const ValueResult<std::vector<std::uint8_t>> encoded = encode_actor_native(package, input);
        CHECK(encoded.has_value());
        if (!encoded) {
            continue;
        }
        // pre-super (4 + 8) + super (8) + bool (4) + label + guid pair (32) + tail (2)
        CHECK(encoded->size() == 12U + 8U + 4U + 12U + 32U + 2U);
        const std::int64_t script_start = 12;
        const std::int64_t script_end = 16;
        add_export(package, -2, *encoded, script_start, script_end);
        const ValueResult<ActorNativeDecoded> decoded =
            decode_actor_native(package, 0U, input.flags);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->has_pre_super_owned_components &&
                  decoded->pre_super_owned_components.size() == 2U &&
                  decoded->pre_super_owned_components[0] == -2);
            CHECK(decoded->has_cooked_label && decoded->is_cooked &&
                  decoded->actor_label == "MyActor");
            CHECK(decoded->has_actor_instance_guid &&
                  decoded->actor_instance_guid_words[0] == 0x10U &&
                  decoded->actor_instance_guid_words[7] == 0x17U);
            CHECK(decoded->opaque_tail.size() == 2U && decoded->opaque_tail[0] == 0xABU);
        }
        // Malformed: truncated label bytes.
        std::vector<std::uint8_t> truncated = *encoded;
        truncated.resize(truncated.size() - 18U);
        Package bad = package;
        bad.export_payload_overrides[0] = truncated;
        const ValueResult<ActorNativeDecoded> malformed = decode_actor_native(bad, 0U, input.flags);
        CHECK(!malformed.has_value() &&
              malformed.error().category == ErrorCategory::malformed_structure);
        // Gate failures.
        Package no_gates = make_package(swapped);
        add_export(no_gates, -2, *encoded, script_start, script_end);
        const ValueResult<ActorNativeDecoded> ungated =
            decode_actor_native(no_gates, 0U, input.flags);
        CHECK(ungated.has_value() && !ungated->has_cooked_label &&
              !ungated->has_actor_instance_guid);
        const ValueResult<ActorNativeDecoded> remote =
            decode_actor_native(package, 0U, input.flags | GActorNativeFlagMigratingRemoteObjects);
        CHECK(!remote.has_value() &&
              remote.error().category == ErrorCategory::unsupported_operation);
        const ValueResult<std::vector<std::uint8_t>> bad_gate =
            encode_actor_native(no_gates, input);
        CHECK(!bad_gate.has_value() &&
              bad_gate.error().category == ErrorCategory::unsupported_version);
    }
}

void test_component_native_round_trip() {
    for (const bool swapped : {false, true}) {
        Package package = make_package(swapped);
        package.summary.custom_versions.set(
            kFortniteReleaseBranchCustomObjectVersionKey,
            custom_version::kFortniteReleaseActorComponentUcsModifiedPropertiesSparseStorage);
        ComponentNativeEncodeInput input;
        const std::vector<std::uint8_t> super = {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
        input.super_bytes = super;
        input.has_ucs_modified_properties = true;
        SimpleMemberReference member;
        member.member_parent = -4;
        member.member_name = {0, 0};
        member.member_guid_words = {0xA1U, 0xB2U, 0xC3U, 0xD4U};
        input.ucs_modified_properties = std::span<const SimpleMemberReference>(&member, 1U);
        const std::vector<std::uint8_t> tail = {0x99U};
        input.opaque_tail = tail;
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_actor_component_native(package, input);
        CHECK(encoded.has_value());
        if (!encoded) {
            continue;
        }
        CHECK(encoded->size() == 8U + 4U + 28U + 1U);
        add_export(package, -4, *encoded, 0, 4);
        const ValueResult<ComponentNativeDecoded> decoded =
            decode_actor_component_native(package, 0U);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->has_ucs_modified_properties &&
                  decoded->ucs_modified_properties.size() == 1U &&
                  decoded->ucs_modified_properties[0].member_parent == -4 &&
                  decoded->ucs_modified_properties[0].member_guid_words[3] == 0xD4U);
            CHECK(decoded->opaque_tail.size() == 1U && decoded->opaque_tail[0] == 0x99U);
        }
        Package no_gate = make_package(swapped);
        add_export(no_gate, -4, *encoded, 0, 4);
        const ValueResult<ComponentNativeDecoded> ungated =
            decode_actor_component_native(no_gate, 0U);
        CHECK(ungated.has_value() && !ungated->has_ucs_modified_properties);
        const ValueResult<std::vector<std::uint8_t>> bad_gate =
            encode_actor_component_native(no_gate, input);
        CHECK(!bad_gate.has_value() &&
              bad_gate.error().category == ErrorCategory::unsupported_version);
        const ValueResult<ComponentNativeDecoded> remote =
            decode_actor_component_native(package, 0U, GComponentNativeFlagMigratingRemoteObjects);
        CHECK(!remote.has_value() &&
              remote.error().category == ErrorCategory::unsupported_operation);
    }
}

void test_world_settings_fixup_native() {
    for (const bool swapped : {false, true}) {
        Package package = make_package(swapped);
        package.summary.custom_versions.set(kReleaseObjectVersionKey, 5);
        package.summary.custom_versions.set(kEnterpriseObjectVersionKey, 2);
        package.summary.custom_versions.set(kWorldSettingVersionKey, 0);
        std::vector<std::uint8_t> payload(4U, 0U);
        payload.insert(payload.end(), 4U, 0U);
        add_export(package, -6, payload, 0, 4);
        const ValueResult<WorldSettingsNativeDecoded> decoded =
            decode_world_settings_native(package, 0U);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->native_size == 0U && decoded->has_release_version &&
                  decoded->release_version == 5 && decoded->fixup_convert_hlod_screen_size);
            CHECK(decoded->has_enterprise_version && !decoded->fixup_bookmark_extensibility);
            CHECK(decoded->has_world_setting_version && decoded->fixup_deprecated_hierarchical_lod);
        }
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_world_settings_native(package);
        CHECK(encoded.has_value() && encoded->empty());
        // Any native field byte after Super/lazy marker is rejected.
        payload.push_back(0x55U);
        Package bad = package;
        bad.export_payload_overrides[0] = payload;
        const ValueResult<WorldSettingsNativeDecoded> malformed =
            decode_world_settings_native(bad, 0U);
        CHECK(!malformed.has_value() &&
              malformed.error().category == ErrorCategory::malformed_structure);
    }
}

} // namespace

int main() {
    test_actor_native_round_trip();
    test_component_native_round_trip();
    test_world_settings_fixup_native();
    return GFailures == 0 ? 0 : 1;
}
