// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <vector>

#include "package/package.h"
#include "package/package_writer.h"
#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

std::vector<std::uint8_t> zero_hash_field(const std::vector<std::uint8_t>& bytes) {
    std::vector<std::uint8_t> result = bytes;
    for (std::size_t index = 24; index < 44 && index < result.size(); ++index) {
        result[index] = 0;
    }
    return result;
}

std::vector<std::uint8_t> truncated_package(const std::vector<std::uint8_t>& bytes) {
    const std::size_t limit = bytes.size() < 16U ? bytes.size() : 16U;
    return std::vector<std::uint8_t>(bytes.begin(),
                                     bytes.begin() + static_cast<std::ptrdiff_t>(limit));
}

std::vector<std::uint8_t> unsupported_version_package(const std::vector<std::uint8_t>& bytes) {
    std::vector<std::uint8_t> result = bytes;
    if (result.size() >= 16U) {
        const std::uint32_t newer_ue4 = 999U;
        result[12] = static_cast<std::uint8_t>(newer_ue4 & 0xFFU);
        result[13] = static_cast<std::uint8_t>((newer_ue4 >> 8U) & 0xFFU);
        result[14] = static_cast<std::uint8_t>((newer_ue4 >> 16U) & 0xFFU);
        result[15] = static_cast<std::uint8_t>((newer_ue4 >> 24U) & 0xFFU);
    }
    return result;
}

libuasset::WriteOptions verified_write_options() {
    libuasset::WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    return options;
}

bool load_verified(const std::vector<std::uint8_t>& bytes, libuasset::Package& package) {
    libuasset::OpenOptions options;
    options.verify_saved_hash = false;
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(bytes, options);
    if (!loaded) {
        std::cerr << "load failed: " << loaded.error().message << "\n";
        return false;
    }
    package = std::move(*loaded);
    return true;
}

void test_f1() {
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    CHECK(golden.size() == test_fixtures::kF1Size);
    libuasset::Package package;
    CHECK(load_verified(golden, package));
    CHECK(package.summary.total_header_size == 647);
    CHECK(package.summary.name_offset == 308);
    CHECK(package.summary.export_offset == 495);
    CHECK(package.summary.import_offset == 415);
    CHECK(package.names.entries().size() == 6);
    CHECK(package.imports.entries().size() == 2);
    CHECK(package.exports.entries().size() == 1);
    CHECK(package.exports.entries()[0].serial_offset == 647);
    CHECK(package.exports.entries()[0].serial_size == 13);
    CHECK(package.exports.entries()[0].script_serialization_start_offset == 0);
    CHECK(package.exports.entries()[0].script_serialization_end_offset == 9);
    CHECK(package.depends_map.export_dependencies.size() == 1);
    CHECK(package.asset_registry.dependency.present);
    CHECK(package.asset_registry.dependency.import_used_in_game.num_bits == 2);
    CHECK(package.asset_registry.dependency.import_used_in_game.words.size() == 1);
    CHECK(package.asset_registry.dependency.import_used_in_game.words[0] == 3U);
    std::span<const std::uint8_t> payload;
    CHECK(package.get_export_payload(0, payload));
    CHECK(payload.size() == 13);
    CHECK(payload[0] == 0 && payload[8] == 0 && payload[12] == 0);

    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, verified_write_options());
    CHECK(written.has_value());
    if (written) {
        CHECK(written->bytes.size() == golden.size());
        CHECK(zero_hash_field(written->bytes) == golden);
        bool has_nonzero_hash = false;
        for (std::size_t index = 24; index < 44; ++index) {
            if (written->bytes[index] != 0) {
                has_nonzero_hash = true;
            }
        }
        CHECK(has_nonzero_hash);
        libuasset::OpenOptions options;
        options.verify_saved_hash = true;
        libuasset::ValueResult<libuasset::Package> reopened =
            libuasset::load_package_from_memory(written->bytes, options);
        CHECK(reopened.has_value());
    }
}

void test_f5() {
    const std::vector<std::uint8_t> golden = test_fixtures::build_f5_package();
    CHECK(golden.size() == test_fixtures::kF5Size);
    libuasset::Package package;
    CHECK(load_verified(golden, package));
    CHECK(package.names.entries().size() == 8);
    CHECK(package.exports.entries().size() == 3);
    CHECK(package.depends_map.export_dependencies.size() == 3);
    CHECK(package.depends_map.export_dependencies[0].empty());
    CHECK(package.depends_map.export_dependencies[1].size() == 1);
    CHECK(package.depends_map.export_dependencies[1][0] == 1);
    CHECK(package.depends_map.export_dependencies[2].size() == 1);
    CHECK(package.depends_map.export_dependencies[2][0] == 1);
    CHECK(package.exports.entries()[1].outer_index == 1);
    CHECK(package.exports.entries()[2].outer_index == 1);
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, verified_write_options());
    CHECK(written.has_value());
    if (written) {
        CHECK(written->bytes.size() == golden.size());
        CHECK(zero_hash_field(written->bytes) == golden);
    }
}

