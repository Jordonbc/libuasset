// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/plugin_assets.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "assets/plugin_asset_serializers.h"
#include "core/ascii_case.h"

namespace {

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using libuasset::PluginAssetCapability;
using libuasset::PluginAssetContext;
using libuasset::PluginAssetEntry;
using libuasset::PluginDecodedPayload;

void put_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}
void put_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    for (unsigned shift = 0; shift < 32U; shift += 8U) {
        out.push_back(
            static_cast<std::uint8_t>((static_cast<std::uint32_t>(value) >> shift) & 0xFFU));
    }
}
void put_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned shift = 0; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}
void put_f32(std::vector<std::uint8_t>& out, float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    put_i32(out, static_cast<std::int32_t>(bits));
}
void put_f64(std::vector<std::uint8_t>& out, double value) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    put_u64(out, bits);
}
void put_bool32(std::vector<std::uint8_t>& out, bool value) {
    put_i32(out, value ? 1 : 0);
}
void put_fstring(std::vector<std::uint8_t>& out, const char* text) {
    const std::size_t length = std::strlen(text);
    put_i32(out, static_cast<std::int32_t>(length == 0U ? 0U : length + 1U));
    if (length == 0U) {
        return;
    }
    for (std::size_t index = 0; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
    out.push_back(0U);
}

std::span<const std::uint8_t> span_of(const std::vector<std::uint8_t>& bytes) {
    return std::span<const std::uint8_t>(bytes.data(), bytes.size());
}

/** Decodes, re-encodes and asserts byte identity plus exact tail bounds. */
void check_roundtrip(const char* codec, const std::vector<std::uint8_t>& bytes,
                     std::uint64_t expected_tail_offset, const PluginAssetContext& context,
                     const char* file, int line) {
    const libuasset::ValueResult<PluginDecodedPayload> decoded =
        libuasset::decode_plugin_asset_part_a(codec, context, span_of(bytes));
    if (!decoded) {
        std::fprintf(stderr, "%s:%d codec %s decode failed\n", file, line, codec);
        ++GFailures;
        return;
    }
    if (decoded->tail_offset != expected_tail_offset) {
        std::fprintf(stderr, "%s:%d codec %s tail offset %llu != %llu\n", file, line, codec,
                     static_cast<unsigned long long>(decoded->tail_offset),
                     static_cast<unsigned long long>(expected_tail_offset));
        ++GFailures;
    }
    const std::span<const std::uint8_t> tail = span_of(bytes).subspan(decoded->tail_offset);
    const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
        libuasset::encode_plugin_asset_part_a(codec, context, *decoded, tail);
    if (!encoded) {
        std::fprintf(stderr, "%s:%d codec %s encode failed\n", file, line, codec);
        ++GFailures;
        return;
    }
    if (*encoded != bytes) {
        std::fprintf(stderr, "%s:%d codec %s round-trip mismatch\n", file, line, codec);
        ++GFailures;
    }
}

#define ROUNDTRIP(codec, bytes, tail_offset, context)                                              \
    check_roundtrip(codec, bytes, tail_offset, context, __FILE__, __LINE__)

void test_classification() {
    /* Every §2-§20 family is represented and part-A tagged. */
    struct Expect {
        const char* path;
        PluginAssetCapability capability;
        bool is_struct;
        bool payload_layout;
    };
    const Expect expectations[] = {
        {"PaperSprite", PluginAssetCapability::migration_only, false, false},
        {"PaperSpriteSheet", PluginAssetCapability::migration_only, false, false},
        {"/Script/Paper2D.PaperFlipbookComponent", PluginAssetCapability::migration_only, false,
         false},
        {"ChaosClothConfig", PluginAssetCapability::no_payload, false, false},
        {"ChaosClothAsset", PluginAssetCapability::native_payload, false, true},
        {"ChaosOutfitAsset", PluginAssetCapability::native_payload, false, true},
        {"ChooserTable", PluginAssetCapability::migration_only, false, false},
        {"ProxyAsset", PluginAssetCapability::migration_only, false, false},
        {"OpenColorIOColorTransform", PluginAssetCapability::native_payload, false, true},
        {"CompositingElement", PluginAssetCapability::migration_only, false, false},
        {"InputMappingContext", PluginAssetCapability::migration_only, false, false},
        {"EnhancedInputUserSettings", PluginAssetCapability::native_payload, false, true},
        {"CameraAsset", PluginAssetCapability::migration_only, false, false},
        {"FramingZone", PluginAssetCapability::structured, true, true},
        {"CameraVariableTable", PluginAssetCapability::structured, true, true},
        {"VariantSet", PluginAssetCapability::migration_only, false, false},
        {"PropertyValue", PluginAssetCapability::migration_only, false, false},
        {"DataprepParameterizationBindings", PluginAssetCapability::native_payload, false, true},
        {"DatasmithParametricSurfaceData", PluginAssetCapability::native_payload, false, true},
        {"CADKernelParametricSurfaceData", PluginAssetCapability::native_payload, false, true},
        {"LidarPointCloud", PluginAssetCapability::native_payload, false, true},
        {"LidarPointCloudImportSettings_ASCII", PluginAssetCapability::structured, true, true},
        {"DatasmithStaticMeshCADImportData", PluginAssetCapability::native_payload, false, true},
        {"AvaPlaybackNode", PluginAssetCapability::native_payload, false, true},
        {"CineAssembly", PluginAssetCapability::native_payload, false, true},
        {"CineAssemblySchema", PluginAssetCapability::native_payload, false, true},
        {"DMXLibrary", PluginAssetCapability::migration_only, false, false},
        {"CurveExpressionsDataAsset", PluginAssetCapability::native_payload, false, true},
        {"NNEModelTestData", PluginAssetCapability::native_payload, false, true},
        {"UAFAnimGraph", PluginAssetCapability::native_payload, false, true},
        {"FastGeoContainer", PluginAssetCapability::external_blocked, false, false},
        {"NaniteDisplacedMesh", PluginAssetCapability::external_blocked, false, false},
        {"ParticleSystem", PluginAssetCapability::no_payload, false, false},
        {"ParticleSystemReplay", PluginAssetCapability::native_payload, false, true},
        {"ParticleEmitterReplayFrame", PluginAssetCapability::structured, true, false},
        {"NiagaraSystem", PluginAssetCapability::native_payload, false, true},
        {"NiagaraSimCache", PluginAssetCapability::external_blocked, false, false},
        {"PCGSettings", PluginAssetCapability::no_payload, false, false},
        {"PCGMetadata", PluginAssetCapability::native_payload, false, true},
        {"PCGPointArray", PluginAssetCapability::native_payload, true, true},
        {"PCGSourceDataContainer", PluginAssetCapability::native_payload, true, true},
        {"PCGMetadataDomain", PluginAssetCapability::external_blocked, true, false},
        {"MeshPartitionCollisionComponent", PluginAssetCapability::native_payload, false, true},
        {"NiagaraDataInterfaceTexture", PluginAssetCapability::native_payload, false, true},
        {"NiagaraVariableCommonReference", PluginAssetCapability::structured, true, true},
        {"GaussianSplat", PluginAssetCapability::native_payload, false, true},
        {"GaussianSplatFormat", PluginAssetCapability::native_payload, true, true},
        {"UsdStageActor", PluginAssetCapability::external_blocked, false, false},
        {"UsdPrimTwin", PluginAssetCapability::structured, false, false},
        {"AbcImportSettings", PluginAssetCapability::migration_only, false, false},
        {"InterchangeCurveKey", PluginAssetCapability::structured, true, true},
        {"InterchangeCurve", PluginAssetCapability::structured, true, true},
        {"InterchangeStepCurve", PluginAssetCapability::structured, true, true},
        {"ImgMediaSource", PluginAssetCapability::migration_only, false, false},
        {"AjaTimecodeProvider", PluginAssetCapability::migration_only, false, false},
        {"CaptureCardMediaSource", PluginAssetCapability::no_payload, false, false},
        {"MetaHumanConfig", PluginAssetCapability::migration_only, false, false},
        {"MetaHumanPerformance", PluginAssetCapability::native_payload, false, false},
        {"MetaHumanCharacter", PluginAssetCapability::external_blocked, false, false},
        {"FrameAnimationData", PluginAssetCapability::native_payload, true, true},
        {"ModelDataContainer", PluginAssetCapability::native_payload, true, true},
        {"EditorOnlyAssetReference", PluginAssetCapability::migration_only, true, false},
    };
    for (const Expect& expected : expectations) {
        const PluginAssetEntry* entry = libuasset::find_plugin_asset_entry(expected.path);
        CHECK(entry != nullptr);
        if (entry == nullptr) {
            std::fprintf(stderr, "missing entry %s\n", expected.path);
            continue;
        }
        CHECK(entry->capability == expected.capability);
        CHECK(entry->is_struct == expected.is_struct);
        CHECK((entry->codec != nullptr) == expected.payload_layout);
        CHECK(entry->is_part_a);
    }
    CHECK(libuasset::find_plugin_asset_entry("NotAPluginClass") == nullptr);
    CHECK(libuasset::find_plugin_asset_entry("papersprite") != nullptr);

    uasset_plugin_asset_class_info info{};
    CHECK(uasset_plugin_asset_classify("/Script/Paper2D.PaperSprite", &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.capability == UASSET_PLUGIN_CAPABILITY_MIGRATION_ONLY);
    CHECK(info.is_part_a == 1U && info.has_payload_layout == 0U);

    CHECK(uasset_plugin_asset_classify("NotAPluginClass", &info, nullptr) == UASSET_OK);
    CHECK(info.capability == UASSET_PLUGIN_CAPABILITY_UNKNOWN);
    CHECK(uasset_plugin_asset_classify(nullptr, &info, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_plugin_asset_classify("X", nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_plugin_asset_class_info gauss{};
    CHECK(uasset_plugin_asset_classify("GaussianSplatFormat", &gauss, nullptr) == UASSET_OK);
    CHECK(gauss.has_payload_layout == 1U && gauss.is_struct == 1U && gauss.has_opaque_data == 1U);

    /* Registry identities are unique (case-insensitive); adjacent §13 rows are intact. */
    const auto entries = libuasset::plugin_asset_entries();
    CHECK(entries.size() >= 198U);
    std::size_t native_without_codec = 0U;
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        const PluginAssetEntry& entry = entries[index];
        CHECK(entry.bare_name != nullptr && entry.bare_name[0] != '\0');
        for (std::size_t prior = 0U; prior < index; ++prior) {
            CHECK(!libuasset::ascii_equals_fold(entry.bare_name, entries[prior].bare_name));
        }
        if (entry.capability == PluginAssetCapability::native_payload && entry.codec == nullptr) {
            ++native_without_codec;
        }
    }
    CHECK(native_without_codec == 3U);
    CHECK(libuasset::find_plugin_asset_entry("ParticleSystemReplayFrame") != nullptr);
    CHECK(libuasset::find_plugin_asset_entry("ParticleEmitterReplayFrame") != nullptr);
    CHECK(libuasset::find_plugin_asset_entry("DynamicSpriteEmitterReplayDataBase") != nullptr);

    /* Native payload classes without an exact typed layout fail closed for typed APIs. */
    const char* const classification_only[] = {"ChaosClothAssetBase", "ChaosOutfit",
                                               "MetaHumanPerformance"};
    const std::uint8_t bytes[] = {0x11, 0x22};
    for (const char* name : classification_only) {
        uasset_plugin_asset_class_info info{};
        CHECK(uasset_plugin_asset_classify(name, &info, nullptr) == UASSET_OK);
        CHECK(info.capability == UASSET_PLUGIN_CAPABILITY_NATIVE_PAYLOAD &&
              info.has_payload_layout == 0U);
        uasset_plugin_asset_payload* payload = nullptr;
        uasset_plugin_asset_tail_info tail{};
        CHECK(uasset_plugin_asset_decode(name, nullptr, bytes, sizeof(bytes), &payload, &tail,
                                         nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(uasset_plugin_asset_validate(name, nullptr, bytes, sizeof(bytes), &tail, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        uasset_plugin_asset_inspection inspection{};
        CHECK(uasset_plugin_asset_inspect(name, nullptr, bytes, sizeof(bytes), &inspection, &tail,
                                          nullptr) == UASSET_OK);
        CHECK(inspection.has_typed_payload == 0U && inspection.field_count == 0U);
        CHECK(inspection.capability == UASSET_PLUGIN_CAPABILITY_NATIVE_PAYLOAD);
        CHECK(tail.offset == 0U && tail.size == sizeof(bytes));
    }
}

void test_chaos_cloth_asset() {
    PluginAssetContext context;
    std::vector<std::uint8_t> bytes;
    put_i32(bytes, 1); // bCooked generic bool
    put_i32(bytes, 2); // NumClothCollections
    const std::uint8_t tail[] = {0x11, 0x22, 0x33};
    bytes.insert(bytes.end(), tail, tail + 3);
    ROUNDTRIP("chaos_cloth_asset", bytes, 8U, context);

    const libuasset::ValueResult<PluginDecodedPayload> decoded =
        libuasset::decode_plugin_asset_part_a("chaos_cloth_asset", context, span_of(bytes));
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->find("bCooked") != nullptr && decoded->find("bCooked")->integer == 1);
        CHECK(decoded->find("NumClothCollections")->integer == 2);
        CHECK(decoded->tail_opaque_required);
    }

    /* Truncated prefix and negative/oversized counts fail closed. */
    std::vector<std::uint8_t> truncated(3U, 0U);
    CHECK(!libuasset::decode_plugin_asset_part_a("chaos_cloth_asset", context, span_of(truncated)));
    std::vector<std::uint8_t> negative;
    put_i32(negative, 0);
    put_i32(negative, -1);
    CHECK(!libuasset::decode_plugin_asset_part_a("chaos_cloth_asset", context, span_of(negative)));
    std::vector<std::uint8_t> oversized;
    put_i32(oversized, 0);
    put_i32(oversized, 0x7FFFFFFF); // exceeds the container entry ceiling
    CHECK(!libuasset::decode_plugin_asset_part_a("chaos_cloth_asset", context, span_of(oversized)));
}

void test_ocio_shader_maps() {
    PluginAssetContext modern;
    std::vector<std::uint8_t> bytes;
    put_i32(bytes, 2);
    bytes.insert(bytes.end(), {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x01, 0x02});
    ROUNDTRIP("ocio_shader_maps", bytes, 4U, modern);

    PluginAssetContext legacy;
    legacy.legacy = true;
    std::vector<std::uint8_t> legacy_bytes;
    put_i32(legacy_bytes, 7);
    legacy_bytes.insert(legacy_bytes.end(), {0x01});
    ROUNDTRIP("ocio_shader_maps", legacy_bytes, 4U, legacy);
    const libuasset::ValueResult<PluginDecodedPayload> decoded =
        libuasset::decode_plugin_asset_part_a("ocio_shader_maps", legacy, span_of(legacy_bytes));
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->find("NumTexturesDeprecated") != nullptr &&
              decoded->find("NumTexturesDeprecated")->integer == 7);
        CHECK(!decoded->tail_opaque_required);
    }
    std::vector<std::uint8_t> negative;
    put_i32(negative, -3);
    CHECK(!libuasset::decode_plugin_asset_part_a("ocio_shader_maps", modern, span_of(negative)));
}

void test_ei_user_settings() {
    PluginAssetContext context;
    std::vector<std::uint8_t> bytes;
    put_i32(bytes, 1); // SaveVersion
    put_i32(bytes, 0); // NumberHeaders
    bytes.insert(bytes.end(), {0xDE, 0xAD});
    ROUNDTRIP("ei_user_settings", bytes, 8U, context);

    std::vector<std::uint8_t> truncated;
    put_i32(truncated, 1);
    CHECK(!libuasset::decode_plugin_asset_part_a("ei_user_settings", context, span_of(truncated)));

    /* SaveVersion above the supplied current gate is rejected on load. */
    PluginAssetContext gated;
    gated.has_gate_version[0] = true;
    gated.gate_version[0] = 1;
    std::vector<std::uint8_t> too_new;
    put_i32(too_new, 2);
    put_i32(too_new, 0);
    CHECK(!libuasset::decode_plugin_asset_part_a("ei_user_settings", gated, span_of(too_new)));
    ROUNDTRIP("ei_user_settings", bytes, 8U, gated);

    /* Mutating NumberHeaders does not alter SaveVersion. */
    const libuasset::ValueResult<PluginDecodedPayload> decoded =
        libuasset::decode_plugin_asset_part_a("ei_user_settings", context, span_of(bytes));
    CHECK(decoded.has_value());
    if (decoded) {
        PluginDecodedPayload mutated = *decoded;
        for (PluginDecodedPayload::ScalarField& field : mutated.fields) {
            if (field.name == "NumberHeaders") {
                field.integer = 3;
            }
        }
        const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
            libuasset::encode_plugin_asset_part_a("ei_user_settings", context, mutated,
                                                  span_of(bytes).subspan(8U));
        CHECK(encoded.has_value());
        if (encoded) {
            const libuasset::ValueResult<PluginDecodedPayload> verified =
                libuasset::decode_plugin_asset_part_a("ei_user_settings", context,
                                                      span_of(*encoded));
            CHECK(verified.has_value() && verified->find("SaveVersion")->integer == 1 &&
                  verified->find("NumberHeaders")->integer == 3);
        }
    }
}

void put_name_ref(std::vector<std::uint8_t>& out, std::int32_t index, std::int32_t number) {
    put_i32(out, index);
    put_i32(out, number);
}

void test_dataprep_bindings() {
    PluginAssetContext context;
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 0); // NumParameters
        put_i32(bytes, 0); // NumBoundObjects
        put_i32(bytes, 0); // NumBindings
        bytes.insert(bytes.end(), {0x42});
        ROUNDTRIP("dataprep_bindings", bytes, 12U, context);
    }
    {
        /* One named parameter (FName 8B + bindings 4B) and one bound object
         * (object ref 4B + bindings 4B), plus one opaque binding entry. */
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 1);
        put_name_ref(bytes, 12, 0);
        put_i32(bytes, 2);
        put_i32(bytes, 1);
        put_i32(bytes, 5); // object reference
        put_i32(bytes, 1);
        put_i32(bytes, 1); // NumBindings; binding body opaque
        bytes.insert(bytes.end(), {0xAA, 0xBB, 0xCC});
        ROUNDTRIP("dataprep_bindings", bytes, 32U, context);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("dataprep_bindings", context, span_of(bytes));
        CHECK(decoded.has_value() && decoded->find("Parameter[0].ParameterName") != nullptr &&
              decoded->find("BoundObject[0].Object")->integer == 5 &&
              decoded->find("NumBindings")->integer == 1);
    }
    std::vector<std::uint8_t> negative;
    put_i32(negative, -1);
    CHECK(!libuasset::decode_plugin_asset_part_a("dataprep_bindings", context, span_of(negative)));
    std::vector<std::uint8_t> short_param;
    put_i32(short_param, 1);
    short_param.insert(short_param.end(), 8U, 0U); // fewer than 12 bytes for the entry
    CHECK(
        !libuasset::decode_plugin_asset_part_a("dataprep_bindings", context, span_of(short_param)));
}

void test_parametric_surface() {
    PluginAssetContext modern;
    modern.has_gate_version[0] = true;
    modern.gate_version[0] = 10;
    std::vector<std::uint8_t> bytes;
    put_i32(bytes, 3);
    bytes.insert(bytes.end(), {0x01, 0x02, 0x03, 0x99});
    ROUNDTRIP("parametric_surface", bytes, 4U, modern);
    const libuasset::ValueResult<PluginDecodedPayload> decoded =
        libuasset::decode_plugin_asset_part_a("parametric_surface", modern, span_of(bytes));
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->find("RawDataSize") != nullptr &&
              decoded->find("RawDataSize")->integer == 3);
    }
    /* raw size beyond remaining bytes is truncated. */
    std::vector<std::uint8_t> overrun;
    put_i32(overrun, 10);
    overrun.push_back(0x01);
    CHECK(!libuasset::decode_plugin_asset_part_a("parametric_surface", modern, span_of(overrun)));

    PluginAssetContext legacy;
    legacy.has_gate_version[0] = true;
    legacy.gate_version[0] = 9;
    std::vector<std::uint8_t> legacy_bytes = {0xAA, 0xBB};
    ROUNDTRIP("parametric_surface", legacy_bytes, 0U, legacy);
    const libuasset::ValueResult<PluginDecodedPayload> legacy_decoded =
        libuasset::decode_plugin_asset_part_a("parametric_surface", legacy, span_of(legacy_bytes));
    CHECK(legacy_decoded.has_value());
    if (legacy_decoded) {
        CHECK(legacy_decoded->fields.empty());
        CHECK(legacy_decoded->tail_offset == 0U);
    }
    /* cooking forces the modern layout regardless of the legacy gate. */
    PluginAssetContext cooking = legacy;
    cooking.cooking = true;
    ROUNDTRIP("parametric_surface", bytes, 4U, cooking);
}

