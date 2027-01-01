// SPDX-License-Identifier: MPL-2.0

#include "assets/audio_umg_input_conformance.h"

#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "format/binary_io.h"
#include "format/serialization_archive.h"

namespace libuasset {
namespace {

using libuasset::ErrorCategory;
using libuasset::LoadArchive;
using libuasset::ParseLimits;
using libuasset::SaveArchive;
using libuasset::SerializationContext;
using libuasset::Status;
using libuasset::ValueResult;

constexpr const char* GSection = "audio-umg-conformance";
constexpr std::size_t GMaxEngineEntries = 1U << 20;
constexpr std::size_t GSimpleMemberReferenceBytes = 28U;

SerializationContext conformance_context(const ParseLimits& limits = ParseLimits{}) {
    return SerializationContext(PackageFileVersion{}, limits);
}

std::unexpected<Error> fail(ErrorCategory category, std::string message,
                            const char* section = GSection) {
    return std::unexpected(make_error(category, std::move(message), section));
}

std::size_t max_entries(const ParseLimits& limits) {
    return effective_max_entries(limits, GMaxEngineEntries);
}

} // namespace

ValueResult<ActorComponentUcsProperties>
decode_actor_component_ucs_properties(bool swapped, std::span<const std::uint8_t> bytes,
                                      bool sparse_storage_gate, const ParseLimits& limits,
                                      const char* section) {
    ActorComponentUcsProperties result;
    if (!sparse_storage_gate) {
        return result;
    }
    result.has_storage = true;
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    std::int32_t count = 0;
    const Status count_status =
        archive.bounded_count(count, GSimpleMemberReferenceBytes, max_entries(limits), section);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    result.properties.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        SimpleMemberReference reference;
        Status status = archive.i32(reference.member_parent_ref);
        if (status)
            status = archive.name_ref(reference.member_name);
        if (status)
            status = archive.guid(reference.member_guid);
        if (!status) {
            return std::unexpected(status.error());
        }
        result.properties.push_back(reference);
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_actor_component_ucs_properties(bool swapped, const ActorComponentUcsProperties& properties,
                                      bool sparse_storage_gate, const ParseLimits& limits,
                                      const char* section) {
    if (!sparse_storage_gate) {
        if (!properties.properties.empty()) {
            return fail(ErrorCategory::invalid_argument,
                        "UCSModifiedProperties requires sparse storage gate", section);
        }
        return std::vector<std::uint8_t>{};
    }
    if (properties.properties.size() > max_entries(limits)) {
        return fail(ErrorCategory::invalid_argument, "UCSModifiedProperties count exceeds limits",
                    section);
    }
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, conformance_context(limits));
    const std::int32_t count = static_cast<std::int32_t>(properties.properties.size());
    Status status = archive.bounded_count(count, max_entries(limits), section);
    for (const SimpleMemberReference& reference : properties.properties) {
        if (status)
            status = archive.i32(reference.member_parent_ref);
        if (status)
            status = archive.name_ref(reference.member_name);
        if (status)
            status = archive.guid(reference.member_guid);
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<ActorPieDuplicateComponents>
decode_actor_pie_duplicate_components(bool swapped, std::span<const std::uint8_t> bytes,
                                      bool duplicate_for_pie, const ParseLimits& limits,
                                      const char* section) {
    ActorPieDuplicateComponents result;
    if (!duplicate_for_pie) {
        return result;
    }
    result.active = true;
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    std::int32_t count = 0;
    const Status count_status = archive.bounded_count(count, 4U, max_entries(limits), section);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    result.component_refs.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        std::int32_t ref = 0;
        const Status status = archive.i32(ref);
        if (!status) {
            return std::unexpected(status.error());
        }
        result.component_refs.push_back(ref);
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_actor_pie_duplicate_components(bool swapped, const ActorPieDuplicateComponents& components,
                                      bool duplicate_for_pie, const ParseLimits& limits,
                                      const char* section) {
    if (!duplicate_for_pie) {
        if (!components.component_refs.empty()) {
            return fail(ErrorCategory::invalid_argument,
                        "Actor PIE duplicate components require PPF_DuplicateForPIE", section);
        }
        return std::vector<std::uint8_t>{};
    }
    if (components.component_refs.size() > max_entries(limits)) {
        return fail(ErrorCategory::invalid_argument,
                    "Actor PIE duplicate component count exceeds limits", section);
    }
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, conformance_context(limits));
    const std::int32_t count = static_cast<std::int32_t>(components.component_refs.size());
    Status status = archive.bounded_count(count, max_entries(limits), section);
    for (std::int32_t ref : components.component_refs) {
        if (status)
            status = archive.i32(ref);
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<InstancedSkinnedMeshPrefix>
decode_instanced_skinned_mesh_prefix(bool swapped, std::span<const std::uint8_t> bytes,
                                     const char* section) {
    BinaryReader reader(bytes, swapped);
    InstancedSkinnedMeshPrefix result;
    Status status = reader.read_bool32(result.cooked);
    if (status)
        status = reader.read_bool32(result.has_skip_serialization_properties_data);
    if (!status) {
        return fail(ErrorCategory::malformed_structure,
                    "UInstancedSkinnedMeshComponent bool prefix is truncated", section);
    }
    result.opaque_tail_offset = reader.position();
    result.opaque_tail_size = bytes.size() - result.opaque_tail_offset;
    result.consumed = reader.position();
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_instanced_skinned_mesh_prefix(bool swapped, const InstancedSkinnedMeshPrefix& prefix,
                                     std::span<const std::uint8_t> opaque_tail,
                                     const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    writer.write_bool32(prefix.cooked);
    writer.write_bool32(prefix.has_skip_serialization_properties_data);
    writer.write_bytes(opaque_tail);
    return writer.take_bytes();
}

ValueResult<CurveTablePrefix> decode_curve_table_prefix(bool swapped,
                                                        std::span<const std::uint8_t> bytes,
                                                        bool shrink_curve_table_size_gate,
                                                        const ParseLimits& limits,
                                                        const char* section) {
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    CurveTablePrefix result;
    Status status = archive.i32(result.num_rows);
    if (!status) {
        return fail(ErrorCategory::malformed_structure, "UCurveTable NumRows is truncated",
                    section);
    }
    if (result.num_rows < 0 || static_cast<std::size_t>(result.num_rows) > max_entries(limits)) {
        return fail(ErrorCategory::malformed_structure, "UCurveTable NumRows is invalid", section);
    }
    if (shrink_curve_table_size_gate) {
        std::uint8_t mode = 0U;
        status = archive.u8(mode);
        if (!status) {
            return fail(ErrorCategory::malformed_structure,
                        "UCurveTable CurveTableMode byte is truncated", section);
        }
        if (mode > static_cast<std::uint8_t>(CurveTableMode::rich_curves)) {
            return fail(ErrorCategory::malformed_structure,
                        "UCurveTable CurveTableMode value is invalid", section);
        }
        result.mode = static_cast<CurveTableMode>(mode);
        result.mode_byte_present = true;
    } else {
        result.legacy_mode_inferred = true;
        result.mode = result.num_rows > 0 ? CurveTableMode::rich_curves : CurveTableMode::empty;
    }
    result.rows_offset = reader.position();
    result.rows_size = bytes.size() - result.rows_offset;
    result.consumed = reader.position();
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_curve_table_prefix(bool swapped,
                                                                 const CurveTablePrefix& prefix,
                                                                 bool shrink_curve_table_size_gate,
                                                                 const char* section) {
    if (prefix.num_rows < 0) {
        return fail(ErrorCategory::invalid_argument, "UCurveTable NumRows is negative", section);
    }
    if (static_cast<std::uint8_t>(prefix.mode) >
        static_cast<std::uint8_t>(CurveTableMode::rich_curves)) {
        return fail(ErrorCategory::invalid_argument, "UCurveTable CurveTableMode is invalid",
                    section);
    }
    if (!shrink_curve_table_size_gate) {
        const CurveTableMode inferred =
            prefix.num_rows > 0 ? CurveTableMode::rich_curves : CurveTableMode::empty;
        if (prefix.mode != inferred) {
            return fail(ErrorCategory::invalid_argument,
                        "Pre-ShrinkCurveTableSize mode requires inferred rich/empty value",
                        section);
        }
    }
    BinaryWriter writer(swapped);
    writer.write_i32(prefix.num_rows);
    if (shrink_curve_table_size_gate) {
        writer.write_u8(static_cast<std::uint8_t>(prefix.mode));
    }
    return writer.take_bytes();
}

ValueResult<RecastNavMeshDataChunkFrame>
decode_recast_nav_mesh_data_chunk_frame(bool swapped, std::span<const std::uint8_t> bytes,
                                        const ParseLimits& limits, const char* section) {
    (void)limits;
    BinaryReader reader(bytes, swapped);
    RecastNavMeshDataChunkFrame result;
    Status status = reader.read_i32(result.nav_mesh_version);
    if (status)
        status = reader.read_i64(result.size_bytes);
    if (!status) {
        return fail(ErrorCategory::malformed_structure,
                    "URecastNavMeshDataChunk frame header is truncated", section);
    }
    if (result.size_bytes < 0 ||
        static_cast<std::uint64_t>(result.size_bytes) > reader.remaining()) {
        return fail(ErrorCategory::malformed_structure,
                    "URecastNavMeshDataChunk size exceeds input", section);
    }
    result.payload_offset = reader.position();
    result.payload_size = static_cast<std::uint64_t>(result.size_bytes);
    result.consumed = static_cast<std::size_t>(reader.position() + result.payload_size);
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_recast_nav_mesh_data_chunk_frame(bool swapped, std::int32_t nav_mesh_version,
                                        std::span<const std::uint8_t> payload, const ParseLimits&,
                                        const char* section) {
    if (payload.size() > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
        return fail(ErrorCategory::invalid_argument,
                    "URecastNavMeshDataChunk payload size exceeds int64", section);
    }
    BinaryWriter writer(swapped);
    writer.write_i32(nav_mesh_version);
    writer.write_i64(static_cast<std::int64_t>(payload.size()));
    writer.write_bytes(payload);
    return writer.take_bytes();
}

ValueResult<RecastNavMeshFrame> decode_recast_nav_mesh_frame(bool swapped,
                                                             std::span<const std::uint8_t> bytes,
                                                             const ParseLimits& limits,
                                                             const char* section) {
    (void)limits;
    BinaryReader reader(bytes, swapped);
    RecastNavMeshFrame result;
    Status status = reader.read_u32(result.nav_mesh_version);
    if (status)
        status = reader.read_u32(result.size_bytes);
    if (!status) {
        return fail(ErrorCategory::malformed_structure,
                    "ARecastNavMesh size frame header is truncated", section);
    }
    if (result.size_bytes > reader.remaining()) {
        return fail(ErrorCategory::malformed_structure, "ARecastNavMesh payload size exceeds input",
                    section);
    }
    result.payload_offset = reader.position();
    result.payload_size = result.size_bytes;
    result.consumed = static_cast<std::size_t>(reader.position() + result.payload_size);
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_recast_nav_mesh_frame(bool swapped, std::uint32_t nav_mesh_version,
                             std::span<const std::uint8_t> payload, const ParseLimits&,
                             const char* section) {
    if (payload.size() > std::numeric_limits<std::uint32_t>::max()) {
        return fail(ErrorCategory::invalid_argument, "ARecastNavMesh payload size exceeds uint32",
                    section);
    }
    BinaryWriter writer(swapped);
    writer.write_u32(nav_mesh_version);
    writer.write_u32(static_cast<std::uint32_t>(payload.size()));
    writer.write_bytes(payload);
    return writer.take_bytes();
}

ValueResult<LandscapeHeightfieldCollisionTail>
decode_landscape_heightfield_collision_tail(bool swapped, std::span<const std::uint8_t> bytes,
                                            bool old_ue4_collision_gate, const ParseLimits& limits,
                                            const char* section) {
    (void)limits;
    if (old_ue4_collision_gate) {
        return fail(ErrorCategory::unsupported_operation,
                    "Pre-UE4-collision-cooking Landscape editor object tail is unpinned", section);
    }
    BinaryReader reader(bytes, swapped);
    LandscapeHeightfieldCollisionTail result;
    Status status = reader.read_bool32(result.cooked);
    if (!status) {
        return fail(ErrorCategory::malformed_structure,
                    "ULandscapeHeightfieldCollisionComponent bCooked is truncated", section);
    }
    if (result.cooked) {
        if (reader.remaining() == 0U) {
            return fail(ErrorCategory::malformed_structure,
                        "ULandscapeHeightfieldCollisionComponent cooked bulk record is missing",
                        section);
        }
        result.has_bulk = true;
        const std::span<const std::uint8_t> remaining =
            bytes.subspan(static_cast<std::size_t>(reader.position()));
        const ValueResult<std::size_t> consumed =
            decode_bulk_record(remaining, swapped, result.bulk);
        if (!consumed) {
            return std::unexpected(consumed.error());
        }
        status = reader.skip(*consumed);
        if (!status) {
            return std::unexpected(status.error());
        }
        const bool inline_payload = (result.bulk.flags & bulk_flags::kForceInlinePayload) != 0U &&
                                    result.bulk.size_on_disk > 0;
        if (inline_payload) {
            if (static_cast<std::uint64_t>(result.bulk.size_on_disk) > reader.remaining()) {
                return fail(ErrorCategory::malformed_structure,
                            "Landscape cooked collision inline payload is truncated", section);
            }
            result.has_inline_payload = true;
            result.inline_payload_offset = reader.position();
            result.inline_payload_size = static_cast<std::uint64_t>(result.bulk.size_on_disk);
            status = reader.skip(result.inline_payload_size);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        result.opaque_tail_offset = reader.position();
        result.opaque_tail_size = bytes.size() - result.opaque_tail_offset;
    } else {
        result.opaque_tail_offset = reader.position();
        result.opaque_tail_size = bytes.size() - result.opaque_tail_offset;
    }
    result.consumed = bytes.size();
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_landscape_heightfield_collision_tail(
    bool swapped, const LandscapeHeightfieldCollisionTail& tail,
    std::span<const std::uint8_t> inline_payload, std::span<const std::uint8_t> opaque_tail,
    bool old_ue4_collision_gate, const ParseLimits&, const char* section) {
    if (old_ue4_collision_gate) {
        return fail(ErrorCategory::unsupported_operation,
                    "Pre-UE4-collision-cooking Landscape editor object tail is unpinned", section);
    }
    BinaryWriter writer(swapped);
    writer.write_bool32(tail.cooked);
    if (tail.cooked) {
        if (!tail.has_bulk || !opaque_tail.empty()) {
            return fail(ErrorCategory::invalid_argument,
                        "Cooked Landscape collision tail requires bulk and no editor tail",
                        section);
        }
        const bool is_inline_payload =
            (tail.bulk.flags & bulk_flags::kForceInlinePayload) != 0U && tail.bulk.size_on_disk > 0;
        if (is_inline_payload) {
            if (static_cast<std::uint64_t>(inline_payload.size()) !=
                static_cast<std::uint64_t>(tail.bulk.size_on_disk)) {
                return fail(ErrorCategory::invalid_argument,
                            "Landscape cooked inline payload size disagrees with bulk record",
                            section);
            }
        } else if (!inline_payload.empty()) {
            return fail(ErrorCategory::invalid_argument,
                        "Non-inline Landscape bulk forbids inline payload", section);
        }
        const ValueResult<std::vector<std::uint8_t>> record =
            encode_bulk_record(tail.bulk, swapped);
        if (!record) {
            return std::unexpected(record.error());
        }
        writer.write_bytes(*record);
        if (is_inline_payload) {
            writer.write_bytes(inline_payload);
        }
    } else {
        if (tail.has_bulk || !inline_payload.empty()) {
            return fail(ErrorCategory::invalid_argument,
                        "Uncooked Landscape editor tail forbids cooked bulk", section);
        }
        writer.write_bytes(opaque_tail);
    }
    return writer.take_bytes();
}

ValueResult<FontFaceCookedPrefix>
decode_font_face_cooked_prefix(bool swapped, std::span<const std::uint8_t> bytes,
                               bool added_cooked_bool_gate, const ParseLimits& limits,
                               const char* section) {
    if (!added_cooked_bool_gate) {
        return fail(ErrorCategory::unsupported_operation,
                    "Pre-AddedCookedBoolFontFaceAssets UFontFace layout is unpinned", section);
    }
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    FontFaceCookedPrefix result;
    result.has_cooked_bool = true;
    Status status = archive.bool32(result.cooked);
    if (!status) {
        return fail(ErrorCategory::malformed_structure, "UFontFace bCooked is truncated", section);
    }
    if (!result.cooked) {
        /* shortcut: editor bLoadInlineData/FontFaceData layout is unpinned; upgrade when pinned. */
        return fail(ErrorCategory::unsupported_operation,
                    "UFontFace editor inline-data branch is outside pinned layout", section);
    }
    result.has_source_filename = true;
    status = archive.fstring(result.source_filename);
    if (!status) {
        return fail(ErrorCategory::malformed_structure,
                    "UFontFace cooked source filename is truncated", section);
    }
    result.opaque_tail_offset = reader.position();
    result.opaque_tail_size = bytes.size() - result.opaque_tail_offset;
    result.consumed = reader.position();
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_font_face_cooked_prefix(
    bool swapped, const FontFaceCookedPrefix& prefix, std::span<const std::uint8_t> opaque_tail,
    bool added_cooked_bool_gate, const ParseLimits& limits, const char* section) {
    if (!added_cooked_bool_gate) {
        return fail(ErrorCategory::unsupported_operation,
                    "Pre-AddedCookedBoolFontFaceAssets UFontFace layout is unpinned", section);
    }
    if (!prefix.cooked || !prefix.has_source_filename) {
        return fail(ErrorCategory::unsupported_operation,
                    "UFontFace editor inline-data branch is outside pinned layout", section);
    }
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, conformance_context(limits));
    Status status = archive.bool32(true);
    if (status)
        status = archive.fstring(prefix.source_filename);
    if (!status) {
        return std::unexpected(status.error());
    }
    std::vector<std::uint8_t> result = writer.take_bytes();
    result.insert(result.end(), opaque_tail.begin(), opaque_tail.end());
    return result;
}

ValueResult<FbxSceneImportRecord>
decode_fbx_scene_import_record(bool swapped, std::span<const std::uint8_t> bytes,
                               bool editor_data_present, bool editor_filtered,
                               const ParseLimits& limits, const char* section) {
    FbxSceneImportRecord result;
    if (!editor_data_present || editor_filtered) {
        return result;
    }
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    FString json;
    const Status status = archive.fstring(json);
    if (!status) {
        return fail(ErrorCategory::malformed_structure,
                    "UFbxSceneImportData JSON FString is truncated", section);
    }
    result.has_json_string = true;
    const std::string text = json.to_utf8();
    result.has_scene_info = !text.empty();
    ValueResult<FbxSceneImportData> data = decode_fbx_scene_import_json(text, limits, section);
    if (!data) {
        return std::unexpected(data.error());
    }
    result.data = std::move(*data);
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_fbx_scene_import_record(bool swapped, const FbxSceneImportRecord& record,
                               bool editor_data_present, bool editor_filtered,
                               const ParseLimits& limits, const char* section) {
    if (!editor_data_present || editor_filtered) {
        if (record.has_json_string) {
            return fail(ErrorCategory::invalid_argument,
                        "UFbxSceneImportData JSON string requires editor non-filtered gate",
                        section);
        }
        return std::vector<std::uint8_t>{};
    }
    std::string text;
    if (record.has_scene_info) {
        text = encode_fbx_scene_import_json(record.data);
    }
    ValueResult<FString> json = FString::from_utf8(text);
    if (!json) {
        return fail(json.error().category, json.error().message, section);
    }
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, conformance_context(limits));
    const Status status = archive.fstring(*json);
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

} // namespace libuasset
