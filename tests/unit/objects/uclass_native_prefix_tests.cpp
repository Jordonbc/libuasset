// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/object_properties.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string_view>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {
using Bytes = std::vector<std::uint8_t>;
using Package = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

enum Names { none, core, package, cls, object, wrong_package, asset };
enum class Identity { sentinel, native_import, misleading_outer, wrong_metaclass, ordinary };

void word(Bytes& out, std::uint32_t value, bool swapped) {
    for (unsigned index = 0; index < 4; ++index) {
        out.push_back(static_cast<std::uint8_t>(value >> (8U * (swapped ? 3U - index : index))));
    }
}

Bytes make_prefix(bool swapped, bool has_guid) {
    Bytes bytes;
    word(bytes, has_guid ? 1U : 0U, swapped);
    if (has_guid) {
        word(bytes, 0x12345678, swapped);
        word(bytes, 0x89abcdef, swapped);
        word(bytes, 0x11223344, swapped);
        word(bytes, 0x55667788, swapped);
    }
    // Class-native fields are not modeled by this fixture. These sentinel
    // bytes prove that no inferred parser consumes or rewrites the tail.
    for (std::uint8_t byte : {std::uint8_t{0xff}, std::uint8_t{0x00}, std::uint8_t{0x7e},
                              std::uint8_t{0xa4}, std::uint8_t{0x19}}) {
        bytes.push_back(byte);
    }
    return bytes;
}

bool save(uasset_package* p, Bytes& out) {
    uasset_error error{};
    std::uint8_t* data = nullptr;
    std::size_t size = 0;
    if (uasset_package_write_memory(p, nullptr, &data, &size, &error) != UASSET_OK) {
        std::fprintf(stderr, "could not save synthetic class package: %s\n", error.message);
        return false;
    }
    const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> holder(
        data, uasset_buffer_release);
    out.assign(data, data + size);
    return true;
}

bool fixture(const Bytes& payload, bool swapped, std::int32_t ue5, Identity identity, Bytes& out,
             bool cdo = false, bool script = false) {
    Package source(uasset_package_create(nullptr), uasset_package_release);
    if (!source) {
        return false;
    }
    source->package.summary.versions.ue5 = ue5;
    source->package.summary.byte_swapped = swapped;
    source->package.byte_swapped = swapped;
    const char* names[]{"None",   "/Script/CoreUObject", "Package",     "Class",
                        "Object", "/Game/Wrong",         "FixtureClass"};
    std::uint32_t index = 0;
    for (const char* name : names) {
        if (uasset_package_add_name(source.get(), name, &index, nullptr) != UASSET_OK) {
            return false;
        }
    }
    uasset_import_info outer{};
    outer.object_name.index = identity == Identity::misleading_outer ? wrong_package : core;
    outer.class_name.index = package;
    outer.class_package.index = core;
    if (uasset_package_add_import(source.get(), &outer, &index, nullptr) != UASSET_OK) {
        return false;
    }
    uasset_import_info type{};
    type.object_name.index = identity == Identity::ordinary ? object : cls;
    type.class_name.index = identity == Identity::wrong_metaclass ? package : cls;
    type.class_package.index = core;
    type.outer_index = -1;
    if (identity == Identity::misleading_outer) {
        type.has_package_name = 1;
        type.package_name.index = core;
    }
    if (uasset_package_add_import(source.get(), &type, &index, nullptr) != UASSET_OK) {
        return false;
    }
    uasset_export_info entry{};
    entry.class_index = identity == Identity::sentinel ? 0 : -2;
    entry.object_name.index = identity == Identity::sentinel ? cls : asset;
    entry.first_export_dependency = -1;
    entry.object_flags = cdo ? 0x10U : 0U;
    if (script) {
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = 1;
    }
    return uasset_package_add_export(source.get(), &entry, payload.data(), payload.size(), &index,
                                     nullptr) == UASSET_OK &&
           save(source.get(), out);
}

