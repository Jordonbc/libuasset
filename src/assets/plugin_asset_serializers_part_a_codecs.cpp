// SPDX-License-Identifier: MPL-2.0

#include "assets/plugin_asset_serializers.h"

#include <cmath>
#include <cstring>
#include <string>
#include <type_traits>
#include <utility>

#include "format/binary_io.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"

namespace {

using libuasset::BinaryReader;
using libuasset::BinaryWriter;
using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::FString;
using libuasset::LoadArchive;
using libuasset::PluginAssetContext;
using libuasset::PluginDecodedPayload;
using libuasset::SaveArchive;
using libuasset::SerializationContext;
using libuasset::Status;
using libuasset::ValueResult;

constexpr const char* GSection = "plugin-assets";
constexpr std::uint64_t GNameRefBytes = 8U;
constexpr std::uint64_t GFStringMinimumBytes = 4U;
constexpr std::size_t GMaxEntries = 1U << 22;

/** Builds one malformed-structure error attributed to this codec family. */
std::unexpected<Error> malformed(const char* message, std::uint64_t offset = 0,
                                 bool has_offset = false) {
    if (has_offset) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::malformed_structure, message, GSection, offset));
    }
    return std::unexpected(
        libuasset::make_error(ErrorCategory::malformed_structure, message, GSection));
}

/** Returns one decoded integer field, or fallback when absent. */
std::int64_t integer_field(const PluginDecodedPayload& payload, std::string_view name,
                           std::int64_t fallback = 0) {
    const PluginDecodedPayload::ScalarField* field = payload.find(name);
    return field != nullptr ? field->integer : fallback;
}

/** Returns true when a gate was supplied and is below a threshold. */
bool gate_before(const PluginAssetContext& context, std::size_t index, std::int32_t threshold) {
    const std::optional<std::int32_t> value = context.gate(index);
    return value.has_value() && *value < threshold;
}

/** Retrieves one typed caller value for save, or fails on a missing/mistyped field. */
template <typename T>
std::optional<T> read_field(const PluginDecodedPayload& payload, const char* name) {
    const PluginDecodedPayload::ScalarField* field = payload.find(name);
    if (field == nullptr) {
        return std::nullopt;
    }
    if constexpr (std::is_same_v<T, FString>) {
        return FString::from_ascii(field->text);
    } else if constexpr (std::is_same_v<T, bool>) {
        return field->integer != 0;
    } else if constexpr (std::is_same_v<T, libuasset::NameRef>) {
        const std::uint64_t packed = static_cast<std::uint64_t>(field->integer);
        return libuasset::NameRef{static_cast<std::int32_t>(packed >> 32),
                                  static_cast<std::int32_t>(packed & 0xFFFFFFFFU)};
    } else if constexpr (std::is_same_v<T, float> || std::is_same_v<T, double>) {
        return static_cast<T>(field->real);
    } else {
        return static_cast<T>(field->integer);
    }
}

/** Reads or writes one scalar field in one authoritative field order. */
template <typename Archive, typename T>
Status scalar_field(Archive& archive, const char* name, T& value, PluginDecodedPayload& payload) {
    if constexpr (Archive::is_loading) {
        Status status;
        if constexpr (std::is_same_v<T, std::uint8_t>) {
            status = archive.u8(value);
        } else if constexpr (std::is_same_v<T, std::int8_t>) {
            status = archive.i8(value);
        } else if constexpr (std::is_same_v<T, std::uint16_t>) {
            status = archive.u16(value);
        } else if constexpr (std::is_same_v<T, std::int16_t>) {
            status = archive.i16(value);
        } else if constexpr (std::is_same_v<T, std::uint32_t>) {
            status = archive.u32(value);
        } else if constexpr (std::is_same_v<T, std::int32_t>) {
            status = archive.i32(value);
        } else if constexpr (std::is_same_v<T, std::uint64_t>) {
            status = archive.u64(value);
        } else if constexpr (std::is_same_v<T, float>) {
            status = archive.f32(value);
        } else if constexpr (std::is_same_v<T, double>) {
            status = archive.f64(value);
        } else if constexpr (std::is_same_v<T, bool>) {
            status = archive.bool32(value);
        } else if constexpr (std::is_same_v<T, FString>) {
            status = archive.fstring(value);
        } else if constexpr (std::is_same_v<T, libuasset::NameRef>) {
            status = archive.name_ref(value);
        } else {
            static_assert(!std::is_same_v<T, T>, "Unsupported plugin scalar field type");
        }
        if (!status) {
            return status;
        }
        if constexpr (std::is_same_v<T, libuasset::NameRef>) {
            payload.set_integer(name, static_cast<std::int64_t>(value.index) << 32 |
                                          static_cast<std::uint32_t>(value.number));
        } else if constexpr (std::is_same_v<T, float> || std::is_same_v<T, double>) {
            payload.set_real(name, value);
        } else if constexpr (std::is_same_v<T, FString>) {
            payload.set_text(name, value.to_utf8());
        } else if constexpr (std::is_same_v<T, bool>) {
            payload.set_bool(name, value);
        } else {
            payload.set_integer(name, static_cast<std::int64_t>(value));
        }
        return {};
    } else {
        const std::optional<T> supplied = read_field<T>(payload, name);
        if (!supplied) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument,
                           std::string("Plugin payload is missing field ") + name, GSection));
        }
        value = *supplied;
        if constexpr (std::is_same_v<T, std::uint8_t>) {
            return archive.u8(value);
        } else if constexpr (std::is_same_v<T, std::int8_t>) {
            return archive.i8(value);
        } else if constexpr (std::is_same_v<T, std::uint16_t>) {
            return archive.u16(value);
        } else if constexpr (std::is_same_v<T, std::int16_t>) {
            return archive.i16(value);
        } else if constexpr (std::is_same_v<T, std::uint32_t>) {
            return archive.u32(value);
        } else if constexpr (std::is_same_v<T, std::int32_t>) {
            return archive.i32(value);
        } else if constexpr (std::is_same_v<T, std::uint64_t>) {
            return archive.u64(value);
        } else if constexpr (std::is_same_v<T, float>) {
            return archive.f32(value);
        } else if constexpr (std::is_same_v<T, double>) {
            return archive.f64(value);
        } else if constexpr (std::is_same_v<T, bool>) {
            return archive.bool32(value);
        } else if constexpr (std::is_same_v<T, FString>) {
            return archive.fstring(value);
        } else if constexpr (std::is_same_v<T, libuasset::NameRef>) {
            return archive.name_ref(value);
        } else {
            static_assert(!std::is_same_v<T, T>, "Unsupported plugin scalar field type");
        }
    }
}

