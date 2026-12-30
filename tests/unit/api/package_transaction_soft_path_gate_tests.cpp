// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/transaction.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>

#include "api/common/c_api_internal.h"
#include "support/property/property_mutation_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

uasset_transaction_soft_path_desc modern_desc() {
    uasset_transaction_soft_path_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.variant = UASSET_TRANSACTION_SOFT_PATH_MODERN;
    desc.package_name.index = PM_N_SOFT_PKG;
    desc.asset_name.index = PM_N_SOFT_ASSET;
    desc.sub_path = "Sub";
    return desc;
}

void test_modern_boundary_positive(bool swapped) {
    uasset_error error{};
    PackageOwner package(pm_package_create(&error), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    if (swapped) {
        package->package.byte_swapped = true;
        package->package.summary.byte_swapped = true;
    }
    uasset_package_transaction* transaction = nullptr;
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    if (transaction == nullptr) {
        return;
    }
    uasset_package* staged = uasset_package_transaction_package(transaction);
    CHECK(staged != nullptr);
    if (staged != nullptr) {
        staged->package.summary.versions.ue5 = 1008;
    }
    uasset_transaction_soft_path_desc desc = modern_desc();
    std::uint32_t index = 99U;
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_OK);
    CHECK(index == 0U);
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
          UASSET_OK);
    CHECK(bytes != nullptr && size > 0U);
    CHECK(uasset_package_soft_object_path_count(package.get()) == 1U);
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1U;
    PackageOwner reopened(uasset_package_open_memory(bytes, size, &options, &error),
                          uasset_package_release);
    CHECK(reopened != nullptr);
    if (reopened != nullptr) {
        CHECK(uasset_package_soft_object_path_count(reopened.get()) == 1U);
    }
    uasset_buffer_release(bytes);
    uasset_package_transaction_release(transaction);
}

void test_version_gate_boundaries(bool swapped) {
    uasset_error error{};
    PackageOwner package(pm_package_create(&error), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    if (swapped) {
        package->package.byte_swapped = true;
        package->package.summary.byte_swapped = true;
    }
    /* 1007 is below the table gate: every variant reports unsupported. */
    uasset_package_transaction* transaction = nullptr;
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    if (transaction == nullptr) {
        return;
    }
    uasset_package* staged = uasset_package_transaction_package(transaction);
    CHECK(staged != nullptr);
    if (staged != nullptr) {
        staged->package.summary.versions.ue5 = 1007;
    }
    uasset_transaction_soft_path_desc desc = modern_desc();
    std::uint32_t index = 88U;
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(index == 88U);
    desc.variant = UASSET_TRANSACTION_SOFT_PATH_LEGACY_FNAME_FSTRING;
    desc.legacy_asset_path.index = PM_N_SOFT_ASSET;
    desc.legacy_sub_path = "Legacy";
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(index == 88U);
    uasset_package_transaction_rollback(transaction);
    uasset_package_transaction_release(transaction);

    /* 1008 is the exact table gate: modern is accepted, legacy variants are
       version-mismatched invalid arguments. */
    transaction = nullptr;
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    if (transaction == nullptr) {
        return;
    }
    staged = uasset_package_transaction_package(transaction);
    CHECK(staged != nullptr);
    if (staged != nullptr) {
        staged->package.summary.versions.ue5 = 1008;
    }
    desc = modern_desc();
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_OK);
    CHECK(index == 0U);
    desc.variant = UASSET_TRANSACTION_SOFT_PATH_LEGACY_FNAME_FSTRING;
    desc.legacy_asset_path.index = PM_N_SOFT_ASSET;
    desc.legacy_sub_path = "Legacy";
    std::uint32_t sentinel = 55U;
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT && sentinel == 55U);
    desc.variant = UASSET_TRANSACTION_SOFT_PATH_LEGACY_FSTRING_ONLY;
    desc.legacy_full_path = "/Game/Test/Asset";
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel == 55U);
    uasset_package_transaction_rollback(transaction);
    uasset_package_transaction_release(transaction);
}

} // namespace

int main() {
    test_modern_boundary_positive(false);
    test_modern_boundary_positive(true);
    test_version_gate_boundaries(false);
    test_version_gate_boundaries(true);
    if (GFailures == 0) {
        std::printf("[PASS] unit.api.package_transaction_soft_path_gate\n");
        return 0;
    }
    std::fprintf(stderr, "%d soft path gate check(s) failed\n", GFailures);
    return 1;
}
