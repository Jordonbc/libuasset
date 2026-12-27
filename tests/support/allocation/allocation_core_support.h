// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_ALLOCATION_CORE_SUPPORT_H
#define LIBUASSET_TESTS_SUPPORT_ALLOCATION_CORE_SUPPORT_H

/**
 * Shared helpers and compact synthetic fixtures for core-family allocation sweeps.
 *
 * Test sources include allocation_failure_support.h before this header; the
 * single libuasset-tests executable provides the centralized replacement
 * operators in allocation_failure_runtime.cpp. Helpers verify that
 * allocation-free exports issue no tracked C++ allocation attempt and sweep
 * allocation-bearing exports while checking structured error containment and
 * output restoration.
 */

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "allocation_failure_support.h"
#include "allocation_sweep_case.h"
#include "api/common/c_api_internal.h"

namespace allocation_test {

using CoreBytes = std::vector<std::uint8_t>;
using CorePackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

/** Verifies one operation succeeds without issuing any tracked allocation attempt. */
template <typename Operation> void check_zero_allocations(const char* label, Operation operation) {
    const long baseline = live_allocations();
    SweepResult result = injected_call(0, operation);
    if (result.escaped_exception) {
        std::fprintf(stderr, "allocation-free export %s leaked an exception\n", label);
    }
    check(!result.escaped_exception, "!result.escaped_exception", __LINE__);
    if (result.status != UASSET_OK) {
        std::fprintf(stderr, "allocation-free export %s failed with status %d\n", label,
                     static_cast<int>(result.status));
    }
    check(result.status == UASSET_OK, "result.status == UASSET_OK", __LINE__);
    if (result.allocation_attempts != 0) {
        std::fprintf(stderr, "allocation-free export %s issued %ld allocation attempt(s)\n", label,
                     result.allocation_attempts);
    }
    check(result.allocation_attempts == 0, "result.allocation_attempts == 0", __LINE__);
    check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
}

/**
 * Sweeps one operation with caller-owned output storage across injected failures.
 *
 * Each iteration starts from the supplied initial output state. Failures must
 * leave outputs byte-identical to that initial state and report a structured
 * internal error; success is cleaned up through the supplied callback.
 */
template <typename Outputs, typename Operation, typename Cleanup>
void sweep_core_operation(const char* label, const Outputs& initial, Operation operation,
                          Cleanup cleanup) {
    const long baseline = live_allocations();
    sweep_allocation_failures(label, [&](long failure_index) {
        Outputs outputs = initial;
        const std::array<unsigned char, sizeof(Outputs)> before = snapshot_object_bytes(outputs);
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(
            failure_index, [&]() -> uasset_status { return operation(outputs, &error); });
        if (result.status == UASSET_OK) {
            check(error.code == UASSET_OK, "error.code == UASSET_OK", __LINE__);
        } else if (!result.escaped_exception) {
            check(object_bytes_equal(outputs, before), "outputs unchanged on failure", __LINE__);
            check_structured_internal(error);
        }
        cleanup(outputs);
        if (live_allocations() != baseline) {
            std::fprintf(stderr, "allocation imbalance for %s at failure index %ld: %ld vs %ld\n",
                         label, failure_index, live_allocations(), baseline);
        }
        check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
        return result;
    });
}

/** Sweeps one status-only operation whose side effects are checked by the caller. */
template <typename Operation> void sweep_core_status(const char* label, Operation operation) {
    const long baseline = live_allocations();
    sweep_allocation_failures(label, [&](long failure_index) {
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result =
            injected_call(failure_index, [&]() -> uasset_status { return operation(&error); });
        if (result.status == UASSET_OK) {
            check(error.code == UASSET_OK, "error.code == UASSET_OK", __LINE__);
        } else if (!result.escaped_exception) {
            check_structured_internal(error);
        }
        check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
        return result;
    });
}

/** Verifies one allocation-free destructive operation may release existing storage. */
template <typename Operation>
void check_zero_allocations_releasing(const char* label, Operation operation) {
    const long baseline = live_allocations();
    SweepResult result = injected_call(0, operation);
    if (result.escaped_exception) {
        std::fprintf(stderr, "allocation-free export %s leaked an exception\n", label);
    }
    check(!result.escaped_exception, "!result.escaped_exception", __LINE__);
    if (result.status != UASSET_OK) {
        std::fprintf(stderr, "allocation-free export %s failed with status %d\n", label,
                     static_cast<int>(result.status));
    }
    check(result.status == UASSET_OK, "result.status == UASSET_OK", __LINE__);
    if (result.allocation_attempts != 0) {
        std::fprintf(stderr, "allocation-free export %s issued %ld allocation attempt(s)\n", label,
                     result.allocation_attempts);
    }
    check(result.allocation_attempts == 0, "result.allocation_attempts == 0", __LINE__);
    check(live_allocations() <= baseline, "live_allocations() <= baseline", __LINE__);
}

/**
 * Sweeps one status-only state-retaining operation against fresh resources.
 *
 * Each iteration creates a new resource outside injection and releases it
 * before checking that the tracked allocation count returned to baseline.
 */
template <typename Resource, typename Create, typename Release, typename Operation>
void sweep_core_resource_status(const char* label, Create create, Release release,
                                Operation operation) {
    const long baseline = live_allocations();
    sweep_allocation_failures(label, [&](long failure_index) {
        Resource resource = create();
        check(resource != nullptr, "resource != nullptr", __LINE__);
        if (resource == nullptr) {
            SweepResult failed{};
            return failed;
        }
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(
            failure_index, [&]() -> uasset_status { return operation(resource, &error); });
        if (result.status == UASSET_OK) {
            check(error.code == UASSET_OK, "error.code == UASSET_OK", __LINE__);
        } else if (!result.escaped_exception) {
            check_structured_internal(error);
        }
        release(resource);
        check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
        return result;
    });
}

/**
 * Sweeps one status-only operation whose successful call retains process state.
 *
 * Failures must leave the live allocation count unchanged from that iteration.
 * A successful call may retain owned state because the API exposes no release.
 */
template <typename Operation>
void sweep_core_status_retaining(const char* label, Operation operation) {
    sweep_allocation_failures(label, [&](long failure_index) {
        const long baseline = live_allocations();
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result =
            injected_call(failure_index, [&]() -> uasset_status { return operation(&error); });
        if (result.status == UASSET_OK) {
            check(error.code == UASSET_OK, "error.code == UASSET_OK", __LINE__);
            check(live_allocations() >= baseline, "live_allocations() >= baseline", __LINE__);
        } else if (!result.escaped_exception) {
            check_structured_internal(error);
            check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
        }
        return result;
    });
}

/** Verifies one allocation-free operation with cleanup executed after the probe. */
template <typename Operation, typename Cleanup>
void check_zero_allocations_with_cleanup(const char* label, Operation operation, Cleanup cleanup) {
    const long baseline = live_allocations();
    SweepResult result = injected_call(0, operation);
    check(!result.escaped_exception, "!result.escaped_exception", __LINE__);
    if (result.status != UASSET_OK) {
        std::fprintf(stderr, "allocation-free export %s failed with status %d\n", label,
                     static_cast<int>(result.status));
    }
    check(result.status == UASSET_OK, "result.status == UASSET_OK", __LINE__);
    check(result.allocation_attempts == 0, "result.allocation_attempts == 0", __LINE__);
    cleanup();
    check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
}

/** Sweeps one pointer-returning create export with caller-supplied release. */
template <typename Operation, typename Release>
void sweep_core_pointer(const char* label, Operation operation, Release release) {
    using Pointer = std::invoke_result_t<Operation, uasset_error*>;
    const long baseline = live_allocations();
    sweep_allocation_failures(label, [&](long failure_index) {
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        Pointer pointer = nullptr;
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            pointer = operation(&error);
            return pointer != nullptr ? UASSET_OK : error.code;
        });
        if (result.status == UASSET_OK) {
            check(pointer != nullptr, "pointer != nullptr", __LINE__);
            check(error.code == UASSET_OK, "error.code == UASSET_OK", __LINE__);
            release(pointer);
        } else if (!result.escaped_exception) {
            check(pointer == nullptr, "pointer == nullptr", __LINE__);
            check_structured_internal(error);
        }
        check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
        return result;
    });
}

