// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/numeric.h>
#include <libuasset/advanced/property/object_properties.h>

#include <cstdio>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {
using PackageHandle = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using BufferHandle = std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)>;
using ListHandle =
    std::unique_ptr<uasset_tagged_property_list, decltype(&uasset_tagged_property_list_release)>;

bool check_version(std::int32_t version, bool swapped) {
    PackageHandle source(uasset_package_create(nullptr), uasset_package_release);
    if (!source) {
        return false;
    }
    // Only fixture creation needs the private controls to select historical
    // package and byte orders. Reopened input and every assertion use the C ABI.
    source->package.summary.versions.ue5 = version;
    source->package.summary.byte_swapped = swapped;
    source->package.byte_swapped = swapped;
    const char* names[]{"None",   "/Script/CoreUObject", "Package", "Class", "Object", "Asset",
                        "Health", "IntProperty"};
    std::uint32_t id = 0;
    for (const char* name : names) {
        if (uasset_package_add_name(source.get(), name, &id, nullptr) != UASSET_OK) {
            return false;
        }
    }
    uasset_import_info type{};
    type.class_package.index = 1;
    type.class_name.index = 2;
    type.object_name.index = 1;
    if (uasset_package_add_import(source.get(), &type, &id, nullptr) != UASSET_OK) {
        return false;
    }
    type.class_name.index = 3;
    type.outer_index = -1;
    type.object_name.index = 4;
    if (uasset_package_add_import(source.get(), &type, &id, nullptr) != UASSET_OK) {
        return false;
    }
    std::vector<std::uint8_t> bytes{0xe3, 0xd7};
    const auto word = [&](std::uint32_t n) {
        for (unsigned i = 0; i < 4; ++i) {
            bytes.push_back(static_cast<std::uint8_t>(n >> (8U * (swapped ? 3U - i : i))));
        }
    };
    const std::size_t start = bytes.size();
    if (version >= 1011) {
        bytes.push_back(0); // Root control exists independently of modern tag layout.
    }
    const auto tag_offset = bytes.size();
    word(6);
    word(0); // Health FName
    word(7);
    word(0); // IntProperty FName
    if (version >= 1012) {
        word(0);            // No child types
        word(4);            // Int32 payload size
        bytes.push_back(0); // No modern flags
    } else {
        word(4);
        word(0);            // Legacy ArrayIndex
        bytes.push_back(0); // Legacy HasPropertyGuid
        if (version >= 1011) {
            bytes.push_back(0); // Legacy tag extension mask
        }
    }
    const auto value_offset = bytes.size();
    word(0x12345678);
    word(0);
    word(0); // None FName
    const std::size_t end = bytes.size();
    word(1); // Generic archive bool32, not a tagged Boolean.
    word(0x01020304);
    word(0x11223344);
    word(0x55667788);
    word(0xaabbccdd);
    const std::size_t tail = bytes.size();
    bytes.push_back(0xfa);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    if (version >= 1010) {
        entry.script_serialization_start_offset = static_cast<std::int64_t>(start);
        entry.script_serialization_end_offset = static_cast<std::int64_t>(end);
    }
    if (uasset_package_add_export(source.get(), &entry, bytes.data(), bytes.size(), &id, nullptr) !=
        UASSET_OK) {
        return false;
    }

    uasset_error error{};
    std::uint8_t* output = nullptr;
    std::size_t output_size = 0;
    auto status = uasset_package_write_memory(source.get(), nullptr, &output, &output_size, &error);
    BufferHandle written(output, uasset_buffer_release);
    if (status != UASSET_OK) {
        std::fprintf(stderr, "package fixture write: %s\n", error.message);
        return false;
    }
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    PackageHandle loaded(uasset_package_open_memory(written.get(), output_size, &options, &error),
                         uasset_package_release);
    if (!loaded) {
        std::fprintf(stderr, "package fixture read: %s\n", error.message);
        return false;
    }
    uasset_object_property_frame frame{};
    frame.native_tail_offset = 0x1234;
    uasset_tagged_property_list* list = nullptr;
    status = uasset_package_read_export_properties(loaded.get(), 0, &frame, &list, &error);
    ListHandle properties(list, uasset_tagged_property_list_release);
    if (version < 1010) {
        // Unlike ordinary exact UObject, this fixture has an opaque prefix.
        // Pre-offset discovery cannot step over it to the valid-looking tags.
        return status != UASSET_OK && !properties && frame.native_tail_offset == 0x1234;
    }
    if (status != UASSET_OK) {
        std::fprintf(stderr, "property query: %s\n", error.message);
        return false;
    }
    uasset_tagged_property_info tag{};
    uasset_numeric_value value{};
    return uasset_tagged_property_list_count(properties.get()) == 1 &&
           uasset_tagged_property_list_get(properties.get(), 0, &tag, nullptr) == UASSET_OK &&
           tag.modern == (version >= 1012) && tag.tag_offset == tag_offset &&
           tag.value_offset == value_offset && frame.stream.offset == start &&
           frame.stream.length == end - start && frame.stream.class_stream == 1 &&
           frame.native_tail_offset == tail && !frame.is_class_default_object &&
           frame.has_lazy_guid_marker && frame.has_lazy_guid &&
           frame.lazy_guid_words[0] == 0x01020304 && frame.lazy_guid_words[3] == 0xaabbccdd &&
           uasset_package_get_numeric_property(loaded.get(), &frame.stream, 0, &value, nullptr) ==
               UASSET_OK &&
           value.kind == UASSET_NUMERIC_INT32 && value.value.i32 == 0x12345678;
}
} // namespace

int main() {
    for (const auto version : {1009, 1010, 1011, 1012, 1018}) {
        for (const bool swapped : {false, true}) {
            if (!check_version(version, swapped)) {
                std::fprintf(stderr, "Object frame Version %d, swapped %d failed\n", version,
                             swapped);
                return 1;
            }
        }
    }
    return 0;
}
