// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"

namespace libuasset {

/** One FWorldPartitionRuntimeCellPropertyOverride tagged value. */
struct RuntimeCellTaggedOverride {
    std::array<std::uint32_t, 4> owner_container_id_words{};
    FString asset_path;
    std::string asset_path_text;
    NameRef package_name{};
    std::vector<std::array<std::uint32_t, 4>> container_path;
};

/** One FWorldPartitionRuntimeCellObjectMapping tagged value. */
struct RuntimeCellTaggedMapping {
    NameRef package_name{};
    NameRef path{};
    NameRef base_class_package_name{};
    NameRef base_class_name{};
    NameRef native_class_package_name{};
    NameRef native_class_name{};
    std::array<std::uint32_t, 4> container_id_words{};
    double container_rotation[4] = {0.0, 0.0, 0.0, 0.0};
    double container_translation[3] = {0.0, 0.0, 0.0};
    double container_scale[3] = {0.0, 0.0, 0.0};
    double editor_parent_rotation[4] = {0.0, 0.0, 0.0, 0.0};
    double editor_parent_translation[3] = {0.0, 0.0, 0.0};
    double editor_parent_scale[3] = {0.0, 0.0, 0.0};
    NameRef container_package{};
    NameRef world_package{};
    std::array<std::uint32_t, 4> actor_instance_guid_words{};
    NameRef loaded_path{};
    bool is_editor_only = false;
    std::vector<RuntimeCellTaggedOverride> property_overrides;
};

/** Decoded tagged struct stream plus opaque trailing bytes. */
struct RuntimeCellMappingTaggedDecodeResult {
    RuntimeCellTaggedMapping mapping;
    std::size_t consumed = 0U;
    std::size_t opaque_tail_offset = 0U;
    std::size_t opaque_tail_size = 0U;
    std::uint32_t property_override_count = 0U;
};

/**
 * Decodes one FWorldPartitionRuntimeCellObjectMapping tagged struct stream.
 *
 * Requires modern complete property tags (UE5 >= 1012) and no root class-control
 * byte. `parse_overrides` decodes nested PropertyOverrides elements; otherwise
 * the entire tagged stream is still consumed and structured overrides are left
 * empty. Bytes after the terminating None are reported opaque.
 */
ValueResult<RuntimeCellMappingTaggedDecodeResult>
decode_wp_runtime_cell_mapping_tagged(const Package& package, std::span<const std::uint8_t> bytes,
                                      const char* section, bool parse_overrides);

/** Encodes one FWorldPartitionRuntimeCellObjectMapping tagged struct stream. */
ValueResult<std::vector<std::uint8_t>>
encode_wp_runtime_cell_mapping_tagged(const Package& package,
                                      const RuntimeCellTaggedMapping& mapping, const char* section);

/** Allocation-free view of one decoded mapping for the public C ABI. */
struct RuntimeCellMappingTaggedView {
    NameRef package_name{};
    NameRef path{};
    NameRef base_class_package_name{};
    NameRef base_class_name{};
    NameRef native_class_package_name{};
    NameRef native_class_name{};
    std::array<std::uint32_t, 4> container_id_words{};
    double container_rotation[4] = {0.0, 0.0, 0.0, 0.0};
    double container_translation[3] = {0.0, 0.0, 0.0};
    double container_scale[3] = {0.0, 0.0, 0.0};
    double editor_parent_rotation[4] = {0.0, 0.0, 0.0, 0.0};
    double editor_parent_translation[3] = {0.0, 0.0, 0.0};
    double editor_parent_scale[3] = {0.0, 0.0, 0.0};
    NameRef container_package{};
    NameRef world_package{};
    std::array<std::uint32_t, 4> actor_instance_guid_words{};
    NameRef loaded_path{};
    bool is_editor_only = false;
    std::uint32_t property_override_count = 0U;
    std::size_t consumed = 0U;
    std::size_t opaque_tail_offset = 0U;
    std::size_t opaque_tail_size = 0U;
};

/** Allocation-free mapping decode used by the public raw-boundary decoder. */
ValueResult<RuntimeCellMappingTaggedView>
decode_wp_runtime_cell_mapping_view(const Package& package, std::span<const std::uint8_t> bytes,
                                    const char* section);

/** Decodes a persisted TArray<FWorldPartitionRuntimeCellObjectMapping> value. */
ValueResult<std::vector<RuntimeCellTaggedMapping>>
decode_wp_runtime_cell_packages_tagged(const Package& package, std::span<const std::uint8_t> bytes,
                                       const char* section);

/** Encodes a persisted TArray<FWorldPartitionRuntimeCellObjectMapping> value. */
ValueResult<std::vector<std::uint8_t>>
encode_wp_runtime_cell_packages_tagged(const Package& package,
                                       std::span<const RuntimeCellTaggedMapping> packages,
                                       const char* section);

} // namespace libuasset
