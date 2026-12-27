// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <span>
#include <string_view>

#include "package/package.h"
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

constexpr std::size_t kPayloadSize = 1U;
constexpr std::int32_t kInvalidClassIndex = 99;
constexpr std::int32_t kSelfOuterIndex = 1;

void test_invalid_programmatic_graph_rejected_without_reparse() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return;
    }
    libuasset::Package& package = *created;
    std::uint32_t object_name = 0;
    CHECK(package.add_name("BadObject", object_name).has_value());
    libuasset::ExportEntry bad_class;
    bad_class.class_index = kInvalidClassIndex;
    bad_class.object_name = libuasset::NameRef{static_cast<std::int32_t>(object_name), 0};
    bad_class.first_export_dependency = -1;
    const std::uint8_t payload[kPayloadSize] = {0};
    std::uint32_t export_index = 0;
    CHECK(package
              .add_export(bad_class, std::span<const std::uint8_t>(payload, kPayloadSize),
                          export_index)
              .has_value());

    libuasset::WriteOptions options;
    options.verify_after_write = false;
    options.verify_saved_hash = false;
    const libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, options);
    CHECK(!written.has_value());
    if (!written) {
        CHECK(written.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

void test_cyclic_programmatic_outer_rejected_without_reparse() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return;
    }
    libuasset::Package& package = *created;
    std::uint32_t core_name = 0;
    std::uint32_t package_name = 0;
    std::uint32_t class_name = 0;
    std::uint32_t object_name = 0;
    std::uint32_t asset_name = 0;
    CHECK(package.add_name("/Script/CoreUObject", core_name).has_value());
    CHECK(package.add_name("Package", package_name).has_value());
    CHECK(package.add_name("Class", class_name).has_value());
    CHECK(package.add_name("Object", object_name).has_value());
    CHECK(package.add_name("SelfObject", asset_name).has_value());
    libuasset::ImportEntry package_import;
    package_import.class_package = libuasset::NameRef{static_cast<std::int32_t>(core_name), 0};
    package_import.class_name = libuasset::NameRef{static_cast<std::int32_t>(package_name), 0};
    package_import.object_name = libuasset::NameRef{static_cast<std::int32_t>(core_name), 0};
    std::uint32_t import_index = 0;
    CHECK(package.add_import(package_import, import_index).has_value());
    libuasset::ImportEntry object_import;
    object_import.class_package = libuasset::NameRef{static_cast<std::int32_t>(core_name), 0};
    object_import.class_name = libuasset::NameRef{static_cast<std::int32_t>(class_name), 0};
    object_import.object_name = libuasset::NameRef{static_cast<std::int32_t>(object_name), 0};
    object_import.outer_index = -1;
    CHECK(package.add_import(object_import, import_index).has_value());
    libuasset::ExportEntry cyclic;
    cyclic.class_index = -static_cast<std::int32_t>(import_index + 1U);
    cyclic.outer_index = kSelfOuterIndex;
    cyclic.object_name = libuasset::NameRef{static_cast<std::int32_t>(asset_name), 0};
    cyclic.first_export_dependency = -1;
    const std::uint8_t payload[kPayloadSize] = {0};
    std::uint32_t export_index = 0;
    CHECK(
        package
            .add_export(cyclic, std::span<const std::uint8_t>(payload, kPayloadSize), export_index)
            .has_value());

    libuasset::WriteOptions options;
    options.verify_after_write = false;
    options.verify_saved_hash = false;
    const libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, options);
    CHECK(!written.has_value());
    if (!written) {
        CHECK(written.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

} // namespace

int main() {
    test_invalid_programmatic_graph_rejected_without_reparse();
    test_cyclic_programmatic_outer_rejected_without_reparse();
    return GFailures == 0 ? 0 : 1;
}
