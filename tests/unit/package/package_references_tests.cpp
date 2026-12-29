// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package_tables.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using libuasset::BinaryReader;
using libuasset::BinaryWriter;
using libuasset::CustomVersionContainer;
using libuasset::DependsMap;
using libuasset::Diagnostics;
using libuasset::ErrorCategory;
using libuasset::FString;
using libuasset::NameEntry;
using libuasset::NameRef;
using libuasset::NameTable;
using libuasset::PackageFileVersion;
using libuasset::ParseLimits;
using libuasset::SoftObjectPath;
using libuasset::SoftObjectPathTable;
using libuasset::VersionView;

constexpr std::uint64_t kTableOffset = 8U;
constexpr std::uint32_t kWordBytes = 4U;

/** Writes a uint32 word in the chosen byte order. */
void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < kWordBytes; ++index) {
        const std::uint32_t shift = swapped ? (kWordBytes - 1U - index) : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * shift)) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

void append_fstring(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    const std::size_t length = std::strlen(text);
    append_i32(out, static_cast<std::int32_t>(length + 1U), swapped);
    for (std::size_t index = 0U; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
    out.push_back(0U);
}

NameTable make_names() {
    NameTable names;
    NameEntry none;
    none.name = FString::from_ascii("None");
    names.push_back(std::move(none));
    NameEntry asset;
    asset.name = FString::from_ascii("Asset");
    names.push_back(std::move(asset));
    return names;
}

PackageFileVersion make_versions(std::int32_t ue4, std::int32_t ue5) {
    PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.legacy_ue3_version = 864;
    versions.ue4 = ue4;
    versions.ue5 = ue5;
    versions.licensee = 0;
    versions.ue5_field_present = true;
    return versions;
}

/** Writes a DependsMap payload (table only) with an 8-byte offset prefix. */
std::vector<std::uint8_t> write_depends(const DependsMap& map, bool swapped) {
    BinaryWriter writer(swapped);
    for (std::uint64_t index = 0U; index < kTableOffset; ++index) {
        writer.write_u8(0U);
    }
    if (!map.write(writer).has_value()) {
        return {};
    }
    return writer.bytes();
}

void test_depends_roundtrip_both_orders(bool swapped) {
    DependsMap source;
    source.present = true;
    source.export_dependencies = {{1, -1, 0}, {}, {2}};
    const std::vector<std::uint8_t> bytes = write_depends(source, swapped);
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    {
        BinaryReader reader(bytes, swapped);
        DependsMap parsed;
        Diagnostics diagnostics;
        ParseLimits limits;
        std::uint64_t end = 0U;
        const libuasset::Status status =
            parsed.read(reader, 3, static_cast<std::int32_t>(kTableOffset), 1, bytes.size(), limits,
                        diagnostics, end);
        CHECK(status.has_value());
        CHECK(end == bytes.size());
        CHECK(parsed.present);
        CHECK(parsed.export_dependencies.size() == 3U);
        if (parsed.export_dependencies.size() == 3U) {
            CHECK(parsed.export_dependencies[0].size() == 3U);
            if (parsed.export_dependencies[0].size() == 3U) {
                CHECK(parsed.export_dependencies[0][0] == 1);
                CHECK(parsed.export_dependencies[0][1] == -1);
                CHECK(parsed.export_dependencies[0][2] == 0);
            }
            CHECK(parsed.export_dependencies[1].empty());
            CHECK(parsed.export_dependencies[2].size() == 1U);
            if (parsed.export_dependencies[2].size() == 1U) {
                CHECK(parsed.export_dependencies[2][0] == 2);
            }
        }
        bool saw_null_warning = false;
        for (const libuasset::Diagnostic& diagnostic : diagnostics.items()) {
            if (diagnostic.message.find("null package index") != std::string::npos) {
                saw_null_warning = true;
            }
        }
        CHECK(saw_null_warning);
    }
}

void test_depends_out_of_range_and_truncation(bool swapped) {
    DependsMap source;
    source.present = true;
    source.export_dependencies = {{5}};
    const std::vector<std::uint8_t> bytes = write_depends(source, swapped);
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    {
        BinaryReader reader(bytes, swapped);
        DependsMap parsed;
        Diagnostics diagnostics;
        ParseLimits limits;
        std::uint64_t end = 0U;
        const libuasset::Status status =
            parsed.read(reader, 1, static_cast<std::int32_t>(kTableOffset), 1, bytes.size(), limits,
                        diagnostics, end);
        CHECK(!status.has_value());
        if (!status.has_value()) {
            CHECK(status.error().category == ErrorCategory::malformed_structure);
        }
        CHECK(parsed.export_dependencies.empty());
        CHECK(end == 0U);
    }
    {
        std::vector<std::uint8_t> truncated(bytes.begin(), bytes.end() - 1U);
        // Keep count=1 in sync with the truncated payload: read_one with
        // export_count 1 will fail on the dependency word read.
        BinaryReader reader(truncated, swapped);
        DependsMap parsed;
        Diagnostics diagnostics;
        ParseLimits limits;
        std::uint64_t end = 0U;
        const libuasset::Status status =
            parsed.read(reader, 1, static_cast<std::int32_t>(kTableOffset), 1, truncated.size(),
                        limits, diagnostics, end);
        CHECK(!status.has_value());
    }
}

/** Serializes a single soft object path with an 8-byte prefix for offset reads. */
std::vector<std::uint8_t> write_path(const SoftObjectPath& path, const VersionView& versions,
                                     bool swapped) {
    BinaryWriter writer(swapped);
    for (std::uint64_t index = 0U; index < kTableOffset; ++index) {
        writer.write_u8(0U);
    }
    if (!libuasset::write_soft_object_path(writer, path, versions).has_value()) {
        return {};
    }
    return writer.bytes();
}

libuasset::ValueResult<SoftObjectPath> read_path(const std::vector<std::uint8_t>& bytes,
                                                 const VersionView& versions, bool swapped,
                                                 const NameTable& names,
                                                 Diagnostics* diagnostics = nullptr) {
    BinaryReader reader(bytes, swapped);
    if (reader.seek(kTableOffset).has_value() == false) {
        return std::unexpected(libuasset::make_error(ErrorCategory::malformed_structure, "seek"));
    }
    Diagnostics local;
    Diagnostics& sink = diagnostics != nullptr ? *diagnostics : local;
    return libuasset::read_soft_object_path(reader, versions, names, ParseLimits{}, sink);
}

void test_modern_utf8_subpath_both_orders(bool swapped) {
    PackageFileVersion files = make_versions(522, 1007);
    CustomVersionContainer custom;
    custom.set(libuasset::kFortniteMainBranchObjectVersionKey,
               libuasset::custom_version::kFortniteMainSoftObjectPathUtf8SubPaths);
    const VersionView versions(files, custom);
    SoftObjectPath path;
    path.variant = SoftObjectPath::Variant::modern_direct;
    path.package_name = NameRef{0, 0};
    path.asset_name = NameRef{1, 0};
    path.sub_path.bytes = "SubPath";
    const std::vector<std::uint8_t> bytes = write_path(path, versions, swapped);
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    const NameTable names = make_names();
    const libuasset::ValueResult<SoftObjectPath> parsed =
        read_path(bytes, versions, swapped, names);
    CHECK(parsed.has_value());
    if (parsed.has_value()) {
        CHECK(parsed->variant == SoftObjectPath::Variant::modern_direct);
        CHECK((parsed->package_name == NameRef{0, 0}));
        CHECK((parsed->asset_name == NameRef{1, 0}));
        CHECK(parsed->sub_path.bytes == "SubPath");
        CHECK(parsed->legacy_raw_sub_path_wire.empty());
    }
    // Verify the exact serialized tail is a compact UTF-8 string.
    std::vector<std::uint8_t> expected;
    append_u32(expected, static_cast<std::uint32_t>(path.package_name.index), swapped);
    append_u32(expected, static_cast<std::uint32_t>(path.package_name.number), swapped);
    append_u32(expected, static_cast<std::uint32_t>(path.asset_name.index), swapped);
    append_u32(expected, static_cast<std::uint32_t>(path.asset_name.number), swapped);
    append_i32(expected, static_cast<std::int32_t>(path.sub_path.bytes.size()), swapped);
    for (const char c : std::string("SubPath")) {
        expected.push_back(static_cast<std::uint8_t>(c));
    }
    CHECK(bytes.size() == kTableOffset + expected.size());
    if (bytes.size() == kTableOffset + expected.size()) {
        CHECK(std::equal(expected.begin(), expected.end(), bytes.begin() + kTableOffset));
    }
}

void test_modern_legacy_subpath_preserves_raw(bool swapped) {
    PackageFileVersion files = make_versions(522, 1007);
    CustomVersionContainer custom;
    // No FortniteMain version: pre-Utf8SubPaths modern layout; trailing NULs
    // are trimmed because the trailing-NUL preservation gate is inactive.
    const VersionView versions(files, custom);
    SoftObjectPath path;
    path.variant = SoftObjectPath::Variant::modern_direct;
    path.package_name = NameRef{0, 0};
    path.asset_name = NameRef{1, 0};
    // Legacy wire: i32 length 4 then "Ab\0\0" (trailing NULs).
    std::vector<std::uint8_t> wire;
    append_i32(wire, 4, swapped);
    wire.push_back('A');
    wire.push_back('b');
    wire.push_back(0U);
    wire.push_back(0U);
    path.legacy_raw_sub_path_wire = wire;
    const std::vector<std::uint8_t> bytes = write_path(path, versions, swapped);
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    const NameTable names = make_names();
    const libuasset::ValueResult<SoftObjectPath> parsed =
        read_path(bytes, versions, swapped, names);
    CHECK(parsed.has_value());
    if (parsed.has_value()) {
        CHECK(parsed->variant == SoftObjectPath::Variant::modern_direct);
        CHECK(parsed->sub_path.bytes == "Ab");
        CHECK(parsed->legacy_raw_sub_path_wire == wire);
    }
}

void test_legacy_fname_fstring_and_fstring_only(bool swapped) {
    const NameTable names = make_names();
    {
        PackageFileVersion files = make_versions(514, 0);
        CustomVersionContainer custom;
        const VersionView versions(files, custom);
        SoftObjectPath path;
        path.variant = SoftObjectPath::Variant::legacy_fname_fstring;
        path.legacy_asset_path = NameRef{1, 0};
        path.legacy_sub_path = FString::from_ascii("Sub");
        const std::vector<std::uint8_t> bytes = write_path(path, versions, swapped);
        CHECK(!bytes.empty());
        if (!bytes.empty()) {
            std::vector<std::uint8_t> expected;
            append_u32(expected, static_cast<std::uint32_t>(path.legacy_asset_path.index), swapped);
            append_u32(expected, static_cast<std::uint32_t>(path.legacy_asset_path.number),
                       swapped);
            append_fstring(expected, "Sub", swapped);
            CHECK(bytes.size() == kTableOffset + expected.size());
            if (bytes.size() == kTableOffset + expected.size()) {
                CHECK(std::equal(expected.begin(), expected.end(), bytes.begin() + kTableOffset));
            }
            Diagnostics diagnostics;
            const libuasset::ValueResult<SoftObjectPath> parsed =
                read_path(bytes, versions, swapped, names, &diagnostics);
            CHECK(parsed.has_value());
            if (parsed.has_value()) {
                CHECK(parsed->variant == SoftObjectPath::Variant::legacy_fname_fstring);
                CHECK((parsed->legacy_asset_path == NameRef{1, 0}));
                CHECK(parsed->legacy_sub_path.to_utf8() == "Sub");
            }
            bool saw_info = false;
            for (const libuasset::Diagnostic& diagnostic : diagnostics.items()) {
                if (diagnostic.message.find("Decoded legacy FName+FString soft object path") !=
                    std::string::npos) {
                    saw_info = true;
                }
            }
            CHECK(saw_info);
        }
    }
    {
        PackageFileVersion files = make_versions(300, 0);
        CustomVersionContainer custom;
        const VersionView versions(files, custom);
        SoftObjectPath path;
        path.variant = SoftObjectPath::Variant::legacy_fstring_only;
        path.legacy_full_path = FString::from_ascii("/Game/A.A");
        const std::vector<std::uint8_t> bytes = write_path(path, versions, swapped);
        CHECK(!bytes.empty());
        if (!bytes.empty()) {
            std::vector<std::uint8_t> expected;
            append_fstring(expected, "/Game/A.A", swapped);
            CHECK(bytes.size() == kTableOffset + expected.size());
            if (bytes.size() == kTableOffset + expected.size()) {
                CHECK(std::equal(expected.begin(), expected.end(), bytes.begin() + kTableOffset));
            }
            Diagnostics diagnostics;
            const libuasset::ValueResult<SoftObjectPath> parsed =
                read_path(bytes, versions, swapped, names, &diagnostics);
            CHECK(parsed.has_value());
            if (parsed.has_value()) {
                CHECK(parsed->variant == SoftObjectPath::Variant::legacy_fstring_only);
                CHECK(parsed->legacy_full_path.to_utf8() == "/Game/A.A");
            }
            bool saw_info = false;
            for (const libuasset::Diagnostic& diagnostic : diagnostics.items()) {
                if (diagnostic.message.find("Decoded legacy FString-only soft object path") !=
                    std::string::npos) {
                    saw_info = true;
                }
            }
            CHECK(saw_info);
        }
    }
}

void test_soft_object_path_truncation_and_validation() {
    PackageFileVersion files = make_versions(522, 1007);
    CustomVersionContainer custom;
    custom.set(libuasset::kFortniteMainBranchObjectVersionKey,
               libuasset::custom_version::kFortniteMainSoftObjectPathUtf8SubPaths);
    const VersionView versions(files, custom);
    SoftObjectPath path;
    path.variant = SoftObjectPath::Variant::modern_direct;
    path.package_name = NameRef{0, 0};
    path.asset_name = NameRef{1, 0};
    path.sub_path.bytes = "Sub";
    const std::vector<std::uint8_t> bytes = write_path(path, versions, false);
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    {
        std::vector<std::uint8_t> truncated(bytes.begin(), bytes.end() - 1U);
        const NameTable names = make_names();
        const libuasset::ValueResult<SoftObjectPath> parsed =
            read_path(truncated, versions, false, names);
        CHECK(!parsed.has_value());
        if (!parsed.has_value()) {
            CHECK(parsed.error().category == ErrorCategory::malformed_structure);
        }
    }
    {
        // Invalid name reference: use a names table with only "None".
        NameTable only_none;
        NameEntry none;
        none.name = FString::from_ascii("None");
        only_none.push_back(std::move(none));
        const libuasset::ValueResult<SoftObjectPath> parsed =
            read_path(bytes, versions, false, only_none);
        CHECK(!parsed.has_value());
        if (!parsed.has_value()) {
            CHECK(parsed.error().category == ErrorCategory::malformed_structure);
        }
    }
}

void test_soft_object_path_table_read_write(bool swapped) {
    PackageFileVersion files = make_versions(522, 1007);
    CustomVersionContainer custom;
    custom.set(libuasset::kFortniteMainBranchObjectVersionKey,
               libuasset::custom_version::kFortniteMainSoftObjectPathUtf8SubPaths);
    const VersionView versions(files, custom);
    SoftObjectPathTable source;
    SoftObjectPath first;
    first.variant = SoftObjectPath::Variant::modern_direct;
    first.package_name = NameRef{0, 0};
    first.asset_name = NameRef{1, 0};
    first.sub_path.bytes = "One";
    source.entries.push_back(first);
    SoftObjectPath second = first;
    second.sub_path.bytes = "Two";
    source.entries.push_back(second);

    BinaryWriter writer(swapped);
    for (std::uint64_t index = 0U; index < kTableOffset; ++index) {
        writer.write_u8(0U);
    }
    CHECK(source.write(writer, versions).has_value());
    const std::vector<std::uint8_t> bytes = writer.bytes();
    {
        BinaryReader reader(bytes, swapped);
        SoftObjectPathTable parsed;
        Diagnostics diagnostics;
        ParseLimits limits;
        std::uint64_t end = 0U;
        const libuasset::Status status =
            parsed.read(reader, 2, static_cast<std::int32_t>(kTableOffset), versions, make_names(),
                        bytes.size(), limits, diagnostics, end);
        CHECK(status.has_value());
        CHECK(end == bytes.size());
        CHECK(parsed.entries.size() == 2U);
        if (parsed.entries.size() == 2U) {
            CHECK(parsed.entries[0].sub_path.bytes == "One");
            CHECK(parsed.entries[1].sub_path.bytes == "Two");
        }
    }
    {
        BinaryReader reader(bytes, swapped);
        SoftObjectPathTable parsed;
        Diagnostics diagnostics;
        ParseLimits limits;
        std::uint64_t end = 0U;
        const libuasset::Status status =
            parsed.read(reader, 3, static_cast<std::int32_t>(kTableOffset), versions, make_names(),
                        bytes.size(), limits, diagnostics, end);
        CHECK(!status.has_value());
        if (!status.has_value()) {
            CHECK(status.error().category == ErrorCategory::malformed_structure);
        }
        CHECK(parsed.entries.empty());
    }
    {
        std::vector<std::uint8_t> truncated(bytes.begin(), bytes.end() - 1U);
        BinaryReader reader(truncated, swapped);
        SoftObjectPathTable parsed;
        Diagnostics diagnostics;
        ParseLimits limits;
        std::uint64_t end = 0U;
        const libuasset::Status status =
            parsed.read(reader, 2, static_cast<std::int32_t>(kTableOffset), versions, make_names(),
                        truncated.size(), limits, diagnostics, end);
        CHECK(!status.has_value());
    }
}

} // namespace

int main() {
    test_depends_roundtrip_both_orders(false);
    test_depends_roundtrip_both_orders(true);
    test_depends_out_of_range_and_truncation(false);
    test_depends_out_of_range_and_truncation(true);
    test_modern_utf8_subpath_both_orders(false);
    test_modern_utf8_subpath_both_orders(true);
    test_modern_legacy_subpath_preserves_raw(false);
    test_modern_legacy_subpath_preserves_raw(true);
    test_legacy_fname_fstring_and_fstring_only(false);
    test_legacy_fname_fstring_and_fstring_only(true);
    test_soft_object_path_truncation_and_validation();
    test_soft_object_path_table_read_write(false);
    test_soft_object_path_table_read_write(true);
    if (GFailures == 0) {
        std::printf("[PASS] unit.package.package_references\n");
        return 0;
    }
    std::fprintf(stderr, "%d package references check(s) failed\n", GFailures);
    return 1;
}
