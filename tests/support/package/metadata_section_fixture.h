// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_sections.h"
#include "package/package_summary.h"
#include "package/package_writer.h"

namespace {

int GFailures = 0;
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::int32_t kNameNone = 0, kNameCorePackage = 1, kNameClass = 2, kNameObject = 3;
constexpr std::int32_t kNamePackage = 4, kNameAsset = 5, kNameRootKey = 6, kNameTagKey = 7;
constexpr std::int32_t kNameDependencyPackage = 8;
constexpr std::size_t kNameCount = 9, kExportPayloadSize = 13, kSavedHashOffset = 24;
constexpr std::size_t kSavedHashSize = 20U, kGuidSize = 16U, kEndTagSize = 4U;
constexpr std::size_t kEngineVersionSize = 14U;
constexpr std::size_t kRegistryDependencyImportBitsetSize = 8U,
                      kRegistryDependencyExtraDepsOffset = 16U;
constexpr std::int32_t kUe4Version = 522, kOlderUe4Version = 521, kNewerUe4Version = 523;
constexpr std::int32_t kUe5Version = 1018;
constexpr std::size_t kWorldTileDirectOffset = 8U;
void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}
void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 0; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}
void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}
void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}
void append_i64(std::vector<std::uint8_t>& out, std::int64_t value) {
    append_u64(out, static_cast<std::uint64_t>(value));
}
void append_f32(std::vector<std::uint8_t>& out, float value) {
    append_u32(out, std::bit_cast<std::uint32_t>(value));
}
void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    out.insert(out.end(), count, 0U);
}
void append_fstring(std::vector<std::uint8_t>& out, std::string_view text) {
    if (text.empty()) {
        append_i32(out, 0);
        return;
    }
    append_i32(out, static_cast<std::int32_t>(text.size() + 1U));
    for (char value : text) {
        out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(value)));
    }
    out.push_back(0U);
}
void append_utf8_string(std::vector<std::uint8_t>& out, std::string_view text) {
    append_i32(out, static_cast<std::int32_t>(text.size()));
    for (char value : text) {
        out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(value)));
    }
}
void append_name_ref(std::vector<std::uint8_t>& out, std::int32_t index, std::int32_t number = 0) {
    append_i32(out, index);
    append_i32(out, number);
}
void append_guid(std::vector<std::uint8_t>& out, const libuasset::Guid& guid) {
    append_u32(out, guid.a);
    append_u32(out, guid.b);
    append_u32(out, guid.c);
    append_u32(out, guid.d);
}
void write_u32_at(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    if (offset + 4U > bytes.size()) {
        return;
    }
    for (unsigned int index = 0; index < 4U; ++index) {
        bytes[offset + index] = static_cast<std::uint8_t>((value >> (index * 8U)) & 0xFFU);
    }
}
void write_i32_at(std::vector<std::uint8_t>& bytes, std::size_t offset, std::int32_t value) {
    write_u32_at(bytes, offset, static_cast<std::uint32_t>(value));
}
void write_i64_at(std::vector<std::uint8_t>& bytes, std::size_t offset, std::int64_t value) {
    if (offset + 8U > bytes.size()) {
        return;
    }
    const std::uint64_t bits = static_cast<std::uint64_t>(value);
    for (unsigned int index = 0; index < 8U; ++index) {
        bytes[offset + index] = static_cast<std::uint8_t>((bits >> (index * 8U)) & 0xFFU);
    }
}

std::vector<std::uint8_t> zero_hash(std::vector<std::uint8_t> bytes) {
    for (std::size_t index = kSavedHashOffset;
         index < kSavedHashOffset + kSavedHashSize && index < bytes.size(); ++index) {
        bytes[index] = 0U;
    }
    return bytes;
}

std::vector<std::uint8_t> build_names() {
    const std::array<const char*, kNameCount> names = {
        "None",   "/Script/CoreUObject", "Class", "Object", "Package", "TV01", "RootKey", "TagKey",
        "DepPkg",
    };
    std::vector<std::uint8_t> out;
    for (const char* name : names) {
        append_fstring(out, name);
        append_u32(out, 0U);
    }
    return out;
}

enum class SoftPathFixture {
    none,
    indexed_utf8,
    legacy_ansi_nul,
    legacy_wide_nul,
};

std::vector<std::uint8_t> build_soft_object_paths(SoftPathFixture mode) {
    std::vector<std::uint8_t> out;
    switch (mode) {
    case SoftPathFixture::none:
        return out;
    case SoftPathFixture::indexed_utf8:
        append_name_ref(out, kNamePackage);
        append_name_ref(out, kNameAsset);
        append_utf8_string(out, "Sub/Meta");
        return out;
    case SoftPathFixture::legacy_ansi_nul:
        append_name_ref(out, kNamePackage);
        append_name_ref(out, kNameAsset);
        append_i32(out, 4);
        out.insert(out.end(), {'A', 'b', 0U, 0U});
        return out;
    case SoftPathFixture::legacy_wide_nul: {
        append_name_ref(out, kNamePackage);
        append_name_ref(out, kNameAsset);
        append_i32(out, -5);
        const std::array<std::uint16_t, 5> units = {'W', 'i', 'd', 'e', 0U};
        for (std::uint16_t unit : units) {
            out.push_back(static_cast<std::uint8_t>(unit & 0xFFU));
            out.push_back(static_cast<std::uint8_t>((unit >> 8U) & 0xFFU));
        }
        return out;
    }
    }
    return out;
}

std::vector<std::uint8_t> build_empty_metadata() {
    std::vector<std::uint8_t> out;
    append_i32(out, 0);
    append_i32(out, 0);
    return out;
}

std::vector<std::uint8_t> build_metadata_blob(bool indexed_soft_path) {
    std::vector<std::uint8_t> out;
    append_i32(out, 1); // NumObjectMetaDataMap
    append_i32(out, 1); // NumRootMetaDataMap
    if (indexed_soft_path) {
        append_i32(out, 0); // Indexed soft object path table entry.
    } else {
        // Object entry: modern direct soft object path plus two string tags.
        append_name_ref(out, kNamePackage);
        append_name_ref(out, kNameAsset);
        append_utf8_string(out, "Sub/Meta");
    }
    append_i32(out, 2);
    append_name_ref(out, kNameTagKey);
    append_fstring(out, "TagValue");
    append_name_ref(out, kNameRootKey);
    append_fstring(out, "SecondValue");
    // Root entry: FName plus FString value.
    append_name_ref(out, kNameRootKey);
    append_fstring(out, "RootValue");
    return out;
}
void append_import(std::vector<std::uint8_t>& out, std::int32_t class_package_index,
                   std::int32_t class_name_index, std::int32_t outer_index,
                   std::int32_t object_name_index, std::int32_t package_name_index) {
    append_name_ref(out, class_package_index);
    append_name_ref(out, class_name_index);
    append_i32(out, outer_index);
    append_name_ref(out, object_name_index);
    append_name_ref(out, package_name_index);
    append_u32(out, 0U);
}

std::vector<std::uint8_t> build_imports() {
    std::vector<std::uint8_t> out;
    append_import(out, kNameCorePackage, kNamePackage, 0, kNameCorePackage, kNameNone);
    append_import(out, kNameCorePackage, kNameClass, -1, kNameObject, kNameNone);
    return out;
}

} // namespace
