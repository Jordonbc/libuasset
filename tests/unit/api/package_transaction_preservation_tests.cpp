// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/package/transaction.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/property/tagged_reconstruction_fixture.h"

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

std::vector<std::uint8_t> write_memory(uasset_package* package) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    const uasset_status status =
        uasset_package_write_memory(package, nullptr, &data, &size, &error);
    CHECK(status == UASSET_OK);
    std::vector<std::uint8_t> bytes;
    if (status == UASSET_OK && data != nullptr) {
        bytes.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return bytes;
}

PackageOwner open_loaded(const std::vector<std::uint8_t>& bytes, bool verify_hash) {
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = verify_hash ? 1U : 0U;
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        std::fprintf(stderr, "open failed: %s\n", error.message);
    }
    return package;
}

std::vector<std::uint8_t> export_payload(uasset_package* package, std::uint32_t index) {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_get_export_payload(package, index, &data, &size, nullptr) == UASSET_OK);
    if (data == nullptr || size == 0U) {
        return {};
    }
    return std::vector<std::uint8_t>(data, data + size);
}

std::vector<std::uint8_t> canonical_bytes(bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return {};
    }
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    const recon_bytes first_value = re_nested_value("PreservationFirst", swapped ? 1 : 0);
    const recon_bytes second_value = re_nested_value("PreservationSecond", swapped ? 1 : 0);
    recon_bytes first = re_export(&first_value, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    recon_bytes second = re_export(&second_value, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    std::memset(first.data + first.script_end, 0, 4U);
    first.size = first.script_end + 4U;
    std::memset(second.data + second.script_end, 0, 4U);
    second.size = second.script_end + 4U;
    CHECK(re_add_exports(package.get(), &first, second.data, second.size) == UASSET_OK);
    CHECK(uasset_package_set_export_payload(package.get(), 1U, second.data, second.size, 0,
                                            static_cast<std::int64_t>(second.script_end),
                                            nullptr) == UASSET_OK);
    return write_memory(package.get());
}

void test_noop_commit_byte_identical(bool swapped) {
    const std::vector<std::uint8_t> input = canonical_bytes(swapped);
    CHECK(!input.empty());
    if (input.empty()) {
        return;
    }
    PackageOwner package = open_loaded(input, false);
    if (package == nullptr) {
        return;
    }
    const std::vector<std::uint8_t> payload0 = export_payload(package.get(), 0U);
    const std::vector<std::uint8_t> payload1 = export_payload(package.get(), 1U);
    CHECK(!payload0.empty() && !payload1.empty());

    uasset_package_transaction* transaction = nullptr;
    uasset_error error{};
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    CHECK(transaction != nullptr);
    if (transaction == nullptr) {
        return;
    }
    CHECK(uasset_package_transaction_validate(transaction, &error) == UASSET_OK);
    std::uint8_t* committed = nullptr;
    std::size_t committed_size = 0U;
    CHECK(uasset_package_transaction_commit(transaction, nullptr, &committed, &committed_size,
                                            &error) == UASSET_OK);
    CHECK(committed != nullptr && committed_size > 0U);
    if (committed != nullptr && committed_size == input.size()) {
        CHECK(std::memcmp(committed, input.data(), input.size()) == 0);
    }
    PackageOwner reopened =
        open_loaded(std::vector<std::uint8_t>(committed, committed + committed_size), true);
    if (reopened != nullptr) {
        CHECK(export_payload(reopened.get(), 0U) == payload0);
        CHECK(export_payload(reopened.get(), 1U) == payload1);
        CHECK(uasset_package_export_count(reopened.get()) == 2U);
    }
    uasset_buffer_release(committed);
    uasset_package_transaction_release(transaction);
}

void test_edit_preserves_unaffected_exports(bool swapped) {
    const std::vector<std::uint8_t> input = canonical_bytes(swapped);
    CHECK(!input.empty());
    if (input.empty()) {
        return;
    }
    PackageOwner package = open_loaded(input, false);
    if (package == nullptr) {
        return;
    }
    const std::vector<std::uint8_t> payload0 = export_payload(package.get(), 0U);
    const std::vector<std::uint8_t> payload1 = export_payload(package.get(), 1U);
    uasset_export_info before0{};
    uasset_export_info before1{};
    CHECK(uasset_package_get_export(package.get(), 0U, &before0, nullptr) == UASSET_OK);
    CHECK(uasset_package_get_export(package.get(), 1U, &before1, nullptr) == UASSET_OK);

    uasset_package_transaction* transaction = nullptr;
    uasset_error error{};
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    if (transaction == nullptr) {
        return;
    }
    uasset_transaction_export_patch patch{};
    patch.struct_size = sizeof(patch);
    patch.field_flags = UASSET_TRANSACTION_PATCH_IS_ASSET;
    patch.is_asset = 1U;
    CHECK(uasset_package_transaction_modify_export(transaction, 0U, &patch, &error) == UASSET_OK);
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
          UASSET_OK);
    CHECK(bytes != nullptr && size > 0U);
    PackageOwner reopened = open_loaded(std::vector<std::uint8_t>(bytes, bytes + size), true);
    if (reopened != nullptr) {
        CHECK(export_payload(reopened.get(), 0U) == payload0);
        CHECK(export_payload(reopened.get(), 1U) == payload1);
        uasset_export_info after0{};
        uasset_export_info after1{};
        CHECK(uasset_package_get_export(reopened.get(), 0U, &after0, nullptr) == UASSET_OK);
        CHECK(uasset_package_get_export(reopened.get(), 1U, &after1, nullptr) == UASSET_OK);
        CHECK(after0.is_asset != 0U);
        CHECK(after1.is_asset == before1.is_asset);
        CHECK(after0.object_flags == before0.object_flags);
        CHECK(after1.object_flags == before1.object_flags);
        CHECK(after0.object_name.index == before0.object_name.index);
        CHECK(after1.object_name.index == before1.object_name.index);
    }
    uasset_buffer_release(bytes);
    uasset_package_transaction_release(transaction);
}

