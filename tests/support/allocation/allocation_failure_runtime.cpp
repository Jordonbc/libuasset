// SPDX-License-Identifier: MPL-2.0

#include "support/allocation/allocation_failure_support.h"

/**
 * Process-wide replacement allocation operators for the single test executable.
 *
 * The test harness tracks allocations and injects failures through the inline
 * state supplied by allocation_failure_support.h; this translation unit
 * provides the one required set of replacement operators.
 */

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
