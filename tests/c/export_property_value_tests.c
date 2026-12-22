#include <libuasset/libuasset_object_properties.h>
#include <libuasset/libuasset_scalar_property.h>

#include "support/property_value_fixture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    GCountName = PV_FIRST, GIntType, GOpaqueName, GOpaqueType,
    GExportIndex = 0, GCountOrdinal = 0, GOpaqueOrdinal = 1, GMissingOrdinal = 2,
    GRootNode = 0, GPackageImportAsClass = -1, GNoDependency = -1,
    GClassStream = 1, GRootControlNone = 0, GTagFlagsNone = 0,
    GPrefixBytes = 2, GMarkerBytes = sizeof(uint32_t), GWordBytes = sizeof(uint32_t),
    GExpectedFirst = 42, GExpectedUpdated = 73, GStreamCap = 16U << 20,
    GInvalidRootControl = 0x80, GInvalidLazyMarker = 2,
};
static const char* const GNames[] = {"Count", "IntProperty", "Opaque", "VendorProperty"};
static const uint8_t GOpaqueBytes[] = {0xff, 0xc1, 0x77, 0x18, 0xee};
static unsigned GFailures;
#define CHECK(expression) do { if (!(expression)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expression); ++GFailures; \
} } while (0)

/* A platform-neutral fixture plus an optional independent linker probe. */
#ifdef LIBUASSET_TEST_EXPORT_VALUE_PARSE_COUNT
void lu_test_reset_value_parser_count(void);
size_t lu_test_value_parser_count(void);
#define RESET_PARSE_COUNT() lu_test_reset_value_parser_count()
#define CHECK_PARSE_COUNT(expected) CHECK(lu_test_value_parser_count() == (expected))
#else
#define RESET_PARSE_COUNT() ((void)0)
#define CHECK_PARSE_COUNT(expected) ((void)(expected))
#endif

/** Assemble an independently encoded modern script with opaque prefix and suffix. */
static pv_package make_export(size_t* script_end) {
    static const uint8_t GPrefix[GPrefixBytes] = {0xd5, 0x6a};
    static const uint8_t GTail = 0xdb;
    uint8_t payload[128] = {0};
    uint8_t count_bytes[GWordBytes] = {0};
    const pv_type_node count[] = {{GIntType, 0}};
    const pv_type_node opaque[] = {{GOpaqueType, 0}};
    memcpy(payload, GPrefix, sizeof(GPrefix));
    size_t size = GPrefixBytes;
    payload[size++] = GRootControlNone;
    pv_word(count_bytes, 0, GExpectedFirst);
    size = pv_tag(payload, size, GCountName, count, sizeof(count) / sizeof(count[0]),
                  GTagFlagsNone, count_bytes, sizeof(count_bytes));
    size = pv_tag(payload, size, GOpaqueName, opaque, sizeof(opaque) / sizeof(opaque[0]),
                  GTagFlagsNone, GOpaqueBytes, sizeof(GOpaqueBytes));
    size = pv_terminator(payload, size);
    *script_end = size;
    size = pv_word(payload, size, 0); /* Valid absent lazy GUID. */
    payload[size++] = GTail;
    pv_package result = pv_make_package(GNames, sizeof(GNames) / sizeof(GNames[0]),
                                        payload, size, *script_end);
    CHECK(result.package != NULL && result.payload != NULL);
    CHECK(lu_package_set_export_payload(result.package, GExportIndex, payload, size,
                                        GPrefixBytes, (int64_t)*script_end, NULL) == LU_OK);
    return result;
}

/** Verify a canonical scalar node, never a bridge-specific value type. */
static int int_node(const lu_property_value* value, int32_t expected) {
    lu_value_node_info info = {0};
    return lu_property_value_node_count(value) == 1 &&
           lu_property_value_get_node(value, GRootNode, &info, NULL) == LU_OK &&
           info.kind == LU_VALUE_INT32 && info.role == LU_VALUE_ROLE_ROOT &&
           info.numeric.kind == LU_NUMERIC_INT32 && info.numeric.value.i32 == expected;
}

