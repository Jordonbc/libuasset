// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "package/package.h"
#include "package/package_tables.h"
#include "package/package_validation.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::int32_t kCount = 2;
constexpr std::int32_t kOtherCount = 2;
constexpr std::size_t kPrefixBytes = 8U;

libuasset::PackageFileVersion current_versions() {
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.ue4 = 522;
    versions.ue5 = 1018;
    versions.licensee = 0;
    return versions;
}

libuasset::NameTable make_names() {
    libuasset::NameTable names;
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii("None");
    names.push_back(std::move(entry));
    return names;
}

libuasset::ExportEntry make_export() {
    libuasset::ExportEntry entry;
    entry.object_name = libuasset::NameRef{0, 0};
    return entry;
}

libuasset::ImportEntry make_import() {
    libuasset::ImportEntry entry;
    entry.class_package = libuasset::NameRef{0, 0};
    entry.class_name = libuasset::NameRef{0, 0};
    entry.object_name = libuasset::NameRef{0, 0};
    entry.has_package_name = true;
    entry.package_name = libuasset::NameRef{0, 0};
    return entry;
}

std::vector<std::uint8_t> write_exports(const libuasset::ExportEntry& first,
                                        const libuasset::PackageFileVersion& versions) {
    libuasset::ExportTable table;
    table.push_back(first);
    table.push_back(make_export());
    libuasset::BinaryWriter writer;
    for (std::size_t index = 0U; index < kPrefixBytes; ++index) {
        writer.write_u8(0U);
    }
    if (!table.write(writer, versions).has_value()) {
        return {};
    }
    return writer.bytes();
}

std::vector<std::uint8_t> write_imports(const libuasset::ImportEntry& first,
                                        const libuasset::PackageFileVersion& versions) {
    libuasset::ImportTable table;
    table.push_back(first);
    table.push_back(make_import());
    libuasset::BinaryWriter writer;
    for (std::size_t index = 0U; index < kPrefixBytes; ++index) {
        writer.write_u8(0U);
    }
    if (!table.write(writer, versions).has_value()) {
        return {};
    }
    return writer.bytes();
}

libuasset::Status read_exports(const std::vector<std::uint8_t>& bytes,
                               const libuasset::PackageFileVersion& versions,
                               libuasset::ExportTable& table) {
    libuasset::BinaryReader reader(bytes);
    const libuasset::NameTable names = make_names();
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    std::uint64_t end = 0U;
    return table.read(reader, kCount, static_cast<std::int32_t>(kPrefixBytes), versions, names,
                      bytes.size(), limits, diagnostics, end, kOtherCount);
}

libuasset::Status read_imports(const std::vector<std::uint8_t>& bytes,
                               const libuasset::PackageFileVersion& versions,
                               libuasset::ImportTable& table) {
    libuasset::BinaryReader reader(bytes);
    const libuasset::NameTable names = make_names();
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    std::uint64_t end = 0U;
    return table.read(reader, kCount, static_cast<std::int32_t>(kPrefixBytes), versions, names,
                      bytes.size(), limits, diagnostics, end, kOtherCount);
}

void check_index_error(const libuasset::Status& status, const std::string& field,
                       const std::string& path) {
    CHECK(!status.has_value());
    if (status) {
        return;
    }
    const libuasset::Error& error = status.error();
    CHECK(error.category == libuasset::ErrorCategory::malformed_structure);
    CHECK(error.section == field);
    CHECK(error.path == path);
    CHECK(error.limit == "exports=2|imports=2");
    CHECK(error.message.find("is out of range") != std::string::npos);
}

void test_export_table_index_boundaries() {
    const libuasset::PackageFileVersion versions = current_versions();
    struct FieldCase {
        const char* field;
        const char* path;
        std::int32_t libuasset::ExportEntry::* member;
    };
    const FieldCase cases[] = {
        {"export ClassIndex", "export[0].ClassIndex", &libuasset::ExportEntry::class_index},
        {"export SuperIndex", "export[0].SuperIndex", &libuasset::ExportEntry::super_index},
        {"export TemplateIndex", "export[0].TemplateIndex",
         &libuasset::ExportEntry::template_index},
        {"export OuterIndex", "export[0].OuterIndex", &libuasset::ExportEntry::outer_index},
    };
    const std::int32_t valid_values[] = {0, 1, 2, -1, -2};
    const std::int32_t invalid_values[] = {3, -3, std::numeric_limits<std::int32_t>::max(),
                                           std::numeric_limits<std::int32_t>::min()};
    for (const FieldCase& field : cases) {
        for (const std::int32_t value : valid_values) {
            libuasset::ExportEntry entry = make_export();
            entry.*field.member = value;
            libuasset::ExportTable table;
            const libuasset::Status status =
                read_exports(write_exports(entry, versions), versions, table);
            CHECK(status.has_value());
        }
        for (const std::int32_t value : invalid_values) {
            libuasset::ExportEntry entry = make_export();
            entry.*field.member = value;
            libuasset::ExportTable table;
            const libuasset::Status status =
                read_exports(write_exports(entry, versions), versions, table);
            check_index_error(status, field.field, field.path);
        }
    }
}

