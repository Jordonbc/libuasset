// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "core/error.h"
#include "package/package.h"

namespace libuasset::asset_wire {

/** Decoded gated cached-data bool and optional nested tagged struct stream. */
struct MaterialCachedStreamDecode {
    bool has_saved_cached_data = false;
    bool saved_cached_data = false;
    bool has_cached_stream = false;
    std::uint64_t cached_stream_offset = 0;
    std::uint64_t cached_stream_length = 0;
    std::size_t consumed = 0;
};

/** Decodes one gated cached-data bool and following nested tagged struct stream. */
ValueResult<MaterialCachedStreamDecode>
decode_material_cached_stream(const Package& package, std::span<const std::uint8_t> bytes,
                              bool has_saved_cached_data_gate, const char* section);

/** Decoded gated UMaterial bForceNaniteUsage bool field. */
struct MaterialFieldBoolDecode {
    bool has_field = false;
    bool value = false;
    std::uint64_t opaque_tail_offset = 0;
    std::size_t consumed = 0;
};

/** Decodes the gated UMaterial bForceNaniteUsage bool32 field. */
ValueResult<MaterialFieldBoolDecode>
decode_material_force_nanite_usage(bool byte_swapped,
                                   std::span<const std::uint8_t> bytes,
                                   bool has_nanite_force_usage_gate, const char* section);

/** Decoded gated legacy FColor material-input constant word. */
struct MaterialFieldWordDecode {
    bool has_value = false;
    std::uint32_t value = 0U;
    std::uint64_t opaque_tail_offset = 0;
    std::size_t consumed = 0;
};

/** Decodes the gated legacy expression-input FColor uint32 word. */
ValueResult<MaterialFieldWordDecode>
decode_material_expression_legacy_color(bool byte_swapped,
                                        std::span<const std::uint8_t> bytes,
                                        bool has_legacy_color_input, const char* section);

/** Decoded UMaterialInstance gated saved-cached-data bool prefix. */
struct MaterialInstancePrefixDecode {
    bool has_saved_cached_data = false;
    bool saved_cached_data = false;
    bool has_opaque_cached_data = false;
    std::uint64_t opaque_tail_offset = 0;
    std::size_t consumed = 0;
};

/** Decodes the gated UMaterialInstance bSavedCachedData bool32 prefix. */
ValueResult<MaterialInstancePrefixDecode>
decode_material_instance_prefix(bool byte_swapped, std::span<const std::uint8_t> bytes,
                                bool has_saved_cached_data_gate, const char* section);

} // namespace libuasset::asset_wire
