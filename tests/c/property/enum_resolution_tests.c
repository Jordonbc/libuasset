// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <libuasset/advanced/property/enum_property.h>

#include <stdio.h>
#include <string.h>

static unsigned GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static const uasset_enum_member GStateMembers[] = {
    {"EState::Initial", 0},
    {"EState::Running", 5},
    {"EState::Max", 9},
};

static const uasset_enum_member GFlagMembers[] = {
    {"A", 1},
    {"B", 2},
    {"C", 4},
};

static const uasset_enum_member GNegativeMembers[] = {
    {"NegA", -5},
    {"NegB", -2},
};

static uasset_enum_schema make_schema(const uasset_enum_member* members, uint32_t count,
                                      uint8_t is_flags) {
    uasset_enum_schema schema = {0};
    schema.struct_size = sizeof(schema);
    schema.members = members;
    schema.member_count = count;
    schema.is_flags = is_flags;
    return schema;
}

static void check_resolution(const char* entry, const uasset_enum_schema* schema, uint32_t kind,
                             int64_t value) {
    uasset_enum_resolved_value out;
    memset(&out, 0x5a, sizeof(out));
    CHECK(uasset_enum_resolve_name(entry, schema, &out, NULL) == UASSET_OK);
    CHECK(out.struct_size == sizeof(out) && out.resolution == kind && out.value == value);
}

static void test_name_resolution(void) {
    const uasset_enum_schema state = make_schema(GStateMembers, 3U, 0U);
    check_resolution("EState::Initial", &state, UASSET_ENUM_RESOLUTION_MEMBER, 0);
    check_resolution("EState::Running", &state, UASSET_ENUM_RESOLUTION_MEMBER, 5);
    check_resolution("None", &state, UASSET_ENUM_RESOLUTION_FALLBACK, 9);
    check_resolution("EState::Unknown", &state, UASSET_ENUM_RESOLUTION_FALLBACK, 9);
    check_resolution("EState::Initial|EState::Running", &state, UASSET_ENUM_RESOLUTION_FALLBACK, 9);

    const uasset_enum_schema negative = make_schema(GNegativeMembers, 2U, 0U);
    check_resolution("NegA", &negative, UASSET_ENUM_RESOLUTION_MEMBER, -5);
    check_resolution("Missing", &negative, UASSET_ENUM_RESOLUTION_FALLBACK, -2);
    check_resolution("None", &negative, UASSET_ENUM_RESOLUTION_FALLBACK, -2);
}

static void test_bitfield_resolution(void) {
    const uasset_enum_schema flags = make_schema(GFlagMembers, 3U, 1U);
    check_resolution("A", &flags, UASSET_ENUM_RESOLUTION_MEMBER, 1);
    check_resolution("A|B|C", &flags, UASSET_ENUM_RESOLUTION_BITFIELD, 7);
    check_resolution("B|C", &flags, UASSET_ENUM_RESOLUTION_BITFIELD, 6);
    check_resolution("A|B|A", &flags, UASSET_ENUM_RESOLUTION_BITFIELD, 3);
    check_resolution("None", &flags, UASSET_ENUM_RESOLUTION_NONE, 0);
    check_resolution("Unknown", &flags, UASSET_ENUM_RESOLUTION_FALLBACK, 0);
    check_resolution("A|Z", &flags, UASSET_ENUM_RESOLUTION_FALLBACK, 0);
    check_resolution("A|", &flags, UASSET_ENUM_RESOLUTION_FALLBACK, 0);
    check_resolution("|A", &flags, UASSET_ENUM_RESOLUTION_FALLBACK, 0);
    check_resolution("A||B", &flags, UASSET_ENUM_RESOLUTION_FALLBACK, 0);
}

