// SPDX-License-Identifier: MPL-2.0

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/versioning.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "property/properties.h"
#include "world/world_partition_runtime_mapping.h"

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

Package make_package(bool swapped, std::int32_t ue5 = 1018) {
    Package package;
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = ue5;
    const char* const names[] = {"None",
                                 "/Script/CoreUObject",
                                 "Class",
                                 "/Script/Engine",
                                 "N4",
                                 "N5",
                                 "N6",
                                 "N7",
                                 "N8",
                                 "N9",
                                 "Package",
                                 "Path",
                                 "BaseClass",
                                 "NativeClass",
                                 "ContainerID",
                                 "ContainerTransform",
                                 "EditorOnlyParentTransform",
                                 "ContainerPackage",
                                 "WorldPackage",
                                 "ActorInstanceGuid",
                                 "LoadedPath",
                                 "bIsEditorOnly",
                                 "PropertyOverrides",
                                 "OwnerContainerID",
                                 "AssetPath",
                                 "PackageName",
                                 "ContainerPath",
                                 "NameProperty",
                                 "StructProperty",
                                 "BoolProperty",
                                 "ArrayProperty",
                                 "StrProperty",
                                 "TopLevelAssetPath",
                                 "AssetName",
                                 "Guid",
                                 "Transform",
                                 "Quat",
                                 "Vector",
                                 "Rotation",
                                 "Translation",
                                 "Scale3D",
                                 "WorldPartitionRuntimeCellPropertyOverride"};
    for (const char* name : names) {
        NameEntry entry;
        entry.name = FString::from_ascii(name);
        package.names.push_back(std::move(entry));
    }
    return package;
}

RuntimeCellTaggedMapping sample_mapping() {
    RuntimeCellTaggedMapping mapping;
    mapping.package_name = {4, 0};
    mapping.path = {5, 0};
    mapping.base_class_package_name = {6, 0};
    mapping.base_class_name = {7, 0};
    mapping.native_class_package_name = {8, 0};
    mapping.native_class_name = {9, 0};
    mapping.container_id_words = {0xA1U, 0xB2U, 0xC3U, 0xD4U};
    for (std::size_t i = 0U; i < 4U; ++i) {
        mapping.container_rotation[i] = static_cast<double>(i) + 1.0;
        mapping.editor_parent_rotation[i] = static_cast<double>(i) + 11.0;
    }
    for (std::size_t i = 0U; i < 3U; ++i) {
        mapping.container_translation[i] = static_cast<double>(i) + 5.0;
        mapping.container_scale[i] = static_cast<double>(i) + 8.0;
        mapping.editor_parent_translation[i] = static_cast<double>(i) + 21.0;
        mapping.editor_parent_scale[i] = static_cast<double>(i) + 24.0;
    }
    mapping.container_package = {10, 0};
    mapping.world_package = {11, 0};
    mapping.actor_instance_guid_words = {1U, 2U, 3U, 4U};
    mapping.loaded_path = {12, 0};
    mapping.is_editor_only = true;
    RuntimeCellTaggedOverride override_entry;
    override_entry.owner_container_id_words = {0x21U, 0x22U, 0x23U, 0x24U};
    override_entry.asset_path = FString::from_ascii("AssetPath");
    override_entry.package_name = {4, 0};
    override_entry.container_path = {std::array<std::uint32_t, 4>{0x31U, 0x32U, 0x33U, 0x34U}};
    mapping.property_overrides.push_back(override_entry);
    return mapping;
}

