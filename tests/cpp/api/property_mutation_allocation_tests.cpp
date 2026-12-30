// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/property_mutation.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"

namespace {

using allocation_test::check_structured_internal;
using allocation_test::injected_call;
using allocation_test::live_allocations;
using allocation_test::sweep_allocation_failures;
using allocation_test::SweepResult;

constexpr const char* GNames[] = {"None",  "/Script/CoreUObject", "Package", "Class", "Object",
                                  "Asset", "IntProperty",         "Count",   "Text",  "Value"};
enum {
    NNone = 0,
    NCore,
    NPackage,
    NClass,
    NObject,
    NAsset,
    NIntProperty,
    NCount,
    NText,
    NValue,
    NCountTotal
};

void put_u32(std::uint8_t* out, std::size_t& at, std::uint32_t value) {
    for (unsigned int index = 0U; index < 4U; ++index) {
        out[at++] = static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU);
    }
}

void put_name(std::uint8_t* out, std::size_t& at, std::uint32_t index) {
    put_u32(out, at, index);
    put_u32(out, at, 0U);
}

void build_payload(std::uint8_t* payload, std::size_t& payload_size, std::size_t& script_end) {
    std::memset(payload, 0, 256U);
    std::size_t at = 0U;
    payload[at++] = 0U; /* class-control byte */
    put_name(payload, at, NCount);
    put_name(payload, at, NIntProperty);
    put_u32(payload, at, 0U); /* type-tree children */
    put_u32(payload, at, 4U); /* value size */
    payload[at++] = 0U;       /* flags */
    put_u32(payload, at, 5U);
    put_name(payload, at, NNone);
    script_end = at;
    put_u32(payload, at, 0U); /* lazy GUID marker */
    payload_size = at;
}

uasset_package* make_package() {
    uasset_package* package = uasset_package_create(nullptr);
    if (package == nullptr) {
        return nullptr;
    }
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < static_cast<std::uint32_t>(NCountTotal); ++name) {
        if (uasset_package_add_name(package, GNames[name], &index, nullptr) != UASSET_OK ||
            index != name) {
            uasset_package_release(package);
            return nullptr;
        }
    }
    uasset_import_info import{};
    import.class_package.index = NCore;
    import.class_name.index = NPackage;
    import.object_name.index = NCore;
    if (uasset_package_add_import(package, &import, &index, nullptr) != UASSET_OK) {
        uasset_package_release(package);
        return nullptr;
    }
    import = {};
    import.class_package.index = NCore;
    import.class_name.index = NClass;
    import.outer_index = -1;
    import.object_name.index = NObject;
    if (uasset_package_add_import(package, &import, &index, nullptr) != UASSET_OK) {
        uasset_package_release(package);
        return nullptr;
    }
    std::uint8_t payload[256];
    std::size_t payload_size = 0U;
    std::size_t script_end = 0U;
    build_payload(payload, payload_size, script_end);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = NAsset;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    if (uasset_package_add_export(package, &entry, payload, payload_size, &index, nullptr) !=
            UASSET_OK ||
        index != 0U) {
        uasset_package_release(package);
        return nullptr;
    }
    return package;
}

} // namespace

int main() {
    const long baseline = live_allocations();
    sweep_allocation_failures("uasset_package_apply_property_mutation", [&](long failure_index) {
        uasset_package* package = make_package();
        allocation_test::check(package != nullptr, "package != nullptr", __LINE__);
        if (package == nullptr) {
            return SweepResult{};
        }
        uasset_property_path_segment path{};
        path.struct_size = sizeof(path);
        path.kind = UASSET_PROPERTY_PATH_SEGMENT_FIELD;
        path.field_name = "Count";
        uasset_property_mutation_value value{};
        value.struct_size = sizeof(value);
        value.kind = UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER;
        value.signed_integer = 9;
        uasset_property_mutation mutation{};
        mutation.struct_size = sizeof(mutation);
        mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
        mutation.path = &path;
        mutation.path_count = 1U;
        mutation.value = &value;
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_package_apply_property_mutation(package, 0U, &mutation, nullptr, &error);
        });
        if (result.status == UASSET_OK) {
            allocation_test::check(error.code == UASSET_OK, "error.code == UASSET_OK", __LINE__);
        } else if (!result.escaped_exception) {
            check_structured_internal(error);
        }
        uasset_package_release(package);
        allocation_test::check(live_allocations() == baseline, "live_allocations() == baseline",
                               __LINE__);
        return result;
    });
    if (allocation_test::GFailures != 0) {
        std::fprintf(stderr, "%d property mutation allocation check(s) failed\n",
                     allocation_test::GFailures);
        return 1;
    }
    std::printf("[PASS] integration.cpp.api.property_mutation_allocation\n");
    return 0;
}
