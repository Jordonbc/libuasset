#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/reference_values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "core/versioning.h"

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

unsigned GFailures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum NameIndex : uint32_t {
    N_NONE = 0,
    N_CORE = 1,
    N_PACKAGE = 2,
    N_CLASS = 3,
    N_OBJECT = 4,
    N_HOLDER = 5,
    N_TARGET = 6,
    N_VALUE = 7,
    N_LAZY = 8,
    N_CLASS_PROP = 9,
    N_INTERFACE_PROP = 10
};

const char* const GNames[] = {"None",
                              "/Script/CoreUObject",
                              "Package",
                              "Class",
                              "Object",
                              "Holder",
                              "Target",
                              "Value",
                              "LazyObjectProperty",
                              "ClassProperty",
                              "InterfaceProperty"};

const uint32_t GGuidWords[4]{0x11223344U, 0x55667788U, 0x99aabbccU, 0xddeeff00U};

void word(std::vector<uint8_t>& out, uint32_t value, bool swapped) {
    for (size_t i = 0; i < 4U; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 3U - i : i) * 8U)));
}

void name_ref(std::vector<uint8_t>& out, uint32_t index, bool swapped) {
    word(out, index, swapped);
    word(out, 0U, swapped);
}

std::vector<uint8_t> holder_payload(bool swapped, uint32_t type_index, uint32_t initial_index) {
    std::vector<uint8_t> payload;
    payload.push_back(0U); /* root class-control */
    name_ref(payload, N_VALUE, swapped);
    name_ref(payload, type_index, swapped);
    word(payload, 0U, swapped); /* complete type InnerCount */
    word(payload, 4U, swapped); /* Size */
    payload.push_back(0U);      /* flags */
    word(payload, initial_index, swapped);
    name_ref(payload, N_NONE, swapped); /* script terminator */
    word(payload, 0U, swapped);         /* lazy marker absent */
    return payload;
}

std::vector<uint8_t> target_payload(bool swapped) {
    std::vector<uint8_t> payload;
    payload.push_back(0U);
    name_ref(payload, N_NONE, swapped);
    word(payload, 1U, swapped); /* bHasGuid = true */
    for (uint32_t value : GGuidWords)
        word(payload, value, swapped);
    return payload;
}

Owner make_package(bool swapped, uint32_t type_index) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p != nullptr);
    if (p == nullptr)
        return p;
    p->package.summary.versions.ue4 = 522;
    p->package.summary.versions.ue5 = 1018U;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    uint32_t index = 0U;
    for (const char* text : GNames)
        CHECK(uasset_package_add_name(p.get(), text, &index, nullptr) == UASSET_OK);
    uasset_import_info imp{};
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    imp.class_name.index = N_CLASS;
    imp.outer_index = -1;
    imp.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);

    const std::vector<uint8_t> holder = holder_payload(swapped, type_index, 0U);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_HOLDER;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<int64_t>(holder.size() - 4U);
    uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(p.get(), &entry, holder.data(), holder.size(), &export_index,
                                nullptr) == UASSET_OK);
    const std::vector<uint8_t> target = target_payload(swapped);
    entry.object_name.index = N_TARGET;
    entry.script_serialization_end_offset = 9; /* root control + None */
    CHECK(uasset_package_add_export(p.get(), &entry, target.data(), target.size(), &export_index,
                                nullptr) == UASSET_OK);
    return p;
}

uasset_object_property_frame discover_frame(const Owner& p) {
    uasset_object_property_frame frame{};
    uasset_tagged_property_list* list = nullptr;
    CHECK(uasset_package_read_export_properties(const_cast<uasset_package*>(p.get()), 0U, &frame, &list,
                                            nullptr) == UASSET_OK);
    if (list != nullptr)
        uasset_tagged_property_list_release(list);
    return frame;
}

int32_t read_property_index(const Owner& p, uint32_t expected_kind) {
    const uasset_object_property_frame frame = discover_frame(p);
    uasset_reference_property_value value{};
    CHECK(uasset_package_get_reference_property_value(p.get(), &frame.stream, 0U, &value, nullptr) ==
          UASSET_OK);
    CHECK(value.property_kind == expected_kind);
    return value.package_index;
}

