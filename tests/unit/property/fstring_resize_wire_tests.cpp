// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/object_properties.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"

namespace {

using PackageHandle = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using BufferHandle = std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)>;
using StringHandle = std::unique_ptr<uasset_fstring_value, decltype(&uasset_fstring_release)>;
using PropertyList =
    std::unique_ptr<uasset_tagged_property_list, decltype(&uasset_tagged_property_list_release)>;
using Bytes = std::vector<std::uint8_t>;

enum NameIndex : std::int32_t {
    kNone,
    kCore,
    kPackage,
    kClass,
    kObject,
    kAsset,
    kCaption,
    kStrProperty,
    kCounter,
    kIntProperty,
    kOtherText,
    kUnknownProperty
};

constexpr std::array<const char*, kUnknownProperty + 1U> kFixtureNames{
    "None",    "/Script/CoreUObject", "Package", "Class",       "Object",    "Asset",
    "Caption", "StrProperty",         "Counter", "IntProperty", "OtherText", "UnknownProperty"};
constexpr std::uint32_t kExport = 0;
constexpr std::uint32_t kCaptionOrdinal = 0;
constexpr std::uint32_t kCounterOrdinal = 1;
constexpr std::uint32_t kNoneOrdinal = 3;
constexpr std::size_t kEndTagSize = sizeof(std::uint32_t);
constexpr std::uint8_t kUnknownByte = 0xa7U;
constexpr std::uint8_t kNullByte = 0;
constexpr std::uint32_t kCounterBits = 0x12345678U;
constexpr std::array<std::uint32_t, 4> kLazyGuid{0x01020304U, 0x11223344U, 0x55667788U,
                                                 0xaabbccddU};
constexpr std::string_view kOldCaption = "abc";
constexpr std::string_view kShortCaption = "x";
constexpr std::string_view kFixedCaption = "xyz";
constexpr std::string_view kSiblingText = "keep";
constexpr std::array<std::uint16_t, 4> kWideCaption{0x03a9U, 0x03b2U, 0xd83dU, 0xde80U};

int GFailures = 0;

void verify(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        ++GFailures;
    }
}

#define CHECK(condition) verify(static_cast<bool>(condition), #condition, __LINE__)

struct FixtureOptions {
    std::int32_t version = libuasset::kCurrentUE5Version;
    bool swapped = false;
    bool opaque_prefix = false;
    bool opaque_tail = false;
    bool unknown_sibling = false;
    bool malformed_string = false;
};

struct FixturePayload {
    Bytes bytes;
    std::int64_t script_start;
    std::int64_t script_end;
};

/** Writes a known root leaf tag directly in the selected historical wire form. */
void tag(libuasset::BinaryWriter& stream, NameIndex name, NameIndex type,
         std::span<const std::uint8_t> value, std::int32_t version) {
    stream.write_name_ref(libuasset::NameRef{name, kNone});
    stream.write_name_ref(libuasset::NameRef{type, kNone});
    const bool modern = version >= libuasset::ue5_version::kPropertyTagCompleteTypeName;
    if (modern) {
        stream.write_i32(0); // No child types.
    }
    stream.write_i32(static_cast<std::int32_t>(value.size()));
    if (!modern) {
        stream.write_i32(0); // Legacy ArrayIndex.
    }
    stream.write_u8(0); // Modern flags or legacy HasPropertyGuid.
    if (!modern && version >= libuasset::ue5_version::kPropertyTagExtension) {
        stream.write_u8(0); // Legacy tag extension mask.
    }
    stream.write_bytes(value);
}

/** Independent ASCII/UTF16 fixture encoder, not the API setter's encoder. */
Bytes ansi_wire(std::string_view value, bool swapped, bool malformed = false) {
    libuasset::BinaryWriter output(swapped);
    const std::int32_t count = static_cast<std::int32_t>(value.size()) + (malformed ? 2 : 1);
    output.write_i32(count);
    output.write_bytes(
        std::span(reinterpret_cast<const std::uint8_t*>(value.data()), value.size()));
    output.write_u8(kNullByte);
    return output.take_bytes();
}

Bytes wide_wire(bool swapped) {
    libuasset::BinaryWriter output(swapped);
    output.write_i32(-static_cast<std::int32_t>(kWideCaption.size() + 1U));
    for (const std::uint16_t unit : kWideCaption) {
        output.write_u16(unit);
    }
    output.write_u16(0);
    return output.take_bytes();
}