void test_other_structural_codecs() {
    PluginAssetContext context;
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 1);
        bytes.insert(bytes.end(), {0x77});
        ROUNDTRIP("cine_assembly_schema", bytes, 4U, context);
    }
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 2);
        put_name_ref(bytes, 4, 0);
        put_name_ref(bytes, 5, 1);
        put_i32(bytes, 0);
        ROUNDTRIP("curve_expressions_data_asset", bytes, 24U, context);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("curve_expressions_data_asset", context,
                                                  span_of(bytes));
        CHECK(decoded.has_value() && decoded->find("NamedConstant[1]") != nullptr &&
              decoded->find("ExpressionMapCount")->integer == 0);
        std::vector<std::uint8_t> truncated;
        put_i32(truncated, 1);
        truncated.insert(truncated.end(), 4U, 0U);
        CHECK(!libuasset::decode_plugin_asset_part_a("curve_expressions_data_asset", context,
                                                     span_of(truncated)));
    }
    {
        std::vector<std::uint8_t> bytes;
        put_u64(bytes, 4);
        bytes.insert(bytes.end(), {1, 2, 3, 4, 5});
        ROUNDTRIP("nne_model_test_data", bytes, 8U, context);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("nne_model_test_data", context, span_of(bytes));
        CHECK(decoded.has_value() && decoded->find("DataSize") != nullptr &&
              decoded->find("DataSize")->integer == 4);
        std::vector<std::uint8_t> truncated;
        put_u64(truncated, 100);
        CHECK(!libuasset::decode_plugin_asset_part_a("nne_model_test_data", context,
                                                     span_of(truncated)));
    }
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 2);
        bytes.insert(bytes.end(), {0xAB, 0xCD});
        ROUNDTRIP("uaf_anim_graph", bytes, 4U, context);
    }
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 5); // ClipIDNumber
        put_i32(bytes, 0); // frame count
        bytes.insert(bytes.end(), {0x55});
        ROUNDTRIP("particle_system_replay", bytes, 8U, context);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("particle_system_replay", context,
                                                  span_of(bytes));
        CHECK(decoded.has_value() && decoded->find("ClipIDNumber")->integer == 5);
    }
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 1);
        bytes.insert(bytes.end(), {0x01});
        ROUNDTRIP("niagara_system", bytes, 4U, context);
    }
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 3);
        bytes.insert(bytes.end(), {0x01, 0x02});
        ROUNDTRIP("pcg_metadata", bytes, 4U, context);
    }
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 1);
        bytes.insert(bytes.end(), 24U, 0x5A);
        ROUNDTRIP("pcg_landscape_cache", bytes, 4U, context);
        std::vector<std::uint8_t> short_tail;
        put_i32(short_tail, 2);
        short_tail.insert(short_tail.end(), 24U, 0x5A);
        CHECK(!libuasset::decode_plugin_asset_part_a("pcg_landscape_cache", context,
                                                     span_of(short_tail)));
    }
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 4);
        bytes.insert(bytes.end(), {0x01});
        ROUNDTRIP("pcg_point_array", bytes, 4U, context);
    }
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 12); // DirtyGeneration
        put_i32(bytes, 1);  // NumEntries (>= 16 bytes each required)
        bytes.insert(bytes.end(), 16U, 0x22);
        ROUNDTRIP("pcg_source_data_container", bytes, 8U, context);
        std::vector<std::uint8_t> short_tail;
        put_i32(short_tail, 0);
        put_i32(short_tail, 1);
        CHECK(!libuasset::decode_plugin_asset_part_a("pcg_source_data_container", context,
                                                     span_of(short_tail)));
    }
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 10);
        put_i32(bytes, 20);
        put_i32(bytes, 4);
        put_i32(bytes, 100);
        bytes.insert(bytes.end(), {0x0F});
        ROUNDTRIP("metahuman_model_data_container", bytes, 16U, context);
    }
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 2);
        bytes.insert(bytes.end(), {0xAA});
        ROUNDTRIP("frame_animation_data", bytes, 4U, context);
    }
}