std::vector<uint8_t> export_bytes(const Owner& p, uint32_t index) {
    const uint8_t* data = nullptr;
    size_t size = 0U;
    CHECK(uasset_package_get_export_payload(const_cast<uasset_package*>(p.get()), index, &data, &size,
                                        nullptr) == UASSET_OK);
    std::vector<uint8_t> out;
    if (data != nullptr)
        out.assign(data, data + size);
    return out;
}

void test_lazy_guid_proof_retarget() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, N_LAZY);
        if (!p)
            continue;
        const std::vector<uint8_t> target_before = export_bytes(p, 1U);
        const uasset_object_property_frame frame = discover_frame(p);
        // The unrestricted setter still refuses non-null lazy retargets.
        CHECK(uasset_package_set_reference_property_value(p.get(), &frame.stream, 0U,
                                                      UASSET_REFERENCE_PROPERTY_LAZY, 1,
                                                      nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(read_property_index(p, UASSET_REFERENCE_PROPERTY_LAZY) == 0);
        CHECK(uasset_package_set_lazy_reference_property_value_with_guid_proof(
                  p.get(), &frame.stream, 0U, 2, GGuidWords, nullptr) == UASSET_OK);
        CHECK(read_property_index(p, UASSET_REFERENCE_PROPERTY_LAZY) == 2);
        CHECK(export_bytes(p, 1U) == target_before);

        // Wrong proof fails atomically.
        const uint32_t wrong[4]{GGuidWords[0] ^ 1U, GGuidWords[1], GGuidWords[2], GGuidWords[3]};
        CHECK(uasset_package_set_lazy_reference_property_value_with_guid_proof(
                  p.get(), &frame.stream, 0U, 2, wrong, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(read_property_index(p, UASSET_REFERENCE_PROPERTY_LAZY) == 2);
        // Imported target cannot carry a local GUID annotation.
        CHECK(uasset_package_set_lazy_reference_property_value_with_guid_proof(
                  p.get(), &frame.stream, 0U, -1, GGuidWords, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        // Clearing requires zero proof words and leaves target annotation intact.
        const uint32_t zero[4]{0U, 0U, 0U, 0U};
        CHECK(uasset_package_set_lazy_reference_property_value_with_guid_proof(
                  p.get(), &frame.stream, 0U, 0, zero, nullptr) == UASSET_OK);
        CHECK(read_property_index(p, UASSET_REFERENCE_PROPERTY_LAZY) == 0);
        CHECK(export_bytes(p, 1U) == target_before);
        CHECK(uasset_package_set_lazy_reference_property_value_with_guid_proof(
                  p.get(), &frame.stream, 0U, 0, GGuidWords, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }
}

void test_class_and_interface_reference_writers() {
    for (const bool swapped : {false, true}) {
        for (const uint32_t type_index : {N_CLASS_PROP, N_INTERFACE_PROP}) {
            const uint32_t expected_kind = type_index == N_CLASS_PROP
                                               ? UASSET_REFERENCE_PROPERTY_CLASS
                                               : UASSET_REFERENCE_PROPERTY_INTERFACE;
            Owner p = make_package(swapped, type_index);
            if (!p)
                continue;
            const uasset_object_property_frame frame = discover_frame(p);
            CHECK(uasset_package_set_reference_property_value(p.get(), &frame.stream, 0U, expected_kind,
                                                          2, nullptr) == UASSET_OK);
            CHECK(read_property_index(p, expected_kind) == 2);
            CHECK(uasset_package_set_reference_property_value(p.get(), &frame.stream, 0U, expected_kind,
                                                          0, nullptr) == UASSET_OK);
            CHECK(read_property_index(p, expected_kind) == 0);
            CHECK(uasset_package_set_reference_property_value(p.get(), &frame.stream, 0U, expected_kind,
                                                          -99,
                                                          nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_package_set_reference_property_value(
                      p.get(), &frame.stream, 0U, UASSET_REFERENCE_PROPERTY_OBJECT, 2, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
        }
    }
}
} // namespace

int main() {
    test_lazy_guid_proof_retarget();
    test_class_and_interface_reference_writers();
    if (GFailures != 0) {
        std::fprintf(stderr, "%u failure(s)\n", GFailures);
        return 1;
    }
    return 0;
}