/**
 * Reads or writes a bounded int32 count field in one authoritative order.
 *
 * The minimum element size is only enforced where the spec gives an exact
 * element width; otherwise 0 is passed because element bodies stay opaque and
 * are preserved verbatim in the tail.
 */
template <typename Archive>
Status count_field(Archive& archive, const char* name, std::int32_t& value,
                   std::uint64_t min_element_bytes, PluginDecodedPayload& payload) {
    if constexpr (Archive::is_loading) {
        const Status status =
            archive.bounded_count(value, min_element_bytes, GMaxEntries, GSection);
        if (!status) {
            return status;
        }
        payload.set_integer(name, value);
        return {};
    } else {
        const std::int64_t supplied = integer_field(payload, name, 0);
        if (supplied < 0 || supplied > static_cast<std::int64_t>(GMaxEntries)) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Plugin count field is out of range", GSection));
        }
        value = static_cast<std::int32_t>(supplied);
        return archive.bounded_count(value, GMaxEntries, GSection);
    }
}

/** Records the start of the unconsumed opaque tail on load. */
template <typename Archive>
void tail_marker(Archive& archive, PluginDecodedPayload& payload, bool opaque_required) {
    if constexpr (Archive::is_loading) {
        payload.tail_offset = archive.position();
        payload.tail_opaque_required = opaque_required;
    }
}

/** Validates that a length-framed opaque region fits the available tail. */
template <typename Archive>
Status framed_length(Archive& archive, std::span<const std::uint8_t> tail, std::uint64_t length) {
    if constexpr (Archive::is_loading) {
        if (length > archive.remaining()) {
            return malformed("Length-framed plugin payload is truncated", archive.position(), true);
        }
        return {};
    } else {
        if (length > tail.size()) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument,
                           "Length-framed plugin payload exceeds supplied opaque tail", GSection));
        }
        return {};
    }
}

/** Reads or writes one uint64 length-prefixed opaque region (opaque tail bytes). */
template <typename Archive>
Status opaque_bytes_field(Archive& archive, const char* name, std::uint64_t& length,
                          PluginDecodedPayload& payload, std::span<const std::uint8_t> tail) {
    if constexpr (Archive::is_loading) {
        const Status status = scalar_field(archive, name, length, payload);
        if (!status) {
            return status;
        }
        return framed_length(archive, tail, length);
    } else {
        const std::int64_t supplied = integer_field(payload, name, 0);
        if (supplied < 0 || static_cast<std::uint64_t>(supplied) > tail.size()) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Opaque payload length exceeds supplied tail",
                                              GSection));
        }
        length = static_cast<std::uint64_t>(supplied);
        return scalar_field(archive, name, length, payload);
    }
}

/** Reads or writes one bounded int32 length-prefixed opaque region. */
template <typename Archive>
Status opaque_bytes_field32(Archive& archive, const char* name, std::int32_t& length,
                            PluginDecodedPayload& payload, std::span<const std::uint8_t> tail) {
    if constexpr (Archive::is_loading) {
        const Status status = count_field(archive, name, length, 1U, payload);
        if (!status) {
            return status;
        }
        return framed_length(archive, tail, static_cast<std::uint64_t>(length));
    } else {
        const std::int64_t supplied = integer_field(payload, name, 0);
        if (supplied < 0 || static_cast<std::uint64_t>(supplied) > tail.size()) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Opaque payload length exceeds supplied tail",
                                              GSection));
        }
        length = static_cast<std::int32_t>(supplied);
        return count_field(archive, name, length, 1U, payload);
    }
}

