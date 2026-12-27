// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/native_object.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

using Bytes = std::vector<std::uint8_t>;
using Package = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

void put32_order(Bytes& out, std::uint32_t value, bool swapped) {
    for (unsigned index = 0U; index < 4U; ++index) {
        const unsigned shift = swapped ? 8U * (3U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}
void putName_order(Bytes& out, std::uint32_t index, bool swapped) {
    put32_order(out, index, swapped);
    put32_order(out, 0U, swapped);
}

bool test_blueprint_generated_class_native_payload(bool swapped) {
    const char* names[] = {"None",           "/Script/CoreUObject",     "Package", "Class",
                           "/Script/Engine", "BlueprintGeneratedClass", "Object",  "Asset"};
    Package package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    std::uint32_t index = 0U;
    for (const char* name : names) {
        CHECK(uasset_package_add_name(package.get(), name, &index, nullptr) == UASSET_OK);
    }
    uasset_import_info import{};
    import.class_package.index = 1U;
    import.class_name.index = 2U;
    import.object_name.index = 4U; /* /Script/Engine */
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK &&
          index == 0U);
    import.class_name.index = 3U;
    import.object_name.index = 5U; /* BlueprintGeneratedClass */
    import.outer_index = -1;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK &&
          index == 1U);

    Bytes payload;
    payload.push_back(0U);               /* root class control */
    putName_order(payload, 0U, swapped); /* None script terminator */
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    put32_order(payload, 0U, swapped);          /* lazy marker without GUID */
    put32_order(payload, 0U, swapped);          /* UStruct SuperStruct */
    put32_order(payload, 0U, swapped);          /* UStruct Children count */
    put32_order(payload, 0U, swapped);          /* PropertyCount */
    put32_order(payload, 0U, swapped);          /* ScriptBytecodeSize */
    put32_order(payload, 0U, swapped);          /* SerializedScriptSize */
    put32_order(payload, 0U, swapped);          /* FuncMap count */
    put32_order(payload, 0x00000001U, swapped); /* ClassFlags */
    put32_order(payload, 0U, swapped);          /* ClassWithin */
    putName_order(payload, 0U, swapped);        /* ClassConfigName None */
    put32_order(payload, 0U, swapped);          /* Interfaces count */
    put32_order(payload, 0U, swapped);          /* ClassGeneratedBy */
    put32_order(payload, 0U, swapped);          /* bDeprecatedForceScriptOrder */
    putName_order(payload, 0U, swapped);        /* dummy FName */
    put32_order(payload, 0U, swapped);          /* bCooked */
    put32_order(payload, 1U, swapped);          /* ClassDefaultObject reference */
    payload.push_back(0x5AU);                   /* opaque trailing editor-tag/CDO-body bytes */
    payload.push_back(0xA5U);

    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 7U;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(), &index,
                                    nullptr) == UASSET_OK &&
          index == 0U);
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;

    uasset_native_object* object = nullptr;
    CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, nullptr) == UASSET_OK);
    uasset_native_object_info info{};
    CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_OBJECT_CLASS && info.native_tail_offset == 13U &&
          info.class_flags == 1U && info.has_class_default_object &&
          info.class_default_object == 1 && info.trailing_size == 2U &&
          info.trailing_offset + info.trailing_size == payload.size());
    const std::uint8_t* trailing = nullptr;
    size_t trailing_size = 0U;
    CHECK(uasset_native_object_get_trailing_bytes(object, &trailing, &trailing_size, nullptr) ==
              UASSET_OK &&
          trailing_size == 2U && trailing[0] == 0x5AU && trailing[1] == 0xA5U);
    uasset_native_object_release(object);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_blueprint_generated_class_native_payload(false) &&
                   test_blueprint_generated_class_native_payload(true)
               ? 0
               : 1;
}