void test_rollback_restores_live_bytes(bool swapped) {
    const std::vector<std::uint8_t> input = canonical_bytes(swapped);
    CHECK(!input.empty());
    if (input.empty()) {
        return;
    }
    PackageOwner package = open_loaded(input, false);
    if (package == nullptr) {
        return;
    }
    const std::vector<std::uint8_t> baseline = write_memory(package.get());
    CHECK(baseline == input);

    uasset_package_transaction* transaction = nullptr;
    uasset_error error{};
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    if (transaction == nullptr) {
        return;
    }
    uasset_package_transaction* nested = reinterpret_cast<uasset_package_transaction*>(0x1);
    CHECK(uasset_package_transaction_begin(package.get(), &nested, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(nested == reinterpret_cast<uasset_package_transaction*>(0x1));
    uasset_package* borrowed = uasset_package_transaction_package(transaction);
    CHECK(borrowed != nullptr);
    if (borrowed != nullptr) {
        CHECK(uasset_package_transaction_begin(borrowed, &nested, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        uasset_package_release(borrowed); /* Safe no-op for transaction-scoped handle. */
        CHECK(uasset_package_export_count(borrowed) == 2U);
    }
    std::uint32_t name_index = 0U;
    CHECK(uasset_package_transaction_add_name(transaction, "StagedTempName", &name_index, &error) ==
          UASSET_OK);
    CHECK(uasset_package_set_package_flags(package.get(), 0x00010000U, &error) == UASSET_OK);
    const std::vector<std::uint8_t> edited_live = write_memory(package.get());
    uasset_package_transaction_rollback(transaction);
    CHECK(uasset_package_transaction_package(transaction) == nullptr);
    CHECK(write_memory(package.get()) == edited_live);
    uasset_package_transaction_rollback(transaction); /* Repeated close is a no-op. */
    uasset_package_transaction_release(transaction);
}

void test_failed_commit_and_live_conflict(bool swapped) {
    const std::vector<std::uint8_t> input = canonical_bytes(swapped);
    CHECK(!input.empty());
    if (input.empty()) {
        return;
    }
    {
        PackageOwner package = open_loaded(input, false);
        if (package == nullptr) {
            return;
        }
        const std::vector<std::uint8_t> baseline = write_memory(package.get());
        uasset_package_transaction* transaction = nullptr;
        uasset_error error{};
        CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
        if (transaction == nullptr) {
            return;
        }
        uasset_transaction_export_patch patch{};
        patch.struct_size = sizeof(patch);
        patch.field_flags = UASSET_TRANSACTION_PATCH_SUPER_INDEX;
        patch.super_index = 1; /* Export 0 points to itself as Super. */
        CHECK(uasset_package_transaction_modify_export(transaction, 0U, &patch, &error) ==
              UASSET_OK);
        std::uint8_t sentinel = 0xAAU;
        std::uint8_t* out_data = &sentinel;
        std::size_t out_size = 321U;
        const uasset_status failed =
            uasset_package_transaction_commit(transaction, nullptr, &out_data, &out_size, &error);
        CHECK(failed != UASSET_OK);
        CHECK(error.code == failed);
        CHECK(out_data == &sentinel && out_size == 321U);
        CHECK(uasset_package_transaction_package(transaction) != nullptr);
        CHECK(write_memory(package.get()) == baseline);
        uasset_package_transaction_rollback(transaction);
        CHECK(write_memory(package.get()) == baseline);
        uasset_package_transaction_release(transaction);
    }
    {
        PackageOwner package = open_loaded(input, false);
        if (package == nullptr) {
            return;
        }
        uasset_package_transaction* transaction = nullptr;
        uasset_error error{};
        CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
        if (transaction == nullptr) {
            return;
        }
        std::uint32_t ignored = 0U;
        CHECK(uasset_package_transaction_add_name(transaction, "ConflictName", &ignored, &error) ==
              UASSET_OK);
        CHECK(uasset_package_set_package_flags(package.get(), 0x00010000U, &error) == UASSET_OK);
        const std::vector<std::uint8_t> edited_live = write_memory(package.get());
        std::uint8_t sentinel = 0xBBU;
        std::uint8_t* out_data = &sentinel;
        std::size_t out_size = 654U;
        CHECK(uasset_package_transaction_commit(transaction, nullptr, &out_data, &out_size,
                                                &error) == UASSET_ERROR_PRESERVATION);
        CHECK(out_data == &sentinel && out_size == 654U);
        CHECK(uasset_package_transaction_package(transaction) != nullptr);
        CHECK(write_memory(package.get()) == edited_live);
        uasset_package_transaction_rollback(transaction);
        CHECK(write_memory(package.get()) == edited_live);
        uasset_package_transaction_release(transaction);
    }
}

} // namespace

int main() {
    test_noop_commit_byte_identical(false);
    test_noop_commit_byte_identical(true);
    test_edit_preserves_unaffected_exports(false);
    test_edit_preserves_unaffected_exports(true);
    test_rollback_restores_live_bytes(false);
    test_rollback_restores_live_bytes(true);
    test_failed_commit_and_live_conflict(false);
    test_failed_commit_and_live_conflict(true);
    if (GFailures == 0) {
        std::printf("[PASS] unit.api.package_transaction_preservation\n");
        return 0;
    }
    std::fprintf(stderr, "%d transaction preservation check(s) failed\n", GFailures);
    return 1;
}