// --- §7.2 FFramingZone helper -------------------------------------------------
template <typename Archive>
Status framing_zone_fields(Archive& archive, const char* name, PluginDecodedPayload& payload) {
    double left = 0.0;
    double top = 0.0;
    double right = 0.0;
    double bottom = 0.0;
    const std::string p(name);
    Status status = scalar_field(archive, (p + ".LeftBound").c_str(), left, payload);
    status = status ? scalar_field(archive, (p + ".TopBound").c_str(), top, payload) : status;
    status = status ? scalar_field(archive, (p + ".RightBound").c_str(), right, payload) : status;
    status = status ? scalar_field(archive, (p + ".BottomBound").c_str(), bottom, payload) : status;
    return status;
}

// --- §3.3 UChaosClothAsset ----------------------------------------------------
template <typename Archive>
Status chaos_cloth_asset(Archive& archive, const PluginAssetContext&,
                         std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    bool b_cooked = false;
    Status status = scalar_field(archive, "bCooked", b_cooked, payload);
    if (!status) {
        return status;
    }
    std::int32_t num_collections = 0;
    status = count_field(archive, "NumClothCollections", num_collections, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §5 UOpenColorIOColorTransform shader-map resources -----------------------
template <typename Archive>
Status ocio_shader_maps(Archive& archive, const PluginAssetContext& context,
                        std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    if (context.legacy) {
        std::int32_t textures_deprecated = 0;
        const Status status =
            scalar_field(archive, "NumTexturesDeprecated", textures_deprecated, payload);
        tail_marker(archive, payload, false);
        (void)tail;
        return status;
    }
    std::int32_t num_resources = 0;
    const Status status =
        count_field(archive, "NumResourcesToSave", num_resources, GFStringMinimumBytes, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §6.2 UEnhancedInputUserSettings ------------------------------------------
template <typename Archive>
Status ei_user_settings(Archive& archive, const PluginAssetContext& context,
                        std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::int32_t save_version = 0;
    Status status = scalar_field(archive, "SaveVersion", save_version, payload);
    if (!status) {
        return status;
    }
    const std::optional<std::int32_t> current_version = context.gate(0U);
    if constexpr (Archive::is_loading) {
        if (current_version.has_value() && save_version > *current_version) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_version,
                           "Enhanced Input SaveVersion exceeds supported version", GSection));
        }
    }
    std::int32_t number_headers = 0;
    status = count_field(archive, "NumberHeaders", number_headers, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §8.2 UDataprepParameterizationBindings -----------------------------------
template <typename Archive>
Status dataprep_bindings(Archive& archive, const PluginAssetContext&,
                         std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::int32_t num_parameters = 0;
    Status status = count_field(archive, "NumParameters", num_parameters, 12U, payload);
    if (!status) {
        return status;
    }
    for (std::int32_t index = 0; index < num_parameters; ++index) {
        const std::string prefix = "Parameter[" + std::to_string(index) + "].";
        libuasset::NameRef parameter_name;
        std::int32_t binding_count = 0;
        status = scalar_field(archive, (prefix + "ParameterName").c_str(), parameter_name, payload);
        status =
            status ? scalar_field(archive, (prefix + "NumBindings").c_str(), binding_count, payload)
                   : status;
        if (!status) {
            return status;
        }
    }
    std::int32_t num_objects = 0;
    status = count_field(archive, "NumBoundObjects", num_objects, 8U, payload);
    if (!status) {
        return status;
    }
    for (std::int32_t index = 0; index < num_objects; ++index) {
        const std::string prefix = "BoundObject[" + std::to_string(index) + "].";
        std::int32_t object_ref = 0;
        std::int32_t binding_count = 0;
        status = scalar_field(archive, (prefix + "Object").c_str(), object_ref, payload);
        status =
            status ? scalar_field(archive, (prefix + "NumBindings").c_str(), binding_count, payload)
                   : status;
        if (!status) {
            return status;
        }
    }
    /* The third map's FDataprepParameterizationBinding entries use tagged
     * SerializeItem framing, so they remain opaque. */
    std::int32_t num_bindings = 0;
    status = count_field(archive, "NumBindings", num_bindings, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §8.3 UDatasmithParametricSurfaceData / UCADKernelParametricSurfaceData ----
template <typename Archive>
Status parametric_surface(Archive& archive, const PluginAssetContext& context,
                          std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    const bool serialize_raw =
        context.cooking || !gate_before(context, 0U, 10 /* CoreTechParametricSurfaceOptim */);
    if (!serialize_raw) {
        tail_marker(archive, payload, false);
        return {};
    }
    std::int32_t raw_size = 0;
    const Status status = opaque_bytes_field32(archive, "RawDataSize", raw_size, payload, tail);
    tail_marker(archive, payload, true);
    return status;
}

// --- §9.1 UCineAssemblySchema -------------------------------------------------
template <typename Archive>
Status cine_assembly_schema(Archive& archive, const PluginAssetContext&,
                            std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::int32_t count = 0;
    const Status status = count_field(archive, "AssemblyMetadataCount", count, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §12.1 UCurveExpressionsDataAsset -----------------------------------------
template <typename Archive>
Status curve_expressions_data_asset(Archive& archive, const PluginAssetContext&,
                                    std::span<const std::uint8_t> tail,
                                    PluginDecodedPayload& payload) {
    std::int32_t named_constants = 0;
    Status status =
        count_field(archive, "NamedConstantsCount", named_constants, GNameRefBytes, payload);
    if (!status) {
        return status;
    }
    for (std::int32_t index = 0; index < named_constants; ++index) {
        libuasset::NameRef name;
        status = scalar_field(archive, ("NamedConstant[" + std::to_string(index) + "]").c_str(),
                              name, payload);
        if (!status) {
            return status;
        }
    }
    std::int32_t expression_count = 0;
    status = count_field(archive, "ExpressionMapCount", expression_count, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §12.1 UNNEModelTestData --------------------------------------------------
template <typename Archive>
Status nne_model_test_data(Archive& archive, const PluginAssetContext&,
                           std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::uint64_t data_size = 0;
    const Status status = opaque_bytes_field(archive, "DataSize", data_size, payload, tail);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §12.1 UUAFAnimGraph ------------------------------------------------------
template <typename Archive>
Status uaf_anim_graph(Archive& archive, const PluginAssetContext& context,
                      std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    if (context.legacy) {
        /* Legacy load before AnimNextCombineParameterBlocksAndGraphs seeks
         * past the export payload; no typed prefix exists. */
        tail_marker(archive, payload, true);
        (void)tail;
        return {};
    }
    std::int32_t buffer_size = 0;
    const Status status =
        opaque_bytes_field32(archive, "SharedDataArchiveBufferSize", buffer_size, payload, tail);
    tail_marker(archive, payload, true);
    return status;
}

// --- §13.2 UParticleSystemReplay ---------------------------------------------
template <typename Archive>
Status particle_system_replay(Archive& archive, const PluginAssetContext&,
                              std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::int32_t clip_id = 0;
    Status status = scalar_field(archive, "ClipIDNumber", clip_id, payload);
    if (!status) {
        return status;
    }
    status = count_field(archive, "FrameCount", clip_id, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §14.1 UNiagaraSystem -----------------------------------------------------
template <typename Archive>
Status niagara_system(Archive& archive, const PluginAssetContext&,
                      std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::int32_t emitter_count = 0;
    const Status status =
        count_field(archive, "EmitterCompiledDataNum", emitter_count, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §15.1 UPCGMetadata -------------------------------------------------------
template <typename Archive>
Status pcg_metadata(Archive& archive, const PluginAssetContext&, std::span<const std::uint8_t> tail,
                    PluginDecodedPayload& payload) {
    std::int32_t domain_count = 0;
    const Status status = count_field(archive, "DomainIDsCount", domain_count, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §15.1 UPCGLandscapeCache -------------------------------------------------
template <typename Archive>
Status pcg_landscape_cache(Archive& archive, const PluginAssetContext&,
                           std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::int32_t num_entries = 0;
    const Status status = count_field(archive, "NumEntries", num_entries, 24U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §15.2 FPCGPointArray -----------------------------------------------------
template <typename Archive>
Status pcg_point_array(Archive& archive, const PluginAssetContext&,
                       std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::int32_t num_points = 0;
    const Status status = count_field(archive, "NumPoints", num_points, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §15.2 FPCGSourceDataContainer --------------------------------------------
template <typename Archive>
Status pcg_source_data_container(Archive& archive, const PluginAssetContext&,
                                 std::span<const std::uint8_t> tail,
                                 PluginDecodedPayload& payload) {
    std::uint32_t dirty_generation = 0;
    Status status = scalar_field(archive, "DirtyGeneration", dirty_generation, payload);
    if (!status) {
        return status;
    }
    std::int32_t num_entries = 0;
    status = count_field(archive, "NumEntries", num_entries, GNameRefBytes + 8U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §16 FGaussianSplatFormat -------------------------------------------------
template <typename Archive>
Status gaussian_splat_format(Archive& archive, const PluginAssetContext& context,
                             std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::int32_t num_splats = 0;
    Status status = scalar_field(archive, "NumSplats", num_splats, payload);
    if (!status) {
        return status;
    }
    if (!gate_before(context, 0U, 1 /* RuntimeSHDegree */)) {
        std::int32_t sh_degree = 0;
        status = scalar_field(archive, "SHDegree", sh_degree, payload);
        if (!status) {
            return status;
        }
    }
    std::int32_t num_clusters = 0;
    status = count_field(archive, "NumClusters", num_clusters, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §18 FInterchangeCurveKey -------------------------------------------------
template <typename Archive>
Status interchange_curve_key(Archive& archive, const PluginAssetContext&,
                             std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::uint8_t interp_mode = 0;
    std::uint8_t tangent_mode = 0;
    std::uint8_t tangent_weight_mode = 0;
    float time = 0.0F;
    float value = 0.0F;
    float arrive_tangent = 0.0F;
    float arrive_tangent_weight = 0.0F;
    float leave_tangent = 0.0F;
    float leave_tangent_weight = 0.0F;
    Status status = scalar_field(archive, "InterpMode", interp_mode, payload);
    status = status ? scalar_field(archive, "TangentMode", tangent_mode, payload) : status;
    status =
        status ? scalar_field(archive, "TangentWeightMode", tangent_weight_mode, payload) : status;
    status = status ? scalar_field(archive, "Time", time, payload) : status;
    status = status ? scalar_field(archive, "Value", value, payload) : status;
    status = status ? scalar_field(archive, "ArriveTangent", arrive_tangent, payload) : status;
    status = status ? scalar_field(archive, "ArriveTangentWeight", arrive_tangent_weight, payload)
                    : status;
    status = status ? scalar_field(archive, "LeaveTangent", leave_tangent, payload) : status;
    status = status ? scalar_field(archive, "LeaveTangentWeight", leave_tangent_weight, payload)
                    : status;
    tail_marker(archive, payload, false);
    (void)tail;
    return status;
}

// --- §18 FInterchangeCurve ----------------------------------------------------
template <typename Archive>
Status interchange_curve(Archive& archive, const PluginAssetContext&,
                         std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::int32_t key_count = 0;
    Status status = count_field(archive, "KeysCount", key_count, 27U, payload);
    if (!status) {
        return status;
    }
    FString channel_name;
    status = scalar_field(archive, "ChannelName", channel_name, payload);
    tail_marker(archive, payload, false);
    (void)tail;
    return status;
}

// --- §18 FInterchangeStepCurve ------------------------------------------------
template <typename Archive>
Status interchange_step_curve(Archive& archive, const PluginAssetContext&,
                              std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::int32_t key_times = 0;
    const Status status = count_field(archive, "KeyTimesCount", key_times, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §20 FMetaHumanTextureSynthesizerModelData::FModelDataContainer -----------
template <typename Archive>
Status metahuman_model_data_container(Archive& archive, const PluginAssetContext&,
                                      std::span<const std::uint8_t> tail,
                                      PluginDecodedPayload& payload) {
    std::int32_t num_rows = 0;
    std::int32_t num_columns = 0;
    std::int32_t word_size = 0;
    std::int32_t uncompressed_size = 0;
    Status status = scalar_field(archive, "NumRows", num_rows, payload);
    status = status ? scalar_field(archive, "NumColumns", num_columns, payload) : status;
    status = status ? scalar_field(archive, "WordSize", word_size, payload) : status;
    status =
        status ? scalar_field(archive, "UncompressedSize", uncompressed_size, payload) : status;
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §20 FFrameAnimationData --------------------------------------------------
template <typename Archive>
Status frame_animation_data(Archive& archive, const PluginAssetContext&,
                            std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::int32_t pose_count = 0;
    const Status status = count_field(archive, "PoseCount", pose_count, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §7.2 FFramingZone --------------------------------------------------------
template <typename Archive>
Status framing_zone(Archive& archive, const PluginAssetContext&, std::span<const std::uint8_t> tail,
                    PluginDecodedPayload& payload) {
    const Status status = framing_zone_fields(archive, "FramingZone", payload);
    tail_marker(archive, payload, false);
    (void)tail;
    return status;
}

// --- §7.2 FCameraVariableTable ------------------------------------------------
template <typename Archive>
Status camera_variable_table(Archive& archive, const PluginAssetContext&,
                             std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::uint32_t capacity = 0;
    std::uint32_t used = 0;
    Status status = scalar_field(archive, "Capacity", capacity, payload);
    status = status ? scalar_field(archive, "Used", used, payload) : status;
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        if (used > capacity) {
            return malformed("FCameraVariableTable Used exceeds Capacity", archive.position(),
                             true);
        }
    }
    /* Memory[] element layout and the Entries byte block are opaque. */
    tail_marker(archive, payload, true);
    (void)tail;
    return {};
}

// --- §8.3 UDatasmithStaticMeshCADImportData ----------------------------------
template <typename Archive>
Status cad_import_data(Archive& archive, const PluginAssetContext& context,
                       std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    if (gate_before(context, 0U, 1 /* FixSerializationOfBulkAndExtraData */) &&
        context.has_gate_version[0]) {
        tail_marker(archive, payload, true);
        (void)tail;
        return {};
    }
    std::uint8_t global_flags = 0;
    std::uint8_t class_flags = 0;
    Status status = scalar_field(archive, "GlobalStripFlags", global_flags, payload);
    status = status ? scalar_field(archive, "ClassStripFlags", class_flags, payload) : status;
    if (!status) {
        return status;
    }
    /* Editor data included is derivable from bit 0; the legacy TArray<uint8>
     * sink only writes when source files exist, so it stays opaque. */
    tail_marker(archive, payload, true);
    (void)tail;
    return {};
}

// --- §8.4 ULidarPointCloud ----------------------------------------------------
template <typename Archive>
Status lidar_point_cloud(Archive& archive, const PluginAssetContext& context,
                         std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    const std::optional<std::int32_t> version = context.gate(0U);
    if (version.has_value() && *version > 13) {
        std::int32_t body_setup = 0;
        const Status status = scalar_field(archive, "BodySetup", body_setup, payload);
        if (!status) {
            return status;
        }
    }
    FString import_file_path;
    Status status = scalar_field(archive, "ImportFilePath", import_file_path, payload);
    if (!status) {
        return status;
    }
    bool valid_octree = false;
    status = scalar_field(archive, "bValidOctree", valid_octree, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §8.4 FLidarPointCloudImportSettings_ASCII -------------------------------
template <typename Archive>
Status lidar_import_settings_ascii(Archive& archive, const PluginAssetContext& context,
                                   std::span<const std::uint8_t> tail,
                                   PluginDecodedPayload& payload) {
    const std::optional<std::int32_t> version = context.gate(0U);
    if (version.has_value() && *version < 10) {
        tail_marker(archive, payload, false);
        (void)tail;
        return {};
    }
    if (version.has_value() && *version < 18) {
        std::int32_t dummy = 0;
        const Status status = scalar_field(archive, "DummyField", dummy, payload);
        tail_marker(archive, payload, true);
        (void)tail;
        return status;
    }
    std::int32_t lines_to_skip = 0;
    Status status = scalar_field(archive, "LinesToSkip", lines_to_skip, payload);
    FString delimiter;
    status = status ? scalar_field(archive, "Delimiter", delimiter, payload) : status;
    if (!status) {
        return status;
    }
    std::int32_t columns = 0;
    status = count_field(archive, "ColumnsCount", columns, 0U, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §9.1 UAvaPlaybackNode ----------------------------------------------------
template <typename Archive>
Status ava_playback_node(Archive& archive, const PluginAssetContext&,
                         std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    std::uint8_t global_flags = 0;
    std::uint8_t class_flags = 0;
    Status status = scalar_field(archive, "GlobalStripFlags", global_flags, payload);
    status = status ? scalar_field(archive, "ClassStripFlags", class_flags, payload) : status;
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        if ((global_flags & 0x01U) == 0U) {
            std::int32_t graph_node = 0;
            status = scalar_field(archive, "GraphNode", graph_node, payload);
        }
    } else {
        if ((static_cast<std::uint32_t>(integer_field(payload, "GlobalStripFlags", 0)) & 0x01U) ==
            0U) {
            std::int32_t graph_node = 0;
            status = scalar_field(archive, "GraphNode", graph_node, payload);
        }
    }
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §9.1 UCineAssembly -------------------------------------------------------
template <typename Archive>
Status cine_assembly(Archive& archive, const PluginAssetContext&,
                     std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    FString json_string;
    const Status status = scalar_field(archive, "JsonString", json_string, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §12.1 UMeshPartitionCollisionComponent ----------------------------------
template <typename Archive>
Status mesh_partition_collision_component(Archive& archive, const PluginAssetContext& context,
                                          std::span<const std::uint8_t> tail,
                                          PluginDecodedPayload& payload) {
    /* `legacy` models the filtered/absent-editor-data archive with no fields. */
    if (context.legacy) {
        tail_marker(archive, payload, false);
        (void)tail;
        return {};
    }
    bool has_collision = false;
    Status status = scalar_field(archive, "bHasCollisionData", has_collision, payload);
    if (!status) {
        return status;
    }
    if (has_collision) {
        bool has_mesh = false;
        status = scalar_field(archive, "bHasMesh", has_mesh, payload);
    }
    /* FTriMeshCollisionData nested layout stays opaque. */
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

// --- §14.4 Niagara data-interface stream data --------------------------------
template <typename Archive>
Status niagara_di_stream_data(Archive& archive, const PluginAssetContext& context,
                              std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    if (gate_before(context, 0U, 1 /* TextureDataInterfaceUsesCustomSerialize */) &&
        context.has_gate_version[0]) {
        tail_marker(archive, payload, false);
        (void)tail;
        return {};
    }
    std::int32_t stream_size = 0;
    const Status status =
        opaque_bytes_field32(archive, "StreamDataSize", stream_size, payload, tail);
    tail_marker(archive, payload, true);
    return status;
}

// --- §13.4 FNiagaraVariableCommonReference -----------------------------------
template <typename Archive>
Status niagara_variable_common_reference(Archive& archive, const PluginAssetContext&,
                                         std::span<const std::uint8_t> tail,
                                         PluginDecodedPayload& payload) {
    libuasset::NameRef name;
    std::int32_t underlying_type = 0;
    Status status = scalar_field(archive, "Name", name, payload);
    status = status ? scalar_field(archive, "UnderlyingType", underlying_type, payload) : status;
    tail_marker(archive, payload, false);
    (void)tail;
    return status;
}

// --- §16 UGaussianSplat -------------------------------------------------------
template <typename Archive>
Status gaussian_splat_object(Archive& archive, const PluginAssetContext& context,
                             std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    if (context.legacy) {
        /* Editor float-format path. */
        std::int32_t num_splats = 0;
        std::int32_t sh_degree = 0;
        Status status = scalar_field(archive, "NumSplats", num_splats, payload);
        status = status ? scalar_field(archive, "SHDegree", sh_degree, payload) : status;
        tail_marker(archive, payload, true);
        (void)tail;
        return status;
    }
    std::int32_t runtime_struct_type = 0;
    const Status status = scalar_field(archive, "RuntimeStructType", runtime_struct_type, payload);
    if (!status) {
        return status;
    }
    const bool present = integer_field(payload, "RuntimeStructType", 1) != 0;
    tail_marker(archive, payload, present);
    (void)tail;
    return {};
}

// --- §3.5 UChaosOutfitAsset ---------------------------------------------------
template <typename Archive>
Status chaos_outfit_asset(Archive& archive, const PluginAssetContext& context,
                          std::span<const std::uint8_t> tail, PluginDecodedPayload& payload) {
    /* `legacy` models the editor-data gate being closed (no Outfit, uncooked). */
    if (context.legacy) {
        tail_marker(archive, payload, false);
        (void)tail;
        return {};
    }
    bool b_cooked = false;
    const Status status = scalar_field(archive, "bCooked", b_cooked, payload);
    tail_marker(archive, payload, true);
    (void)tail;
    return status;
}

/** One direction-templated codec entry with load/save wrappers. */
struct CodecBinding {
    std::string_view tag;
    Status (*load)(const PluginAssetContext&, std::span<const std::uint8_t>, PluginDecodedPayload&);
    Status (*save)(const PluginAssetContext&, std::span<const std::uint8_t>, PluginDecodedPayload&,
                   std::vector<std::uint8_t>&);
};

/** Invokes one codec template through its load/save archive instantiation. */
#define PLUGIN_CODEC_LOAD(Codec)                                                                   \
    [](const PluginAssetContext& context, std::span<const std::uint8_t> bytes,                     \
       PluginDecodedPayload& payload) -> Status {                                                  \
        BinaryReader reader(bytes, context.swapped);                                               \
        LoadArchive archive(reader, SerializationContext{});                                       \
        const Status status = Codec<LoadArchive>(archive, context, bytes, payload);                \
        if (status) {                                                                              \
            payload.tail_offset = archive.position();                                              \
        }                                                                                          \
        return status;                                                                             \
    }
#define PLUGIN_CODEC_SAVE(Codec)                                                                   \
    [](const PluginAssetContext& context, std::span<const std::uint8_t> tail,                      \
       PluginDecodedPayload& payload, std::vector<std::uint8_t>& out) -> Status {                  \
        BinaryWriter writer(context.swapped);                                                      \
        SaveArchive archive(writer, SerializationContext{});                                       \
        const Status status = Codec<SaveArchive>(archive, context, tail, payload);                 \
        if (!status) {                                                                             \
            return status;                                                                         \
        }                                                                                          \
        out = writer.take_bytes();                                                                 \
        out.insert(out.end(), tail.begin(), tail.end());                                           \
        return {};                                                                                 \
    }

#define PLUGIN_CODEC_BIND(Tag, Codec)                                                              \
    CodecBinding {                                                                                 \
        Tag, PLUGIN_CODEC_LOAD(Codec), PLUGIN_CODEC_SAVE(Codec)                                    \
    }

const CodecBinding* find_codec(std::string_view tag) {
    static const CodecBinding GBindings[] = {
        PLUGIN_CODEC_BIND("chaos_cloth_asset", chaos_cloth_asset),
        PLUGIN_CODEC_BIND("ocio_shader_maps", ocio_shader_maps),
        PLUGIN_CODEC_BIND("ei_user_settings", ei_user_settings),
        PLUGIN_CODEC_BIND("dataprep_bindings", dataprep_bindings),
        PLUGIN_CODEC_BIND("parametric_surface", parametric_surface),
        PLUGIN_CODEC_BIND("cine_assembly_schema", cine_assembly_schema),
        PLUGIN_CODEC_BIND("curve_expressions_data_asset", curve_expressions_data_asset),
        PLUGIN_CODEC_BIND("nne_model_test_data", nne_model_test_data),
        PLUGIN_CODEC_BIND("uaf_anim_graph", uaf_anim_graph),
        PLUGIN_CODEC_BIND("particle_system_replay", particle_system_replay),
        PLUGIN_CODEC_BIND("niagara_system", niagara_system),
        PLUGIN_CODEC_BIND("pcg_metadata", pcg_metadata),
        PLUGIN_CODEC_BIND("pcg_landscape_cache", pcg_landscape_cache),
        PLUGIN_CODEC_BIND("pcg_point_array", pcg_point_array),
        PLUGIN_CODEC_BIND("pcg_source_data_container", pcg_source_data_container),
        PLUGIN_CODEC_BIND("gaussian_splat_format", gaussian_splat_format),
        PLUGIN_CODEC_BIND("interchange_curve_key", interchange_curve_key),
        PLUGIN_CODEC_BIND("interchange_curve", interchange_curve),
        PLUGIN_CODEC_BIND("interchange_step_curve", interchange_step_curve),
        PLUGIN_CODEC_BIND("metahuman_model_data_container", metahuman_model_data_container),
        PLUGIN_CODEC_BIND("frame_animation_data", frame_animation_data),
        PLUGIN_CODEC_BIND("framing_zone", framing_zone),
        PLUGIN_CODEC_BIND("camera_variable_table", camera_variable_table),
        PLUGIN_CODEC_BIND("cad_import_data", cad_import_data),
        PLUGIN_CODEC_BIND("lidar_point_cloud", lidar_point_cloud),
        PLUGIN_CODEC_BIND("lidar_import_settings_ascii", lidar_import_settings_ascii),
        PLUGIN_CODEC_BIND("ava_playback_node", ava_playback_node),
        PLUGIN_CODEC_BIND("cine_assembly", cine_assembly),
        PLUGIN_CODEC_BIND("mesh_partition_collision_component", mesh_partition_collision_component),
        PLUGIN_CODEC_BIND("niagara_di_stream_data", niagara_di_stream_data),
        PLUGIN_CODEC_BIND("niagara_variable_common_reference", niagara_variable_common_reference),
        PLUGIN_CODEC_BIND("gaussian_splat_object", gaussian_splat_object),
        PLUGIN_CODEC_BIND("chaos_outfit_asset", chaos_outfit_asset),
    };
    for (const CodecBinding& binding : GBindings) {
        if (binding.tag == tag) {
            return &binding;
        }
    }
    return nullptr;
}

} // namespace

namespace libuasset {

void PluginDecodedPayload::set_integer(std::string name, std::int64_t value) {
    fields.push_back(ScalarField{std::move(name), value, 0.0, {}, ScalarField::Kind::integer});
}
void PluginDecodedPayload::set_unsigned(std::string name, std::uint64_t value) {
    fields.push_back(ScalarField{
        std::move(name), static_cast<std::int64_t>(value), 0.0, {}, ScalarField::Kind::integer});
}
void PluginDecodedPayload::set_real(std::string name, double value) {
    fields.push_back(ScalarField{std::move(name), 0, value, {}, ScalarField::Kind::real});
}
void PluginDecodedPayload::set_text(std::string name, std::string value) {
    fields.push_back(
        ScalarField{std::move(name), 0, 0.0, std::move(value), ScalarField::Kind::text});
}
void PluginDecodedPayload::set_bool(std::string name, bool value) {
    fields.push_back(
        ScalarField{std::move(name), value ? 1 : 0, 0.0, {}, ScalarField::Kind::boolean});
}
const PluginDecodedPayload::ScalarField*
PluginDecodedPayload::find(std::string_view name) const noexcept {
    for (const ScalarField& field : fields) {
        if (field.name == name) {
            return &field;
        }
    }
    return nullptr;
}

ValueResult<PluginDecodedPayload> decode_plugin_asset_part_a(std::string_view codec,
                                                             const PluginAssetContext& context,
                                                             std::span<const std::uint8_t> bytes) {
    const CodecBinding* binding = find_codec(codec);
    if (binding == nullptr) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "No typed plugin payload codec for " + std::string(codec),
                                          GSection));
    }
    PluginDecodedPayload payload;
    const Status status = binding->load(context, bytes, payload);
    if (!status) {
        return std::unexpected(status.error());
    }
    return payload;
}

ValueResult<std::vector<std::uint8_t>>
encode_plugin_asset_part_a(std::string_view codec, const PluginAssetContext& context,
                           const PluginDecodedPayload& payload,
                           std::span<const std::uint8_t> tail) {
    const CodecBinding* binding = find_codec(codec);
    if (binding == nullptr) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "No typed plugin payload codec for " + std::string(codec),
                                          GSection));
    }
    /* Caller-supplied fields are validated by re-decoding the composed stream
     * under the same context and comparing the field set exactly. */
    PluginDecodedPayload mutable_payload = payload;
    std::vector<std::uint8_t> out;
    const Status status = binding->save(context, tail, mutable_payload, out);
    if (!status) {
        return std::unexpected(status.error());
    }
    const ValueResult<PluginDecodedPayload> verified =
        decode_plugin_asset_part_a(codec, context, out);
    if (!verified) {
        return std::unexpected(verified.error());
    }
    if (verified->fields.size() != payload.fields.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "Decoded payload field count differs from supplied payload", GSection));
    }
    for (std::size_t index = 0; index < payload.fields.size(); ++index) {
        const PluginDecodedPayload::ScalarField& expected = payload.fields[index];
        const PluginDecodedPayload::ScalarField& actual = verified->fields[index];
        if (expected.name != actual.name || expected.kind != actual.kind ||
            expected.integer != actual.integer || expected.real != actual.real ||
            expected.text != actual.text) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Decoded payload field " + expected.name +
                                                  " differs from supplied payload",
                                              GSection));
        }
    }
    return out;
}

} // namespace libuasset
