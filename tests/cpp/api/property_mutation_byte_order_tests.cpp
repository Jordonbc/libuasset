// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/property_mutation.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "api/common/c_api_internal.h"
#include "support/property/property_mutation_fixture.h"

namespace {

int GFailures;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

pm_wire build_modern_stream(int swapped) {
    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    const pm_type str_nodes[] = {{PM_N_STR_PROPERTY, 0U}};
    pm_i32(&value, 5, swapped);
    pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_fstring(&value, "abc", swapped);
    pm_tag(&stream, PM_N_LABEL, str_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, swapped);
    pm_terminator(&stream, swapped);
    return stream;
}

pm_wire build_legacy_count_stream(int swapped) {
    pm_wire stream;
    std::memset(&stream, 0, sizeof(stream));
    pm_name(&stream, PM_N_COUNT, 0, swapped);
    pm_name(&stream, PM_N_INT_PROPERTY, 0, swapped);
    pm_i32(&stream, 4, swapped);
    pm_i32(&stream, 0, swapped);
    pm_u8(&stream, 0U);
    pm_i32(&stream, 5, swapped);
    pm_name(&stream, PM_N_NONE, 0, swapped);
    return stream;
}

bool apply_replace(uasset_package* package, const char* name, uasset_property_mutation_value* value,
                   uasset_error* error) {
    uasset_property_path_segment path[1] = {pm_field_segment(name)};
    uasset_property_mutation mutation =
        pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, value);
    return uasset_package_apply_property_mutation(package, 0U, &mutation, nullptr, error) ==
           UASSET_OK;
}

void test_modern_byte_orders() {
    for (int swapped = 0; swapped <= 1; ++swapped) {
        const pm_wire stream = build_modern_stream(swapped);
        uasset_error error;
        std::memset(&error, 0, sizeof(error));
        uasset_package* package = pm_package_create(&error);
        CHECK(package != nullptr);
        if (package == nullptr) {
            continue;
        }
        if (swapped != 0) {
            package->package.byte_swapped = true;
            package->package.summary.byte_swapped = true;
        }
        uint32_t export_index = 0U;
        CHECK(pm_attach_stream_export(package, stream.bytes, stream.pos, &export_index, &error) ==
                  UASSET_OK &&
              export_index == 0U);
        uasset_property_mutation_value value =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
        value.signed_integer = 42;
        CHECK(apply_replace(package, "Count", &value, &error));
        uasset_property_value* decoded = nullptr;
        CHECK(pm_decode_property_named(package, 0U, "Count", &decoded, nullptr));
        if (decoded != nullptr) {
            CHECK(pm_node_int32(decoded, 0U, 42));
            uasset_property_value_release(decoded);
        }
        value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_STRING);
        value.text = "a longer swapped label";
        CHECK(apply_replace(package, "Label", &value, &error));
        decoded = nullptr;
        CHECK(pm_decode_property_named(package, 0U, "Label", &decoded, nullptr));
        if (decoded != nullptr) {
            CHECK(pm_node_string(decoded, 0U, "a longer swapped label"));
            uasset_property_value_release(decoded);
        }
        uint8_t* bytes = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_write_memory(package, nullptr, &bytes, &size, &error) == UASSET_OK &&
              bytes != nullptr && size > 0U);
        uasset_open_options options;
        std::memset(&options, 0, sizeof(options));
        uasset_open_options_init(&options);
        options.verify_saved_hash = 1U;
        uasset_package* reopened = uasset_package_open_memory(bytes, size, &options, &error);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            uasset_property_value* reread = nullptr;
            CHECK(pm_decode_property_named(reopened, 0U, "Label", &reread, nullptr));
            if (reread != nullptr) {
                CHECK(pm_node_string(reread, 0U, "a longer swapped label"));
                uasset_property_value_release(reread);
            }
            uasset_package_release(reopened);
        }
        uasset_buffer_release(bytes);
        uasset_package_release(package);
    }
}

void test_legacy_version_gate(int swapped) {
    const pm_wire stream = build_legacy_count_stream(swapped);
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    uasset_package* package = pm_package_create(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue5 = 1000;
    if (swapped != 0) {
        package->package.byte_swapped = true;
        package->package.summary.byte_swapped = true;
    }
    pm_wire payload;
    std::memset(&payload, 0, sizeof(payload));
    pm_bytes(&payload, stream.bytes, stream.pos);
    pm_u32(&payload, 0U, swapped); /* lazy GUID marker false */
    uint32_t export_index = 0U;
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = PM_N_ASSET;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 0U;
    CHECK(uasset_package_add_export(package, &entry, payload.bytes, payload.pos, &export_index,
                                    &error) == UASSET_OK &&
          export_index == 0U);
    uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
    value.signed_integer = 42;
    CHECK(apply_replace(package, "Count", &value, &error));
    uasset_property_value* decoded = nullptr;
    CHECK(pm_decode_property_named(package, 0U, "Count", &decoded, nullptr));
    if (decoded != nullptr) {
        CHECK(pm_node_int32(decoded, 0U, 42));
        uasset_property_value_release(decoded);
    }
    uasset_package_release(package);
}

} // namespace

int main() {
    test_modern_byte_orders();
    test_legacy_version_gate(0);
    test_legacy_version_gate(1);
    if (GFailures != 0) {
        std::fprintf(stderr, "%d property mutation byte-order check(s) failed\n", GFailures);
        return 1;
    }
    std::printf("[PASS] integration.cpp.api.property_mutation_byte_order\n");
    return 0;
}
