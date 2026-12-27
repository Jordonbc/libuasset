// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/validation/validation_report.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/blake3.h"
#include "package/package.h"
#include "support/package/golden_packages.h"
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

constexpr std::size_t kSavedHashOffset = 24U;
constexpr std::size_t kSavedHashSize = 20U;
constexpr std::size_t kMetadataTrailerSize = 48U;
constexpr std::uint8_t kMismatchMask = 0x5AU;
constexpr std::uint8_t kStaleByte = 0x5AU;
constexpr std::uint64_t kInvalidFieldOffset = std::numeric_limits<std::uint64_t>::max();

struct Fixture {
    const char* name = "";
    std::vector<std::uint8_t> bytes;
    std::size_t hash_end = 0U;
};

void update_saved_hash(std::vector<std::uint8_t>& bytes, std::size_t hash_end) {
    for (std::size_t index = kSavedHashOffset; index < kSavedHashOffset + kSavedHashSize; ++index) {
        bytes[index] = 0U;
    }
    const std::array<std::uint8_t, kSavedHashSize> digest =
        libuasset::blake3_20(std::span<const std::uint8_t>(bytes.data(), hash_end));
    for (std::size_t index = 0U; index < kSavedHashSize; ++index) {
        bytes[kSavedHashOffset + index] = digest[index];
    }
}

Fixture make_little_fixture() {
    Fixture fixture;
    fixture.name = "little-endian";
    fixture.bytes = test_fixtures::build_f1_package();
    fixture.hash_end = fixture.bytes.size();
    update_saved_hash(fixture.bytes, fixture.hash_end);
    return fixture;
}

Fixture make_swapped_fixture() {
    Fixture fixture;
    fixture.name = "byte-swapped";
    fixture.bytes = test_fixtures::build_metadata_rich_package_swapped();
    fixture.hash_end = fixture.bytes.size() - kMetadataTrailerSize;
    update_saved_hash(fixture.bytes, fixture.hash_end);
    return fixture;
}

std::vector<Fixture> make_fixtures() {
    std::vector<Fixture> fixtures;
    fixtures.push_back(make_little_fixture());
    fixtures.push_back(make_swapped_fixture());
    return fixtures;
}

uasset_package* open_unverified(const std::vector<std::uint8_t>& bytes) {
    uasset_open_options options;
    uasset_open_options_init(&options);
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        std::fprintf(stderr, "open failed: %s\n", error.message);
    }
    return package;
}

uasset_validation_report* build_report(uasset_package* package, bool verify, bool use_options,
                                       uasset_error* error = nullptr) {
    uasset_validation_report* report = nullptr;
    if (!use_options) {
        CHECK(uasset_package_validate_layers(package, &report, error) == UASSET_OK);
        return report;
    }
    uasset_validation_report_options options;
    uasset_validation_report_options_init(&options);
    options.verify_saved_hash = verify ? 1U : 0U;
    CHECK(uasset_package_validate_layers_with_options(package, nullptr, &options, &report, error) ==
          UASSET_OK);
    return report;
}

bool has_saved_hash_finding(const uasset_validation_report* report, const char* expected_category,
                            uasset_severity severity,
                            uasset_validation_finding_info* out_info = nullptr) {
    bool found = false;
    const std::uint32_t count = uasset_validation_report_count(report);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_validation_finding_info info{};
        uasset_string message{};
        if (uasset_validation_report_get(report, index, &info, &message, nullptr) != UASSET_OK) {
            CHECK(false);
            continue;
        }
        if (std::string(info.section) == "saved-hash" &&
            std::string(info.category) == expected_category && info.severity == severity) {
            found = true;
            if (out_info != nullptr) {
                *out_info = info;
            }
        }
        uasset_string_release(&message);
    }
    return found;
}

bool all_zero_20(const std::uint8_t (&hash)[20]) {
    for (std::size_t index = 0U; index < 20U; ++index) {
        if (hash[index] != 0U) {
            return false;
        }
    }
    return true;
}