bool inspect(std::string_view label, const Bytes& serialized, const Bytes& original_payload,
             uasset_status expected, bool encoded_guid = false) {
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    uasset_error error{};
    Package source(
        uasset_package_open_memory(serialized.data(), serialized.size(), &options, &error),
        uasset_package_release);
    if (!source) {
        std::fprintf(stderr, "could not open synthetic class package: %s\n", error.message);
        return false;
    }
    uasset_uclass_native_prefix prefix{};
    std::memset(&prefix, 0x5e, sizeof(prefix));
    std::array<std::uint8_t, sizeof(prefix)> before{};
    std::memcpy(before.data(), &prefix, before.size());
    const auto status = uasset_package_get_uclass_native_prefix(source.get(), 0, &prefix, &error);
    if (status != expected) {
        std::fprintf(stderr, "%.*s expected %d, got %d (%s)\n", static_cast<int>(label.size()),
                     label.data(), expected, status, error.message);
        return false;
    }
    if (expected != UASSET_OK) {
        return error.code == expected && std::memcmp(before.data(), &prefix, before.size()) == 0;
    }
    const std::size_t expected_tail = encoded_guid ? 20U : 4U;
    if (prefix.struct_size != sizeof(prefix) || prefix.native_tail_offset != expected_tail ||
        prefix.has_lazy_guid != encoded_guid ||
        prefix.lazy_guid_words[0] != (encoded_guid ? 0x12345678U : 0U) ||
        prefix.lazy_guid_words[3] != (encoded_guid ? 0x55667788U : 0U)) {
        return false;
    }
    uasset_object_property_frame frame{};
    uasset_tagged_property_list* list = nullptr;
    const auto script =
        uasset_package_read_export_properties(source.get(), 0, &frame, &list, &error);
    if (script != UASSET_ERROR_UNSUPPORTED_OPERATION || list != nullptr) {
        uasset_tagged_property_list_release(list);
        return false;
    }
    Bytes saved;
    if (!save(source.get(), saved)) {
        return false;
    }
    Package reopened(uasset_package_open_memory(saved.data(), saved.size(), &options, &error),
                     uasset_package_release);
    const std::uint8_t* payload = nullptr;
    std::size_t size = 0;
    return reopened &&
           uasset_package_get_uclass_native_prefix(reopened.get(), 0, &prefix, nullptr) ==
               UASSET_OK &&
           prefix.native_tail_offset == expected_tail &&
           uasset_package_get_export_payload(reopened.get(), 0, &payload, &size, nullptr) ==
               UASSET_OK &&
           payload && size == original_payload.size() &&
           std::equal(original_payload.begin(), original_payload.end(), payload);
}

bool positives(const std::filesystem::path& directory) {
    for (const bool swapped : {false, true}) {
        for (const bool guid : {false, true}) {
            for (const auto identity : {Identity::sentinel, Identity::native_import}) {
                for (const auto ue5 : {1000, 1018}) {
                    const auto bytes = make_prefix(swapped, guid);
                    Bytes serialized;
                    if (!fixture(bytes, swapped, ue5, identity, serialized) ||
                        !inspect("known UClass", serialized, bytes, UASSET_OK, guid)) {
                        return false;
                    }
                    if (!directory.empty() && ue5 == 1018 && identity == Identity::native_import &&
                        guid) {
                        std::ofstream file(directory / (swapped ? "class-prefix-be.uasset"
                                                                : "class-prefix-le.uasset"),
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
    }
    return true;
}

bool negatives() {
    const Bytes valid = make_prefix(false, false);
    const auto expect = [&](std::string_view label, const Bytes& bytes, uasset_status status,
                            Identity id = Identity::sentinel, bool cdo = false, bool script = false,
                            std::int32_t ue5 = 1018) {
        Bytes encoded;
        return fixture(bytes, false, ue5, id, encoded, cdo, script) &&
               inspect(label, encoded, bytes, status);
    };
    Bytes invalid_bool = valid;
    invalid_bool[0] = 2;
    Bytes truncated_guid{1, 0, 0, 0, 1, 0, 0};
    Bytes zero_guid(20, 0);
    zero_guid[0] = 1;
    return expect("misleading explicit import name", valid, UASSET_ERROR_UNSUPPORTED_OPERATION,
                  Identity::misleading_outer) &&
           expect("non-Class metaclass", valid, UASSET_ERROR_UNSUPPORTED_OPERATION,
                  Identity::wrong_metaclass) &&
           expect("ordinary UObject", valid, UASSET_ERROR_UNSUPPORTED_OPERATION,
                  Identity::ordinary) &&
           expect("class default object", valid, UASSET_ERROR_UNSUPPORTED_OPERATION,
                  Identity::sentinel, true) &&
           expect("class with reflected bounds", valid, UASSET_ERROR_MALFORMED_PROPERTY,
                  Identity::sentinel, false, true) &&
           expect("UE4 class", valid, UASSET_ERROR_UNSUPPORTED_OPERATION, Identity::sentinel, false,
                  false, 0) &&
           expect("invalid marker", invalid_bool, UASSET_ERROR_MALFORMED_PROPERTY) &&
           expect("truncated marker", Bytes{0, 0}, UASSET_ERROR_MALFORMED_PROPERTY) &&
           expect("truncated GUID", truncated_guid, UASSET_ERROR_MALFORMED_PROPERTY) &&
           expect("zero GUID", zero_guid, UASSET_ERROR_MALFORMED_PROPERTY);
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
    return positives(output_dir) && negatives() ? 0 : 1;
}