static void test_invalid_schema(void) {
    const uasset_enum_schema valid = make_schema(GStateMembers, 3U, 0U);
    uasset_enum_resolved_value sentinel;
    memset(&sentinel, 0x3c, sizeof(sentinel));
    const uasset_enum_resolved_value before = sentinel;

    uasset_enum_schema bad = valid;
    bad.struct_size = 1U;
    CHECK(uasset_enum_resolve_name("EState::Running", &bad, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    bad = valid;
    bad.reserved[0] = 1U;
    CHECK(uasset_enum_resolve_name("EState::Running", &bad, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    bad = valid;
    bad.is_flags = 2U;
    CHECK(uasset_enum_resolve_name("EState::Running", &bad, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    bad = valid;
    bad.members = NULL;
    CHECK(uasset_enum_resolve_name("EState::Running", &bad, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    bad = valid;
    bad.member_count = 0U;
    CHECK(uasset_enum_resolve_name("EState::Running", &bad, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    const uasset_enum_member bad_name_member = {NULL, 1};
    bad = make_schema(&bad_name_member, 1U, 0U);
    CHECK(uasset_enum_resolve_name("EState::Running", &bad, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    const uasset_enum_member empty_name_member = {"", 1};
    bad = make_schema(&empty_name_member, 1U, 0U);
    CHECK(uasset_enum_resolve_name("EState::Running", &bad, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    const uasset_enum_member duplicate_members[] = {{"A", 1}, {"A", 2}};
    bad = make_schema(duplicate_members, 2U, 0U);
    CHECK(uasset_enum_resolve_name("A", &bad, &sentinel, NULL) == UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    CHECK(uasset_enum_resolve_name("EState::Running", NULL, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    CHECK(uasset_enum_resolve_name(NULL, &valid, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    CHECK(uasset_enum_resolve_name("", &valid, &sentinel, NULL) == UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    CHECK(uasset_enum_resolve_name("EState::Running", &valid, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

enum { N_ENUM_TYPE = PV_FIRST, N_ESTATE, N_BYTE_TYPE, N_RUNNING, N_UNKNOWN, N_PROP, N_EXTRA_COUNT };

static const char* const GNames[] = {"EnumProperty",    "EState",          "ByteProperty",
                                     "EState::Running", "EState::Unknown", "Value"};

static void test_bounded_text_and_many_tokens(void) {
    char overlong[1100];
    memset(overlong, 'A', sizeof(overlong) - 1U);
    overlong[sizeof(overlong) - 1U] = '\0';
    const uasset_enum_member overlong_member = {overlong, 1};
    uasset_enum_schema schema = make_schema(&overlong_member, 1U, 0U);
    uasset_enum_resolved_value sentinel;
    memset(&sentinel, 0x6b, sizeof(sentinel));
    const uasset_enum_resolved_value before = sentinel;
    CHECK(uasset_enum_resolve_name("A", &schema, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    const uasset_enum_schema flags = make_schema(GFlagMembers, 3U, 1U);
    CHECK(uasset_enum_resolve_name(overlong, &flags, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    /* Unterminated input is rejected after a bounded scan of limit + 1 bytes. */
    char unterminated[1026];
    memset(unterminated, 'B', sizeof(unterminated));
    CHECK(uasset_enum_resolve_name(unterminated, &flags, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    const uasset_enum_member unterminated_member = {unterminated, 1};
    schema = make_schema(&unterminated_member, 1U, 0U);
    CHECK(uasset_enum_resolve_name("A", &schema, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    char combined[256] = {0};
    size_t position = 0U;
    for (size_t index = 0U; index < 32U; ++index) {
        if (index != 0U)
            combined[position++] = '|';
        combined[position++] = 'A';
        combined[position++] = '|';
        combined[position++] = 'B';
    }
    uasset_enum_resolved_value out;
    memset(&out, 0x5a, sizeof(out));
    CHECK(uasset_enum_resolve_name(combined, &flags, &out, NULL) == UASSET_OK &&
          out.struct_size == sizeof(out) && out.resolution == UASSET_ENUM_RESOLUTION_BITFIELD &&
          out.value == 3);
}

static void test_package_resolution(void) {
    const pv_type_node enum_type[] = {{N_ENUM_TYPE, 2U}, {N_ESTATE, 0U}, {N_BYTE_TYPE, 0U}};
    uint8_t payload[256] = {0};
    size_t position = 0;
    uint8_t value[8] = {0};
    size_t v = pv_name(value, 0, N_RUNNING);
    position = pv_tag(payload, position, N_PROP, enum_type, 3U, 0U, value, v);
    v = pv_name(value, 0, N_UNKNOWN);
    position = pv_tag(payload, position, N_PROP, enum_type, 3U, 0U, value, v);
    position = pv_terminator(payload, position);
    pv_package fixture =
        pv_make_package(GNames, N_EXTRA_COUNT - PV_FIRST, payload, position, position);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL)
        return;

    const uasset_enum_schema schema = make_schema(GStateMembers, 3U, 0U);
    uasset_stored_enum_value raw;
    uasset_enum_resolved_value resolved;
    memset(&raw, 0x11, sizeof(raw));
    memset(&resolved, 0x22, sizeof(resolved));
    CHECK(uasset_package_get_enum_property_resolved(fixture.package, &fixture.range, 0U, &schema,
                                                    &raw, &resolved, NULL) == UASSET_OK);
    CHECK(raw.kind == UASSET_ENUM_STRONG && raw.entry.index == (int32_t)N_RUNNING &&
          raw.entry.number == 0 && raw.has_enum_path == 1U &&
          raw.enum_path.index == (int32_t)N_ESTATE && raw.has_underlying_type == 1U &&
          raw.underlying_type.index == (int32_t)N_BYTE_TYPE);
    CHECK(resolved.struct_size == sizeof(resolved) &&
          resolved.resolution == UASSET_ENUM_RESOLUTION_MEMBER && resolved.value == 5);

    memset(&raw, 0x11, sizeof(raw));
    memset(&resolved, 0x22, sizeof(resolved));
    CHECK(uasset_package_get_enum_property_resolved(fixture.package, &fixture.range, 1U, &schema,
                                                    &raw, &resolved, NULL) == UASSET_OK);
    CHECK(raw.kind == UASSET_ENUM_STRONG && raw.entry.index == (int32_t)N_UNKNOWN &&
          raw.entry.number == 0 && raw.has_enum_path == 1U &&
          raw.enum_path.index == (int32_t)N_ESTATE);
    CHECK(resolved.resolution == UASSET_ENUM_RESOLUTION_FALLBACK && resolved.value == 9);

    const uasset_enum_schema flags = make_schema(GFlagMembers, 3U, 1U);
    memset(&raw, 0x11, sizeof(raw));
    memset(&resolved, 0x22, sizeof(resolved));
    CHECK(uasset_package_get_enum_property_resolved(fixture.package, &fixture.range, 0U, &flags,
                                                    &raw, &resolved, NULL) == UASSET_OK);
    CHECK(raw.entry.index == (int32_t)N_RUNNING &&
          resolved.resolution == UASSET_ENUM_RESOLUTION_FALLBACK && resolved.value == 0);
    pv_release(&fixture);
}

int main(void) {
    test_name_resolution();
    test_bitfield_resolution();
    test_invalid_schema();
    test_bounded_text_and_many_tokens();
    test_package_resolution();
    return GFailures == 0 ? 0 : 1;
}