void test_mapping_tagged_round_trip_and_tags() {
    for (const bool swapped : {false, true}) {
        Package package = make_package(swapped);
        const RuntimeCellTaggedMapping mapping = sample_mapping();
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_wp_runtime_cell_mapping_tagged(package, mapping, "wp-runtime-mapping");
        CHECK(encoded.has_value());
        if (!encoded) {
            continue;
        }
        const VersionView versions(package.summary.versions, package.summary.custom_versions);
        Diagnostics diagnostics;
        const ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
            *encoded, false, versions, package.names, package.limits, diagnostics, swapped, true);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->consumed_size == encoded->size());
            CHECK(parsed->properties.size() == 14U);
            if (parsed->properties.size() == 14U) {
                static const char* const fields[] = {"Package",
                                                     "Path",
                                                     "BaseClass",
                                                     "NativeClass",
                                                     "ContainerID",
                                                     "ContainerTransform",
                                                     "EditorOnlyParentTransform",
                                                     "ContainerPackage",
                                                     "WorldPackage",
                                                     "ActorInstanceGuid",
                                                     "LoadedPath",
                                                     "bIsEditorOnly",
                                                     "PropertyOverrides"};
                for (std::size_t i = 0U; i < 13U; ++i) {
                    CHECK(parsed->properties[i].name_text == fields[i]);
                }
                CHECK(parsed->properties[11].root_type_name == "BoolProperty");
                CHECK(!parsed->properties[11].has_value_bytes && parsed->properties[11].bool_true);
                CHECK(parsed->properties[12].name_text == "PropertyOverrides");
                CHECK(parsed->properties[13].terminator);
            }
        }
        const ValueResult<RuntimeCellMappingTaggedDecodeResult> decoded =
            decode_wp_runtime_cell_mapping_tagged(package, *encoded, "wp-runtime-mapping", true);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->consumed == encoded->size() && decoded->opaque_tail_size == 0U);
            CHECK(decoded->mapping.package_name.index == 4 &&
                  decoded->mapping.loaded_path.index == 12);
            CHECK(decoded->mapping.container_id_words == mapping.container_id_words);
            CHECK(decoded->mapping.container_rotation[3] == 4.0 &&
                  decoded->mapping.container_translation[2] == 7.0 &&
                  decoded->mapping.container_scale[2] == 10.0);
            CHECK(decoded->mapping.editor_parent_rotation[3] == 14.0 &&
                  decoded->mapping.editor_parent_translation[2] == 23.0 &&
                  decoded->mapping.editor_parent_scale[2] == 26.0);
            CHECK(decoded->mapping.actor_instance_guid_words == mapping.actor_instance_guid_words);
            CHECK(decoded->mapping.is_editor_only);
            CHECK(decoded->property_override_count == 1U &&
                  decoded->mapping.property_overrides.size() == 1U);
            if (decoded->mapping.property_overrides.size() == 1U) {
                const RuntimeCellTaggedOverride& entry = decoded->mapping.property_overrides[0];
                CHECK(entry.owner_container_id_words ==
                      mapping.property_overrides[0].owner_container_id_words);
                CHECK(entry.asset_path_text == "AssetPath");
                CHECK(entry.package_name.index == 4);
                CHECK(entry.container_path.size() == 1U &&
                      entry.container_path[0] == mapping.property_overrides[0].container_path[0]);
            }
            // Mutation round-trip: change nested override data and preserve the rest.
            RuntimeCellTaggedMapping changed = decoded->mapping;
            changed.property_overrides[0].asset_path = FString::from_ascii("OtherPath");
            changed.property_overrides[0].container_path.clear();
            changed.is_editor_only = false;
            const ValueResult<std::vector<std::uint8_t>> reencoded =
                encode_wp_runtime_cell_mapping_tagged(package, changed, "wp-runtime-mapping");
            CHECK(reencoded.has_value());
            if (reencoded) {
                const ValueResult<RuntimeCellMappingTaggedDecodeResult> reparsed =
                    decode_wp_runtime_cell_mapping_tagged(package, *reencoded, "wp-runtime-mapping",
                                                          true);
                CHECK(reparsed.has_value());
                if (reparsed) {
                    CHECK(reparsed->mapping.property_overrides[0].asset_path_text == "OtherPath" &&
                          reparsed->mapping.property_overrides[0].container_path.empty() &&
                          !reparsed->mapping.is_editor_only &&
                          reparsed->mapping.container_id_words == mapping.container_id_words);
                }
            }
        }
        // Opaque trailing bytes after None are preserved by decoders.
        std::vector<std::uint8_t> with_tail = *encoded;
        with_tail.insert(with_tail.end(), {0xDEU, 0xADU});
        const ValueResult<RuntimeCellMappingTaggedDecodeResult> tailed =
            decode_wp_runtime_cell_mapping_tagged(package, with_tail, "wp-runtime-mapping", false);
        CHECK(tailed.has_value() && tailed->consumed == encoded->size() &&
              tailed->opaque_tail_offset == encoded->size() && tailed->opaque_tail_size == 2U &&
              tailed->property_override_count == 1U);
        // Truncated and legacy fail closed.
        const ValueResult<RuntimeCellMappingTaggedDecodeResult> truncated =
            decode_wp_runtime_cell_mapping_tagged(
                package, std::span<const std::uint8_t>(encoded->data(), encoded->size() - 5U),
                "wp-runtime-mapping", true);
        CHECK(!truncated.has_value());
        Package legacy = make_package(swapped, 1011);
        const ValueResult<std::vector<std::uint8_t>> legacy_encoded =
            encode_wp_runtime_cell_mapping_tagged(legacy, mapping, "wp-runtime-mapping");
        CHECK(!legacy_encoded.has_value() &&
              legacy_encoded.error().category == ErrorCategory::unsupported_operation);
        Package cooked = make_package(swapped);
        cooked.summary.package_flags |= package_flags::kCooked;
        const ValueResult<RuntimeCellMappingTaggedDecodeResult> cooked_decoded =
            decode_wp_runtime_cell_mapping_tagged(cooked, *encoded, "wp-runtime-mapping", true);
        CHECK(!cooked_decoded.has_value() &&
              cooked_decoded.error().category == ErrorCategory::unsupported_operation);
    }
}

void test_packages_array_round_trip_and_errors() {
    for (const bool swapped : {false, true}) {
        Package package = make_package(swapped);
        RuntimeCellTaggedMapping second = sample_mapping();
        second.package_name = {5, 0};
        second.property_overrides.clear();
        const std::array<RuntimeCellTaggedMapping, 2> packages{sample_mapping(), second};
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_wp_runtime_cell_packages_tagged(package, packages, "wp-runtime-mapping");
        CHECK(encoded.has_value());
        if (!encoded) {
            continue;
        }
        const ValueResult<std::vector<RuntimeCellTaggedMapping>> decoded =
            decode_wp_runtime_cell_packages_tagged(package, *encoded, "wp-runtime-mapping");
        CHECK(decoded.has_value() && decoded->size() == 2U);
        if (decoded && decoded->size() == 2U) {
            CHECK((*decoded)[0].package_name.index == 4 &&
                  (*decoded)[0].property_overrides.size() == 1U &&
                  (*decoded)[1].package_name.index == 5 &&
                  (*decoded)[1].property_overrides.empty());
        }
        const ValueResult<std::vector<RuntimeCellTaggedMapping>> truncated =
            decode_wp_runtime_cell_packages_tagged(
                package, std::span<const std::uint8_t>(encoded->data(), encoded->size() - 3U),
                "wp-runtime-mapping");
        CHECK(!truncated.has_value());
    }
}

} // namespace

int main() {
    test_mapping_tagged_round_trip_and_tags();
    test_packages_array_round_trip_and_errors();
    return GFailures == 0 ? 0 : 1;
}