void check_valid_fixture(const Fixture& fixture) {
    uasset_package* package = open_unverified(fixture.bytes);
    if (package == nullptr) {
        return;
    }

    uasset_validation_report* default_report = build_report(package, false, false);
    CHECK(default_report != nullptr);
    if (default_report != nullptr) {
        uasset_validation_saved_hash_info info{};
        CHECK(uasset_validation_report_saved_hash_info(default_report, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
        CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_UNVERIFIED));
        CHECK(info.field_offset == kSavedHashOffset);
        CHECK(info.coverage_offset == 0U);
        CHECK(info.coverage_size == fixture.hash_end);
        CHECK(std::memcmp(info.stored_hash, fixture.bytes.data() + kSavedHashOffset,
                          kSavedHashSize) == 0);
        CHECK(all_zero_20(info.computed_hash));
        bool reserved_zero = true;
        for (std::size_t index = 0U; index < sizeof(info.reserved); ++index) {
            reserved_zero = reserved_zero && info.reserved[index] == 0U;
        }
        CHECK(reserved_zero);
        CHECK(!has_saved_hash_finding(default_report, "hash-mismatch", UASSET_SEVERITY_ERROR));
        uasset_validation_report_release(default_report);
    }

    uasset_validation_report* verified_report = build_report(package, true, true);
    CHECK(verified_report != nullptr);
    if (verified_report != nullptr) {
        uasset_validation_saved_hash_info info{};
        CHECK(uasset_validation_report_saved_hash_info(verified_report, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_VERIFIED));
        CHECK(info.field_offset == kSavedHashOffset);
        CHECK(info.coverage_offset == 0U);
        CHECK(info.coverage_size == fixture.hash_end);
        CHECK(std::memcmp(info.computed_hash, info.stored_hash, kSavedHashSize) == 0);
        CHECK(!has_saved_hash_finding(verified_report, "hash-mismatch", UASSET_SEVERITY_ERROR));
        uasset_validation_report_release(verified_report);
    }
    uasset_package_release(package);
}

void test_valid_saved_hash_both_endians() {
    const std::vector<Fixture> fixtures = make_fixtures();
    for (const Fixture& fixture : fixtures) {
        check_valid_fixture(fixture);
    }
}

void test_hash_mismatch_opt_in_and_default_both_endians() {
    const std::vector<Fixture> fixtures = make_fixtures();
    for (const Fixture& fixture : fixtures) {
        std::vector<std::uint8_t> mismatched = fixture.bytes;
        mismatched[kSavedHashOffset] ^= kMismatchMask;
        uasset_package* package = open_unverified(mismatched);
        if (package == nullptr) {
            continue;
        }

        uasset_validation_report* default_report = build_report(package, false, false);
        CHECK(default_report != nullptr);
        if (default_report != nullptr) {
            uasset_validation_saved_hash_info info{};
            CHECK(uasset_validation_report_saved_hash_info(default_report, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_UNVERIFIED));
            CHECK(all_zero_20(info.computed_hash));
            CHECK(!has_saved_hash_finding(default_report, "hash-mismatch", UASSET_SEVERITY_ERROR));
            uasset_validation_report_release(default_report);
        }

        uasset_validation_report* verified_report = build_report(package, true, true);
        CHECK(verified_report != nullptr);
        if (verified_report != nullptr) {
            uasset_validation_saved_hash_info info{};
            CHECK(uasset_validation_report_saved_hash_info(verified_report, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_MISMATCH));
            CHECK(info.coverage_size == fixture.hash_end);
            CHECK(std::memcmp(info.computed_hash, info.stored_hash, kSavedHashSize) != 0);
            uasset_validation_finding_info finding{};
            CHECK(has_saved_hash_finding(verified_report, "hash-mismatch", UASSET_SEVERITY_ERROR,
                                         &finding));
            CHECK(!has_saved_hash_finding(verified_report, "malformed-structure",
                                          UASSET_SEVERITY_ERROR));
            CHECK(finding.layer == UASSET_VALIDATION_LAYER_STRUCTURAL);
            CHECK(finding.has_offset == 1U && finding.offset == kSavedHashOffset);
            CHECK(std::string(finding.path) == "summary.SavedHash");
            CHECK(std::string(finding.limit) == "blake3-20-match");
            uasset_validation_layer_info structural{};
            CHECK(uasset_validation_report_layer_info(verified_report,
                                                      UASSET_VALIDATION_LAYER_STRUCTURAL,
                                                      &structural, nullptr) == UASSET_OK);
            CHECK(structural.outcome ==
                  static_cast<std::uint32_t>(UASSET_VALIDATION_OUTCOME_ERROR));
            uasset_validation_report_release(verified_report);
        }
        uasset_package_release(package);
    }
}

