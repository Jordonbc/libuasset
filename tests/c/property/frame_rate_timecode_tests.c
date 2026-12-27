// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <libuasset/advanced/property/frame_time.h>

#include <stdio.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum frame_struct_name {
    N_STRUCT = PV_FIRST,
    N_FRAME_RATE,
    N_FRAME_TIME,
    N_QUALIFIED_FRAME_TIME,
    N_TIMECODE,
    N_UINT32,
    N_INT,
    N_FLOAT,
    N_BOOL,
    N_FRAME_NUMBER,
    N_SUB_FRAME,
    N_NUMERATOR,
    N_DENOMINATOR,
    N_TIME,
    N_RATE,
    N_HOURS,
    N_MINUTES,
    N_SECONDS,
    N_FRAMES,
    N_DROP_FRAME,
    N_PROPERTY
};

static const char* const GNames[] = {
    "StructProperty", "FrameRate",      "FrameTime",   "QualifiedFrameTime",
    "Timecode",       "UInt32Property", "IntProperty", "FloatProperty",
    "BoolProperty",   "FrameNumber",    "SubFrame",    "Numerator",
    "Denominator",    "Time",           "Rate",        "Hours",
    "Minutes",        "Seconds",        "Frames",      "bDropFrame",
    "Wrapper"};

static size_t tag_struct(uint8_t* payload, size_t at, uint32_t name, uint32_t structure,
                         const uint8_t* value, size_t size) {
    const pv_type_node nodes[] = {{N_STRUCT, 1}, {structure, 1}, {PV_CORE, 0}};
    return pv_tag(payload, at, name, nodes, sizeof nodes / sizeof nodes[0], 0U, value, size);
}

