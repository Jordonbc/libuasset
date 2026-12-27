// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "package/package.h"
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

bool has_message(const libuasset::Package& package, libuasset::Severity severity,
                 const std::string& needle, const char* path = nullptr,
                 const char* limit = nullptr) {
    for (const libuasset::Diagnostic& diagnostic : package.diagnostics.items()) {
        if (diagnostic.severity == severity &&
            diagnostic.message.find(needle) != std::string::npos &&
            (path == nullptr || diagnostic.path == path) &&
            (limit == nullptr || diagnostic.limit == limit)) {
            return true;
        }
    }
    return false;
}

void test_class_super_and_duplicate_semantics() {
    libuasset::Package package;
    for (const char* name : {"None", "/Script/CoreUObject", "Class", "Object", "Package", "Asset",
                             "Dup", "dup", "MyClass"}) {
        add_name(package, name);
    }
    package.imports.entries().push_back(make_import(1, 2, 3));     // Class Object
    package.imports.entries().push_back(make_import(1, 2, 8));     // Class MyClass (unknown)
    package.exports.entries().push_back(make_export(0, 0, 0, 2));  // "Class" (valid UClass)
    package.exports.entries().push_back(make_export(-1, 0, 0, 5)); // "Asset" class Object
    package.exports.entries().push_back(make_export(-1, 1, 0, 5)); // Object super nonzero
    package.exports.entries().push_back(make_export(-2, 4, 0, 5)); // self super (index 3 -> raw 4)
    package.exports.entries().push_back(make_export(-1, 0, 0, 6)); // Dup
    package.exports.entries().push_back(make_export(-1, 0, 0, 7)); // dup case-insensitive

    CHECK(libuasset::validate_object_graph(package).has_value());
    CHECK(has_message(package, libuasset::Severity::info,
                      "ClassIndex 0 for the UClass object class itself", "export[0].ClassIndex",
                      "zero-allowed-for-UClass-object"));
    CHECK(has_message(package, libuasset::Severity::warning,
                      "resolved class 'Object' is not a struct/class export",
                      "export[2].SuperIndex", "zero-for-non-struct-class"));
    CHECK(has_message(package, libuasset::Severity::warning, "SuperIndex references itself",
                      "export[3].SuperIndex", "not-self-reference"));
    CHECK(has_message(package, libuasset::Severity::warning,
                      "Duplicate export object name 'dup' under the same outer index 0",
                      "export[5]", "unique-name-under-outer"));
    // Unknown class MyClass never triggers a guessed non-struct/class warning.
    for (const libuasset::Diagnostic& diagnostic : package.diagnostics.items()) {
        if (diagnostic.message.find("resolved class 'MyClass'") != std::string::npos) {
            CHECK(false);
        }
    }
}

void test_class_index_zero_requires_uclass() {
    libuasset::Package package;
    for (const char* name :
         {"None", "/Script/CoreUObject", "Class", "Object", "Package", "Asset"}) {
        add_name(package, name);
    }
    package.exports.entries().push_back(make_export(0, 0, 0, 2)); // "Class" (valid UClass)
    package.exports.entries().push_back(make_export(0, 0, 0, 5)); // "Asset" invalid class 0

    const libuasset::Status status = libuasset::validate_object_graph(package);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(status.error().path == "export[1].ClassIndex");
        CHECK(status.error().limit == "zero-only-for-UClass-object");
        CHECK(status.error().message.find("does not resolve to the UClass object class") !=
              std::string::npos);
    }
}

void test_outer_cycle_still_rejected() {
    libuasset::Package package;
    for (const char* name : {"None", "A", "B"}) {
        add_name(package, name);
    }
    libuasset::ImportEntry import = make_import(0, 0, 0);
    package.imports.entries().push_back(import);
    package.exports.entries().push_back(make_export(-1, 0, 2, 1)); // A outer B (+2)
    package.exports.entries().push_back(make_export(-1, 0, 1, 2)); // B outer A (+1)
    const libuasset::Status status = libuasset::validate_object_graph(package);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(status.error().message.find("Circular outer chain") != std::string::npos);
    }
}

} // namespace

int main() {
    test_class_super_and_duplicate_semantics();
    test_class_index_zero_requires_uclass();
    test_outer_cycle_still_rejected();
    if (GFailures == 0) {
        std::printf("[PASS] unit.export_semantics\n");
        return 0;
    }
    std::fprintf(stderr, "%d export semantics check(s) failed\n", GFailures);
    return 1;
}
