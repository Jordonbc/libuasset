#include <libuasset/libuasset_numeric.h>
#include <libuasset/libuasset_object_properties.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string_view>
#include <vector>

#include "c_api_internal.h"

namespace {
using Bytes = std::vector<std::uint8_t>;
using Package = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using Snapshot = std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)>;

enum Names { none, core, package, cls, object, health, int_property, asset, derived, other };
enum class ClassShape { exact, derived_type, spoofed_outer, wrong_metaclass, numbered };

void word(Bytes& out, std::uint32_t value, bool swapped) {
    for (unsigned index = 0; index < 4; ++index) {
        out.push_back(static_cast<std::uint8_t>(value >> (8U * (swapped ? 3U - index : index))));
    }
}

Bytes wire(bool swapped, bool with_guid, bool empty = false) {
    Bytes out;
    if (!empty) {
        word(out, health, swapped); word(out, 0, swapped);
        word(out, int_property, swapped); word(out, 0, swapped);
        word(out, 4, swapped); // Size
        word(out, 0, swapped); // ArrayIndex
        out.push_back(0);      // Legacy optional property GUID not written
        word(out, 0x12345678, swapped);
    }
    word(out, none, swapped); word(out, 0, swapped);
    word(out, with_guid ? 1U : 0U, swapped);
    if (with_guid) {
        word(out, 0x11223344, swapped); word(out, 0x55667788, swapped);
        word(out, 0x99aabbcc, swapped); word(out, 0xddeeff00, swapped);
    }
    return out;
}

bool save(lu_package* source, Bytes& out) {
    lu_error error{};
    std::uint8_t* data = nullptr;
    std::size_t size = 0;
    if (lu_package_write_memory(source, nullptr, &data, &size, &error) != LU_OK) {
        std::fprintf(stderr, "save: %s\n", error.message);
        return false;
    }
    const std::unique_ptr<std::uint8_t, decltype(&lu_buffer_release)> buffer(data, lu_buffer_release);
    out.assign(data, data + size);
    return true;
}

bool encode(const Bytes& payload, std::int32_t ue5, bool swapped, ClassShape shape,
            bool cdo, Bytes& serialized) {
    Package source(lu_package_create(nullptr), lu_package_release);
    if (!source) {
        return false;
    }
    // The private fields here only seed independent fixture versions. Reads,
    // typed edits, writes and all checks on the reopened package use the C ABI.
    source->package.summary.versions.ue5 = ue5;
    source->package.summary.byte_swapped = swapped;
    source->package.byte_swapped = swapped;
    const char* strings[]{"None", "/Script/CoreUObject", "Package", "Class", "Object",
                          "Health", "IntProperty", "Asset", "Derived", "/Game/Other"};
    std::uint32_t index = 0;
    for (const auto* name : strings) {
        if (lu_package_add_name(source.get(), name, &index, nullptr) != LU_OK) {
            return false;
        }
    }
    lu_import_info outer{};
    outer.class_name.index = package;
    outer.class_package.index = core;
    outer.object_name.index = shape == ClassShape::spoofed_outer ? other : core;
    if (lu_package_add_import(source.get(), &outer, &index, nullptr) != LU_OK || index != 0) {
        return false;
    }
    lu_import_info type{};
    type.class_name.index = shape == ClassShape::wrong_metaclass ? package : cls;
    type.class_package.index = core;
    type.object_name.index = shape == ClassShape::derived_type ? derived : object;
    type.object_name.number = shape == ClassShape::numbered ? 1 : 0;
    type.outer_index = -1;
    if (shape == ClassShape::spoofed_outer) {
        // Path resolution alone reports the exact native name because this
        // explicit name masks the structurally contradictory outer import.
        type.has_package_name = 1;
        type.package_name.index = core;
    }
    if (lu_package_add_import(source.get(), &type, &index, nullptr) != LU_OK || index != 1) {
        return false;
    }
    lu_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = asset;
    entry.object_flags = cdo ? 0x10U : 0U;
    entry.first_export_dependency = -1;
    return lu_package_add_export(source.get(), &entry, payload.data(), payload.size(), &index,
                                 nullptr) == LU_OK && save(source.get(), serialized);
}

