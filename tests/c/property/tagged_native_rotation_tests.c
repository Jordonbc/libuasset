// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <libuasset/advanced/property/tagged_native.h>

#include <stdio.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum rotation_name { N_STRUCT = PV_FIRST, N_ROTATOR, N_ROTATOR3F, N_FROTATOR, N_PROPERTY };

static const char* const GNames[] = {"StructProperty", "Rotator", "Rotator3f", "FRotator",
                                     "Wrapper"};

int main(void) {
    uint8_t payload[1024] = {0};
    uint8_t value[64] = {0};
    const pv_type_node rotator_type[] = {{N_STRUCT, 1}, {N_ROTATOR, 1}, {PV_CORE, 0}};
    const pv_type_node rotator3f_type[] = {{N_STRUCT, 1}, {N_ROTATOR3F, 1}, {PV_CORE, 0}};
    const pv_type_node frotator_type[] = {{N_STRUCT, 1}, {N_FROTATOR, 1}, {PV_CORE, 0}};

    size_t v = 0U;
    v = pv_double(value, v, 1.0);
    v = pv_double(value, v, -2.5);
    v = pv_double(value, v, 3.25);
    size_t n = pv_tag(payload, 0U, N_PROPERTY, rotator_type, 3U, 0x08U, value, v);

    v = 0U;
    v = pv_float(value, v, 1.0F);
    v = pv_float(value, v, -1.0F);
    v = pv_float(value, v, 3.0F);
    n = pv_tag(payload, n, N_PROPERTY, rotator3f_type, 3U, 0x08U, value, v);

    v = 0U;
    v = pv_double(value, v, -4.0);
    v = pv_double(value, v, 5.0);
    v = pv_double(value, v, 6.0);
    n = pv_tag(payload, n, N_PROPERTY, frotator_type, 3U, 0x08U, value, v);
    n = pv_terminator(payload, n);
    const size_t stream_length = n;
    payload[n++] = 0xE5U;

    pv_package fixture =
        pv_make_package(GNames, sizeof GNames / sizeof GNames[0], payload, n, stream_length);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return 1;
    }

    uasset_float_struct_value rotator = {0};
    CHECK(uasset_package_get_native_float_struct_property(fixture.package, &fixture.range, 0U,
                                                          &rotator, NULL) == UASSET_OK);
    CHECK(rotator.kind == UASSET_FLOAT_STRUCT_ROTATOR &&
          rotator.component_width == UASSET_FLOAT_STRUCT_BINARY64 &&
          rotator.component_bits[0] == UINT64_C(0x3ff0000000000000) &&
          rotator.component_bits[1] == UINT64_C(0xc004000000000000) &&
          rotator.component_bits[2] == UINT64_C(0x400a000000000000));

    uasset_float_struct_value rotator3f = {0};
    CHECK(uasset_package_get_native_float_struct_property(fixture.package, &fixture.range, 1U,
                                                          &rotator3f, NULL) == UASSET_OK);
    CHECK(rotator3f.kind == UASSET_FLOAT_STRUCT_ROTATOR3F &&
          rotator3f.component_width == UASSET_FLOAT_STRUCT_BINARY32 &&
          rotator3f.component_bits[0] == UINT64_C(0x3f800000) &&
          rotator3f.component_bits[1] == UINT64_C(0xbf800000) &&
          rotator3f.component_bits[2] == UINT64_C(0x40400000));

    uasset_float_struct_value frotator = {0};
    CHECK(uasset_package_get_native_float_struct_property(fixture.package, &fixture.range, 2U,
                                                          &frotator, NULL) == UASSET_OK);
    CHECK(frotator.kind == UASSET_FLOAT_STRUCT_ROTATOR &&
          frotator.component_width == UASSET_FLOAT_STRUCT_BINARY64 &&
          frotator.component_bits[0] == UINT64_C(0xc010000000000000) &&
          frotator.component_bits[2] == UINT64_C(0x4018000000000000));
    pv_release(&fixture);
    return GFailures == 0 ? 0 : 1;
}