/** Check the owner's exact bounded opaque preservation. */
static int opaque_node(const lu_property_value* value) {
    lu_value_node_info info = {0};
    lu_value_wire_view wire = {0};
    return lu_property_value_node_count(value) == 1 &&
           lu_property_value_get_node(value, GRootNode, &info, NULL) == LU_OK &&
           info.kind == LU_VALUE_UNKNOWN && info.has_property_name &&
           info.property_name.index == GOpaqueName &&
           lu_property_value_get_wire(value, GRootNode, &wire, NULL) == LU_OK &&
           wire.data != NULL && wire.size == sizeof(GOpaqueBytes) &&
           memcmp(wire.data, GOpaqueBytes, wire.size) == 0;
}

/** Exercise current ownership, independent explicit-range parity, and no partial outputs. */
static void test_offset_free_decode(void) {
    size_t script_end = 0;
    pv_package fixture = make_export(&script_end);
    lu_property_value *before = NULL, *opaque = NULL, *manual = NULL, *current = NULL;
    lu_error error = {0};
    RESET_PARSE_COUNT();
    CHECK(lu_package_decode_export_property_value(fixture.package, GExportIndex, GCountOrdinal,
                                                  &before, &error) == LU_OK);
    CHECK_PARSE_COUNT(1);
    CHECK(int_node(before, GExpectedFirst));
    RESET_PARSE_COUNT();
    CHECK(lu_package_decode_export_property_value(fixture.package, GExportIndex, GOpaqueOrdinal,
                                                  &opaque, &error) == LU_OK);
    CHECK_PARSE_COUNT(1);
    CHECK(opaque_node(opaque));

    lu_object_property_frame frame = {0};
    lu_tagged_property_list* properties = NULL;
    CHECK(lu_package_read_export_properties(fixture.package, GExportIndex, &frame,
                                            &properties, NULL) == LU_OK);
    CHECK(frame.stream.offset == GPrefixBytes && frame.stream.class_stream == GClassStream);
    CHECK(lu_package_decode_property_value(fixture.package, &frame.stream, GOpaqueOrdinal,
                                          &manual, NULL) == LU_OK && opaque_node(manual));
    lu_tagged_property_list_release(properties);
    lu_property_value_release(manual);

    lu_property_value* untouched = before;
    CHECK(lu_package_decode_export_property_value(fixture.package, GExportIndex, GMissingOrdinal,
                                                  &untouched, &error) ==
          LU_ERROR_INVALID_ARGUMENT && untouched == before);
    CHECK(lu_package_decode_export_property_value(fixture.package, UINT32_MAX, GCountOrdinal,
                                                  &untouched, &error) ==
          LU_ERROR_INVALID_ARGUMENT && untouched == before);

    lu_scalar_property_snapshot* edit = NULL;
    lu_scalar_property_info old = {0};
    CHECK(lu_package_read_export_scalar(fixture.package, GExportIndex, GCountOrdinal, &edit, NULL) ==
          LU_OK && lu_scalar_property_snapshot_get_info(edit, &old, NULL) == LU_OK);
    if (edit != NULL) {
        old.value.value.numeric.value.i32 = GExpectedUpdated;
        CHECK(lu_package_set_export_scalar(fixture.package, edit, &old.value, NULL) == LU_OK);
    }
    lu_scalar_property_snapshot_release(edit);
    RESET_PARSE_COUNT();
    CHECK(lu_package_decode_export_property_value(fixture.package, GExportIndex, GCountOrdinal,
                                                  &current, NULL) == LU_OK);
    CHECK_PARSE_COUNT(1);
    CHECK(int_node(current, GExpectedUpdated) && int_node(before, GExpectedFirst));
    pv_release(&fixture);
    CHECK(int_node(current, GExpectedUpdated) && opaque_node(opaque) &&
          int_node(before, GExpectedFirst));
    lu_property_value_release(current);
    lu_property_value_release(opaque);
    lu_property_value_release(before);
}

