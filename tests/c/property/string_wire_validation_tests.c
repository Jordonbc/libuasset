// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/string_validation.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static unsigned GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void put_u32(uint8_t* out, uint32_t value, uint8_t swapped) {
    for (uint8_t i = 0U; i < 4U; ++i) {
        const uint8_t byte = swapped ? (uint8_t)(3U - i) : i;
        out[i] = (uint8_t)(value >> (8U * byte));
    }
}

static void put_u16(uint8_t* out, uint16_t value, uint8_t swapped) {
    if (swapped) {
        out[0] = (uint8_t)(value >> 8U);
        out[1] = (uint8_t)value;
    } else {
        out[0] = (uint8_t)value;
        out[1] = (uint8_t)(value >> 8U);
    }
}

static void sentinel_info(uasset_string_wire_validation_info* value) {
    memset(value, 0x5A, sizeof(*value));
    value->struct_size = 777U;
    value->kind = 777U;
}

static void check_fstring_common(void) {
    const uint8_t data[4] = {0U, 0U, 0U, 0U};
    uasset_string_wire_validation_info out;
    size_t consumed = 99U;
    CHECK(uasset_fstring_validate_wire(0U, data, sizeof(data), 0U, &out, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 4U && out.struct_size == sizeof(out));
    CHECK(out.kind == UASSET_STRING_WIRE_FSTRING_EMPTY && out.declared_count == 0);
    CHECK(out.wire_size == 4U && out.payload_offset == 4U && out.payload_size == 0U);
    CHECK(out.has_terminator == 0U && out.is_legacy_empty == 0U && out.is_utf16 == 0U);
    CHECK(out.raw_unit_count == 0U && out.terminator_offset == 0U);
    CHECK(out.has_utf16_stop_unit == 0U && out.utf16_stop_unit_index == 0U &&
          out.utf16_decoded_unit_count == 0U && out.utf16_units_after_stop == 0U);
    CHECK(out.surrogate_pair_count == 0U && out.unpaired_high_surrogate_count == 0U &&
          out.unpaired_low_surrogate_count == 0U && out.has_unpaired_surrogates == 0U);
    CHECK(out.utf8_valid == 0U && out.utf8_code_point_count == 0U);

    sentinel_info(&out);
    consumed = 77U;
    const uasset_string_wire_validation_info previous = out;
    CHECK(uasset_fstring_validate_wire(0U, data, 3U, 0U, &out, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(memcmp(&out, &previous, sizeof(out)) == 0 && consumed == 77U);
}

static void check_fstring_valid(uint8_t swapped) {
    uasset_string_wire_validation_info out;
    size_t consumed = 0U;
    uint8_t wire[64];

    /* FString "A": N = 2, ANSI 'A' + NUL. */
    put_u32(wire, 2U, swapped);
    wire[4] = 'A';
    wire[5] = 0U;
    wire[6] = 0xAAU;
    memset(&out, 0, sizeof(out));
    CHECK(uasset_fstring_validate_wire(swapped, wire, 7U, 0U, &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 6U && out.kind == UASSET_STRING_WIRE_FSTRING_ANSI &&
          out.declared_count == 2 && out.wire_size == 6U && out.payload_size == 2U);
    CHECK(out.raw_unit_count == 1U && out.has_terminator == 1U && out.terminator_offset == 5U &&
          out.is_legacy_empty == 0U);

    /* Legacy ANSI empty: N = 1, single NUL terminator. */
    put_u32(wire, 1U, swapped);
    wire[4] = 0U;
    CHECK(uasset_fstring_validate_wire(swapped, wire, 5U, 0U, &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 5U && out.kind == UASSET_STRING_WIRE_FSTRING_ANSI &&
          out.declared_count == 1 && out.payload_size == 1U && out.raw_unit_count == 0U);
    CHECK(out.has_terminator == 1U && out.terminator_offset == 4U && out.is_legacy_empty == 1U);

    /* FString UTF-16 "A": N = -2, unit 0x0041 + 0x0000. */
    put_u32(wire, 0xFFFFFFFEU, swapped);
    put_u16(wire + 4U, 0x0041U, swapped);
    put_u16(wire + 6U, 0x0000U, swapped);
    CHECK(uasset_fstring_validate_wire(swapped, wire, 8U, 0U, &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 8U && out.kind == UASSET_STRING_WIRE_FSTRING_UTF16 &&
          out.declared_count == -2 && out.wire_size == 8U && out.payload_size == 4U);
    CHECK(out.raw_unit_count == 1U && out.has_terminator == 1U && out.terminator_offset == 6U &&
          out.is_utf16 == 1U && out.is_legacy_empty == 0U);
    CHECK(out.utf16_decoded_unit_count == 1U && out.surrogate_pair_count == 0U &&
          out.has_unpaired_surrogates == 0U);

    /* Legacy wide empty: N = -1, one 0x0000 unit. */
    put_u32(wire, 0xFFFFFFFFU, swapped);
    put_u16(wire + 4U, 0x0000U, swapped);
    CHECK(uasset_fstring_validate_wire(swapped, wire, 6U, 0U, &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 6U && out.kind == UASSET_STRING_WIRE_FSTRING_UTF16 &&
          out.declared_count == -1 && out.payload_size == 2U && out.raw_unit_count == 0U);
    CHECK(out.terminator_offset == 4U && out.is_legacy_empty == 1U && out.is_utf16 == 1U);

    /* UTF-16 legacy U+FFFF stop with retained post-stop units and surrogates. */
    const uint16_t units[] = {0xD800U, 0x0041U, 0xDC00U, 0xD83DU, 0xDE00U, 0xFFFFU, 0x0042U};
    put_u32(wire, 0xFFFFFFF8U, swapped); /* N = -8, 7 raw units + terminator. */
    for (size_t i = 0U; i < sizeof(units) / sizeof(units[0]); ++i)
        put_u16(wire + 4U + i * 2U, units[i], swapped);
    put_u16(wire + 18U, 0x0000U, swapped);
    uint8_t saved_wire[20];
    memcpy(saved_wire, wire, sizeof(saved_wire));
    CHECK(uasset_fstring_validate_wire(swapped, wire, 20U, 0U, &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 20U && out.declared_count == -8 && out.raw_unit_count == 7U &&
          out.payload_size == 16U && out.terminator_offset == 18U);
    CHECK(out.has_utf16_stop_unit == 1U && out.utf16_stop_unit_index == 5U &&
          out.utf16_decoded_unit_count == 5U && out.utf16_units_after_stop == 1U);
    CHECK(out.surrogate_pair_count == 1U && out.unpaired_high_surrogate_count == 1U &&
          out.unpaired_low_surrogate_count == 1U && out.has_unpaired_surrogates == 1U);
    CHECK(memcmp(saved_wire, wire, sizeof(saved_wire)) == 0);

    /* UTF-16 stop without surrogates: A, U+FFFF, B, NUL. */
    put_u32(wire, 0xFFFFFFFCU, swapped);
    put_u16(wire + 4U, 0x0041U, swapped);
    put_u16(wire + 6U, 0xFFFFU, swapped);
    put_u16(wire + 8U, 0x0042U, swapped);
    put_u16(wire + 10U, 0x0000U, swapped);
    CHECK(uasset_fstring_validate_wire(swapped, wire, 12U, 0U, &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 12U && out.has_utf16_stop_unit == 1U && out.utf16_stop_unit_index == 1U &&
          out.utf16_decoded_unit_count == 1U && out.utf16_units_after_stop == 1U &&
          out.has_unpaired_surrogates == 0U);

    /* Payload bound uses stored units excluding the terminator. */
    put_u32(wire, 3U, swapped); /* "AB" NUL. */
    wire[4] = 'A';
    wire[5] = 'B';
    wire[6] = 0U;
    CHECK(uasset_fstring_validate_wire(swapped, wire, 7U, 1U, &out, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_fstring_validate_wire(swapped, wire, 7U, 2U, &out, &consumed, NULL) == UASSET_OK);
}

static void check_fstring_invalid(uint8_t swapped) {
    uasset_string_wire_validation_info out;
    size_t consumed = 0U;
    uint8_t wire[16];

    /* INT32_MIN cannot be negated. */
    put_u32(wire, 0x80000000U, swapped);
    sentinel_info(&out);
    consumed = 77U;
    const uasset_string_wire_validation_info previous = out;
    CHECK(uasset_fstring_validate_wire(swapped, wire, 4U, 0U, &out, &consumed, NULL) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          memcmp(&out, &previous, sizeof(out)) == 0 && consumed == 77U);

    /* ANSI non-NUL terminator. */
    put_u32(wire, 2U, swapped);
    wire[4] = 'A';
    wire[5] = 'X';
    CHECK(uasset_fstring_validate_wire(swapped, wire, 6U, 0U, &out, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    /* UTF-16 non-zero terminator. */
    put_u32(wire, 0xFFFFFFFEU, swapped);
    put_u16(wire + 4U, 0x0041U, swapped);
    put_u16(wire + 6U, 0x0001U, swapped);
    CHECK(uasset_fstring_validate_wire(swapped, wire, 8U, 0U, &out, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    /* Truncated ANSI, UTF-16 and prefix. */
    put_u32(wire, 3U, swapped);
    wire[4] = 'A';
    wire[5] = 0U;
    CHECK(uasset_fstring_validate_wire(swapped, wire, 6U, 0U, &out, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    put_u32(wire, 0xFFFFFFFEU, swapped);
    put_u16(wire + 4U, 0x0041U, swapped);
    CHECK(uasset_fstring_validate_wire(swapped, wire, 7U, 0U, &out, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_fstring_validate_wire(swapped, wire, 3U, 0U, &out, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void check_utf8_common(void) {
    const uint8_t zero[4] = {0U, 0U, 0U, 0U};
    uasset_string_wire_validation_info out;
    size_t consumed = 0U;
    CHECK(uasset_utf8_string_validate_wire(0U, zero, sizeof(zero), 0U, &out, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 4U && out.struct_size == sizeof(out) && out.kind == UASSET_STRING_WIRE_UTF8 &&
          out.declared_count == 0);
    CHECK(out.wire_size == 4U && out.payload_offset == 4U && out.payload_size == 0U &&
          out.raw_unit_count == 0U && out.has_terminator == 0U && out.is_legacy_empty == 0U);
    CHECK(out.utf8_valid == 1U && out.utf8_code_point_count == 0U &&
          out.surrogate_pair_count == 0U);
}

static void check_utf8_valid(uint8_t swapped) {
    uasset_string_wire_validation_info out;
    size_t consumed = 0U;
    uint8_t wire[32];

    put_u32(wire, 2U, swapped);
    wire[4] = 'H';
    wire[5] = 'i';
    wire[6] = 0xCCU; /* Trailing byte after this valid value. */
    CHECK(uasset_utf8_string_validate_wire(swapped, wire, 7U, 0U, &out, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 6U && out.wire_size == 6U && out.payload_size == 2U &&
          out.raw_unit_count == 2U && out.declared_count == 2);
    CHECK(out.has_terminator == 0U && out.utf8_valid == 1U && out.utf8_code_point_count == 2U &&
          out.surrogate_pair_count == 0U);

    /* "A", U+00E9, U+1F600: 1 + 2 + 4 bytes, 3 code points, 1 astral pair. */
    const uint8_t mixed[] = {'A', 0xC3U, 0xA9U, 0xF0U, 0x9FU, 0x98U, 0x80U};
    put_u32(wire, 7U, swapped);
    memcpy(wire + 4U, mixed, sizeof(mixed));
    CHECK(uasset_utf8_string_validate_wire(swapped, wire, 11U, 0U, &out, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 11U && out.payload_size == 7U && out.raw_unit_count == 7U &&
          out.utf8_code_point_count == 3U && out.surrogate_pair_count == 1U);

    put_u32(wire, 7U, swapped);
    memcpy(wire + 4U, mixed, sizeof(mixed));
    CHECK(uasset_utf8_string_validate_wire(swapped, wire, 11U, 6U, &out, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_utf8_string_validate_wire(swapped, wire, 11U, 7U, &out, &consumed, NULL) ==
          UASSET_OK);
}

static void check_utf8_invalid(uint8_t swapped) {
    uasset_string_wire_validation_info out;
    size_t consumed = 0U;
    uint8_t wire[16];

    const uint32_t negative_counts[] = {0xFFFFFFFFU, 0x80000000U, 0xFFFFFFFEU};
    for (size_t i = 0U; i < sizeof(negative_counts) / sizeof(negative_counts[0]); ++i) {
        put_u32(wire, negative_counts[i], swapped);
        sentinel_info(&out);
        consumed = 55U;
        const uasset_string_wire_validation_info previous = out;
        CHECK(uasset_utf8_string_validate_wire(swapped, wire, 4U, 0U, &out, &consumed, NULL) ==
                  UASSET_ERROR_MALFORMED_STRUCTURE &&
              memcmp(&out, &previous, sizeof(out)) == 0 && consumed == 55U);
    }

    /* Truncated payload. */
    put_u32(wire, 3U, swapped);
    wire[4] = 'A';
    wire[5] = 'B';
    CHECK(uasset_utf8_string_validate_wire(swapped, wire, 6U, 0U, &out, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    /* Overlong C0 80, truncated E2 82, surrogate ED A0 80, out-of-range F4 90 80 80. */
    const uint8_t invalid_overlong[] = {0xC0U, 0x80U};
    const uint8_t invalid_truncated[] = {0xE2U, 0x82U};
    const uint8_t invalid_surrogate[] = {0xEDU, 0xA0U, 0x80U};
    const uint8_t invalid_range[] = {0xF4U, 0x90U, 0x80U, 0x80U};
    const uint8_t* invalid_sets[] = {invalid_overlong, invalid_truncated, invalid_surrogate,
                                     invalid_range};
    const size_t invalid_sizes[] = {sizeof(invalid_overlong), sizeof(invalid_truncated),
                                    sizeof(invalid_surrogate), sizeof(invalid_range)};
    for (size_t i = 0U; i < sizeof(invalid_sets) / sizeof(invalid_sets[0]); ++i) {
        put_u32(wire, (uint32_t)invalid_sizes[i], swapped);
        memcpy(wire + 4U, invalid_sets[i], invalid_sizes[i]);
        CHECK(uasset_utf8_string_validate_wire(swapped, wire, 4U + invalid_sizes[i], 0U, &out,
                                               &consumed,
                                               NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    }
}

static void check_arguments(void) {
    const uint8_t wire[4] = {0U, 0U, 0U, 0U};
    uasset_string_wire_validation_info out;
    size_t consumed = 0U;
    sentinel_info(&out);
    const uasset_string_wire_validation_info previous = out;
    CHECK(uasset_fstring_validate_wire(2U, wire, sizeof(wire), 0U, &out, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_fstring_validate_wire(0U, NULL, sizeof(wire), 0U, &out, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_fstring_validate_wire(0U, wire, sizeof(wire), 0U, NULL, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_fstring_validate_wire(0U, wire, sizeof(wire), 0U, &out, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_utf8_string_validate_wire(2U, wire, sizeof(wire), 0U, &out, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_utf8_string_validate_wire(0U, NULL, sizeof(wire), 0U, &out, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_utf8_string_validate_wire(0U, wire, sizeof(wire), 0U, NULL, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_utf8_string_validate_wire(0U, wire, sizeof(wire), 0U, &out, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&out, &previous, sizeof(out)) == 0 && consumed == 0U);
}

int main(void) {
    check_fstring_common();
    check_utf8_common();
    for (uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        check_fstring_valid(swapped);
        check_fstring_invalid(swapped);
        check_utf8_valid(swapped);
        check_utf8_invalid(swapped);
    }
    check_arguments();
    return GFailures == 0U ? 0 : 1;
}
