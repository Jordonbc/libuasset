// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/allocation/allocation_failure_support.h"
#include "support/package/golden_packages.h"

using namespace allocation_test;

namespace {

constexpr long kDiagnosticMaximumFailurePoints = 64;

/** Verifies make_uasset_strings leaves outputs unchanged when validation fails. */
void test_make_uasset_strings_validation_atomicity() {
    const std::string first_text = "first";
    const std::string second_text = "second";
    char first_sentinel[] = "first-sentinel";
    char second_sentinel[] = "second-sentinel";
    uasset_string first{first_sentinel, sizeof(first_sentinel) - 1U};
    uasset_string second{second_sentinel, sizeof(second_sentinel) - 1U};
    const uasset_string before_first = first;
    const uasset_string before_second = second;
    uasset_error error{};
    const uasset_status status = libuasset::c_api_detail::make_uasset_strings(
        {{&first_text, &first}, {&second_text, &second}, {&first_text, nullptr}}, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(first.data == before_first.data && first.length == before_first.length);
    CHECK(second.data == before_second.data && second.length == before_second.length);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
}

/** Verifies make_uasset_strings rejects duplicate destinations without allocations. */
void test_make_uasset_strings_duplicate_destination_rejected() {
    const std::string first_text = "first";
    const std::string second_text = "second";
    const long baseline = live_allocations();
    char first_sentinel[] = "first-sentinel";
    uasset_string first{first_sentinel, sizeof(first_sentinel) - 1U};
    const uasset_string before_first = first;
    uasset_error error{};
    const uasset_status status = libuasset::c_api_detail::make_uasset_strings(
        {{&first_text, &first}, {&second_text, &first}}, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(first.data == before_first.data && first.length == before_first.length);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(live_allocations() == baseline);
}

/** Verifies make_uasset_strings commits all outputs on success. */
void test_make_uasset_strings_success_commit() {
    const std::string first_text = "first";
    const std::string second_text = "second";
    uasset_string first{};
    uasset_string second{};
    uasset_error error{};
    const uasset_status status = libuasset::c_api_detail::make_uasset_strings(
        {{&first_text, &first}, {&second_text, &second}}, &error);
    CHECK(status == UASSET_OK);
    CHECK(first.data != nullptr && second.data != nullptr);
    if (first.data != nullptr && second.data != nullptr) {
        CHECK(std::string(first.data, first.length) == first_text);
        CHECK(std::string(second.data, second.length) == second_text);
    }
    uasset_string_release(&first);
    uasset_string_release(&second);
}

/** Verifies allocation failure around make_uasset_strings does not modify outputs. */
void test_make_uasset_strings_allocation_failure() {
    const std::string first_text = "first";
    const std::string second_text = "second";
    const long baseline = live_allocations();
    char first_sentinel[] = "first-sentinel";
    char second_sentinel[] = "second-sentinel";
    bool saw_success = false;
    bool saw_injected_failure = false;
    for (long failure_index = 0; failure_index <= kDiagnosticMaximumFailurePoints;
         ++failure_index) {
        uasset_string first{first_sentinel, sizeof(first_sentinel) - 1U};
        uasset_string second{second_sentinel, sizeof(second_sentinel) - 1U};
        const uasset_string before_first = first;
        const uasset_string before_second = second;
        uasset_error error{};
        bool escaped = false;
        uasset_status status = UASSET_ERROR_INTERNAL;
        begin_injection(failure_index);
        try {
            status = libuasset::c_api_detail::make_uasset_strings(
                {{&first_text, &first}, {&second_text, &second}}, &error);
        } catch (const std::bad_alloc&) {
            escaped = true;
        }
        const long attempts = GAllocationAttempts.load(std::memory_order_relaxed);
        end_injection();
        if (escaped) {
            saw_injected_failure = true;
            CHECK(first.data == before_first.data && first.length == before_first.length);
            CHECK(second.data == before_second.data && second.length == before_second.length);
            CHECK(live_allocations() == baseline);
            continue;
        }
        CHECK(status == UASSET_OK);
        CHECK(first.data != nullptr && second.data != nullptr);
        if (first.data != nullptr) {
            CHECK(std::string(first.data, first.length) == first_text);
        }
        if (second.data != nullptr) {
            CHECK(std::string(second.data, second.length) == second_text);
        }
        uasset_string_release(&first);
        uasset_string_release(&second);
        CHECK(live_allocations() == baseline);
        saw_success = true;
        if (attempts <= static_cast<long>(failure_index)) {
            break;
        }
    }
    CHECK(saw_injected_failure);
    CHECK(saw_success);
}

/** Verifies aliased diagnostic detail output strings are rejected without mutation. */
void check_aliased_diagnostic_outputs(uasset_package* package, uasset_string* category,
                                      uasset_string* section, uasset_string* message) {
    const long baseline = live_allocations();
    uasset_diagnostic_info info;
    std::memset(&info, 0x5A, sizeof(info));
    const uasset_diagnostic_info before_info = info;
    const uasset_string before_category = *category;
    const uasset_string before_section = *section;
    const uasset_string before_message = *message;
    uasset_error error{};
    const uasset_status status = uasset_package_get_diagnostic_detail(package, 0U, &info, category,
                                                                      section, message, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &before_info, sizeof(info)) == 0);
    CHECK(category->data == before_category.data && category->length == before_category.length);
    CHECK(section->data == before_section.data && section->length == before_section.length);
    CHECK(message->data == before_message.data && message->length == before_message.length);
    CHECK(live_allocations() == baseline);
}

/** Verifies diagnostic detail rejects duplicate output string pointers. */
void test_diagnostic_detail_rejects_aliased_outputs() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    uasset_error open_error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    CHECK(uasset_package_diagnostic_count(package) > 0U);
    char category_sentinel[] = "category-sentinel";
    char section_sentinel[] = "section-sentinel";
    char message_sentinel[] = "message-sentinel";
    uasset_string category{category_sentinel, sizeof(category_sentinel) - 1U};
    uasset_string section{section_sentinel, sizeof(section_sentinel) - 1U};
    uasset_string message{message_sentinel, sizeof(message_sentinel) - 1U};
    check_aliased_diagnostic_outputs(package, &category, &category, &message);
    check_aliased_diagnostic_outputs(package, &category, &section, &category);
    check_aliased_diagnostic_outputs(package, &category, &section, &section);
    uasset_package_release(package);
}

/** Verifies asset registry object outputs reject duplicate string pointers without mutation. */
void test_asset_registry_object_rejects_aliased_outputs() {
    uasset_package* package = uasset_package_create(nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.asset_registry.objects.resize(1U);
    libuasset::RegistryObjectEntry& entry = package->package.asset_registry.objects[0];
    const libuasset::ValueResult<libuasset::FString> path =
        libuasset::FString::from_ascii("/Game/Asset");
    const libuasset::ValueResult<libuasset::FString> class_name =
        libuasset::FString::from_ascii("Class");
    CHECK(path && class_name);
    if (!path || !class_name) {
        uasset_package_release(package);
        return;
    }
    entry.object_path = *path;
    entry.object_class_name = *class_name;
    char sentinel[] = "sentinel";
    uasset_string aliased{sentinel, sizeof(sentinel) - 1U};
    const uasset_string before = aliased;
    uint32_t tag_count = 0x5AU;
    const long baseline = live_allocations();
    uasset_error error{};
    const uasset_status status = uasset_package_get_asset_registry_object(
        package, 0U, &aliased, &aliased, &tag_count, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(aliased.data == before.data && aliased.length == before.length);
    CHECK(tag_count == 0x5AU);
    CHECK(live_allocations() == baseline);
    uasset_package_release(package);
}

/** Sweeps C++ allocation failures through uasset_package_get_diagnostic_detail. */
void test_diagnostic_detail_allocation_failures() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    /* Warm process-level lazy allocations before measuring package lifetime. */
    uasset_package* warm = uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
    CHECK(warm != nullptr);
    if (warm != nullptr) {
        uasset_package_release(warm);
    }
    const long before_open = live_allocations();
    uasset_error open_error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    CHECK(uasset_package_diagnostic_count(package) > 0U);
    const long baseline = live_allocations();
    bool saw_success = false;
    bool saw_injected_failure = false;
    for (long failure_index = 0; failure_index <= kDiagnosticMaximumFailurePoints;
         ++failure_index) {
        uasset_diagnostic_info info;
        std::memset(&info, 0x5A, sizeof(info));
        const uasset_diagnostic_info before_info = info;
        char category_sentinel[] = "category-sentinel";
        char section_sentinel[] = "section-sentinel";
        char message_sentinel[] = "message-sentinel";
        uasset_string category{category_sentinel, sizeof(category_sentinel) - 1U};
        uasset_string section{section_sentinel, sizeof(section_sentinel) - 1U};
        uasset_string message{message_sentinel, sizeof(message_sentinel) - 1U};
        const uasset_string before_category = category;
        const uasset_string before_section = section;
        const uasset_string before_message = message;
        uasset_error error{};
        bool escaped = false;
        uasset_status status = UASSET_ERROR_INTERNAL;
        begin_injection(failure_index);
        try {
            status = uasset_package_get_diagnostic_detail(package, 0U, &info, &category, &section,
                                                          &message, &error);
        } catch (...) {
            escaped = true;
        }
        const long attempts = GAllocationAttempts.load(std::memory_order_relaxed);
        end_injection();
        CHECK(!escaped);
        if (status == UASSET_OK) {
            CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(uasset_diagnostic_info)));
            CHECK(error.code == UASSET_OK);
            uasset_string_release(&category);
            uasset_string_release(&section);
            uasset_string_release(&message);
            CHECK(live_allocations() == baseline);
            saw_success = true;
            if (attempts <= static_cast<long>(failure_index)) {
                break;
            }
            continue;
        }
        if (attempts > static_cast<long>(failure_index)) {
            saw_injected_failure = true;
        }
        CHECK(status == UASSET_ERROR_INTERNAL);
        CHECK(std::memcmp(&info, &before_info, sizeof(info)) == 0);
        CHECK(category.data == before_category.data && category.length == before_category.length);
        CHECK(section.data == before_section.data && section.length == before_section.length);
        CHECK(message.data == before_message.data && message.length == before_message.length);
        CHECK(error.code == UASSET_ERROR_INTERNAL);
        CHECK(error.no_output == 1U);
        CHECK(live_allocations() == baseline);
    }
    CHECK(saw_injected_failure);
    CHECK(saw_success);
    uasset_package_release(package);
    CHECK(live_allocations() == before_open);
}

} // namespace

int main() {
    test_make_uasset_strings_validation_atomicity();
    test_make_uasset_strings_duplicate_destination_rejected();
    test_make_uasset_strings_success_commit();
    test_make_uasset_strings_allocation_failure();
    test_diagnostic_detail_rejects_aliased_outputs();
    test_asset_registry_object_rejects_aliased_outputs();
    test_diagnostic_detail_allocation_failures();
    if (GFailures == 0) {
        std::printf("[PASS] unit.diagnostic_detail_allocation\n");
        return 0;
    }
    std::fprintf(stderr, "%d diagnostic detail allocation check(s) failed\n", GFailures);
    return 1;
}
