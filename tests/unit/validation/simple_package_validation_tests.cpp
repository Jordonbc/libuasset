// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/validation/validation_report.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/blake3.h"
#include "support/package/golden_packages.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kSavedHashOffset = 24U;
constexpr std::size_t kSavedHashSize = 20U;

std::vector<std::uint8_t> make_valid_hash_f1() {
    std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    std::memset(bytes.data() + kSavedHashOffset, 0, kSavedHashSize);
    const std::array<std::uint8_t, kSavedHashSize> digest =
        libuasset::blake3_20(std::span<const std::uint8_t>(bytes.data(), bytes.size()));
    std::memcpy(bytes.data() + kSavedHashOffset, digest.data(), digest.size());
    return bytes;
}

uasset_package* open_f1(const std::vector<std::uint8_t>& bytes, uasset_error* error) {
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    return uasset_package_open_memory(bytes.data(), bytes.size(), &options, error);
}

void test_no_hash_detects_invalid_programmatic_graph() {
    uasset_error error{};
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::uint32_t name_index = 0U;
    CHECK(uasset_package_add_name(package, "BadObject", &name_index, &error) == UASSET_OK);
    uasset_export_info export_info{};
    export_info.class_index = 99;
    export_info.object_name = uasset_name_ref{static_cast<std::int32_t>(name_index), 0};
    export_info.first_export_dependency = -1;
    const std::uint8_t payload[1] = {0};
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package, &export_info, payload, sizeof(payload), &export_index,
                                    &error) == UASSET_OK);
    CHECK(export_index == 0U);

    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(error.message[0] != '\0');
    CHECK(uasset_package_validate(package, 1U, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.code != UASSET_ERROR_HASH_MISMATCH);
    CHECK(error.code != UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_package_release(package);
}

void test_no_hash_detects_corrupted_loaded_state() {
    const std::vector<std::uint8_t> bytes = make_valid_hash_f1();
    uasset_error error{};
    uasset_package* package = open_f1(bytes, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    CHECK(uasset_package_validate(package, 1U, &error) == UASSET_OK);

    package->package.exports.entries()[0].class_index = 99;
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(uasset_package_validate(package, 1U, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);

    uasset_validation_report* report = nullptr;
    CHECK(uasset_package_validate_layers(package, &report, &error) == UASSET_OK);
    if (report != nullptr) {
        uasset_validation_layer_info structural{};
        CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_STRUCTURAL,
                                                  &structural, nullptr) == UASSET_OK);
        CHECK(structural.outcome == static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_ERROR));
        uasset_validation_report_release(report);
    }
    uasset_package_release(package);
}

void test_original_saved_hash_only_on_unmodified_source() {
    const std::vector<std::uint8_t> valid = make_valid_hash_f1();
    uasset_error error{};
    uasset_package* package = open_f1(valid, &error);
    CHECK(package != nullptr);
    if (package != nullptr) {
        CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
        CHECK(uasset_package_validate(package, 1U, &error) == UASSET_OK);
        uasset_package_release(package);
    }

    std::vector<std::uint8_t> mismatched = valid;
    mismatched[kSavedHashOffset] ^= 0x5AU;
    package = open_f1(mismatched, &error);
    CHECK(package != nullptr);
    if (package != nullptr) {
        CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
        CHECK(uasset_package_validate(package, 1U, &error) == UASSET_ERROR_HASH_MISMATCH);
        CHECK(std::string(error.category) == "hash-mismatch");
        uasset_package_release(package);
    }
}

void test_modified_loaded_explicit_unsupported_without_serialization() {
    const std::vector<std::uint8_t> valid = make_valid_hash_f1();
    uasset_error error{};
    uasset_package* package = open_f1(valid, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::vector<std::uint8_t> original_bytes = package->package.original_bytes.copy();
    const std::vector<std::uint8_t> expanded(64U, 0x33U);
    CHECK(uasset_package_set_export_payload(package, 0U, expanded.data(), expanded.size(), 0, 0,
                                            &error) == UASSET_OK);
    CHECK(package->package.modified);

    /* Pending extent relocation must not be reported as an in-memory defect. */
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(uasset_package_validate(package, 1U, &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(std::string(error.category) == "unsupported-operation");
    CHECK(std::string(error.message).find("no serialization") != std::string::npos);
    CHECK(package->package.original_bytes.copy() == original_bytes);

    std::span<const std::uint8_t> effective_payload;
    CHECK(package->package.get_export_payload(0U, effective_payload));
    CHECK(effective_payload.size() == expanded.size());
    CHECK(package->package.exports.entries()[0].serial_size ==
          static_cast<std::int64_t>(expanded.size()));

    uasset_validation_report_options options;
    uasset_validation_report_options_init(&options);
    options.verify_saved_hash = 1U;
    uasset_validation_report* report = nullptr;
    CHECK(uasset_package_validate_layers_with_options(package, nullptr, &options, &report,
                                                      &error) == UASSET_OK);
    if (report != nullptr) {
        uasset_validation_saved_hash_info info{};
        CHECK(uasset_validation_report_saved_hash_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_UNSUPPORTED));
        uasset_validation_report_release(report);
    }
    uasset_package_release(package);
}

void test_no_hash_detects_invalid_modified_loaded_state() {
    const std::vector<std::uint8_t> valid = make_valid_hash_f1();
    uasset_error error{};
    uasset_package* package = open_f1(valid, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::vector<std::uint8_t> expanded(64U, 0x33U);
    CHECK(uasset_package_set_export_payload(package, 0U, expanded.data(), expanded.size(), 0, 0,
                                            &error) == UASSET_OK);
    package->package.exports.entries()[0].script_serialization_end_offset = 1000;
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(uasset_package_validate(package, 1U, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);

    package->package.exports.entries()[0].script_serialization_end_offset = 0;
    package->package.exports.entries()[0].class_index = 99;
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.code != UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(error.code != UASSET_ERROR_HASH_MISMATCH);
    uasset_package_release(package);
}

void test_programmatic_stored_digest_is_unsupported_on_verify() {
    uasset_error error{};
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    CHECK(package->package.summary.has_saved_hash);
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    CHECK(uasset_package_validate(package, 1U, &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(std::string(error.category) == "unsupported-operation");

    uasset_validation_report_options options;
    uasset_validation_report_options_init(&options);
    options.verify_saved_hash = 1U;
    uasset_validation_report* report = nullptr;
    CHECK(uasset_package_validate_layers_with_options(package, nullptr, &options, &report,
                                                      &error) == UASSET_OK);
    if (report != nullptr) {
        uasset_validation_saved_hash_info info{};
        CHECK(uasset_validation_report_saved_hash_info(report, &info, nullptr) == UASSET_OK);
        CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_UNSUPPORTED));
        uasset_validation_report_release(report);
    }
    uasset_package_release(package);
}

} // namespace

int main() {
    test_no_hash_detects_invalid_programmatic_graph();
    test_no_hash_detects_corrupted_loaded_state();
    test_original_saved_hash_only_on_unmodified_source();
    test_modified_loaded_explicit_unsupported_without_serialization();
    test_no_hash_detects_invalid_modified_loaded_state();
    test_programmatic_stored_digest_is_unsupported_on_verify();
    if (GFailures == 0) {
        std::printf("[PASS] unit.validation.simple_package_validation\n");
        return 0;
    }
    std::fprintf(stderr, "%d simple package validation check(s) failed\n", GFailures);
    return 1;
}
