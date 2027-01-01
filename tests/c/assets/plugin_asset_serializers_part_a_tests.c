// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/plugin_assets.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++g_failures;                                                                          \
        }                                                                                          \
    } while (0)

static void put_le32(uint8_t* out, uint32_t value) {
    for (unsigned shift = 0; shift < 32U; shift += 8U) {
        out[shift / 8U] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

static void test_classify(void) {
    uasset_plugin_asset_class_info info;
    memset(&info, 0x5A, sizeof(info));
    CHECK(uasset_plugin_asset_classify("/Script/Niagara.NiagaraSystem", &info, NULL) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.capability == UASSET_PLUGIN_CAPABILITY_NATIVE_PAYLOAD);
    CHECK(info.is_struct == 0U && info.calls_super == 1U && info.stamps_custom_version == 1U);
    CHECK(info.has_payload_layout == 1U && info.has_opaque_data == 1U && info.is_part_a == 1U);
    CHECK(info.gate_count == 1U);

    memset(&info, 0, sizeof(info));
    CHECK(uasset_plugin_asset_classify("InterchangeCurve", &info, NULL) == UASSET_OK);
    CHECK(info.capability == UASSET_PLUGIN_CAPABILITY_STRUCTURED && info.is_struct == 1U);
    CHECK(info.has_payload_layout == 1U);

    memset(&info, 0, sizeof(info));
    CHECK(uasset_plugin_asset_classify("UnknownPluginClass", &info, NULL) == UASSET_OK);
    CHECK(info.capability == UASSET_PLUGIN_CAPABILITY_UNKNOWN && info.has_payload_layout == 0U);

    CHECK(uasset_plugin_asset_classify(NULL, &info, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_plugin_asset_classify("PaperSprite", NULL, NULL) == UASSET_ERROR_INVALID_ARGUMENT);

    /* Native payload classes without an exact typed layout expose classification only. */
    {
        const char* const classification_only[] = {"ChaosClothAssetBase", "ChaosOutfit",
                                                   "MetaHumanPerformance"};
        const uint8_t bytes[2] = {0x11U, 0x22U};
        uasset_plugin_asset_payload* payload = NULL;
        uasset_plugin_asset_tail_info tail;
        uasset_plugin_asset_inspection inspection;
        size_t index;
        for (index = 0U; index < sizeof(classification_only) / sizeof(classification_only[0]);
             ++index) {
            memset(&info, 0, sizeof(info));
            CHECK(uasset_plugin_asset_classify(classification_only[index], &info, NULL) ==
                  UASSET_OK);
            CHECK(info.capability == UASSET_PLUGIN_CAPABILITY_NATIVE_PAYLOAD &&
                  info.has_payload_layout == 0U);
            CHECK(uasset_plugin_asset_decode(classification_only[index], NULL, bytes, sizeof(bytes),
                                             &payload, &tail,
                                             NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(uasset_plugin_asset_validate(classification_only[index], NULL, bytes,
                                               sizeof(bytes), &tail,
                                               NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
            memset(&inspection, 0, sizeof(inspection));
            CHECK(uasset_plugin_asset_inspect(classification_only[index], NULL, bytes,
                                              sizeof(bytes), &inspection, &tail,
                                              NULL) == UASSET_OK);
            CHECK(inspection.has_typed_payload == 0U && inspection.field_count == 0U &&
                  inspection.capability == UASSET_PLUGIN_CAPABILITY_NATIVE_PAYLOAD);
            CHECK(tail.offset == 0U && tail.size == sizeof(bytes));
        }
    }
}

static void test_roundtrip_and_fields(void) {
    /* UAFAnimGraph: int32 SharedDataArchiveBufferSize=2, then 2 opaque bytes. */
    uint8_t input[6] = {0};
    put_le32(input, 2U);
    input[4] = 0xABU;
    input[5] = 0xCDU;
    uasset_plugin_asset_context context;
    memset(&context, 0, sizeof(context));
    context.struct_size = sizeof(context);
    uasset_plugin_asset_payload* payload = NULL;
    uasset_plugin_asset_tail_info tail;
    memset(&tail, 0x33, sizeof(tail));
    CHECK(uasset_plugin_asset_decode("UAFAnimGraph", &context, input, sizeof(input), &payload,
                                     &tail, NULL) == UASSET_OK);
    CHECK(payload != NULL);
    CHECK(tail.offset == 4U && tail.size == 2U && tail.opaque_required == 1U);
    if (payload == NULL) {
        return;
    }
    CHECK(uasset_plugin_asset_payload_field_count(payload) == 1U);
    uasset_plugin_asset_field_info field;
    memset(&field, 0, sizeof(field));
    CHECK(uasset_plugin_asset_payload_get_field(payload, 0U, &field, NULL) == UASSET_OK);
    CHECK(field.struct_size == sizeof(field) && field.kind == UASSET_PLUGIN_FIELD_INTEGER &&
          field.integer == 2 && strcmp(field.name, "SharedDataArchiveBufferSize") == 0);
    CHECK(uasset_plugin_asset_payload_get_field(payload, 1U, &field, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_plugin_asset_payload_get_field(NULL, 0U, &field, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    /* Unmodified encode yields identical bytes plus opaque tail. */
    uint8_t* output = NULL;
    size_t output_size = 0U;
    CHECK(uasset_plugin_asset_encode("UAFAnimGraph", &context, payload, input + 4, 2U, &output,
                                     &output_size, NULL) == UASSET_OK);
    CHECK(output != NULL && output_size == sizeof(input) &&
          memcmp(output, input, sizeof(input)) == 0);
    uasset_buffer_release(output);

    /* Mutate the size field and gated tail => new prefix and preserved tail bytes. */
    CHECK(uasset_plugin_asset_payload_set_integer_field(payload, "SharedDataArchiveBufferSize", 1,
                                                        NULL) == UASSET_OK);
    uint8_t mutated_tail[3] = {0x01, 0x02, 0x03};
    output = NULL;
    output_size = 0U;
    CHECK(uasset_plugin_asset_encode("UAFAnimGraph", &context, payload, mutated_tail,
                                     sizeof(mutated_tail), &output, &output_size,
                                     NULL) == UASSET_OK);
    uint8_t expected[7] = {0};
    put_le32(expected, 1U);
    memcpy(expected + 4, mutated_tail, 3U);
    CHECK(output != NULL && output_size == sizeof(expected) &&
          memcmp(output, expected, sizeof(expected)) == 0);
    uasset_buffer_release(output);

    /* Tail shorter than the declared framed length is rejected. */
    CHECK(uasset_plugin_asset_encode("UAFAnimGraph", &context, payload, mutated_tail, 0U, &output,
                                     &output_size, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_plugin_asset_encode("UAFAnimGraph", &context, NULL, mutated_tail,
                                     sizeof(mutated_tail), &output, &output_size,
                                     NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_plugin_asset_encode("NotAClass", &context, payload, mutated_tail,
                                     sizeof(mutated_tail), &output, &output_size,
                                     NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);

    char path[64];
    CHECK(uasset_plugin_asset_payload_get_class_path(payload, path, sizeof(path), NULL) ==
          UASSET_OK);
    CHECK(strcmp(path, "UAFAnimGraph") == 0);
    CHECK(uasset_plugin_asset_payload_get_class_path(payload, path, 4U, NULL) == UASSET_OK);
    CHECK(path[3] == '\0');
    CHECK(uasset_plugin_asset_payload_get_class_path(NULL, path, sizeof(path), NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_plugin_asset_payload_release(payload);
    uasset_plugin_asset_payload_release(NULL);
}

static void test_truncated_and_validate(void) {
    uint8_t input[8] = {0};
    put_le32(input, 0U);
    put_le32(input, 1U); /* NumClothCollections=1 */
    uasset_plugin_asset_context context;
    memset(&context, 0, sizeof(context));
    uasset_plugin_asset_tail_info tail;
    CHECK(uasset_plugin_asset_validate("ChaosClothAsset", &context, input, sizeof(input), &tail,
                                       NULL) == UASSET_OK);
    CHECK(tail.offset == 8U && tail.size == 0U && tail.opaque_required == 1U);

    uint8_t truncated[3] = {0};
    CHECK(uasset_plugin_asset_validate("ChaosClothAsset", &context, truncated, sizeof(truncated),
                                       &tail, NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);

    /* Byte-swapped decode picks up the swapped integer without erroring. */
    uint8_t swapped_bytes[8] = {0, 0, 0, 1, 0, 0, 0, 2};
    uasset_plugin_asset_context swapped;
    memset(&swapped, 0, sizeof(swapped));
    swapped.swapped = 1U;
    uasset_plugin_asset_payload* payload = NULL;
    CHECK(uasset_plugin_asset_decode("ChaosClothAsset", &swapped, swapped_bytes,
                                     sizeof(swapped_bytes), &payload, &tail, NULL) == UASSET_OK);
    if (payload != NULL) {
        uasset_plugin_asset_field_info field;
        CHECK(uasset_plugin_asset_payload_get_field(payload, 1U, &field, NULL) == UASSET_OK);
        CHECK(field.integer == 2);
        uasset_plugin_asset_payload_release(payload);
    }

    /* Stateless inspection reports capability, field count and tail bounds. */
    uasset_plugin_asset_inspection inspection;
    memset(&inspection, 0x11, sizeof(inspection));
    memset(&tail, 0x22, sizeof(tail));
    CHECK(uasset_plugin_asset_inspect("ChaosClothAsset", &context, input, sizeof(input),
                                      &inspection, &tail, NULL) == UASSET_OK);
    CHECK(inspection.struct_size == sizeof(inspection) &&
          inspection.capability == UASSET_PLUGIN_CAPABILITY_NATIVE_PAYLOAD &&
          inspection.field_count == 2U && inspection.has_typed_payload == 1U);
    CHECK(tail.offset == 8U && tail.size == 0U && tail.opaque_required == 1U);
    memset(&inspection, 0, sizeof(inspection));
    CHECK(uasset_plugin_asset_inspect("PaperSprite", &context, input, sizeof(input), &inspection,
                                      &tail, NULL) == UASSET_OK);
    CHECK(inspection.capability == UASSET_PLUGIN_CAPABILITY_MIGRATION_ONLY &&
          inspection.has_typed_payload == 0U && inspection.field_count == 0U);
    CHECK(tail.size == sizeof(input));
    CHECK(uasset_plugin_asset_inspect("ChaosClothAsset", &context, truncated, sizeof(truncated),
                                      &inspection, &tail,
                                      NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_plugin_asset_inspect(NULL, &context, input, sizeof(input), &inspection, &tail,
                                      NULL) == UASSET_ERROR_INVALID_ARGUMENT);

    /* Invalid context struct_size and NULL arguments are rejected. */
    uasset_plugin_asset_context bad;
    memset(&bad, 0, sizeof(bad));
    bad.struct_size = 1U;
    CHECK(uasset_plugin_asset_validate("ChaosClothAsset", &bad, input, sizeof(input), &tail,
                                       NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    {
        uasset_plugin_asset_payload* bad_payload = NULL;
        CHECK(uasset_plugin_asset_decode("ChaosClothAsset", &bad, input, sizeof(input),
                                         &bad_payload, &tail,
                                         NULL) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_plugin_asset_inspect("ChaosClothAsset", &bad, input, sizeof(input),
                                          &inspection, &tail,
                                          NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    }
    CHECK(uasset_plugin_asset_validate(NULL, &context, input, sizeof(input), &tail, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_plugin_asset_validate("ChaosClothAsset", &context, NULL, 1U, &tail, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_plugin_asset_validate("PaperSprite", &context, input, sizeof(input), &tail,
                                       NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
}

static void test_structured_fields(void) {
    /* InterchangeCurveKey: 3 enum bytes and 6 float LE values. */
    uint8_t key[27] = {0};
    key[0] = 1U;
    key[1] = 2U;
    key[2] = 3U;
    put_le32(key + 3, 0x3F000000U); /* 0.5f */
    put_le32(key + 7, 0x3FC00000U); /* 1.5f */
    uasset_plugin_asset_context context;
    memset(&context, 0, sizeof(context));
    uasset_plugin_asset_payload* payload = NULL;
    uasset_plugin_asset_tail_info tail;
    CHECK(uasset_plugin_asset_decode("InterchangeCurveKey", &context, key, sizeof(key), &payload,
                                     &tail, NULL) == UASSET_OK);
    if (payload != NULL) {
        CHECK(uasset_plugin_asset_payload_field_count(payload) == 9U);
        uasset_plugin_asset_field_info field;
        CHECK(uasset_plugin_asset_payload_get_field(payload, 0U, &field, NULL) == UASSET_OK);
        CHECK(strcmp(field.name, "InterpMode") == 0 && field.integer == 1);
        CHECK(uasset_plugin_asset_payload_get_field(payload, 3U, &field, NULL) == UASSET_OK);
        CHECK(strcmp(field.name, "Time") == 0 && field.kind == UASSET_PLUGIN_FIELD_REAL &&
              field.real == 0.5);
        CHECK(uasset_plugin_asset_payload_get_field(payload, 4U, &field, NULL) == UASSET_OK);
        CHECK(strcmp(field.name, "Value") == 0 && field.real == 1.5);
        uasset_plugin_asset_payload_release(payload);
        payload = NULL;
    }
    uint8_t truncated[12] = {0};
    CHECK(uasset_plugin_asset_validate("InterchangeCurveKey", &context, truncated,
                                       sizeof(truncated), &tail,
                                       NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);

    /* InterchangeCurve carries KeysCount plus ChannelName FString. */
    uint8_t curve[4 + 4 + 3 + 1] = {0};
    put_le32(curve, 0U);     /* KeysCount */
    put_le32(curve + 4, 3U); /* FString length including NUL */
    curve[8] = 'O';
    curve[9] = 'K';
    curve[10] = 0U;
    curve[11] = 0x77U; /* opaque trailing byte */
    CHECK(uasset_plugin_asset_decode("InterchangeCurve", &context, curve, sizeof(curve), &payload,
                                     &tail, NULL) == UASSET_OK);
    if (payload != NULL) {
        uasset_plugin_asset_field_info field;
        CHECK(uasset_plugin_asset_payload_get_field(payload, 1U, &field, NULL) == UASSET_OK);
        CHECK(strcmp(field.name, "ChannelName") == 0 && field.kind == UASSET_PLUGIN_FIELD_TEXT &&
              strcmp(field.text, "OK") == 0);
        CHECK(uasset_plugin_asset_payload_set_text_field(payload, "ChannelName", "Hi", NULL) ==
              UASSET_OK);
        CHECK(uasset_plugin_asset_payload_set_text_field(payload, "Missing", "Hi", NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_plugin_asset_payload_release(payload);
        payload = NULL;
    }
}

static void put_le64(uint8_t* out, uint64_t value) {
    for (unsigned shift = 0; shift < 64U; shift += 8U) {
        out[shift / 8U] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

static void test_nested_payloads(void) {
    uasset_plugin_asset_context context;
    memset(&context, 0, sizeof(context));
    context.struct_size = sizeof(context);

    /* FFramingZone: four native-endian doubles. */
    uint8_t zone[32] = {0};
    {
        const double values[4] = {-0.25, 0.5, 0.75, -0.125};
        for (unsigned index = 0; index < 4U; ++index) {
            uint64_t bits = 0;
            memcpy(&bits, &values[index], sizeof(bits));
            put_le64(zone + index * 8U, bits);
        }
    }
    uasset_plugin_asset_payload* payload = NULL;
    uasset_plugin_asset_tail_info tail;
    CHECK(uasset_plugin_asset_decode("FramingZone", &context, zone, sizeof(zone), &payload, &tail,
                                     NULL) == UASSET_OK);
    if (payload != NULL) {
        uasset_plugin_asset_field_info field;
        CHECK(uasset_plugin_asset_payload_field_count(payload) == 4U);
        CHECK(uasset_plugin_asset_payload_get_field(payload, 3U, &field, NULL) == UASSET_OK);
        CHECK(strcmp(field.name, "FramingZone.BottomBound") == 0 &&
              field.kind == UASSET_PLUGIN_FIELD_REAL && field.real == -0.125);
        uasset_plugin_asset_payload_release(payload);
        payload = NULL;
    }

    /* UDataprepParameterizationBindings: one parameter, one object, one binding. */
    uint8_t bindings[4 + 12 + 4 + 8 + 4 + 1] = {0};
    memset(bindings, 0, sizeof(bindings));
    put_le32(bindings, 1U);      /* NumParameters */
    put_le32(bindings + 4, 9U);  /* FName ParameterName index */
    put_le32(bindings + 8, 0U);  /* FName number */
    put_le32(bindings + 12, 2U); /* NumBindings */
    put_le32(bindings + 16, 1U); /* NumBoundObjects */
    put_le32(bindings + 20, 4U); /* object reference */
    put_le32(bindings + 24, 1U); /* object bindings */
    put_le32(bindings + 28, 0U); /* NumBindings */
    bindings[32] = 0x5AU;
    CHECK(uasset_plugin_asset_decode("DataprepParameterizationBindings", &context, bindings,
                                     sizeof(bindings), &payload, &tail, NULL) == UASSET_OK);
    if (payload != NULL) {
        uasset_plugin_asset_field_info field;
        CHECK(tail.offset == 32U);
        CHECK(uasset_plugin_asset_payload_get_field(payload, 4U, &field, NULL) == UASSET_OK);
        CHECK(strcmp(field.name, "BoundObject[0].Object") == 0 && field.integer == 4);
        uasset_plugin_asset_payload_release(payload);
        payload = NULL;
    }

    /* UAvaPlaybackNode editor-data strip gate and GraphNode reference. */
    uint8_t ava[7] = {0x00, 0x00, 0x2A, 0x00, 0x00, 0x00, 0xEE};
    CHECK(uasset_plugin_asset_decode("AvaPlaybackNode", &context, ava, sizeof(ava), &payload, &tail,
                                     NULL) == UASSET_OK);
    if (payload != NULL) {
        uasset_plugin_asset_field_info field;
        CHECK(tail.offset == 6U);
        CHECK(uasset_plugin_asset_payload_get_field(payload, 2U, &field, NULL) == UASSET_OK);
        CHECK(strcmp(field.name, "GraphNode") == 0 && field.integer == 42);
        uasset_plugin_asset_payload_release(payload);
        payload = NULL;
    }
    uint8_t ava_stripped[3] = {0x01, 0x00, 0xEE};
    CHECK(uasset_plugin_asset_decode("AvaPlaybackNode", &context, ava_stripped,
                                     sizeof(ava_stripped), &payload, &tail, NULL) == UASSET_OK);
    if (payload != NULL) {
        CHECK(tail.offset == 2U && uasset_plugin_asset_payload_field_count(payload) == 2U);
        uasset_plugin_asset_payload_release(payload);
        payload = NULL;
    }
    CHECK(uasset_plugin_asset_decode("AvaPlaybackNode", &context, ava, 1U, &payload, &tail, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    /* ULidarPointCloud at version >13 decodes BodySetup before import path. */
    uasset_plugin_asset_context lidar_context = context;
    lidar_context.has_gate_version[0] = 1U;
    lidar_context.gate_version[0] = 20;
    uint8_t lidar[4 + 4 + 3 + 4 + 1] = {0};
    put_le32(lidar, 7U);     /* BodySetup */
    put_le32(lidar + 4, 0U); /* empty FString */
    put_le32(lidar + 8, 1U); /* bValidOctree */
    lidar[12] = 0xCA;
    CHECK(uasset_plugin_asset_decode("LidarPointCloud", &lidar_context, lidar, sizeof(lidar),
                                     &payload, &tail, NULL) == UASSET_OK);
    if (payload != NULL) {
        uasset_plugin_asset_field_info field;
        CHECK(tail.offset == 4U + 4U + 4U);
        CHECK(uasset_plugin_asset_payload_get_field(payload, 0U, &field, NULL) == UASSET_OK);
        CHECK(strcmp(field.name, "BodySetup") == 0 && field.integer == 7);
        uasset_plugin_asset_payload_release(payload);
        payload = NULL;
    }

    /* UGaussianSplat runtime null RuntimeStructType reports no required tail. */
    uint8_t no_runtime[4] = {0};
    CHECK(uasset_plugin_asset_decode("GaussianSplat", &context, no_runtime, sizeof(no_runtime),
                                     &payload, &tail, NULL) == UASSET_OK);
    if (payload != NULL) {
        CHECK(tail.offset == 4U && tail.size == 0U && tail.opaque_required == 0U);
        uasset_plugin_asset_payload_release(payload);
        payload = NULL;
    }
}

int main(void) {
    test_classify();
    test_roundtrip_and_fields();
    test_truncated_and_validate();
    test_structured_fields();
    test_nested_payloads();
    if (g_failures == 0) {
        printf("[PASS] integration.c.assets.plugin_asset_serializers_part_a\n");
        return 0;
    }
    return 1;
}