FixturePayload payload(const FixtureOptions& options, std::span<const std::uint8_t> caption) {
    libuasset::BinaryWriter output(options.swapped);
    if (options.opaque_prefix) {
        output.write_u8(kUnknownByte);
    }
    const std::int64_t script_start = static_cast<std::int64_t>(output.size());
    if (options.version >= libuasset::ue5_version::kPropertyTagExtension) {
        output.write_u8(0); // Unmodified standard root class sequence.
    }
    tag(output, kCaption, kStrProperty, caption, options.version);
    libuasset::BinaryWriter counter(options.swapped);
    counter.write_u32(kCounterBits);
    tag(output, kCounter, options.unknown_sibling ? kUnknownProperty : kIntProperty, counter.view(),
        options.version);
    tag(output, kOtherText, kStrProperty, ansi_wire(kSiblingText, options.swapped),
        options.version);
    output.write_name_ref(libuasset::NameRef{kNone, kNone});
    const std::int64_t script_end = static_cast<std::int64_t>(output.size());
    output.write_bool32(true);
    output.write_guid(libuasset::Guid{kLazyGuid[0], kLazyGuid[1], kLazyGuid[2], kLazyGuid[3]});
    if (options.opaque_tail) {
        output.write_u8(kUnknownByte);
    }
    return {output.take_bytes(), script_start, script_end};
}

Bytes save(uasset_package* p) {
    uasset_error error{};
    std::uint8_t* data = nullptr;
    std::size_t size = 0;
    const uasset_status status = uasset_package_write_memory(p, nullptr, &data, &size, &error);
    const BufferHandle guard(data, uasset_buffer_release);
    CHECK(status == UASSET_OK && data != nullptr);
    if (status != UASSET_OK || data == nullptr) {
        std::cerr << error.message << '\n';
        return {};
    }
    return Bytes(data, data + size);
}

PackageHandle open(std::span<const std::uint8_t> data, bool verify_hash = true) {
    uasset_error error{};
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = verify_hash ? 1U : 0U;
    PackageHandle result(uasset_package_open_memory(data.data(), data.size(), &options, &error),
                         uasset_package_release);
    CHECK(result != nullptr);
    if (result == nullptr) {
        std::cerr << error.message << '\n';
    }
    return result;
}

/** Historical version and swapped selection are fixture-only private controls. */
Bytes fixture(const FixtureOptions& options, bool include_other_export = false) {
    PackageHandle package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return {};
    }
    package->package.summary.versions.ue5 = options.version;
    package->package.summary.byte_swapped = options.swapped;
    package->package.byte_swapped = options.swapped;
    std::uint32_t index = 0;
    for (const char* name : kFixtureNames) {
        if (uasset_package_add_name(package.get(), name, &index, nullptr) != UASSET_OK) {
            return {};
        }
    }
    uasset_import_info entry{};
    entry.class_package.index = kCore;
    entry.class_name.index = kPackage;
    entry.object_name.index = kCore;
    if (uasset_package_add_import(package.get(), &entry, &index, nullptr) != UASSET_OK) {
        return {};
    }
    entry.class_name.index = kClass;
    entry.outer_index = -1;
    entry.object_name.index = kObject;
    if (uasset_package_add_import(package.get(), &entry, &index, nullptr) != UASSET_OK) {
        return {};
    }
    const FixturePayload body =
        payload(options, ansi_wire(kOldCaption, options.swapped, options.malformed_string));
    uasset_export_info export_info{};
    export_info.class_index = -2;
    export_info.object_name.index = kAsset;
    export_info.first_export_dependency = -1;
    if (options.version >= libuasset::ue5_version::kScriptSerializationOffset) {
        export_info.script_serialization_start_offset = body.script_start;
        export_info.script_serialization_end_offset = body.script_end;
    }
    if (uasset_package_add_export(package.get(), &export_info, body.bytes.data(), body.bytes.size(),
                                  &index, nullptr) != UASSET_OK) {
        return {};
    }
    if (include_other_export) {
        constexpr std::array<std::uint8_t, 4> other_payload{0xd1U, 0xd2U, 0xd3U, 0xd4U};
        export_info.object_name.index = kOtherText;
        export_info.script_serialization_start_offset = 0;
        export_info.script_serialization_end_offset = 0;
        if (uasset_package_add_export(package.get(), &export_info, other_payload.data(),
                                      other_payload.size(), &index, nullptr) != UASSET_OK) {
            return {};
        }
    }
    return save(package.get());
}

StringHandle new_ansi(std::string_view bytes) {
    const uasset_fstring_view view{UASSET_FSTRING_ANSI, bytes.size(),
                                   reinterpret_cast<const std::uint8_t*>(bytes.data()), nullptr};
    uasset_fstring_value* value = nullptr;
    CHECK(uasset_fstring_create(&view, &value, nullptr) == UASSET_OK);
    return StringHandle(value, uasset_fstring_release);
}