void test_f6_base() {
    const std::vector<std::uint8_t> golden = test_fixtures::build_f6_base_package();
    CHECK(golden.size() == test_fixtures::kF6Size);
    libuasset::Package package;
    CHECK(load_verified(golden, package));
    CHECK(package.exports.entries().size() == 1);
    CHECK(package.exports.entries()[0].serial_size == 45);
    CHECK(package.exports.entries()[0].serial_offset == 680);
    CHECK(package.exports.entries()[0].script_serialization_end_offset == 41);
    CHECK(package.summary.bulk_data_start_offset == 725);
    CHECK(package.end_tag_offset == 725);
    std::span<const std::uint8_t> payload;
    CHECK(package.get_export_payload(0, payload));
    CHECK(payload.size() == 45);
    const std::vector<std::uint8_t> expected_payload = test_fixtures::build_f6_payload_hi();
    CHECK(payload.size() == expected_payload.size());
    CHECK(std::equal(payload.begin(), payload.end(), expected_payload.begin()));
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, verified_write_options());
    CHECK(written.has_value());
    if (written) {
        CHECK(written->bytes.size() == golden.size());
        CHECK(zero_hash_field(written->bytes) == golden);
    }
}

void test_f6_mod_a() {
    const std::vector<std::uint8_t> base = test_fixtures::build_f6_base_package();
    const std::vector<std::uint8_t> payload = test_fixtures::build_f6_payload_yo();
    libuasset::Package package;
    CHECK(load_verified(base, package));
    const libuasset::Status modified = package.set_export_payload(0, payload, 0, 41);
    CHECK(modified.has_value());
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, verified_write_options());
    CHECK(written.has_value());
    if (written) {
        const std::vector<std::uint8_t> expected = test_fixtures::build_f6_mod_a_package(base);
        CHECK(written->bytes.size() == expected.size());
        CHECK(zero_hash_field(written->bytes) == expected);
    }
}

void test_f6_mod_b() {
    const std::vector<std::uint8_t> base = test_fixtures::build_f6_base_package();
    const std::vector<std::uint8_t> payload = test_fixtures::build_f6_payload_hello();
    libuasset::Package package;
    CHECK(load_verified(base, package));
    const libuasset::Status modified = package.set_export_payload(0, payload, 0, 44);
    CHECK(modified.has_value());
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, verified_write_options());
    CHECK(written.has_value());
    if (written) {
        const std::vector<std::uint8_t> expected = test_fixtures::build_f6_mod_b_package(base);
        CHECK(written->bytes.size() == 732);
        CHECK(written->bytes.size() == expected.size());
        CHECK(zero_hash_field(written->bytes) == expected);
        libuasset::OpenOptions options;
        options.verify_saved_hash = true;
        libuasset::ValueResult<libuasset::Package> reopened =
            libuasset::load_package_from_memory(written->bytes, options);
        CHECK(reopened.has_value());
        if (reopened) {
            CHECK(reopened->exports.entries()[0].serial_size == 48);
            CHECK(reopened->exports.entries()[0].script_serialization_end_offset == 44);
            CHECK(reopened->summary.bulk_data_start_offset == 728);
            CHECK(reopened->end_tag_offset == 728);
            std::span<const std::uint8_t> got;
            CHECK(reopened->get_export_payload(0, got));
            CHECK(got.size() == 48);
            CHECK(std::memcmp(got.data(), payload.data(), payload.size()) == 0);
        }
    }
}

} // namespace

bool write_fixture_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }
    if (!bytes.empty()) {
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
    return static_cast<bool>(stream);
}

int main(int argc, char** argv) {
    test_f1();
    test_f5();
    test_f6_base();
    test_f6_mod_a();
    test_f6_mod_b();
    if (argc > 1) {
        const std::filesystem::path directory(argv[1]);
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
        const std::vector<std::uint8_t> f5 = test_fixtures::build_f5_package();
        const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
        const std::vector<std::uint8_t> f6b = test_fixtures::build_f6_mod_b_package(f6);
        const std::vector<std::uint8_t> metadata_rich =
            test_fixtures::build_metadata_rich_package();
        if (!write_fixture_file(directory / "f1.uasset", f1) ||
            !write_fixture_file(directory / "f5.uasset", f5) ||
            !write_fixture_file(directory / "f6.uasset", f6) ||
            !write_fixture_file(directory / "f6_mod_b.uasset", f6b) ||
            !write_fixture_file(directory / "metadata_rich.uasset", metadata_rich) ||
            !write_fixture_file(directory / "metadata_rich.umap", metadata_rich) ||
            !write_fixture_file(directory / "truncated.uasset", truncated_package(f1)) ||
            !write_fixture_file(directory / "unsupported_version.uasset",
                                unsupported_version_package(f1))) {
            std::cerr << "Failed to write golden fixture files\n";
            return 1;
        }
    }
    if (GFailures == 0) {
        std::cout << "[PASS] unit.golden_packages\n";
        return 0;
    }
    std::cerr << GFailures << " golden package check(s) failed\n";
    return 1;
}