/** Appends one little-endian 32-bit word. */
inline void core_put_u32(CoreBytes& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

/** Appends one little-endian 32-bit signed word. */
inline void core_put_i32(CoreBytes& out, std::int32_t value) {
    core_put_u32(out, static_cast<std::uint32_t>(value));
}

/** Appends one serialized FName reference. */
inline void core_put_name(CoreBytes& out, std::uint32_t index) {
    core_put_u32(out, index);
    core_put_u32(out, 0U);
}

/** Appends one NUL-terminated ANSI FString. */
inline void core_put_fstring(CoreBytes& out, const char* text) {
    const std::size_t length = std::strlen(text);
    core_put_u32(out, static_cast<std::uint32_t>(length + 1U));
    for (std::size_t index = 0U; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
    out.push_back(0U);
}

/** Builds a synthetic UEnum/UserDefinedEnum object package fixture. */
inline CorePackageOwner make_core_enum_package() {
    const char* const names[] = {
        "None",           "/Script/CoreUObject", "Package",         "Class",
        "Object",         "/Script/Engine",      "UserDefinedEnum", "Asset",
        "DisplayNameMap", "MapProperty",         "ExtraProp",       "IntProperty",
        "NameProperty",   "StrProperty",         "KeyOne",          "Enum",
    };
    constexpr std::size_t kNameCount = sizeof(names) / sizeof(names[0]);
    CorePackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = 1018;
    for (std::size_t index = 0U; index < kNameCount; ++index) {
        std::uint32_t added = 0U;
        if (uasset_package_add_name(package.get(), names[index], &added, nullptr) != UASSET_OK ||
            added != index) {
            return CorePackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 5;
    std::uint32_t added = 0U;
    if (uasset_package_add_import(package.get(), &import, &added, nullptr) != UASSET_OK ||
        added != 0U) {
        return CorePackageOwner(nullptr, uasset_package_release);
    }
    import.class_name.index = 3;
    import.object_name.index = 6;
    import.outer_index = -1;
    if (uasset_package_add_import(package.get(), &import, &added, nullptr) != UASSET_OK ||
        added != 1U) {
        return CorePackageOwner(nullptr, uasset_package_release);
    }
    CoreBytes stream;
    stream.push_back(0U);
    core_put_name(stream, 8U);
    core_put_name(stream, 9U);
    core_put_u32(stream, 2U);
    core_put_name(stream, 12U);
    core_put_u32(stream, 0U);
    core_put_name(stream, 13U);
    core_put_u32(stream, 0U);
    core_put_u32(stream, 25U);
    stream.push_back(0U);
    core_put_u32(stream, 0U);
    core_put_u32(stream, 1U);
    core_put_name(stream, 14U);
    core_put_fstring(stream, "Disp");
    core_put_name(stream, 10U);
    core_put_name(stream, 11U);
    core_put_u32(stream, 0U);
    core_put_u32(stream, 4U);
    stream.push_back(0U);
    core_put_u32(stream, 3U);
    core_put_name(stream, 0U);
    const std::int64_t script_end = static_cast<std::int64_t>(stream.size());
    core_put_u32(stream, 0U);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 7;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    if (uasset_package_add_export(package.get(), &entry, stream.data(), stream.size(), &added,
                                  nullptr) != UASSET_OK ||
        added != 0U) {
        return CorePackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

} // namespace allocation_test

#endif // LIBUASSET_TESTS_SUPPORT_ALLOCATION_CORE_SUPPORT_H
