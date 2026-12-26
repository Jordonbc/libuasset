#include <libuasset/advanced/objects/native_object.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/name_table.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::uint32_t GFunctionFlagNet = 0x40U;
constexpr std::int32_t GDuplicateFirstPropertyToInit = -2;
constexpr std::int32_t GDuplicateNumParms = 2;
constexpr std::int32_t GDuplicateParmsSize = 16;
constexpr std::int32_t GDuplicateReturnValueOffset = 8;
constexpr std::int16_t GRepOffset = 6;
constexpr std::int32_t GOldestSupportedUe4Version = 522;
constexpr std::int32_t GCurrentUe5Version = 1018;
constexpr std::int64_t GScriptEnd = 9;
constexpr std::uint64_t GNativeTailOffset = 13;

void put16(Bytes& out, std::uint16_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        return;
    }
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void put32(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

void putName(Bytes& out, std::uint32_t index, bool swapped) {
    put32(out, index, swapped);
    put32(out, 0U, swapped);
}

Bytes make_function_payload(bool swapped, bool net, bool truncated) {
    Bytes payload;
    payload.push_back(0U);                                /* Root class-control byte. */
    putName(payload, 0U, swapped);                        /* None terminator. */
    put32(payload, 0U, swapped);                          /* Lazy marker without GUID. */
    put32(payload, 0U, swapped);                          /* SuperStruct. */
    put32(payload, 0U, swapped);                          /* Children count. */
    put32(payload, 0U, swapped);                          /* PropertyCount. */
    put32(payload, 0U, swapped);                          /* ScriptBytecodeSize. */
    put32(payload, 0U, swapped);                          /* SerializedScriptSize. */
    put32(payload, net ? GFunctionFlagNet : 0U, swapped); /* FunctionFlags. */
    if (net) {
        put16(payload, static_cast<std::uint16_t>(GRepOffset), swapped);
    }
    put32(payload, 0U, swapped); /* EventGraphFunction. */
    put32(payload, 0U, swapped); /* EventGraphCallOffset. */
    put32(payload, static_cast<std::uint32_t>(GDuplicateNumParms), swapped);
    put32(payload, static_cast<std::uint32_t>(GDuplicateParmsSize), swapped);
    put32(payload, static_cast<std::uint32_t>(GDuplicateReturnValueOffset), swapped);
    put32(payload, static_cast<std::uint32_t>(GDuplicateFirstPropertyToInit), swapped);
    if (truncated) {
        payload.pop_back();
    }
    return payload;
}

PackageOwner make_package(const Bytes& payload, std::int64_t script_end, bool swapped) {
    const char* names[] = {"None", "/Script/CoreUObject", "Package", "Class", "Function", "Asset"};
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (package == nullptr) {
        return package;
    }
    package->package.summary.versions.ue4 = GOldestSupportedUe4Version;
    package->package.summary.versions.ue5 = GCurrentUe5Version;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    std::uint32_t index = 0U;
    for (const char* name : names) {
        if (uasset_package_add_name(package.get(), name, &index, nullptr) != UASSET_OK) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info outer;
    std::memset(&outer, 0, sizeof(outer));
    outer.class_package.index = 1;
    outer.class_name.index = 2;
    outer.object_name.index = 1;
    if (uasset_package_add_import(package.get(), &outer, &index, nullptr) != UASSET_OK || index != 0U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_import_info function_type;
    std::memset(&function_type, 0, sizeof(function_type));
    function_type.class_package.index = 1;
    function_type.class_name.index = 3;
    function_type.object_name.index = 4;
    function_type.outer_index = -1;
    if (uasset_package_add_import(package.get(), &function_type, &index, nullptr) != UASSET_OK ||
        index != 1U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(), &index,
                              nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

uasset_native_object_decode_options duplicate_options() {
    uasset_native_object_decode_options options;
    std::memset(&options, 0, sizeof(options));
    options.struct_size = static_cast<std::uint32_t>(sizeof(options));
    options.duplicate_archive = 1U;
    return options;
}

void test_duplicate_fields(bool swapped, bool net) {
    Bytes payload = make_function_payload(swapped, net, false);
    PackageOwner package = make_package(payload, GScriptEnd, swapped);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    uasset_native_object* ordinary = nullptr;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_decode_native_object(package.get(), 0U, &ordinary, &error) == UASSET_OK);
    CHECK(ordinary != nullptr);
    if (ordinary != nullptr) {
        uasset_native_object_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_native_object_get_info(ordinary, &info, &error) == UASSET_OK);
        CHECK(info.kind == UASSET_NATIVE_OBJECT_FUNCTION && info.has_duplicate_fields == 0U &&
              info.num_parms == 0 && info.parms_size == 0 && info.return_value_offset == 0 &&
              info.first_property_to_init == 0 && info.trailing_size == 16U);
        CHECK(info.has_function_flags == 1U &&
              info.function_flags == (net ? GFunctionFlagNet : 0U) &&
              info.has_rep_offset == static_cast<std::uint8_t>(net ? 1U : 0U) &&
              (!net || info.rep_offset == GRepOffset) && info.has_event_graph == 1U);
        CHECK(info.has_schema_list == 1U && info.property_count == 0U &&
              info.has_script_bytecode == 1U && info.serialized_script_size == 0U &&
              info.native_tail_offset == GNativeTailOffset);
        uasset_native_object_release(ordinary);
    }

    const uasset_native_object_decode_options options = duplicate_options();
    uasset_native_object* duplicate = nullptr;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_decode_native_object_with_options(package.get(), 0U, nullptr, &options,
                                                       &duplicate, &error) == UASSET_OK);
    CHECK(duplicate != nullptr);
    if (duplicate != nullptr) {
        uasset_native_object_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_native_object_get_info(duplicate, &info, &error) == UASSET_OK);
        CHECK(info.kind == UASSET_NATIVE_OBJECT_FUNCTION && info.has_duplicate_fields == 1U &&
              info.num_parms == GDuplicateNumParms && info.parms_size == GDuplicateParmsSize &&
              info.return_value_offset == GDuplicateReturnValueOffset &&
              info.first_property_to_init == GDuplicateFirstPropertyToInit &&
              info.trailing_size == 0U);
        CHECK(info.function_flags == (net ? GFunctionFlagNet : 0U) &&
              info.has_rep_offset == static_cast<std::uint8_t>(net ? 1U : 0U) &&
              (!net || info.rep_offset == GRepOffset));
        uasset_native_object_release(duplicate);
    }
}

void test_malformed_and_invalid_options() {
    const bool swapped = false;
    Bytes payload = make_function_payload(swapped, false, true);
    PackageOwner package = make_package(payload, GScriptEnd, swapped);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const uasset_native_object_decode_options options = duplicate_options();
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    uasset_native_object* sentinel = reinterpret_cast<uasset_native_object*>(0x1234U);
    uasset_native_object* unchanged = sentinel;
    CHECK(uasset_package_decode_native_object_with_options(package.get(), 0U, nullptr, &options,
                                                       &unchanged,
                                                       &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unchanged == sentinel && error.code == UASSET_ERROR_MALFORMED_PROPERTY);

    uasset_native_object_decode_options invalid = duplicate_options();
    invalid.duplicate_archive = 2U;
    unchanged = sentinel;
    CHECK(uasset_package_decode_native_object_with_options(package.get(), 0U, nullptr, &invalid,
                                                       &unchanged,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == sentinel && error.code == UASSET_ERROR_INVALID_ARGUMENT);

    invalid = duplicate_options();
    invalid.struct_size = 1U;
    unchanged = sentinel;
    CHECK(uasset_package_decode_native_object_with_options(package.get(), 0U, nullptr, &invalid,
                                                       &unchanged,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == sentinel && error.code == UASSET_ERROR_INVALID_ARGUMENT);

    invalid = duplicate_options();
    invalid.reserved[1] = 1U;
    unchanged = sentinel;
    CHECK(uasset_package_decode_native_object_with_options(package.get(), 0U, nullptr, &invalid,
                                                       &unchanged,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == sentinel && error.code == UASSET_ERROR_INVALID_ARGUMENT);

    unchanged = sentinel;
    CHECK(uasset_package_decode_native_object_with_options(nullptr, 0U, nullptr, &options, &unchanged,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == sentinel && error.code == UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        for (const bool net : {false, true}) {
            test_duplicate_fields(swapped, net);
        }
    }
    test_malformed_and_invalid_options();
    return GFailures == 0 ? 0 : 1;
}
