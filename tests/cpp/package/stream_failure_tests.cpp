// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/stream.h>

#include <cstring>
#include <new>
#include <stdexcept>

namespace {
/** Injects an allocation failure after the stream has delivered one chunk. */
int fail_after_chunk(void* user, uint8_t* destination, size_t capacity, size_t* count) {
    bool& delivered = *static_cast<bool*>(user);
    if (delivered) {
        throw std::bad_alloc();
    }
    std::memset(destination, 0, capacity);
    *count = capacity;
    delivered = true;
    return 0;
}

/** Simulates a source whose size cannot be represented by its reader. */
int reject_length(void*, uint8_t*, size_t, size_t*) {
    throw std::length_error("input too large");
}
} // namespace

/** Verifies exception containment with and without a caller error buffer. */
int main() {
    bool delivered = false;
    uasset_read_callbacks callbacks{sizeof(uasset_read_callbacks), &delivered, fail_after_chunk};
    uasset_error error{};
    if (uasset_package_open_stream(&callbacks, nullptr, &error) != nullptr || !delivered ||
        error.code != UASSET_ERROR_INTERNAL || error.severity != UASSET_SEVERITY_ERROR ||
        std::strcmp(error.category, "internal-error") != 0 || error.section[0] == '\0') {
        return 1;
    }
    if (uasset_package_open_stream(&callbacks, nullptr, nullptr) != nullptr) {
        return 1;
    }
    callbacks.read = reject_length;
    return uasset_package_open_stream(&callbacks, nullptr, &error) == nullptr &&
                   error.code == UASSET_ERROR_IO && std::strcmp(error.category, "io-error") == 0
               ? 0
               : 1;
}