/** Absent or malformed framing is never handed to the general value decoder. */
static void test_frame_refusal(void) {
    size_t script_end = 0;
    pv_package fixture = make_export(&script_end);
    lu_property_value* sentinel = NULL;
    CHECK(lu_package_decode_export_property_value(fixture.package, GExportIndex, GCountOrdinal,
                                                  &sentinel, NULL) == LU_OK);
    lu_property_value* untouched = sentinel;
    lu_error error = {0};

    uint32_t other_name = 0;
    CHECK(lu_package_add_name(fixture.package, "UnknownClassInstance", &other_name, NULL) == LU_OK);
    lu_export_info unproven = {0};
    unproven.class_index = GPackageImportAsClass; /* The package import is not a class. */
    unproven.object_name.index = (int32_t)other_name;
    unproven.first_export_dependency = GNoDependency;
    unproven.script_serialization_start_offset = GPrefixBytes;
    unproven.script_serialization_end_offset = (int64_t)script_end;
    uint32_t unproven_index = UINT32_MAX;
    CHECK(lu_package_add_export(fixture.package, &unproven, fixture.payload, fixture.payload_size,
                                &unproven_index, NULL) == LU_OK);
    RESET_PARSE_COUNT();
    CHECK(lu_package_decode_export_property_value(fixture.package, unproven_index, GCountOrdinal,
                                                  &untouched, &error) ==
          LU_ERROR_UNSUPPORTED_OPERATION && untouched == sentinel);
    CHECK_PARSE_COUNT(0);

    CHECK(lu_package_set_export_payload(fixture.package, GExportIndex, fixture.payload,
                                        fixture.payload_size, 0, 0, NULL) == LU_OK);
    RESET_PARSE_COUNT();
    CHECK(lu_package_decode_export_property_value(fixture.package, GExportIndex, GCountOrdinal,
                                                  &untouched, &error) ==
          LU_ERROR_UNSUPPORTED_OPERATION && untouched == sentinel);
    CHECK_PARSE_COUNT(0);

    if (fixture.payload != NULL && script_end < fixture.payload_size) {
        fixture.payload[script_end] = GInvalidLazyMarker;
        CHECK(lu_package_set_export_payload(fixture.package, GExportIndex, fixture.payload,
                                            fixture.payload_size, GPrefixBytes, (int64_t)script_end,
                                            NULL) == LU_OK);
        RESET_PARSE_COUNT();
        CHECK(lu_package_decode_export_property_value(fixture.package, GExportIndex,
                                                      GCountOrdinal, &untouched, &error) ==
              LU_ERROR_MALFORMED_PROPERTY && untouched == sentinel);
        CHECK_PARSE_COUNT(0);
    }
    pv_release(&fixture);
    lu_property_value_release(sentinel);
}

/** Preserve the owner's pre-parse stream cap, even for malformed tag bytes. */
static void test_stream_cap(void) {
    const size_t over = (size_t)GStreamCap + 1U;
    const size_t wire_size = over + GMarkerBytes;
    uint8_t* bytes = calloc(wire_size, 1U);
    CHECK(bytes != NULL);
    if (bytes == NULL) return;
    bytes[0] = GInvalidRootControl;
    pv_package fixture = pv_make_package(GNames, sizeof(GNames) / sizeof(GNames[0]),
                                         bytes, wire_size, GStreamCap);
    free(bytes);
    CHECK(fixture.package != NULL && fixture.payload != NULL);
    lu_property_value* value = NULL;
    lu_error error = {0};
    RESET_PARSE_COUNT();
    CHECK(lu_package_decode_export_property_value(fixture.package, GExportIndex, GCountOrdinal,
                                                  &value, &error) ==
          LU_ERROR_MALFORMED_PROPERTY && value == NULL);
    CHECK_PARSE_COUNT(1);
    CHECK(lu_package_set_export_payload(fixture.package, GExportIndex, fixture.payload, wire_size,
                                        0, (int64_t)over, NULL) == LU_OK);
    RESET_PARSE_COUNT();
    CHECK(lu_package_decode_export_property_value(fixture.package, GExportIndex, GCountOrdinal,
                                                  &value, &error) ==
          LU_ERROR_UNSUPPORTED_OPERATION && value == NULL &&
          strstr(error.message, "bounded decode stream size") != NULL);
    CHECK_PARSE_COUNT(0);
    pv_release(&fixture);
    lu_property_value_release(value);
}

int main(void) {
    test_offset_free_decode();
    test_frame_refusal();
    test_stream_cap();
    return GFailures != 0;
}