void test_gaussian_splat_format() {
    std::vector<std::uint8_t> bytes;
    put_i32(bytes, 1024);
    put_i32(bytes, 3);
    put_i32(bytes, 2);
    bytes.insert(bytes.end(), {0x9A, 0xBC});
    PluginAssetContext modern;
    ROUNDTRIP("gaussian_splat_format", bytes, 12U, modern);

    PluginAssetContext legacy;
    legacy.has_gate_version[0] = true;
    legacy.gate_version[0] = 0; // < RuntimeSHDegree=1, SHDegree derived
    std::vector<std::uint8_t> legacy_bytes;
    put_i32(legacy_bytes, 512);
    put_i32(legacy_bytes, 0);
    legacy_bytes.insert(legacy_bytes.end(), {0xEE});
    ROUNDTRIP("gaussian_splat_format", legacy_bytes, 8U, legacy);
    const libuasset::ValueResult<PluginDecodedPayload> decoded =
        libuasset::decode_plugin_asset_part_a("gaussian_splat_format", legacy,
                                              span_of(legacy_bytes));
    CHECK(decoded.has_value() && decoded->find("SHDegree") == nullptr &&
          decoded->find("NumSplats")->integer == 512);
}

void test_interchange_structs() {
    PluginAssetContext context;
    {
        std::vector<std::uint8_t> bytes;
        put_u8(bytes, 1); // InterpMode
        put_u8(bytes, 2); // TangentMode
        put_u8(bytes, 3); // TangentWeightMode
        put_f32(bytes, 0.5F);
        put_f32(bytes, 1.5F);
        put_f32(bytes, 2.5F);
        put_f32(bytes, 3.5F);
        put_f32(bytes, 4.5F);
        put_f32(bytes, 5.5F);
        bytes.insert(bytes.end(), {0x7F});
        ROUNDTRIP("interchange_curve_key", bytes, 27U, context);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("interchange_curve_key", context, span_of(bytes));
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->find("InterpMode")->integer == 1);
            CHECK(decoded->find("TangentWeightMode")->integer == 3);
            CHECK(decoded->find("Time")->real == 0.5);
            CHECK(decoded->find("LeaveTangentWeight")->real == 5.5);
        }
        std::vector<std::uint8_t> truncated(10U, 0U);
        CHECK(!libuasset::decode_plugin_asset_part_a("interchange_curve_key", context,
                                                     span_of(truncated)));
    }
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 0); // Keys
        put_fstring(bytes, "Channel");
        bytes.insert(bytes.end(), {0x11});
        ROUNDTRIP("interchange_curve", bytes, 16U, context);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("interchange_curve", context, span_of(bytes));
        CHECK(decoded.has_value() && decoded->find("ChannelName") != nullptr &&
              decoded->find("ChannelName")->text == "Channel");
        std::vector<std::uint8_t> bad_count;
        put_i32(bad_count, 5); // requires 5*27 = 135 bytes
        CHECK(!libuasset::decode_plugin_asset_part_a("interchange_curve", context,
                                                     span_of(bad_count)));
    }
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 2);
        bytes.insert(bytes.end(), {0x01});
        ROUNDTRIP("interchange_step_curve", bytes, 4U, context);
    }
}