StringHandle new_wide() {
    const uasset_fstring_view view{UASSET_FSTRING_UTF16, kWideCaption.size(), nullptr,
                                   kWideCaption.data()};
    uasset_fstring_value* value = nullptr;
    CHECK(uasset_fstring_create(&view, &value, nullptr) == UASSET_OK);
    return StringHandle(value, uasset_fstring_release);
}

bool get_frame(uasset_package* package, uasset_object_property_frame& frame) {
    uasset_tagged_property_list* list = nullptr;
    const uasset_status status =
        uasset_package_read_export_properties(package, kExport, &frame, &list, nullptr);
    const PropertyList guard(list, uasset_tagged_property_list_release);
    return status == UASSET_OK;
}

void check_payload(uasset_package* package, const FixturePayload& expected) {
    const std::uint8_t* raw = nullptr;
    std::size_t length = 0;
    CHECK(uasset_package_get_export_payload(package, kExport, &raw, &length, nullptr) == UASSET_OK);
    CHECK(raw != nullptr && std::ranges::equal(std::span(raw, length), expected.bytes));
    uasset_object_property_frame frame{};
    CHECK(get_frame(package, frame));
    CHECK(frame.stream.offset == 0 &&
          frame.stream.length == static_cast<std::uint64_t>(expected.script_end));
    CHECK(frame.native_tail_offset == expected.bytes.size() && frame.has_lazy_guid != 0 &&
          std::ranges::equal(frame.lazy_guid_words, kLazyGuid));
    uasset_export_info info{};
    CHECK(uasset_package_get_export(package, kExport, &info, nullptr) == UASSET_OK);
    CHECK(info.script_serialization_end_offset == expected.script_end);
    CHECK(info.serial_size == static_cast<std::int64_t>(expected.bytes.size()));
}

