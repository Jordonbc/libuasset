// SPDX-License-Identifier: MPL-2.0

#include "package/package_export_metadata.h"

#include <cstdint>
#include <cstdio>
#include <vector>

#include "package/package.h"
#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

libuasset::ValueResult<libuasset::Package> load_rich_package() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    return libuasset::load_package_from_memory(bytes, {});
}

void test_imported_and_local_reference_paths() {
    libuasset::ValueResult<libuasset::Package> loaded = load_rich_package();
    CHECK(loaded.has_value());
    if (!loaded) {
        std::fprintf(stderr, "load failed: %s\n", loaded.error().message.c_str());
        return;
    }
    const libuasset::ExportClassMetadata metadata =
        libuasset::extract_export_class_metadata(*loaded, 0U);
    CHECK(metadata.parent_class_state == libuasset::ExportMetadataState::present);
    CHECK(metadata.generated_class_state == libuasset::ExportMetadataState::present);
    CHECK(metadata.parent_class_path == "/Script/Engine.Actor");
    CHECK(metadata.generated_class_path == "/Game/Test.TestAsset_C");

    const libuasset::ExportClassMetadata absent =
        libuasset::extract_export_class_metadata(*loaded, 1U);
    CHECK(absent.parent_class_state == libuasset::ExportMetadataState::absent);
    CHECK(absent.generated_class_state == libuasset::ExportMetadataState::absent);
    CHECK(absent.parent_class_path.empty());
    CHECK(absent.generated_class_path.empty());

    const libuasset::ExportClassMetadata missing =
        libuasset::extract_export_class_metadata(*loaded, 2U);
    CHECK(missing.parent_class_state == libuasset::ExportMetadataState::unavailable);
    CHECK(missing.generated_class_state == libuasset::ExportMetadataState::unavailable);
}

void test_malformed_script_spans_and_streams() {
    libuasset::ValueResult<libuasset::Package> loaded = load_rich_package();
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    libuasset::Package package = *loaded;
    libuasset::ExportEntry& entry = package.exports.entries()[0];
    const std::int64_t original_end = entry.script_serialization_end_offset;

    entry.has_script_offsets = false;
    libuasset::ExportClassMetadata metadata = libuasset::extract_export_class_metadata(package, 0U);
    CHECK(metadata.parent_class_state == libuasset::ExportMetadataState::unsupported);
    CHECK(metadata.generated_class_state == libuasset::ExportMetadataState::unsupported);

    entry.has_script_offsets = true;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = 0;
    metadata = libuasset::extract_export_class_metadata(package, 0U);
    CHECK(metadata.parent_class_state == libuasset::ExportMetadataState::absent);
    CHECK(metadata.generated_class_state == libuasset::ExportMetadataState::absent);

    entry.script_serialization_start_offset = -1;
    entry.script_serialization_end_offset = original_end;
    metadata = libuasset::extract_export_class_metadata(package, 0U);
    CHECK(metadata.parent_class_state == libuasset::ExportMetadataState::unavailable);
    CHECK(metadata.generated_class_state == libuasset::ExportMetadataState::unavailable);
    CHECK(metadata.parent_class_path.empty());
    CHECK(metadata.generated_class_path.empty());

    entry.script_serialization_start_offset = original_end;
    entry.script_serialization_end_offset = 1;
    metadata = libuasset::extract_export_class_metadata(package, 0U);
    CHECK(metadata.parent_class_state == libuasset::ExportMetadataState::unavailable);
    CHECK(metadata.generated_class_state == libuasset::ExportMetadataState::unavailable);

    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = original_end + 1;
    metadata = libuasset::extract_export_class_metadata(package, 0U);
    CHECK(metadata.parent_class_state == libuasset::ExportMetadataState::unavailable);
    CHECK(metadata.generated_class_state == libuasset::ExportMetadataState::unavailable);

    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = original_end - 1;
    metadata = libuasset::extract_export_class_metadata(package, 0U);
    CHECK(metadata.parent_class_state == libuasset::ExportMetadataState::unavailable);
    CHECK(metadata.generated_class_state == libuasset::ExportMetadataState::unavailable);

    entry.script_serialization_start_offset = 1;
    entry.script_serialization_end_offset = 1;
    metadata = libuasset::extract_export_class_metadata(package, 0U);
    CHECK(metadata.parent_class_state == libuasset::ExportMetadataState::unavailable);
    CHECK(metadata.generated_class_state == libuasset::ExportMetadataState::unavailable);
}

} // namespace

int main() {
    test_imported_and_local_reference_paths();
    test_malformed_script_spans_and_streams();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package.export_metadata_extraction\n");
        return 0;
    }
    std::fprintf(stderr, "%d export metadata extraction check(s) failed\n", GFailures);
    return 1;
}