void test_byte_swap_and_mutation() {
    PluginAssetContext swapped;
    swapped.swapped = true;
    std::vector<std::uint8_t> bytes;
    /* Swapped int32 for bCooked=1 and NumClothCollections=0x00010203. */
    bytes.insert(bytes.end(), {0x00, 0x00, 0x00, 0x01});
    bytes.insert(bytes.end(), {0x00, 0x01, 0x02, 0x03});
    bytes.insert(bytes.end(), {0x99});
    ROUNDTRIP("chaos_cloth_asset", bytes, 8U, swapped);
    const libuasset::ValueResult<PluginDecodedPayload> decoded =
        libuasset::decode_plugin_asset_part_a("chaos_cloth_asset", swapped, span_of(bytes));
    CHECK(decoded.has_value() && decoded->find("bCooked")->integer == 1 &&
          decoded->find("NumClothCollections")->integer == 0x00010203);

    PluginAssetContext context;
    std::vector<std::uint8_t> original;
    put_i32(original, 0);
    put_i32(original, 1);
    original.insert(original.end(), {0x01});
    const libuasset::ValueResult<PluginDecodedPayload> base =
        libuasset::decode_plugin_asset_part_a("chaos_cloth_asset", context, span_of(original));
    CHECK(base.has_value());
    if (base) {
        PluginDecodedPayload mutated = *base;
        for (PluginDecodedPayload::ScalarField& field : mutated.fields) {
            if (field.name == "NumClothCollections") {
                field.integer = 2;
            }
        }
        std::vector<std::uint8_t> tail(original.begin() + 8, original.end());
        const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
            libuasset::encode_plugin_asset_part_a("chaos_cloth_asset", context, mutated,
                                                  span_of(tail));
        CHECK(encoded.has_value());
        if (encoded) {
            std::vector<std::uint8_t> expected;
            put_i32(expected, 0);
            put_i32(expected, 2);
            expected.insert(expected.end(), {0x01});
            CHECK(*encoded == expected);
        }
        /* Missing field and mismatched opaque length fail closed. */
        PluginDecodedPayload missing;
        CHECK(!libuasset::encode_plugin_asset_part_a("chaos_cloth_asset", context, missing,
                                                     span_of(tail)));
        PluginDecodedPayload out_of_range = *base;
        for (PluginDecodedPayload::ScalarField& field : out_of_range.fields) {
            if (field.name == "NumClothCollections") {
                field.integer = 0x7FFFFFFF;
            }
        }
        std::vector<std::uint8_t> no_tail;
        CHECK(!libuasset::encode_plugin_asset_part_a("chaos_cloth_asset", context, out_of_range,
                                                     span_of(no_tail)));
        CHECK(!libuasset::encode_plugin_asset_part_a("not_a_codec", context, *base, span_of(tail)));
    }
    CHECK(!libuasset::decode_plugin_asset_part_a("not_a_codec", context, span_of(original)));
}