void test_absent_and_unsupported_states_both_endians() {
    const std::vector<Fixture> fixtures = make_fixtures();
    for (const Fixture& fixture : fixtures) {
        uasset_package* package = open_unverified(fixture.bytes);
        if (package == nullptr) {
            continue;
        }
        package->package.summary.has_saved_hash = false;
        package->package.summary.saved_hash.fill(0U);

        uasset_validation_report* absent_default = build_report(package, false, false);
        CHECK(absent_default != nullptr);
        if (absent_default != nullptr) {
            uasset_validation_saved_hash_info info{};
            CHECK(uasset_validation_report_saved_hash_info(absent_default, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_ABSENT));
            CHECK(info.field_offset == 0U);
            CHECK(info.coverage_offset == 0U && info.coverage_size == 0U);
            CHECK(all_zero_20(info.stored_hash) && all_zero_20(info.computed_hash));
            uasset_validation_report_release(absent_default);
        }
        uasset_validation_report* absent_verify = build_report(package, true, true);
        CHECK(absent_verify != nullptr);
        if (absent_verify != nullptr) {
            uasset_validation_saved_hash_info info{};
            CHECK(uasset_validation_report_saved_hash_info(absent_verify, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_ABSENT));
            CHECK(!has_saved_hash_finding(absent_verify, "hash-mismatch", UASSET_SEVERITY_ERROR));
            uasset_validation_report_release(absent_verify);
        }
        uasset_package_release(package);

        uasset_package* modified_package = open_unverified(fixture.bytes);
        if (modified_package == nullptr) {
            continue;
        }
        modified_package->package.modified = true;
        uasset_validation_report* unverified_default = build_report(modified_package, false, false);
        CHECK(unverified_default != nullptr);
        if (unverified_default != nullptr) {
            uasset_validation_saved_hash_info info{};
            CHECK(uasset_validation_report_saved_hash_info(unverified_default, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_UNVERIFIED));
            uasset_validation_report_release(unverified_default);
        }
        uasset_validation_report* unsupported_report = build_report(modified_package, true, true);
        CHECK(unsupported_report != nullptr);
        if (unsupported_report != nullptr) {
            uasset_validation_saved_hash_info info{};
            CHECK(uasset_validation_report_saved_hash_info(unsupported_report, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_UNSUPPORTED));
            CHECK(info.coverage_size == fixture.hash_end);
            CHECK(!has_saved_hash_finding(unsupported_report, "hash-mismatch",
                                          UASSET_SEVERITY_ERROR));
            uasset_validation_report_release(unsupported_report);
        }
        uasset_package_release(modified_package);
    }
}

void test_invalid_coverage_bounds_both_endians() {
    const std::vector<Fixture> fixtures = make_fixtures();
    for (const Fixture& fixture : fixtures) {
        {
            uasset_package* package = open_unverified(fixture.bytes);
            if (package == nullptr) {
                continue;
            }
            package->package.summary.saved_hash_offset = kInvalidFieldOffset;
            uasset_validation_report* report = build_report(package, true, true);
            CHECK(report != nullptr);
            if (report != nullptr) {
                uasset_validation_saved_hash_info info{};
                CHECK(uasset_validation_report_saved_hash_info(report, &info, nullptr) ==
                      UASSET_OK);
                CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_INVALID));
                CHECK(info.field_offset == kInvalidFieldOffset);
                CHECK(info.coverage_offset == 0U && info.coverage_size == 0U);
                CHECK(all_zero_20(info.computed_hash));
                uasset_validation_finding_info finding{};
                CHECK(has_saved_hash_finding(report, "malformed-structure", UASSET_SEVERITY_ERROR,
                                             &finding));
                CHECK(!has_saved_hash_finding(report, "hash-mismatch", UASSET_SEVERITY_ERROR));
                CHECK(finding.layer == UASSET_VALIDATION_LAYER_STRUCTURAL);
                CHECK(finding.has_offset == 1U && finding.offset == kInvalidFieldOffset);
                CHECK(std::string(finding.path) == "summary.SavedHash");
                uasset_validation_report_release(report);
            }
            uasset_package_release(package);
        }
        {
            uasset_package* package = open_unverified(fixture.bytes);
            if (package == nullptr) {
                continue;
            }
            package->package.summary.saved_hash_offset = fixture.hash_end - 10U;
            uasset_validation_report* report = build_report(package, true, true);
            CHECK(report != nullptr);
            if (report != nullptr) {
                uasset_validation_saved_hash_info info{};
                CHECK(uasset_validation_report_saved_hash_info(report, &info, nullptr) ==
                      UASSET_OK);
                CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_INVALID));
                CHECK(info.field_offset == fixture.hash_end - 10U);
                CHECK(info.coverage_size == 0U);
                CHECK(has_saved_hash_finding(report, "malformed-structure", UASSET_SEVERITY_ERROR));
                CHECK(!has_saved_hash_finding(report, "hash-mismatch", UASSET_SEVERITY_ERROR));
                uasset_validation_report_release(report);
            }
            uasset_package_release(package);
        }
    }
}