/** Verify both directions and all unaffected bytes through the C API and the actual writer. */
void exercise(const FixtureOptions& options, const char* destination) {
    const Bytes original = fixture(options);
    CHECK(!original.empty());
    PackageHandle package = open(original);
    if (!package) {
        return;
    }
    uasset_object_property_frame old{};
    CHECK(get_frame(package.get(), old));
    const StringHandle wide = new_wide();
    uasset_error error{};
    CHECK(uasset_package_set_fstring_property(package.get(), &old.stream, kCaptionOrdinal,
                                              wide.get(),
                                              &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(save(package.get()) == original);
    const uasset_status growth = uasset_package_resize_fstring_property(
        package.get(), kExport, kCaptionOrdinal, wide.get(), &error);
    CHECK(growth == UASSET_OK);
    if (growth != UASSET_OK) {
        std::cerr << error.message << '\n';
        return;
    }
    const FixturePayload grown = payload(options, wide_wire(options.swapped));
    check_payload(package.get(), grown);
    CHECK(uasset_package_write_file(package.get(), destination, nullptr, &error) == UASSET_OK);
    uasset_open_options verify_hash;
    uasset_open_options_init(&verify_hash);
    verify_hash.verify_saved_hash = 1;
    PackageHandle reopened(uasset_package_open_file(destination, &verify_hash, &error),
                           uasset_package_release);
    CHECK(reopened != nullptr);
    if (!reopened) {
        return;
    }
    check_payload(reopened.get(), grown);
    const StringHandle short_value = new_ansi(kShortCaption);
    const uasset_status shrink = uasset_package_resize_fstring_property(
        reopened.get(), kExport, kCaptionOrdinal, short_value.get(), &error);
    CHECK(shrink == UASSET_OK);
    if (shrink != UASSET_OK) {
        std::cerr << error.message << '\n';
        return;
    }
    const Bytes reshaped = save(reopened.get());
    PackageHandle smaller = open(reshaped);
    if (smaller) {
        check_payload(smaller.get(), payload(options, ansi_wire(kShortCaption, options.swapped)));
    }
}

void check_refusal(const FixtureOptions& options, std::uint32_t ordinal,
                   uasset_status expected_status) {
    const Bytes before = fixture(options);
    PackageHandle package = open(before);
    if (!package) {
        return;
    }
    const StringHandle wide = new_wide();
    uasset_error error{};
    const uasset_status status =
        uasset_package_resize_fstring_property(package.get(), kExport, ordinal, wide.get(), &error);
    CHECK(status == expected_status);
    if (status != expected_status) {
        std::cerr << error.message << '\n';
    }
    CHECK(save(package.get()) == before);
}

Bytes read_file(const char* destination) {
    std::ifstream file(destination, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

/** Nonlocal package bulk blocks the write; rollback retains a prior override too. */
void check_failed_writer_rolls_back(const char* destination) {
    Bytes with_bulk = fixture({});
    if (with_bulk.size() < kEndTagSize) {
        CHECK(false);
        return;
    }
    with_bulk.insert(with_bulk.end() - static_cast<std::ptrdiff_t>(kEndTagSize), kUnknownByte);
    PackageHandle package = open(with_bulk, false);
    if (!package) {
        return;
    }
    uasset_object_property_frame frame{};
    CHECK(get_frame(package.get(), frame));
    const StringHandle fixed = new_ansi(kFixedCaption);
    CHECK(uasset_package_set_fstring_property(package.get(), &frame.stream, kCaptionOrdinal,
                                              fixed.get(), nullptr) == UASSET_OK);
    const Bytes before = save(package.get());
    CHECK(uasset_package_write_file(package.get(), destination, nullptr, nullptr) == UASSET_OK);
    const StringHandle wide = new_wide();
    uasset_error error{};
    CHECK(uasset_package_resize_fstring_property(package.get(), kExport, kCaptionOrdinal,
                                                 wide.get(), &error) == UASSET_ERROR_PRESERVATION);
    CHECK(save(package.get()) == before);
    CHECK(read_file(destination) == before);
}

/** An unrelated pending replacement must not implicitly waive its relocation safety. */
void check_other_pending_opaque_export(const char* destination) {
    PackageHandle package = open(fixture({}, true));
    if (!package) {
        return;
    }
    constexpr std::uint32_t other_export = 1;
    constexpr std::array<std::uint8_t, 4> pending{0xe1U, 0xe2U, 0xe3U, 0xe4U};
    CHECK(uasset_package_set_export_payload(package.get(), other_export, pending.data(),
                                            pending.size(), 0, 0, nullptr) == UASSET_OK);
    const Bytes before = save(package.get());
    CHECK(uasset_package_write_file(package.get(), destination, nullptr, nullptr) == UASSET_OK);
    const StringHandle wide = new_wide();
    uasset_error error{};
    const uasset_status status = uasset_package_resize_fstring_property(
        package.get(), kExport, kCaptionOrdinal, wide.get(), &error);
    CHECK(status == UASSET_ERROR_PRESERVATION);
    if (status != UASSET_ERROR_PRESERVATION) {
        std::cerr << error.message << '\n';
    }
    CHECK(save(package.get()) == before);
    CHECK(read_file(destination) == before);
    check_payload(package.get(), payload({}, ansi_wire(kOldCaption, false)));
    const std::uint8_t* retained = nullptr;
    std::size_t retained_size = 0;
    CHECK(uasset_package_get_export_payload(package.get(), other_export, &retained, &retained_size,
                                            nullptr) == UASSET_OK);
    CHECK(retained != nullptr && std::ranges::equal(std::span(retained, retained_size), pending));
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    for (const std::int32_t version :
         {libuasset::ue5_version::kScriptSerializationOffset,
          libuasset::ue5_version::kPropertyTagExtension,
          libuasset::ue5_version::kPropertyTagCompleteTypeName, libuasset::kCurrentUE5Version}) {
        for (const bool swapped : {false, true}) {
            exercise(FixtureOptions{.version = version, .swapped = swapped}, argv[1]);
        }
    }
    check_refusal({}, kCounterOrdinal, UASSET_ERROR_UNSUPPORTED_OPERATION);
    check_refusal({}, kNoneOrdinal, UASSET_ERROR_INVALID_ARGUMENT);
    check_refusal({.opaque_prefix = true}, kCaptionOrdinal, UASSET_ERROR_PRESERVATION);
    check_refusal({.opaque_tail = true}, kCaptionOrdinal, UASSET_ERROR_PRESERVATION);
    check_refusal({.unknown_sibling = true}, kCaptionOrdinal, UASSET_ERROR_UNSUPPORTED_OPERATION);
    check_refusal({.malformed_string = true}, kCaptionOrdinal, UASSET_ERROR_MALFORMED_STRUCTURE);
    check_refusal({.version = libuasset::ue5_version::kScriptSerializationOffset - 1},
                  kCaptionOrdinal, UASSET_ERROR_UNSUPPORTED_OPERATION);
    check_failed_writer_rolls_back(argv[1]);
    check_other_pending_opaque_export(argv[1]);
    std::error_code ignored;
    std::filesystem::remove(argv[1], ignored);
    return GFailures != 0;
}
