// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "package/package_writer.h"
#include "support/package/golden_packages.h"
#include "support/package/trailer_fixtures.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using test_fixtures::trailer::attach_trailer;
using test_fixtures::trailer::build_trailer;
using test_fixtures::trailer::make_identifier;
using test_fixtures::trailer::TrailerEntry;

bool has_diagnostic(const libuasset::Package& package, libuasset::Severity severity,
                    const std::string& needle, const std::string& section) {
    for (const libuasset::Diagnostic& diagnostic : package.diagnostics.items()) {
        if (diagnostic.severity == severity && diagnostic.section == section &&
            diagnostic.message.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

void test_referenced_and_virtualized_classification() {
    TrailerEntry referenced;
    referenced.identifier = make_identifier(0x11U);
    referenced.offset_in_file = 0x1000;
    referenced.compressed_size = 64U;
    referenced.raw_size = 16U;
    referenced.access_mode = 1U;

    TrailerEntry virtualized;
    virtualized.identifier = make_identifier(0x22U);
    virtualized.offset_in_file = -1;
    virtualized.compressed_size = std::numeric_limits<std::uint64_t>::max();
    virtualized.raw_size = 32U;
    virtualized.access_mode = 2U;

    const std::vector<std::uint8_t> bytes = attach_trailer(
        test_fixtures::build_f1_package(), build_trailer(2, {referenced, virtualized}, {}));
    libuasset::OpenOptions options;
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(bytes, options);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(loaded->trailer.entries.size() == 2U);
    if (loaded->trailer.entries.size() == 2U) {
        CHECK(!loaded->trailer.entries[0].is_local());
        CHECK(loaded->trailer.entries[0].access_mode == 1U);
        CHECK(!loaded->trailer.entries[1].is_local());
        CHECK(loaded->trailer.entries[1].access_mode == 2U);
    }
    CHECK(has_diagnostic(*loaded, libuasset::Severity::warning,
                         "Referenced trailer payload requires an external source",
                         "trailer-entry"));
    CHECK(has_diagnostic(*loaded, libuasset::Severity::info,
                         "Virtualized trailer payload has no local bytes", "trailer-entry"));
    bool saw_path = false;
    for (const libuasset::Diagnostic& diagnostic : loaded->diagnostics.items()) {
        if (diagnostic.message.find("Referenced trailer payload") != std::string::npos) {
            CHECK(diagnostic.path == "trailer.entries[0]");
            CHECK(diagnostic.has_offset);
            CHECK(!diagnostic.no_output);
            saw_path = true;
        }
    }
    CHECK(saw_path);
    // Classification diagnostics are not structural failures; bytes round-trip.
    libuasset::WriteOptions write_options;
    write_options.verify_after_write = true;
    write_options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(*loaded, write_options);
    CHECK(written.has_value());
    if (written) {
        CHECK(written->byte_identical_to_source);
        CHECK(written->bytes == bytes);
    }

    // Structured diagnostic detail exposes category, section, path and offset.
    uasset_package handle{};
    handle.package = *loaded;
    bool saw_public_path = false;
    for (uint32_t index = 0; index < uasset_package_diagnostic_count(&handle); ++index) {
        uasset_diagnostic_info info{};
        uasset_string category{};
        uasset_string section{};
        uasset_string message{};
        uasset_error error{};
        CHECK(uasset_package_get_diagnostic_detail(&handle, index, &info, &category, &section,
                                                   &message, &error) == UASSET_OK);
        if (message.data != nullptr &&
            std::string(message.data, message.length).find("Referenced trailer payload") !=
                std::string::npos) {
            CHECK(info.struct_size == sizeof(uasset_diagnostic_info));
            CHECK(info.has_offset == 1U);
            CHECK(info.no_output == 0U);
            CHECK(std::string(info.path) == "trailer.entries[0]");
            saw_public_path = true;
        }
        uasset_string_release(&category);
        uasset_string_release(&section);
        uasset_string_release(&message);
    }
    CHECK(saw_public_path);
}

void test_unknown_trailer_flags_diagnostics() {
    TrailerEntry entry;
    entry.identifier = make_identifier(0x33U);
    entry.offset_in_file = -1;
    entry.compressed_size = std::numeric_limits<std::uint64_t>::max();
    entry.raw_size = 8U;
    entry.flags = 1U;
    entry.filter_flags = 0x20U;
    entry.access_mode = 2U;
    const std::vector<std::uint8_t> bytes =
        attach_trailer(test_fixtures::build_f1_package(), build_trailer(2, {entry}, {}));
    libuasset::OpenOptions options;
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(bytes, options);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(has_diagnostic(*loaded, libuasset::Severity::warning, "nonzero EPayloadFlags",
                         "trailer-entry"));
    CHECK(has_diagnostic(*loaded, libuasset::Severity::warning, "unknown filter flag bits",
                         "trailer-entry"));
    const libuasset::TrailerLookupEntry& parsed = loaded->trailer.entries[0];
    CHECK(parsed.flags == 1U);
    CHECK(parsed.filter_flags == 0x20U);
}

} // namespace

int main() {
    test_referenced_and_virtualized_classification();
    test_unknown_trailer_flags_diagnostics();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.trailer_classification\n";
        return 0;
    }
    std::cerr << GFailures << " trailer classification check(s) failed\n";
    return 1;
}
