#ifndef LIBUASSET_TESTS_SUPPORT_ALLOCATION_FAILURE_SUPPORT_H
#define LIBUASSET_TESTS_SUPPORT_ALLOCATION_FAILURE_SUPPORT_H

/**
 * Shared C++ allocation-failure injection harness for tests.
 *
 * A test executable includes this header exactly once because it provides
 * process-wide replacement `operator new`/`operator delete` definitions. The
 * header tracks live allocations, injects `std::bad_alloc` at a selected
 * allocation attempt, and offers sweep helpers that verify exception
 * containment and output ownership restoration.
 */

#include <libuasset/libuasset.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#if defined(_WIN32)
#include <malloc.h>
#endif

namespace allocation_test {

constexpr long kFailureDisabled = -1;
constexpr long kMaximumFailurePoints = 100000;
constexpr std::size_t kZeroAllocationSize = 1U;

inline std::atomic<long> GAllocationAttempts{0};
inline std::atomic<long> GFailureIndex{kFailureDisabled};
inline std::atomic<long> GLiveAllocations{0};
inline int GFailures = 0;

/** Checks one condition and records failures without aborting the test. */
inline void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

/**
 * Captures the full object representation of one output aggregate.
 *
 * Every byte is read through a volatile unsigned char pointer so padding bytes
 * are materialized deterministically even when optimizers would otherwise drop
 * padding from ordinary copies.
 */
template <typename Outputs>
std::array<unsigned char, sizeof(Outputs)> snapshot_object_bytes(const Outputs& object) {
    std::array<unsigned char, sizeof(Outputs)> snapshot{};
    const volatile unsigned char* const source =
        reinterpret_cast<const volatile unsigned char*>(&object);
    for (std::size_t index = 0U; index < sizeof(Outputs); ++index) {
        snapshot[index] = source[index];
    }
    return snapshot;
}

/** Compares every object-representation byte against a captured snapshot. */
template <typename Outputs>
bool object_bytes_equal(const Outputs& object,
                        const std::array<unsigned char, sizeof(Outputs)>& snapshot) {
    const volatile unsigned char* const source =
        reinterpret_cast<const volatile unsigned char*>(&object);
    for (std::size_t index = 0U; index < sizeof(Outputs); ++index) {
        if (source[index] != snapshot[index]) {
            return false;
        }
    }
    return true;
}

/** Allocates aligned memory through the platform allocator. */
inline void* allocate_aligned(std::size_t size, std::size_t alignment) {
    const std::size_t requested = size == 0U ? kZeroAllocationSize : size;
#if defined(_WIN32)
    return _aligned_malloc(requested, alignment);
#else
    const std::size_t adjusted = ((requested + alignment - 1U) / alignment) * alignment;
    void* pointer = nullptr;
    if (posix_memalign(&pointer, alignment, adjusted) != 0) {
        return nullptr;
    }
    return pointer;
#endif
}

/** Releases aligned memory allocated through allocate_aligned. */
inline void release_aligned(void* pointer) {
#if defined(_WIN32)
    _aligned_free(pointer);
#else
    std::free(pointer);
#endif
}

/** Allocates and tracks one C++ allocation, injecting failure when armed. */
inline void* allocate_checked(std::size_t size) {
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

/** Releases and untracks one C++ allocation. */
inline void release_checked(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    GLiveAllocations.fetch_sub(1, std::memory_order_relaxed);
    std::free(pointer);
}

/** Allocates and tracks one aligned C++ allocation, injecting failure when armed. */
inline void* allocate_aligned_checked(std::size_t size, std::size_t alignment) {
    const long attempt = GAllocationAttempts.fetch_add(1, std::memory_order_relaxed);
    if (GFailureIndex.load(std::memory_order_relaxed) == attempt) {
        throw std::bad_alloc();
    }
    void* pointer = allocate_aligned(size, alignment);
    if (pointer == nullptr) {
        throw std::bad_alloc();
    }
    GLiveAllocations.fetch_add(1, std::memory_order_relaxed);
    return pointer;
}

/** Releases and untracks one aligned C++ allocation. */
inline void release_aligned_checked(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    GLiveAllocations.fetch_sub(1, std::memory_order_relaxed);
    release_aligned(pointer);
}

/** Arms failure injection at one allocation attempt and resets the attempt counter. */
inline void begin_injection(long failure_index) {
    GAllocationAttempts.store(0, std::memory_order_relaxed);
    GFailureIndex.store(failure_index, std::memory_order_relaxed);
}

/** Disables failure injection. */
inline void end_injection() {
    GFailureIndex.store(kFailureDisabled, std::memory_order_relaxed);
}

/** Returns the current live tracked allocation count. */
inline long live_allocations() {
    return GLiveAllocations.load(std::memory_order_relaxed);
}

/** Verifies an exported operation reported a structured internal failure. */
inline void check_structured_internal(const lu_error& error) {
    if (error.code != LU_ERROR_INTERNAL) {
        std::fprintf(stderr, "unexpected error code %d category '%s' message '%s'\n",
                     static_cast<int>(error.code), error.category, error.message);
    }
    check(error.code == LU_ERROR_INTERNAL, "error.code == LU_ERROR_INTERNAL", __LINE__);
    check(error.severity == LU_SEVERITY_ERROR, "error.severity == LU_SEVERITY_ERROR", __LINE__);
    check(error.category[0] != '\0', "error.category[0] != '\\0'", __LINE__);
    check(error.message[0] != '\0', "error.message[0] != '\\0'", __LINE__);
    check(error.section[0] != '\0', "error.section[0] != '\\0'", __LINE__);
    check(error.no_output == 1U, "error.no_output == 1U", __LINE__);
}

/** Result of one guarded operation invocation under armed failure injection. */
struct SweepResult {
    lu_status status = LU_ERROR_INTERNAL;
    bool escaped_exception = false;
    long allocation_attempts = 0;
};

/** Calls one operation with injection armed and captures attempts and exception escape. */
template <typename Operation> SweepResult injected_call(long failure_index, Operation operation) {
    SweepResult result{};
    begin_injection(failure_index);
    try {
        result.status = operation();
    } catch (...) {
        result.escaped_exception = true;
    }
    result.allocation_attempts = GAllocationAttempts.load(std::memory_order_relaxed);
    end_injection();
    return result;
}

/**
 * Sweeps injected allocation failures across every allocation point of one operation.
 *
 * The operation must invoke `injected_call(failure_index, ...)` and return its
 * result after releasing any successful outputs. Every injected failure must be
 * contained; success is required once no failure is injected.
 */
template <typename Operation>
void sweep_allocation_failures(const char* label, Operation operation,
                               long maximum_failure_points = kMaximumFailurePoints) {
    bool saw_success = false;
    long failure_points = 0;
    for (long failure_index = 0; failure_index <= maximum_failure_points; ++failure_index) {
        SweepResult result{};
        try {
            result = operation(failure_index);
        } catch (...) {
            end_injection();
            result.escaped_exception = true;
        }
        end_injection();
        check(!result.escaped_exception, "!result.escaped_exception", __LINE__);
        if (result.escaped_exception) {
            break;
        }
        const bool failure_injected = result.allocation_attempts > failure_index;
        if (!failure_injected) {
            saw_success = result.status == LU_OK;
            break;
        }
        if (result.status == LU_OK) {
            saw_success = true;
            continue;
        }
        ++failure_points;
    }
    check(saw_success, "saw_success", __LINE__);
    std::printf("[INFO] allocation sweep %s: %ld failure point(s)\n", label, failure_points);
}

/** Sweeps one package-returning export whose result is released on success. */
template <typename Operation>
void sweep_package_pointer(const char* label, long baseline, Operation operation) {
    sweep_allocation_failures(label, [&](long failure_index) {
        lu_package* package = nullptr;
        lu_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> lu_status {
            package = operation(&error);
            return package != nullptr ? LU_OK : error.code;
        });
        if (result.status == LU_OK) {
            check(package != nullptr, "package != nullptr", __LINE__);
            lu_package_release(package);
        } else if (!result.escaped_exception) {
            check(package == nullptr, "package == nullptr", __LINE__);
            if (error.section[0] == '\0') {
                std::fprintf(stderr, "empty error section for %s at failure index %ld: '%s'\n",
                             label, failure_index, error.message);
            }
            check_structured_internal(error);
        }
        check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
        return result;
    });
}

/** Sweeps one string-producing export and verifies output ownership restoration. */
template <typename Operation>
void sweep_string_getter(const char* label, lu_package* package, Operation operation) {
    const long baseline = live_allocations();
    char sentinel_char = 0;
    sweep_allocation_failures(label, [&](long failure_index) {
        lu_string output{&sentinel_char, 77U};
        lu_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(
            failure_index, [&]() -> lu_status { return operation(package, &output, &error); });
        if (result.status == LU_OK) {
            check(output.data != &sentinel_char, "output.data != &sentinel_char", __LINE__);
            check(error.code == LU_OK, "error.code == LU_OK", __LINE__);
            lu_string_release(&output);
        } else if (!result.escaped_exception) {
            check(output.data == &sentinel_char && output.length == 77U,
                  "output unchanged on failure", __LINE__);
            check_structured_internal(error);
        }
        check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
        return result;
    });
}

} // namespace allocation_test