bool inspect(std::string_view label, const Bytes& serialized, const Bytes& wire_bytes,
             lu_status expected, bool swapped = false, bool with_guid = false, bool empty = false) {
    lu_error error{};
    Package loaded(lu_package_open_memory(serialized.data(), serialized.size(), nullptr, &error),
                   lu_package_release);
    if (!loaded) {
        std::fprintf(stderr, "%.*s open: %s\n", static_cast<int>(label.size()), label.data(),
                     error.message);
        return false;
    }
    lu_object_property_frame frame{};
    frame.native_tail_offset = 0xbeef;
    lu_tagged_property_list* list = nullptr;
    const auto status = lu_package_read_export_properties(loaded.get(), 0, &frame, &list, &error);
    const Snapshot properties(list, lu_tagged_property_list_release);
    if (status != expected) {
        std::fprintf(stderr, "%.*s discovery: status %d, expected %d; %s\n",
                     static_cast<int>(label.size()), label.data(), status, expected, error.message);
        return false;
    }
    if (expected != LU_OK) {
        return !properties && frame.native_tail_offset == 0xbeef && error.code == expected;
    }
    const auto expected_tag_bytes = wire_bytes.size() - (with_guid ? 20U : 4U);
    if (!properties || lu_tagged_property_list_count(properties.get()) != (empty ? 0U : 1U) ||
        frame.stream.offset != 0 || frame.stream.length != expected_tag_bytes ||
        frame.stream.class_stream != 1 || frame.native_tail_offset != wire_bytes.size() ||
        frame.is_class_default_object || !frame.has_lazy_guid_marker ||
        (frame.has_lazy_guid != with_guid) ||
        (with_guid && (frame.lazy_guid_words[0] != 0x11223344 || frame.lazy_guid_words[3] != 0xddeeff00))) {
        return false;
    }
    if (empty) {
        return true;
    }
    lu_tagged_property_info info{};
    lu_numeric_value value{};
    if (lu_tagged_property_list_get(properties.get(), 0, &info, &error) != LU_OK || info.modern ||
        !info.has_value_bytes || info.value_size != 4 ||
        lu_package_get_numeric_property(loaded.get(), &frame.stream, 0, &value, &error) != LU_OK ||
        value.kind != LU_NUMERIC_INT32 || value.value.i32 != 0x12345678) {
        return false;
    }
    value.value.i32 = 0x01020304;
    if (lu_package_set_numeric_property(loaded.get(), &frame.stream, 0, &value, &error) != LU_OK) {
        return false;
    }
    Bytes after;
    if (!save(loaded.get(), after)) {
        return false;
    }
    Package moved(lu_package_open_memory(after.data(), after.size(), nullptr, &error),
                  lu_package_release);
    const std::uint8_t* payload = nullptr;
    std::size_t moved_size = 0;
    Bytes expected_wire = wire_bytes;
    Bytes value_bytes;
    word(value_bytes, 0x01020304, swapped);
    std::copy(value_bytes.begin(), value_bytes.end(),
              expected_wire.begin() + static_cast<std::ptrdiff_t>(info.value_offset));
    if (!moved || lu_package_get_export_payload(moved.get(), 0, &payload, &moved_size, &error) != LU_OK ||
        !payload || moved_size != expected_wire.size() ||
        !std::equal(expected_wire.begin(), expected_wire.end(), payload)) {
        return false;
    }
    list = nullptr;
    const auto rediscovered = lu_package_read_export_properties(moved.get(), 0, &frame, &list, &error);
    const Snapshot new_properties(list, lu_tagged_property_list_release);
    return rediscovered == LU_OK && lu_tagged_property_list_count(new_properties.get()) == 1 &&
           lu_package_get_numeric_property(moved.get(), &frame.stream, 0, &value, nullptr) == LU_OK &&
           value.kind == LU_NUMERIC_INT32 && value.value.i32 == 0x01020304;
}