void test_import_table_outer_index_boundaries() {
    const libuasset::PackageFileVersion versions = current_versions();
    // Imports may point at null, an import, or an export (06 section 4).
    const std::int32_t valid_values[] = {0, 1, 2, -1, -2};
    const std::int32_t invalid_values[] = {3, -3, std::numeric_limits<std::int32_t>::max(),
                                           std::numeric_limits<std::int32_t>::min()};
    for (const std::int32_t value : valid_values) {
        libuasset::ImportEntry entry = make_import();
        entry.outer_index = value;
        libuasset::ImportTable table;
        const libuasset::Status status =
            read_imports(write_imports(entry, versions), versions, table);
        CHECK(status.has_value());
    }
    for (const std::int32_t value : invalid_values) {
        libuasset::ImportEntry entry = make_import();
        entry.outer_index = value;
        libuasset::ImportTable table;
        const libuasset::Status status =
            read_imports(write_imports(entry, versions), versions, table);
        check_index_error(status, "import OuterIndex", "import[0].OuterIndex");
    }
}

void test_object_graph_cross_table_boundaries() {
    const libuasset::PackageFileVersion versions = current_versions();
    {
        libuasset::Package package;
        package.summary.versions = versions;
        libuasset::NameEntry none;
        none.name = libuasset::FString::from_ascii("None");
        package.names.push_back(none);
        libuasset::ImportEntry import_entry = make_import();
        import_entry.outer_index = 1;
        package.imports.push_back(import_entry);
        libuasset::ExportEntry export_entry = make_export();
        export_entry.class_index = -1;
        package.exports.push_back(export_entry);
        CHECK(libuasset::validate_object_graph(package).has_value());
    }
    {
        libuasset::Package package;
        package.summary.versions = versions;
        libuasset::NameEntry none;
        none.name = libuasset::FString::from_ascii("None");
        package.names.push_back(none);
        libuasset::ImportEntry import_entry = make_import();
        package.imports.push_back(import_entry);
        libuasset::ExportEntry export_entry = make_export();
        export_entry.class_index = -1;
        export_entry.outer_index = -1;
        package.exports.push_back(export_entry);
        CHECK(libuasset::validate_object_graph(package).has_value());
    }
    {
        libuasset::Package package;
        package.summary.versions = versions;
        libuasset::NameEntry none;
        none.name = libuasset::FString::from_ascii("None");
        package.names.push_back(none);
        libuasset::ImportEntry import_entry = make_import();
        import_entry.outer_index = 1;
        package.imports.push_back(import_entry);
        libuasset::ExportEntry export_entry = make_export();
        export_entry.class_index = -1;
        export_entry.outer_index = -1;
        package.exports.push_back(export_entry);
        const libuasset::Status status = libuasset::validate_object_graph(package);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
            CHECK(status.error().section == "object-graph");
            CHECK(status.error().message.find("Circular outer chain") != std::string::npos);
        }
    }
    {
        libuasset::Package package;
        package.summary.versions = versions;
        libuasset::NameEntry none;
        none.name = libuasset::FString::from_ascii("None");
        package.names.push_back(none);
        libuasset::ImportEntry import_entry = make_import();
        package.imports.push_back(import_entry);
        libuasset::ExportEntry export_entry = make_export();
        export_entry.class_index = -1;
        export_entry.template_index = 2;
        package.exports.push_back(export_entry);
        const libuasset::Status status = libuasset::validate_object_graph(package);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().section == "export TemplateIndex");
            CHECK(status.error().path == "export[0].TemplateIndex");
            CHECK(status.error().limit == "exports=1|imports=1");
        }
    }
    {
        libuasset::Package package;
        package.summary.versions = versions;
        libuasset::NameEntry none;
        none.name = libuasset::FString::from_ascii("None");
        package.names.push_back(none);
        libuasset::ImportEntry import_entry = make_import();
        import_entry.outer_index = 2;
        package.imports.push_back(import_entry);
        const libuasset::Status status = libuasset::validate_object_graph(package);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().section == "import OuterIndex");
            CHECK(status.error().path == "import[0].OuterIndex");
            CHECK(status.error().limit == "exports=0|imports=1");
        }
    }
}

} // namespace

int main() {
    test_export_table_index_boundaries();
    test_import_table_outer_index_boundaries();
    test_object_graph_cross_table_boundaries();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package.package_table_index_validation\n");
        return 0;
    }
    std::fprintf(stderr, "%d package table index validation check(s) failed\n", GFailures);
    return 1;
}