void test_nested_codecs() {
    PluginAssetContext context;
    /* §7.2 FFramingZone: four doubles in exact order. */
    {
        std::vector<std::uint8_t> bytes;
        put_f64(bytes, -0.1);
        put_f64(bytes, 0.2);
        put_f64(bytes, 0.8);
        put_f64(bytes, -0.2);
        ROUNDTRIP("framing_zone", bytes, 32U, context);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("framing_zone", context, span_of(bytes));
        CHECK(decoded.has_value() && decoded->find("FramingZone.LeftBound")->real == -0.1 &&
              decoded->find("FramingZone.BottomBound")->real == -0.2);
        std::vector<std::uint8_t> truncated(16U, 0U);
        CHECK(!libuasset::decode_plugin_asset_part_a("framing_zone", context, span_of(truncated)));
        PluginAssetContext swapped;
        swapped.swapped = true;
        std::vector<std::uint8_t> swapped_bytes;
        put_f64(swapped_bytes, -0.1);
        put_f64(swapped_bytes, 0.2);
        put_f64(swapped_bytes, 0.8);
        put_f64(swapped_bytes, -0.2);
        ROUNDTRIP("framing_zone", swapped_bytes, 32U, swapped);
    }
    /* §7.2 FCameraVariableTable: Capacity/Used header + opaque Memory/Entries. */
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 8);
        put_i32(bytes, 3);
        bytes.insert(bytes.end(), 24U, 0x5E);
        ROUNDTRIP("camera_variable_table", bytes, 8U, context);
        std::vector<std::uint8_t> invalid;
        put_i32(invalid, 2);
        put_i32(invalid, 3);
        CHECK(!libuasset::decode_plugin_asset_part_a("camera_variable_table", context,
                                                     span_of(invalid)));
    }
    /* §8.3 CAD import strip flags with the FixSerializationOfBulkAndExtraData gate. */
    {
        std::vector<std::uint8_t> bytes = {0x00, 0x00, 0xAA};
        ROUNDTRIP("cad_import_data", bytes, 2U, context);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("cad_import_data", context, span_of(bytes));
        CHECK(decoded.has_value() && decoded->find("GlobalStripFlags")->integer == 0);
        PluginAssetContext old;
        old.has_gate_version[0] = true;
        old.gate_version[0] = 0;
        ROUNDTRIP("cad_import_data", bytes, 0U, old);
        std::vector<std::uint8_t> truncated = {0x00};
        CHECK(
            !libuasset::decode_plugin_asset_part_a("cad_import_data", context, span_of(truncated)));
    }
    /* §8.4 ULidarPointCloud with version >13 BodySetup, import path and octree. */
    {
        PluginAssetContext v20;
        v20.has_gate_version[0] = true;
        v20.gate_version[0] = 20;
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 7); // BodySetup
        put_fstring(bytes, "cloud.las");
        put_bool32(bytes, true);
        bytes.insert(bytes.end(), {0xCA, 0xFE});
        ROUNDTRIP("lidar_point_cloud", bytes, 4U + 14U + 4U, v20);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("lidar_point_cloud", v20, span_of(bytes));
        CHECK(decoded.has_value() && decoded->find("BodySetup")->integer == 7 &&
              decoded->find("ImportFilePath")->text == "cloud.las" &&
              decoded->find("bValidOctree")->integer == 1);
        PluginAssetContext v13;
        v13.has_gate_version[0] = true;
        v13.gate_version[0] = 13;
        std::vector<std::uint8_t> old_bytes;
        put_fstring(old_bytes, "");
        put_bool32(old_bytes, false);
        ROUNDTRIP("lidar_point_cloud", old_bytes, 8U, v13); // 4-byte empty + 4-byte bool
        std::vector<std::uint8_t> truncated(4U, 0U);
        CHECK(!libuasset::decode_plugin_asset_part_a("lidar_point_cloud", v20, span_of(truncated)));
    }
    /* §8.4 ASCII import settings gates. */
    {
        PluginAssetContext modern;
        modern.has_gate_version[0] = true;
        modern.gate_version[0] = 18;
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 2);
        put_fstring(bytes, ",");
        put_i32(bytes, 0);
        bytes.insert(bytes.end(), {0x77});
        ROUNDTRIP("lidar_import_settings_ascii", bytes, 4U + 6U + 4U, modern);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("lidar_import_settings_ascii", modern,
                                                  span_of(bytes));
        CHECK(decoded.has_value() && decoded->find("LinesToSkip")->integer == 2 &&
              decoded->find("Delimiter")->text == ",");

        PluginAssetContext mid;
        mid.has_gate_version[0] = true;
        mid.gate_version[0] = 10;
        std::vector<std::uint8_t> mid_bytes;
        put_i32(mid_bytes, 1);
        ROUNDTRIP("lidar_import_settings_ascii", mid_bytes, 4U, mid);

        PluginAssetContext old;
        old.has_gate_version[0] = true;
        old.gate_version[0] = 9;
        std::vector<std::uint8_t> old_bytes = {0x11, 0x22};
        ROUNDTRIP("lidar_import_settings_ascii", old_bytes, 0U, old);
    }
    /* §9.1 UAvaPlaybackNode strip-flag gate. */
    {
        std::vector<std::uint8_t> bytes = {0x00, 0x00};
        put_i32(bytes, 42);
        bytes.push_back(0xEE);
        ROUNDTRIP("ava_playback_node", bytes, 6U, context);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("ava_playback_node", context, span_of(bytes));
        CHECK(decoded.has_value() && decoded->find("GraphNode")->integer == 42);
        std::vector<std::uint8_t> stripped = {0x01, 0x00, 0xEE};
        ROUNDTRIP("ava_playback_node", stripped, 2U, context);
        std::vector<std::uint8_t> truncated = {0x00};
        CHECK(!libuasset::decode_plugin_asset_part_a("ava_playback_node", context,
                                                     span_of(truncated)));
    }
    /* §9.1 UCineAssembly JSON FString. */
    {
        std::vector<std::uint8_t> bytes;
        put_fstring(bytes, "{\"Name\":\"A\"}");
        bytes.push_back(0xFF);
        ROUNDTRIP("cine_assembly", bytes, 17U, context);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("cine_assembly", context, span_of(bytes));
        CHECK(decoded.has_value() && decoded->find("JsonString")->text == "{\"Name\":\"A\"}");
    }
    /* §12.1 UMeshPartitionCollisionComponent gated bools. */
    {
        std::vector<std::uint8_t> bytes;
        put_bool32(bytes, true);
        put_bool32(bytes, false);
        bytes.push_back(0xA1);
        ROUNDTRIP("mesh_partition_collision_component", bytes, 8U, context);
        std::vector<std::uint8_t> no_collision;
        put_bool32(no_collision, false);
        ROUNDTRIP("mesh_partition_collision_component", no_collision, 4U, context);
        PluginAssetContext filtered;
        filtered.legacy = true;
        ROUNDTRIP("mesh_partition_collision_component", bytes, 0U, filtered);
        std::vector<std::uint8_t> missing_mesh;
        put_bool32(missing_mesh, true);
        CHECK(!libuasset::decode_plugin_asset_part_a("mesh_partition_collision_component", context,
                                                     span_of(missing_mesh)));
    }
    /* §12.1 UUAFAnimGraph legacy seek path. */
    {
        std::vector<std::uint8_t> bytes = {0x11, 0x22, 0x33};
        PluginAssetContext legacy;
        legacy.legacy = true;
        ROUNDTRIP("uaf_anim_graph", bytes, 0U, legacy);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("uaf_anim_graph", legacy, span_of(bytes));
        CHECK(decoded.has_value() && decoded->fields.empty());
    }
    /* §14.4 Niagara texture DI stream data and §13.4 common reference. */
    {
        std::vector<std::uint8_t> bytes;
        put_i32(bytes, 3);
        bytes.insert(bytes.end(), {1, 2, 3});
        ROUNDTRIP("niagara_di_stream_data", bytes, 4U, context);
        PluginAssetContext old;
        old.has_gate_version[0] = true;
        old.gate_version[0] = 0;
        ROUNDTRIP("niagara_di_stream_data", bytes, 0U, old);
        std::vector<std::uint8_t> truncated;
        put_i32(truncated, 10);
        CHECK(!libuasset::decode_plugin_asset_part_a("niagara_di_stream_data", context,
                                                     span_of(truncated)));
    }
    {
        std::vector<std::uint8_t> bytes;
        put_name_ref(bytes, 7, 1);
        put_i32(bytes, -3);
        ROUNDTRIP("niagara_variable_common_reference", bytes, 12U, context);
        const libuasset::ValueResult<PluginDecodedPayload> decoded =
            libuasset::decode_plugin_asset_part_a("niagara_variable_common_reference", context,
                                                  span_of(bytes));
        CHECK(decoded.has_value() && decoded->find("Name") != nullptr &&
              decoded->find("UnderlyingType")->integer == -3);
    }
    /* §16 UGaussianSplat editor float vs runtime struct paths. */
    {
        std::vector<std::uint8_t> editor;
        put_i32(editor, 128);
        put_i32(editor, 2);
        editor.push_back(0x42);
        PluginAssetContext editor_ctx;
        editor_ctx.legacy = true;
        ROUNDTRIP("gaussian_splat_object", editor, 8U, editor_ctx);
        std::vector<std::uint8_t> runtime;
        put_i32(runtime, 9);
        runtime.push_back(0x99);
        ROUNDTRIP("gaussian_splat_object", runtime, 4U, context);
        std::vector<std::uint8_t> null_runtime;
        put_i32(null_runtime, 0);
        ROUNDTRIP("gaussian_splat_object", null_runtime, 4U, context);
    }
    /* §3.5 UChaosOutfitAsset gated bCooked prefix. */
    {
        std::vector<std::uint8_t> bytes;
        put_bool32(bytes, true);
        bytes.push_back(0x5A);
        ROUNDTRIP("chaos_outfit_asset", bytes, 4U, context);
        PluginAssetContext closed;
        closed.legacy = true;
        ROUNDTRIP("chaos_outfit_asset", bytes, 0U, closed);
    }
}