#define CHECK(expression) ::allocation_test::check((expression), #expression, __LINE__)

void* operator new(std::size_t size) {
    return allocation_test::allocate_checked(size);
}

void* operator new[](std::size_t size) {
    return allocation_test::allocate_checked(size);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return allocation_test::allocate_checked(size);
    } catch (...) {
        return nullptr;
    }
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return allocation_test::allocate_checked(size);
    } catch (...) {
        return nullptr;
    }
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    return allocation_test::allocate_aligned_checked(size, static_cast<std::size_t>(alignment));
}

void* operator new[](std::size_t size, std::align_val_t alignment) {
    return allocation_test::allocate_aligned_checked(size, static_cast<std::size_t>(alignment));
}

void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    try {
        return allocation_test::allocate_aligned_checked(size, static_cast<std::size_t>(alignment));
    } catch (...) {
        return nullptr;
    }
}

void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    try {
        return allocation_test::allocate_aligned_checked(size, static_cast<std::size_t>(alignment));
    } catch (...) {
        return nullptr;
    }
}

void operator delete(void* pointer) noexcept {
    allocation_test::release_checked(pointer);
}

void operator delete[](void* pointer) noexcept {
    allocation_test::release_checked(pointer);
}

void operator delete(void* pointer, std::size_t) noexcept {
    allocation_test::release_checked(pointer);
}

void operator delete[](void* pointer, std::size_t) noexcept {
    allocation_test::release_checked(pointer);
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    allocation_test::release_aligned_checked(pointer);
}

void operator delete[](void* pointer, std::align_val_t) noexcept {
    allocation_test::release_aligned_checked(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    allocation_test::release_aligned_checked(pointer);
}

void operator delete[](void* pointer, std::size_t, std::align_val_t) noexcept {
    allocation_test::release_aligned_checked(pointer);
}

#endif // LIBUASSET_TESTS_SUPPORT_ALLOCATION_FAILURE_SUPPORT_H
