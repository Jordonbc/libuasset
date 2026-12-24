#include <libuasset/libuasset.h>
#include <libuasset/libuasset_metadata.h>
#include <libuasset/libuasset_metadata_sections.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "c_api_internal.h"
#include "support/golden_packages.h"

namespace {

constexpr long kFailureDisabled = -1;
constexpr long kMaximumFailurePoints = 64;
constexpr std::size_t kZeroAllocationSize = 1U;

std::atomic<long> GAllocationAttempts{0};
std::atomic<long> GFailureIndex{kFailureDisabled};
std::atomic<long> GLiveAllocations{0};
int GFailures = 0;

/** Checks one condition and records failures without aborting the test. */
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

/** Tracks an injected C++ allocation failure and live allocation count. */
void* allocate_checked(std::size_t size) {
    const long attempt = GAllocationAttempts.fetch_add(1, std::memory_order_relaxed);
    if (GFailureIndex.load(std::memory_order_relaxed) == attempt) {
        throw std::bad_alloc();
    }
    void* pointer = std::malloc(size == 0U ? kZeroAllocationSize : size);
    if (pointer == nullptr) {
        throw std::bad_alloc();
    }
    GLiveAllocations.fetch_add(1, std::memory_order_relaxed);
    return pointer;
}

/** Releases an allocation tracked by allocate_checked. */
void release_checked(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    GLiveAllocations.fetch_sub(1, std::memory_order_relaxed);
    std::free(pointer);
}

/** Arms failure injection at one allocation attempt. */
void begin_injection(long failure_index) {
    GAllocationAttempts.store(0, std::memory_order_relaxed);
    GFailureIndex.store(failure_index, std::memory_order_relaxed);
}

/** Disables failure injection. */
void end_injection() {
    GFailureIndex.store(kFailureDisabled, std::memory_order_relaxed);
}

/** Returns the number of live checked C++ allocations. */
long live_allocations() {
    return GLiveAllocations.load(std::memory_order_relaxed);
}

/** Verifies make_lu_strings leaves outputs unchanged when validation fails. */
void test_make_lu_strings_validation_atomicity() {
    const std::string first_text = "first";
    const std::string second_text = "second";
    char first_sentinel[] = "first-sentinel";
    char second_sentinel[] = "second-sentinel";
    lu_string first{first_sentinel, sizeof(first_sentinel) - 1U};
    lu_string second{second_sentinel, sizeof(second_sentinel) - 1U};
    const lu_string before_first = first;
    const lu_string before_second = second;
    lu_error error{};
    const lu_status status = libuasset::c_api_detail::make_lu_strings(
        {{&first_text, &first}, {&second_text, &second}, {&first_text, nullptr}}, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);
    CHECK(first.data == before_first.data && first.length == before_first.length);
    CHECK(second.data == before_second.data && second.length == before_second.length);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);
}

/** Verifies make_lu_strings rejects duplicate destinations without allocations. */
void test_make_lu_strings_duplicate_destination_rejected() {
    const std::string first_text = "first";
    const std::string second_text = "second";
    const long baseline = live_allocations();
    char first_sentinel[] = "first-sentinel";
    lu_string first{first_sentinel, sizeof(first_sentinel) - 1U};
    const lu_string before_first = first;
    lu_error error{};
    const lu_status status = libuasset::c_api_detail::make_lu_strings(
        {{&first_text, &first}, {&second_text, &first}}, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);
    CHECK(first.data == before_first.data && first.length == before_first.length);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);
    CHECK(live_allocations() == baseline);
}

/** Verifies make_lu_strings commits all outputs on success. */
void test_make_lu_strings_success_commit() {
    const std::string first_text = "first";
    const std::string second_text = "second";
    lu_string first{};
    lu_string second{};
    lu_error error{};
    const lu_status status = libuasset::c_api_detail::make_lu_strings(
        {{&first_text, &first}, {&second_text, &second}}, &error);
    CHECK(status == LU_OK);
    CHECK(first.data != nullptr && second.data != nullptr);
    if (first.data != nullptr && second.data != nullptr) {
        CHECK(std::string(first.data, first.length) == first_text);
        CHECK(std::string(second.data, second.length) == second_text);
    }
    lu_string_release(&first);
    lu_string_release(&second);
}