bool positive(const std::filesystem::path& output_dir) {
    for (const auto version : {1000, 1009}) {
        for (const bool endian : {false, true}) {
            for (const bool guid : {false, true}) {
                const auto payload = wire(endian, guid);
                Bytes serialized;
                if (!encode(payload, version, endian, ClassShape::exact, false, serialized) ||
                    !inspect("exact legacy UObject", serialized, payload, LU_OK, endian, guid)) {
                    return false;
                }
                if (version == 1009 && guid && !output_dir.empty()) {
                    std::ofstream file(output_dir / (endian ? "legacy-object-be.uasset" :
                                                               "legacy-object-le.uasset"),
                                       std::ios::binary);
                    file.write(reinterpret_cast<const char*>(serialized.data()),
                               static_cast<std::streamsize>(serialized.size()));
                    if (!file) {
                        return false;
                    }
                }
            }
        }
    }
    const auto payload = wire(false, false, true);
    Bytes serialized;
    return encode(payload, 1009, false, ClassShape::exact, false, serialized) &&
           inspect("genuine legacy empty stream", serialized, payload, LU_OK, false, false, true);
}

bool negative() {
    Bytes canonical = wire(false, false);
    const auto expect = [&](std::string_view label, const Bytes& bytes, lu_status result,
                            ClassShape shape = ClassShape::exact, bool cdo = false,
                            std::int32_t ue5 = 1009) {
        Bytes serialized;
        return encode(bytes, ue5, false, shape, cdo, serialized) &&
               inspect(label, serialized, bytes, result);
    };
    Bytes prefixed = canonical;
    prefixed.insert(prefixed.begin(), 4, 0xff);
    Bytes suffixed = canonical;
    suffixed.push_back(0x7f);
    Bytes invalid_marker = canonical;
    invalid_marker[canonical.size() - 4] = 2;
    Bytes missing_marker = canonical;
    missing_marker.resize(canonical.size() - 4);
    Bytes partial_guid = wire(false, true);
    partial_guid.pop_back();
    return expect("known derived class", canonical, LU_ERROR_UNSUPPORTED_OPERATION, ClassShape::derived_type) &&
           expect("explicit path spoof", canonical, LU_ERROR_UNSUPPORTED_OPERATION, ClassShape::spoofed_outer) &&
           expect("wrong metaclass", canonical, LU_ERROR_UNSUPPORTED_OPERATION, ClassShape::wrong_metaclass) &&
           expect("numbered class name", canonical, LU_ERROR_UNSUPPORTED_OPERATION, ClassShape::numbered) &&
           expect("legacy CDO", canonical, LU_ERROR_UNSUPPORTED_OPERATION, ClassShape::exact, true) &&
           expect("unsupported UE4 fallback", canonical, LU_ERROR_UNSUPPORTED_OPERATION,
                  ClassShape::exact, false, 0) &&
           expect("no >=1010 fallback", canonical, LU_ERROR_UNSUPPORTED_OPERATION,
                  ClassShape::exact, false, 1010) &&
           expect("native-looking prefix followed by real tags", prefixed, LU_ERROR_MALFORMED_STRUCTURE) &&
           expect("unexpected native tail", suffixed, LU_ERROR_MALFORMED_PROPERTY) &&
           expect("invalid marker", invalid_marker, LU_ERROR_MALFORMED_PROPERTY) &&
           expect("absent marker", missing_marker, LU_ERROR_MALFORMED_PROPERTY) &&
           expect("partial GUID", partial_guid, LU_ERROR_MALFORMED_PROPERTY);
}
} // namespace

int main(int argc, char** argv) {
    std::filesystem::path output_dir;
    if (argc == 2) {
        output_dir = argv[1];
        std::error_code error;
        std::filesystem::create_directories(output_dir, error);
        if (error) {
            return 1;
        }
    }
    return positive(output_dir) && negative() ? 0 : 1;
}
