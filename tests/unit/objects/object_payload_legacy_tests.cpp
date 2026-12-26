#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/name_table.h>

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

void put32(Bytes& out, std::uint32_t value) {
    for (unsigned index = 0; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void putName(Bytes& out, std::uint32_t index, std::uint32_t number = 0U) {
    put32(out, index);
    put32(out, number);
}

bool save(uasset_package* package, Bytes& out) {
    uasset_error error{};
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    if (uasset_package_write_memory(package, nullptr, &data, &size, &error) != UASSET_OK) {
        std::fprintf(stderr, "write: %s\n", error.message);
        return false;
    }
    const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> holder(data,
                                                                             uasset_buffer_release);
    out.assign(data, data + size);
    return true;
}

void put32Be(Bytes& out, std::uint32_t value) {
    for (unsigned index = 0; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * (3U - index))) & 0xFFU));
    }
}

Package make_package(std::int32_t ue5, std::int32_t class_index, const Bytes& payload,
                     Bytes& serialized, bool swapped = false, std::int64_t script_end = 0) {
    Package source(uasset_package_create(nullptr), uasset_package_release);
    if (!source) {
        return source;
    }
    source->package.summary.versions.ue5 = ue5;
    source->package.summary.byte_swapped = swapped;
    source->package.byte_swapped = swapped;
    const char* names[] = {"None", "/Script/CoreUObject", "Package", "Class", "Object", "Asset"};
    std::uint32_t index = 0U;
    for (const char* name : names) {
        if (uasset_package_add_name(source.get(), name, &index, nullptr) != UASSET_OK) {
            return Package(nullptr, uasset_package_release);
        }
    }
    uasset_import_info outer{};
    outer.class_package.index = 1U;
    outer.class_name.index = 2U;
    outer.object_name.index = 1U;
    if (uasset_package_add_import(source.get(), &outer, &index, nullptr) != UASSET_OK) {
        return Package(nullptr, uasset_package_release);
    }
    outer.class_name.index = 3U;
    outer.object_name.index = 4U;
    outer.outer_index = -1;
    if (uasset_package_add_import(source.get(), &outer, &index, nullptr) != UASSET_OK) {
        return Package(nullptr, uasset_package_release);
    }
    uasset_export_info entry{};
    entry.class_index = class_index;
    entry.object_name.index = class_index == 0 ? 3U : 5U;
    entry.first_export_dependency = -1;
    entry.script_serialization_end_offset = script_end;
    if (uasset_package_add_export(source.get(), &entry, payload.data(), payload.size(), &index,
                              nullptr) != UASSET_OK) {
        return Package(nullptr, uasset_package_release);
    }
    if (!save(source.get(), serialized)) {
        return Package(nullptr, uasset_package_release);
    }
    uasset_error error{};
    return Package(uasset_package_open_memory(serialized.data(), serialized.size(), nullptr, &error),
                   uasset_package_release);
}

bool test_legacy_object_frame() {
    Bytes payload;
    putName(payload, 0U); /* None */
    put32(payload, 0U);   /* lazy marker without GUID */
    Bytes serialized;
    Package package = make_package(1000, -2, payload, serialized);
    CHECK(package != nullptr);
    uasset_object_payload* object = nullptr;
    CHECK(uasset_package_decode_object_payload(package.get(), 0U, &object, nullptr) == UASSET_OK);
    uasset_object_payload_info info{};
    CHECK(uasset_object_payload_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.family == UASSET_OBJECT_PAYLOAD_OBJECT && info.has_script_block &&
          info.script_offset == 0U && info.script_size == 8U && info.marker_offset == 8U &&
          info.marker_size == 4U && !info.has_lazy_guid && info.native_tail_offset == 12U &&
          info.native_tail_size == 0U && info.payload_size == 12U);
    uasset_object_payload_release(object);
    return true;
}

bool test_legacy_exact_uclass_frame() {
    Bytes payload;
    put32(payload, 1U); /* marker with GUID */
    put32(payload, 0x11111111U);
    put32(payload, 0x22222222U);
    put32(payload, 0x33333333U);
    put32(payload, 0x44444444U);
    payload.push_back(0xA5U);
    payload.push_back(0x5AU);
    Bytes serialized;
    Package package = make_package(1009, 0, payload, serialized);
    CHECK(package != nullptr);
    uasset_object_payload* object = nullptr;
    CHECK(uasset_package_decode_object_payload(package.get(), 0U, &object, nullptr) == UASSET_OK);
    uasset_object_payload_info info{};
    CHECK(uasset_object_payload_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.family == UASSET_OBJECT_PAYLOAD_EXACT_UCLASS && !info.has_script_block &&
          info.marker_offset == 0U && info.marker_size == 20U && info.has_lazy_guid &&
          info.lazy_guid_words[0] == 0x11111111U && info.lazy_guid_words[3] == 0x44444444U &&
          info.native_tail_offset == 20U && info.native_tail_size == 2U);
    uasset_object_payload_release(object);
    return true;
}

bool test_legacy_rejections() {
    Bytes trailing;
    putName(trailing, 0U);
    put32(trailing, 0U);
    trailing.push_back(0xFFU);
    Bytes serialized;
    Package package = make_package(1000, -2, trailing, serialized);
    CHECK(package != nullptr);
    uasset_object_payload* object = reinterpret_cast<uasset_object_payload*>(1U);
    CHECK(uasset_package_decode_object_payload(package.get(), 0U, &object, nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY &&
          object == reinterpret_cast<uasset_object_payload*>(1U));

    Bytes bad_marker;
    put32(bad_marker, 2U);
    package = make_package(1009, 0, bad_marker, serialized);
    CHECK(package != nullptr);
    object = reinterpret_cast<uasset_object_payload*>(1U);
    CHECK(uasset_package_decode_object_payload(package.get(), 0U, &object, nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY &&
          object == reinterpret_cast<uasset_object_payload*>(1U));
    return true;
}

bool test_swapped_object_frame() {
    Bytes payload;
    payload.push_back(0U); /* root class control */
    putName(payload, 0U);  /* None */
    put32Be(payload, 1U);  /* lazy marker with GUID, big endian */
    put32Be(payload, 0x11223344U);
    put32Be(payload, 0x55667788U);
    put32Be(payload, 0x99AABBCCU);
    put32Be(payload, 0xDDEEFF00U);
    Bytes serialized;
    Package package = make_package(1018, -2, payload, serialized, true, 9);
    CHECK(package != nullptr);
    uasset_object_payload* object = nullptr;
    uasset_error error{};
    uasset_error_clear(&error);
    const uasset_status status = uasset_package_decode_object_payload(package.get(), 0U, &object, &error);
    if (status != UASSET_OK) {
        std::fprintf(stderr, "swapped decode status %d: %s\n", static_cast<int>(status),
                     error.message);
    }
    CHECK(status == UASSET_OK);
    uasset_object_payload_info info{};
    CHECK(uasset_object_payload_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.payload_size == payload.size() && info.script_offset == 0U &&
          info.script_size == 9U && info.marker_offset == 9U && info.marker_size == 20U &&
          info.has_lazy_guid && info.lazy_guid_words[0] == 0x11223344U &&
          info.lazy_guid_words[3] == 0xDDEEFF00U && info.native_tail_offset == 29U &&
          info.native_tail_size == 0U);
    uasset_object_payload_release(object);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_legacy_object_frame() && test_legacy_exact_uclass_frame() &&
                   test_legacy_rejections() && test_swapped_object_frame()
               ? 0
               : 1;
}