/** Verifies allocation failure around make_lu_strings does not modify outputs. */
void test_make_lu_strings_allocation_failure() {
    const std::string first_text = "first";
    const std::string second_text = "second";
    const long baseline = live_allocations();
    char first_sentinel[] = "first-sentinel";
    char second_sentinel[] = "second-sentinel";
    bool saw_success = false;
    bool saw_injected_failure = false;
    for (long failure_index = 0; failure_index <= kMaximumFailurePoints; ++failure_index) {
        lu_string first{first_sentinel, sizeof(first_sentinel) - 1U};
        lu_string second{second_sentinel, sizeof(second_sentinel) - 1U};
        const lu_string before_first = first;
        const lu_string before_second = second;
        lu_error error{};
        bool escaped = false;
        lu_status status = LU_ERROR_INTERNAL;
        begin_injection(failure_index);
        try {
            status = libuasset::c_api_detail::make_lu_strings(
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
        CHECK(status == LU_OK);
        CHECK(first.data != nullptr && second.data != nullptr);
        if (first.data != nullptr) {
            CHECK(std::string(first.data, first.length) == first_text);
        }
        if (second.data != nullptr) {
            CHECK(std::string(second.data, second.length) == second_text);
        }
        lu_string_release(&first);
        lu_string_release(&second);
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
void check_aliased_diagnostic_outputs(lu_package* package, lu_string* category, lu_string* section,
                                      lu_string* message) {
    const long baseline = live_allocations();
    lu_diagnostic_info info;
    std::memset(&info, 0x5A, sizeof(info));
    const lu_diagnostic_info before_info = info;
    const lu_string before_category = *category;
    const lu_string before_section = *section;
    const lu_string before_message = *message;
    lu_error error{};
    const lu_status status = lu_package_get_diagnostic_detail(package, 0U, &info, category, section,
                                                              message, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &before_info, sizeof(info)) == 0);
    CHECK(category->data == before_category.data &&
          category->length == before_category.length);
    CHECK(section->data == before_section.data &&
          section->length == before_section.length);
    CHECK(message->data == before_message.data &&
          message->length == before_message.length);
    CHECK(live_allocations() == baseline);
}

/** Verifies diagnostic detail rejects duplicate output string pointers. */
void test_diagnostic_detail_rejects_aliased_outputs() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    lu_error open_error{};
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    CHECK(lu_package_diagnostic_count(package) > 0U);
    char category_sentinel[] = "category-sentinel";
    char section_sentinel[] = "section-sentinel";
    char message_sentinel[] = "message-sentinel";
    lu_string category{category_sentinel, sizeof(category_sentinel) - 1U};
    lu_string section{section_sentinel, sizeof(section_sentinel) - 1U};
    lu_string message{message_sentinel, sizeof(message_sentinel) - 1U};
    check_aliased_diagnostic_outputs(package, &category, &category, &message);
    check_aliased_diagnostic_outputs(package, &category, &section, &category);
    check_aliased_diagnostic_outputs(package, &category, &section, &section);
    lu_package_release(package);
}

/** Verifies asset registry object outputs reject duplicate string pointers without mutation. */
void test_asset_registry_object_rejects_aliased_outputs() {
    lu_package* package = lu_package_create(nullptr);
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
        lu_package_release(package);
        return;
    }
    entry.object_path = *path;
    entry.object_class_name = *class_name;
    char sentinel[] = "sentinel";
    lu_string aliased{sentinel, sizeof(sentinel) - 1U};
    const lu_string before = aliased;
    uint32_t tag_count = 0x5AU;
    const long baseline = live_allocations();
    lu_error error{};
    const lu_status status = lu_package_get_asset_registry_object(
        package, 0U, &aliased, &aliased, &tag_count, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);
    CHECK(aliased.data == before.data && aliased.length == before.length);
    CHECK(tag_count == 0x5AU);
    CHECK(live_allocations() == baseline);
    lu_package_release(package);
}

/** Sweeps C++ allocation failures through lu_package_get_diagnostic_detail. */
void test_diagnostic_detail_allocation_failures() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    /* Warm process-level lazy allocations before measuring package lifetime. */
    lu_package* warm = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
    CHECK(warm != nullptr);
    if (warm != nullptr) {
        lu_package_release(warm);
    }
    const long before_open = live_allocations();
    lu_error open_error{};
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    CHECK(lu_package_diagnostic_count(package) > 0U);
    const long baseline = live_allocations();
    bool saw_success = false;
    bool saw_injected_failure = false;
    for (long failure_index = 0; failure_index <= kMaximumFailurePoints; ++failure_index) {
        lu_diagnostic_info info;
        std::memset(&info, 0x5A, sizeof(info));
        const lu_diagnostic_info before_info = info;
        char category_sentinel[] = "category-sentinel";
        char section_sentinel[] = "section-sentinel";
        char message_sentinel[] = "message-sentinel";
        lu_string category{category_sentinel, sizeof(category_sentinel) - 1U};
        lu_string section{section_sentinel, sizeof(section_sentinel) - 1U};
        lu_string message{message_sentinel, sizeof(message_sentinel) - 1U};
        const lu_string before_category = category;
        const lu_string before_section = section;
        const lu_string before_message = message;
        lu_error error{};
        bool escaped = false;
        lu_status status = LU_ERROR_INTERNAL;
        begin_injection(failure_index);
        try {
            status = lu_package_get_diagnostic_detail(package, 0U, &info, &category, &section,
                                                      &message, &error);
        } catch (...) {
            escaped = true;
        }
        const long attempts = GAllocationAttempts.load(std::memory_order_relaxed);
        end_injection();
        CHECK(!escaped);
        if (status == LU_OK) {
            CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(lu_diagnostic_info)));
            CHECK(error.code == LU_OK);
            lu_string_release(&category);
            lu_string_release(&section);
            lu_string_release(&message);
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
        CHECK(status == LU_ERROR_INTERNAL);
        CHECK(std::memcmp(&info, &before_info, sizeof(info)) == 0);
        CHECK(category.data == before_category.data && category.length == before_category.length);
        CHECK(section.data == before_section.data && section.length == before_section.length);
        CHECK(message.data == before_message.data && message.length == before_message.length);
        CHECK(error.code == LU_ERROR_INTERNAL);
        CHECK(error.no_output == 1U);
        CHECK(live_allocations() == baseline);
    }
    CHECK(saw_injected_failure);
    CHECK(saw_success);
    lu_package_release(package);
    CHECK(live_allocations() == before_open);
}

} // namespace

void* operator new(std::size_t size) {
    return allocate_checked(size);
}
void* operator new[](std::size_t size) {
    return allocate_checked(size);
}

void operator delete(void* pointer) noexcept {
    release_checked(pointer);
}
void operator delete[](void* pointer) noexcept {
    release_checked(pointer);
}
void operator delete(void* pointer, std::size_t) noexcept {
    release_checked(pointer);
}
void operator delete[](void* pointer, std::size_t) noexcept {
    release_checked(pointer);
}

int main() {
    test_make_lu_strings_validation_atomicity();
    test_make_lu_strings_duplicate_destination_rejected();
    test_make_lu_strings_success_commit();
    test_make_lu_strings_allocation_failure();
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
