#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "package.h"
#include "package_validation.h"
#include "support/golden_packages.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kClassIndexOffset = 0U;
constexpr std::size_t kSuperIndexOffset = 4U;
constexpr std::size_t kOuterIndexOffset = 12U;
constexpr std::int32_t kInvalidPackageIndex = 999;
constexpr std::int32_t kSelfExportOuterIndex = 1;

void add_name(libuasset::Package& package, const char* text) {
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii(text);
    package.names.entries().push_back(std::move(entry));
}

libuasset::ImportEntry make_import(std::int32_t class_package, std::int32_t class_name,
                                   std::int32_t object_name) {
    libuasset::ImportEntry entry;
    entry.class_package = libuasset::NameRef{class_package, 0};
    entry.class_name = libuasset::NameRef{class_name, 0};
    entry.outer_index = 0;
    entry.object_name = libuasset::NameRef{object_name, 0};
    return entry;
}

libuasset::ExportEntry make_export(std::int32_t class_index, std::int32_t super_index,
                                   std::int32_t outer_index, std::int32_t name_index) {
    libuasset::ExportEntry entry;
    entry.class_index = class_index;
    entry.super_index = super_index;
    entry.outer_index = outer_index;
    entry.object_name = libuasset::NameRef{name_index, 0};
    entry.first_export_dependency = -1;
    return entry;
}

void patch_u32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (std::size_t index = 0U; index < sizeof(std::uint32_t); ++index) {
        bytes[offset + index] =
            static_cast<std::uint8_t>((value >> (index * 8U)) & 0xFFU);
    }
}

bool contains(const std::string& text, const char* expected) {
    return text.find(expected) != std::string::npos;
}

void expect_public_open_error(const std::vector<std::uint8_t>& bytes, const char* expected_section,
                              const char* expected_path, const char* expected_limit,
                              const char* expected_message) {
    lu_error error{};
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package == nullptr);
    if (package != nullptr) {
        lu_package_release(package);
        return;
    }
    CHECK(error.code == LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(std::string(error.section) == expected_section);
    CHECK(std::string(error.path) == expected_path);
    CHECK(std::string(error.limit) == expected_limit);
    CHECK(contains(std::string(error.message), expected_message));
    CHECK(error.no_output == 1U);
}

void test_export_and_import_object_graph_diagnostics() {
    libuasset::Package package;
    for (const char* name : {"None", "/Script/CoreUObject", "Class", "Object", "Package",
                             "Parent", "Child", "Asset"}) {
        add_name(package, name);
    }
    package.imports.entries().push_back(make_import(1, 2, 3));
    package.imports.entries().push_back(make_import(1, 2, 3));
    package.exports.entries().push_back(make_export(-1, 0, 0, 5)); // Parent.
    package.exports.entries().push_back(make_export(-1, 0, 0, 5)); // Duplicate parent.
    package.exports.entries().push_back(make_export(-1, 0, 1, 6)); // Parent:Child.
    package.exports.entries().push_back(make_export(-1, 0, 2, 6)); // Duplicate full name.
    package.exports.entries().push_back(make_export(0, 0, 0, 7));  // Invalid ClassIndex 0.

    const libuasset::Status status = libuasset::validate_object_graph(package);
    CHECK(status.has_value());
    bool saw_duplicate_full_name = false;
    bool saw_duplicate_import = false;
    bool saw_invalid_class_zero = false;
    for (const libuasset::Diagnostic& diagnostic : package.diagnostics.items()) {
        if (diagnostic.severity == libuasset::Severity::warning &&
            contains(diagnostic.message, "Duplicate export full object name")) {
            saw_duplicate_full_name = diagnostic.path == "export[3]" &&
                                      diagnostic.limit == "unique-full-name";
        }
        if (diagnostic.severity == libuasset::Severity::warning &&
            contains(diagnostic.message, "Duplicate import object name")) {
            saw_duplicate_import = diagnostic.path == "import[1]" &&
                                   diagnostic.limit == "unique-name-under-outer";
        }
        if (diagnostic.severity == libuasset::Severity::warning &&
            contains(diagnostic.message, "does not resolve to the UClass object class")) {
            saw_invalid_class_zero = diagnostic.path == "export[4].ClassIndex" &&
                                     diagnostic.limit == "zero-only-for-UClass-object";
        }
    }
    CHECK(saw_duplicate_full_name);
    CHECK(saw_duplicate_import);
    CHECK(saw_invalid_class_zero);
}

void test_public_export_index_errors() {
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();

    std::vector<std::uint8_t> bad_class = golden;
    patch_u32(bad_class, test_fixtures::kF1ExportOffset + kClassIndexOffset,
              static_cast<std::uint32_t>(kInvalidPackageIndex));
    expect_public_open_error(bad_class, "export ClassIndex", "export[0].ClassIndex",
                             "exports=1|imports=2", "is out of range");

    std::vector<std::uint8_t> bad_super = golden;
    patch_u32(bad_super, test_fixtures::kF1ExportOffset + kSuperIndexOffset,
              static_cast<std::uint32_t>(kInvalidPackageIndex));
    expect_public_open_error(bad_super, "export SuperIndex", "export[0].SuperIndex",
                             "exports=1|imports=2", "is out of range");

    std::vector<std::uint8_t> cyclic_outer = golden;
    patch_u32(cyclic_outer, test_fixtures::kF1ExportOffset + kOuterIndexOffset,
              static_cast<std::uint32_t>(kSelfExportOuterIndex));
    expect_public_open_error(cyclic_outer, "object-graph", "export[0].OuterIndex",
                             "acyclic-required", "Circular outer chain");
}

} // namespace

int main() {
    test_export_and_import_object_graph_diagnostics();
    test_public_export_index_errors();
    if (GFailures == 0) {
        std::printf("[PASS] unit.export_index_validation\n");
        return 0;
    }
    std::fprintf(stderr, "%d export index validation check(s) failed\n", GFailures);
    return 1;
}
