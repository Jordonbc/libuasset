#ifndef LIBUASSET_TESTS_SUPPORT_ALLOCATION_SWEEP_CASE_H
#define LIBUASSET_TESTS_SUPPORT_ALLOCATION_SWEEP_CASE_H

/**
 * Shared output fixtures and case driver for C API allocation sweeps.
 *
 * Test sources include allocation_failure_support.h before this header; the
 * single libuasset-tests executable provides the centralized replacement
 * operators in allocation_failure_runtime.cpp. This header provides common
 * multi-string output layouts and a generic driver that checks structured
 * errors, output cleanup, and live allocation restoration for one
 * injected-failure operation.
 */

#include <libuasset/libuasset.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "allocation_failure_support.h"

namespace allocation_test {

/** Destination for one owned lu_string output. */
struct OneString {
    lu_string value{};
};

/** Destinations for two owned lu_string outputs. */
struct TwoStrings {
    lu_string first{};
    lu_string second{};
};

/** Destinations for three owned lu_string outputs. */
struct ThreeStrings {
    lu_string first{};
    lu_string second{};
    lu_string third{};
};

/** Destinations for four owned lu_string outputs. */
struct FourStrings {
    lu_string first{};
    lu_string second{};
    lu_string third{};
    lu_string fourth{};
};

/** Verifies owned string output state after a sweep iteration. */
inline void verify_string(const lu_string& value, const SweepResult& result) {
    if (result.status == LU_OK) {
        check(value.data != nullptr, "value.data != nullptr", __LINE__);
    } else if (!result.escaped_exception) {
        check(value.data == nullptr, "value.data == nullptr", __LINE__);
    }
}

/** Releases one string output. */
inline void cleanup_one(OneString& outputs) {
    lu_string_release(&outputs.value);
}

/** Releases two string outputs. */
inline void cleanup_two(TwoStrings& outputs) {
    lu_string_release(&outputs.first);
    lu_string_release(&outputs.second);
}

/** Releases three string outputs. */
inline void cleanup_three(ThreeStrings& outputs) {
    lu_string_release(&outputs.first);
    lu_string_release(&outputs.second);
    lu_string_release(&outputs.third);
}

/** Releases four string outputs. */
inline void cleanup_four(FourStrings& outputs) {
    lu_string_release(&outputs.first);
    lu_string_release(&outputs.second);
    lu_string_release(&outputs.third);
    lu_string_release(&outputs.fourth);
}

/**
 * Sweeps one package-context operation across injected allocation failures.
 *
 * The operation lambda receives the context, the output aggregate, and the
 * error pointer. Successful outputs are verified and then released through the
 * cleanup callback; every iteration must preserve the live allocation baseline.
 */
template <typename Outputs, typename Context, typename Operation, typename Verify, typename Cleanup>
void sweep_package_case(const char* label, Context context, Operation operation, Verify verify,
                        Cleanup cleanup) {
    const long baseline = live_allocations();
    sweep_allocation_failures(label, [&](long failure_index) {
        Outputs outputs{};
        const std::array<unsigned char, sizeof(Outputs)> before = snapshot_object_bytes(outputs);
        lu_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(
            failure_index, [&]() -> lu_status { return operation(context, outputs, &error); });
        if (result.status == LU_OK) {
            check(error.code == LU_OK, "error.code == LU_OK", __LINE__);
        } else if (!result.escaped_exception) {
            check(object_bytes_equal(outputs, before), "outputs unchanged on failure", __LINE__);
            if (error.section[0] == '\0') {
                std::fprintf(stderr, "empty error section for %s at failure index %ld: '%s'\n",
                             label, failure_index, error.message);
            }
            check_structured_internal(error);
        }
        verify(outputs, result);
        cleanup(outputs);
        if (live_allocations() != baseline) {
            std::fprintf(stderr, "allocation imbalance for %s at failure index %ld: %ld vs %ld\n",
                         label, failure_index, live_allocations(), baseline);
        }
        check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
        return result;
    });
}

} // namespace allocation_test

#endif // LIBUASSET_TESTS_SUPPORT_ALLOCATION_SWEEP_CASE_H