void test_c_api() {
    const std::uint8_t data[] = {1, 0, 0, 0, 3, 0, 0, 0, 0xDE, 0xAD};
    uasset_plugin_asset_context context{};
    context.struct_size = sizeof(context);
    context.has_gate_version[0] = 0;
    uasset_plugin_asset_payload* payload = nullptr;
    uasset_plugin_asset_tail_info tail{};
    CHECK(uasset_plugin_asset_decode("UAFAnimGraph", &context, data, 8U, &payload, &tail,
                                     nullptr) == UASSET_OK);
    CHECK(payload != nullptr);
    if (payload != nullptr) {
        CHECK(tail.offset == 4U && tail.opaque_required == 1U);
        CHECK(uasset_plugin_asset_payload_field_count(payload) == 1U);
        uasset_plugin_asset_field_info field{};
        CHECK(uasset_plugin_asset_payload_get_field(payload, 0U, &field, nullptr) == UASSET_OK);
        CHECK(field.struct_size == sizeof(field) &&
              std::strcmp(field.name, "SharedDataArchiveBufferSize") == 0 && field.integer == 1);
        CHECK(uasset_plugin_asset_payload_get_field(payload, 1U, &field, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_plugin_asset_payload_set_integer_field(payload, "Missing", 1, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_plugin_asset_context bad_context{};
        bad_context.struct_size = 1U;
        std::uint8_t* out_data = nullptr;
        std::size_t out_size = 0U;
        CHECK(uasset_plugin_asset_encode("UAFAnimGraph", &bad_context, payload, nullptr, 0U,
                                         &out_data, &out_size,
                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        char path[64] = {0};
        CHECK(uasset_plugin_asset_payload_get_class_path(payload, path, sizeof(path), nullptr) ==
              UASSET_OK);
        CHECK(std::strcmp(path, "UAFAnimGraph") == 0);
        uasset_plugin_asset_payload_release(payload);
    }
    uasset_plugin_asset_payload_release(nullptr);

    /* Demonstrate malformed input and argument guards. */
    CHECK(uasset_plugin_asset_decode("UAFAnimGraph", &context, data, 2U, &payload, &tail,
                                     nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_plugin_asset_decode("NotAClass", &context, data, sizeof(data), &payload, &tail,
                                     nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_plugin_asset_decode(nullptr, &context, data, sizeof(data), &payload, &tail,
                                     nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_plugin_asset_context bad_context{};
    bad_context.struct_size = 1U;
    CHECK(uasset_plugin_asset_decode("UAFAnimGraph", &bad_context, data, sizeof(data), &payload,
                                     &tail, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_plugin_asset_inspection inspection{};
    CHECK(uasset_plugin_asset_inspect("UAFAnimGraph", &bad_context, data, sizeof(data), &inspection,
                                      &tail, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_plugin_asset_validate("UAFAnimGraph", &bad_context, data, sizeof(data), &tail,
                                       nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_classification();
    test_chaos_cloth_asset();
    test_ocio_shader_maps();
    test_ei_user_settings();
    test_dataprep_bindings();
    test_parametric_surface();
    test_other_structural_codecs();
    test_gaussian_splat_format();
    test_interchange_structs();
    test_byte_swap_and_mutation();
    test_nested_codecs();
    test_c_api();
    if (GFailures == 0) {
        std::printf("[PASS] unit.assets.plugin_asset_serializers_part_a\n");
        return 0;
    }
    return 1;
}
