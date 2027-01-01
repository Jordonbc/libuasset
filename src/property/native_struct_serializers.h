// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_types.h"

namespace libuasset {

/** Recognized 13.3/13.4 native serializer payload contracts with fully
 * specified wire grammar. Trait-only, post-serialize-only, schema-dependent
 * and compression/externally-unspecified structs are intentionally excluded. */
enum class NativeStructKind : std::uint32_t {
    none = 0,
    instanced_struct = 1,
    instanced_struct_container = 2,
    per_platform_int = 3,
    per_platform_float = 4,
    per_platform_bool = 5,
    per_quality_level_int = 6,
    per_quality_level_float = 7,
    compressed_rich_curve = 8,
    nav_agent_selector = 9,
    dataflow_image = 10,
    expression_input = 11,
    color_material_input = 12,
    scalar_material_input = 13,
    shading_model_material_input = 14,
    substrate_material_input = 15,
    vector_material_input = 16,
    vector2_material_input = 17,
    material_attributes_input = 18,
    font_data = 19,
    movie_scene_segment_identifier = 20,
    movie_scene_sequence_id = 21,
    movie_scene_numeric_variant = 22,
    // 13.4 plugin native serializer contracts with specified wire grammars.
    pcg_data_ptr_wrapper = 23,
    pcg_source_data_container = 24,
    actor_snapshot_hash = 25,
    toolset_json_schema_property = 26,
    scribble_node = 27,
    uaf_node_id = 28,
    uaf_latent_property_metadata = 29,
    uaf_latent_property_handle = 30,
    uaf_anim_next_trait_handle = 31,
    niagara_variable_common_reference = 32,
    dmx_optional_bool = 33,
    dmx_optional_int32 = 34,
    dmx_optional_float = 35,
    dmx_optional_guid = 36,
    dmx_optional_vector2d = 37,
    dmx_optional_string = 38,
    dmx_mvr_fixture_gobo = 39,
    dmx_optional_mvr_fixture_gobo = 40,
    data_cache_duplicated_object_data = 41,
    overridden_property_node = 42,
    instanced_property_bag = 43,
    state_tree_tasks_completion_status = 44,
    field_path = 45,
    per_platform_frame_rate = 46,
    soft_object_path = 47,
    soft_class_path = 48
};

/** Static CppStructOps serializer selection category (13.3 §1.1). */
enum class NativeStructSelection : std::uint8_t {
    none = 0,
    structured_serializer,
    archive_serializer,
    archive_fallthrough,
    tagged_only
};

/** Selection facts for one struct identity. */
struct NativeStructSelectionInfo {
    NativeStructKind kind = NativeStructKind::none;
    NativeStructSelection selection = NativeStructSelection::none;
    bool has_post_serialize = false;
    bool supported = false;
};

/** One map entry or container item. Pointers borrow from the caller's input
 * bytes on decode and from the caller's value on encode. */
struct NativeStructEntry {
    NameRef name_key{};
    std::int32_t int_key = 0;
    std::uint64_t value_bits = 0;
    std::int32_t serial_size = 0;
    std::span<const std::uint8_t> payload;
};

/** Lossless representation of one 13.3 native struct value. Spans borrow
 * from the wire bytes on decode; no string conversion or numeric widening is
 * applied. int_values holds fixed integer fields in documented order.
 * byte_values holds enum/flag bytes. */
struct NativeStructValue {
    NativeStructKind kind = NativeStructKind::none;
    std::uint32_t flags = 0;
    std::int32_t object_ref = 0;
    std::int32_t serial_size = 0;
    bool cooked = false;
    bool legacy_header = false;
    std::uint8_t legacy_version = 0;
    NameRef name_value{};
    std::uint64_t default_bits = 0;
    std::array<std::uint32_t, 4> float_bits{};
    std::array<std::int32_t, 8> int_values{};
    std::array<std::uint8_t, 8> byte_values{};
    std::span<const std::uint8_t> payload;
    std::span<const std::uint8_t> text_wire;
    std::vector<NativeStructEntry> entries;
    std::size_t consumed = 0;
};

/** Archive flags controlling optional size words and legacy branches. */
struct NativeStructArchiveFlags {
    /** Counting or reference-collector archive omits size words. */
    bool counting_or_ref_collector = false;
    /** Non-seekable writer omits the reserved SerialSize words. */
    bool non_seekable = false;
    /** Request the pre-FortniteMain linear-color legacy FColorMaterialInput. */
    bool legacy_color_material_input = false;
    /** FInstancedStruct is a pre-custom-version legacy header (magic or version-only). */
    bool instanced_struct_legacy = false;
};

/** Program object versions and byte order for one native struct wire codec. */
struct NativeStructFormat {
    NativeStructKind kind = NativeStructKind::none;
    std::int32_t ue4 = 0;
    std::int32_t ue5 = 0;
    bool swapped = false;
    NativeStructArchiveFlags archive;
    std::int32_t data_cache_latest_version = 0;
    std::int32_t overridden_node_id_size = 0;
    std::int32_t property_bag_desc_size = 0;
    /** -1: current no leading version byte; 0/1: legacy leading EVersion byte. */
    std::int32_t property_bag_version = -1;
    bool property_bag_inspector = false;
    bool state_tree_tasks_inline = false;
    bool field_path_owner = false;
    bool field_path_historical_ownerless = false;
    /** EditorObjectVersion >= AddedFontFaceAssets (9); false falls through. */
    bool font_data_native = true;
    /** Soft path value is a 4-byte package table index. */
    bool soft_object_path_indexed = false;
    /** Modern soft path uses the pre-Utf8SubPaths subpath form (FortniteMain < 192). */
    bool soft_object_path_legacy_subpath = false;
    /** Modern soft path is FortniteMain 192 (trailing NULs trimmed). */
    bool soft_object_path_unmaintained_trailing_nuls = false;
    /** CoreObjectVersion >= MaterialInputNativeSerialize (1). */
    bool core_material_input_native = true;
    /** FrameworkObjectVersion >= PinsStoreFName (31); false uses legacy FString. */
    bool framework_pins_store_fname = true;
};

/** Resolves an exact short reflected struct name to its selection category. */
NativeStructSelectionInfo native_struct_selection(std::string_view name) noexcept;

/** Returns the implemented wire codec kind for an exact short name, if any. */
std::optional<NativeStructKind> native_struct_kind(std::string_view name) noexcept;

/** Decodes one exact bounded native struct value region. */
ValueResult<NativeStructValue> decode_native_struct(const NativeStructFormat& format,
                                                    std::span<const std::uint8_t> wire,
                                                    const ParseLimits& limits);

/** Encodes one native struct value into exact-sized wire bytes. */
ValueResult<std::vector<std::uint8_t>> encode_native_struct(const NativeStructFormat& format,
                                                            const NativeStructValue& value,
                                                            const ParseLimits& limits);

/** Reports the exact byte count for value without writing bytes. */
ValueResult<std::size_t> native_struct_wire_size(const NativeStructFormat& format,
                                                 const NativeStructValue& value,
                                                 const ParseLimits& limits);

} // namespace libuasset