static void test_frame_rate_and_qualified_frame_time(void) {
    uint8_t payload[2048] = {0};
    uint8_t value[16] = {0};
    const pv_type_node uint_type[] = {{N_UINT32, 0}};
    const pv_type_node float_type[] = {{N_FLOAT, 0}};
    const pv_type_node frame_number_type[] = {{N_STRUCT, 1}, {N_FRAME_NUMBER, 1}, {PV_CORE, 0}};
    const pv_type_node frame_time_member_type[] = {{N_STRUCT, 1}, {N_FRAME_TIME, 1}, {PV_CORE, 0}};
    const pv_type_node frame_rate_member_type[] = {{N_STRUCT, 1}, {N_FRAME_RATE, 1}, {PV_CORE, 0}};

    uint8_t frame_rate_stream[256] = {0};
    size_t size = pv_word(value, 0U, 30U);
    size_t n = pv_tag(frame_rate_stream, 0U, N_NUMERATOR, uint_type, 1U, 0U, value, size);
    size = pv_word(value, 0U, 1U);
    n = pv_tag(frame_rate_stream, n, N_DENOMINATOR, uint_type, 1U, 0U, value, size);
    n = pv_terminator(frame_rate_stream, n);
    const size_t frame_rate_size = n;

    uint8_t frame_time_stream[256] = {0};
    size = pv_word(value, 0U, 0xffffffd6U);
    n = pv_tag(frame_time_stream, 0U, N_FRAME_NUMBER, frame_number_type, 3U, 0x08U, value, size);
    size = pv_word(value, 0U, 0x3e800000U);
    n = pv_tag(frame_time_stream, n, N_SUB_FRAME, float_type, 1U, 0U, value, size);
    n = pv_terminator(frame_time_stream, n);
    const size_t frame_time_size = n;

    uint8_t qualified_stream[512] = {0};
    n = pv_tag(qualified_stream, 0U, N_TIME, frame_time_member_type, 3U, 0U, frame_time_stream,
               frame_time_size);
    n = pv_tag(qualified_stream, n, N_RATE, frame_rate_member_type, 3U, 0U, frame_rate_stream,
               frame_rate_size);
    n = pv_terminator(qualified_stream, n);
    const size_t qualified_size = n;

    size_t at =
        tag_struct(payload, 0U, N_PROPERTY, N_FRAME_RATE, frame_rate_stream, frame_rate_size);
    at = tag_struct(payload, at, N_PROPERTY, N_QUALIFIED_FRAME_TIME, qualified_stream,
                    qualified_size);
    at = pv_terminator(payload, at);
    const size_t stream_length = at;
    payload[at++] = 0xE5U;

    pv_package fixture =
        pv_make_package(GNames, sizeof GNames / sizeof GNames[0], payload, at, stream_length);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return;
    }

    uasset_frame_rate_value rate = {0};
    CHECK(uasset_package_get_frame_rate_property(fixture.package, &fixture.range, 0U, &rate,
                                                 NULL) == UASSET_OK);
    CHECK(rate.present == (UASSET_FRAME_RATE_NUMERATOR | UASSET_FRAME_RATE_DENOMINATOR));
    CHECK(rate.numerator == 30U && rate.denominator == 1U);

    uasset_qualified_frame_time_value qualified = {0};
    CHECK(uasset_package_get_qualified_frame_time_property(fixture.package, &fixture.range, 1U,
                                                           &qualified, NULL) == UASSET_OK);
    CHECK(qualified.present ==
          (UASSET_QUALIFIED_FRAME_TIME_TIME | UASSET_QUALIFIED_FRAME_TIME_RATE));
    CHECK(qualified.time.present == (UASSET_FRAME_TIME_FRAME_NUMBER | UASSET_FRAME_TIME_SUB_FRAME));
    CHECK(qualified.time.frame_number == -42);
    CHECK(qualified.time.sub_frame_bits == 0x3e800000U);
    CHECK(qualified.rate.present == (UASSET_FRAME_RATE_NUMERATOR | UASSET_FRAME_RATE_DENOMINATOR));
    CHECK(qualified.rate.numerator == 30U && qualified.rate.denominator == 1U);

    uasset_timecode_value sentinel;
    memset(&sentinel, 0xcd, sizeof(sentinel));
    uasset_timecode_value unchanged = sentinel;
    CHECK(uasset_package_get_timecode_property(fixture.package, &fixture.range, 0U, &sentinel,
                                               NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(!memcmp(&sentinel, &unchanged, sizeof(sentinel)));
    CHECK(uasset_package_get_frame_rate_property(fixture.package, &fixture.range, 2U, &rate,
                                                 NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    pv_release(&fixture);
}

static void test_timecode(void) {
    uint8_t payload[1024] = {0};
    uint8_t value[4] = {0};
    const pv_type_node int_type[] = {{N_INT, 0}};
    const pv_type_node bool_type[] = {{N_BOOL, 0}};

    uint8_t timecode_stream[512] = {0};
    size_t n = 0U;
    size_t size = pv_word(value, 0U, 1U);
    n = pv_tag(timecode_stream, n, N_HOURS, int_type, 1U, 0U, value, size);
    size = pv_word(value, 0U, 2U);
    n = pv_tag(timecode_stream, n, N_MINUTES, int_type, 1U, 0U, value, size);
    /* Seconds intentionally omitted to verify absence is not a default. */
    size = pv_word(value, 0U, 24U);
    n = pv_tag(timecode_stream, n, N_FRAMES, int_type, 1U, 0U, value, size);
    n = pv_tag(timecode_stream, n, N_DROP_FRAME, bool_type, 1U, 0x10U, NULL, 0U);
    n = pv_terminator(timecode_stream, n);
    const size_t timecode_size = n;

    size_t at = tag_struct(payload, 0U, N_PROPERTY, N_TIMECODE, timecode_stream, timecode_size);
    at = pv_terminator(payload, at);
    const size_t stream_length = at;
    payload[at++] = 0xE5U;
    pv_package fixture =
        pv_make_package(GNames, sizeof GNames / sizeof GNames[0], payload, at, stream_length);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return;
    }

    uasset_timecode_value timecode = {0};
    CHECK(uasset_package_get_timecode_property(fixture.package, &fixture.range, 0U, &timecode,
                                               NULL) == UASSET_OK);
    CHECK(timecode.present == (UASSET_TIMECODE_HOURS | UASSET_TIMECODE_MINUTES |
                               UASSET_TIMECODE_FRAMES | UASSET_TIMECODE_DROP_FRAME));
    CHECK(timecode.hours == 1 && timecode.minutes == 2 && timecode.seconds == 0 &&
          timecode.frames == 24 && timecode.drop_frame == 1U);
    CHECK(timecode.reserved[0] == 0U && timecode.reserved[1] == 0U && timecode.reserved[2] == 0U);
    pv_release(&fixture);
}

int main(void) {
    test_frame_rate_and_qualified_frame_time();
    test_timecode();
    return GFailures == 0 ? 0 : 1;
}