void test_options_validation_and_error_invariants() {
    const Fixture fixture = make_little_fixture();
    uasset_package* package = open_unverified(fixture.bytes);
    if (package == nullptr) {
        return;
    }

    uasset_validation_report_options options;
    std::memset(&options, kStaleByte, sizeof(options));
    uasset_validation_report_options_init(&options);
    CHECK(options.struct_size == static_cast<std::uint32_t>(sizeof(options)));
    CHECK(options.verify_saved_hash == 0U);
    CHECK(options.reserved[0] == 0U && options.reserved[1] == 0U && options.reserved[2] == 0U);

    uasset_validation_report* sentinel_report =
        reinterpret_cast<uasset_validation_report*>(static_cast<std::uintptr_t>(0x1234U));
    uasset_validation_report* report = sentinel_report;
    uasset_error error{};
    error.code = UASSET_ERROR_INTERNAL;
    error.severity = UASSET_SEVERITY_ERROR;
    uasset_validation_report_options small_options = options;
    small_options.struct_size = 1U;
    CHECK(uasset_package_validate_layers_with_options(package, nullptr, &small_options, &report,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == sentinel_report);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT && error.severity == UASSET_SEVERITY_ERROR);
    CHECK(error.category[0] != '\0' && error.message[0] != '\0');

    uasset_validation_report_options bad_reserved = options;
    bad_reserved.reserved[1] = 1U;
    report = sentinel_report;
    CHECK(uasset_package_validate_layers_with_options(package, nullptr, &bad_reserved, &report,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == sentinel_report);

    report = sentinel_report;
    CHECK(uasset_package_validate_layers_with_options(nullptr, nullptr, &options, &report,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report == sentinel_report);

    report = sentinel_report;
    CHECK(uasset_package_validate_layers_with_options(package, nullptr, &options, nullptr,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);

    report = nullptr;
    error.code = UASSET_ERROR_INTERNAL;
    std::memset(error.message, 0, sizeof(error.message));
    error.message[0] = 'x';
    CHECK(uasset_package_validate_layers_with_options(package, nullptr, &options, &report,
                                                      &error) == UASSET_OK);
    CHECK(report != nullptr);
    CHECK(error.code == UASSET_OK && error.severity == UASSET_SEVERITY_INFO &&
          error.message[0] == '\0');
    if (report == nullptr) {
        uasset_package_release(package);
        return;
    }

    uasset_validation_saved_hash_info info;
    std::memset(&info, kStaleByte, sizeof(info));
    const uasset_validation_saved_hash_info before_info = info;
    CHECK(uasset_validation_report_saved_hash_info(nullptr, &info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &before_info, sizeof(info)) == 0);

    CHECK(uasset_validation_report_saved_hash_info(report, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    CHECK(uasset_validation_report_saved_hash_info(report, &info, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
    CHECK(info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_UNVERIFIED));

    uasset_validation_report* default_report = nullptr;
    CHECK(uasset_package_validate_layers_with_options(package, nullptr, nullptr, &default_report,
                                                      &error) == UASSET_OK);
    CHECK(default_report != nullptr);
    if (default_report != nullptr) {
        uasset_validation_saved_hash_info default_info{};
        CHECK(uasset_validation_report_saved_hash_info(default_report, &default_info, nullptr) ==
              UASSET_OK);
        CHECK(default_info.state == static_cast<std::uint32_t>(UASSET_SAVED_HASH_UNVERIFIED));
        uasset_validation_report_release(default_report);
    }

    uasset_validation_report_release(report);
    uasset_package_release(package);
}

} // namespace

int main() {
    test_valid_saved_hash_both_endians();
    test_hash_mismatch_opt_in_and_default_both_endians();
    test_absent_and_unsupported_states_both_endians();
    test_invalid_coverage_bounds_both_endians();
    test_options_validation_and_error_invariants();
    if (GFailures == 0) {
        std::printf("[PASS] unit.validation_report_saved_hash\n");
        return 0;
    }
    std::fprintf(stderr, "%d validation report SavedHash check(s) failed\n", GFailures);
    return 1;
}
