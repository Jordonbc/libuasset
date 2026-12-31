// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>

#include "core/error.h"

namespace libuasset {

/**
 * Private random-access byte source abstraction for positioned reads.
 *
 * Implementations validate every requested range against their logical size.
 * A failed read leaves no destination state guarantee beyond the returned
 * Status; callers must not consume partial destination bytes on failure.
 */
class ByteSource {
  public:
    ByteSource() = default;
    ByteSource(const ByteSource&) = delete;
    ByteSource& operator=(const ByteSource&) = delete;
    virtual ~ByteSource() = default;

    /** Returns the logical source size in bytes. */
    virtual std::uint64_t size() const noexcept = 0;

    /**
     * Reads exactly dst.size() bytes at absolute offset.
     *
     * @param offset Absolute byte offset within the source.
     * @param dst Destination bytes; zero length is always valid in bounds.
     * @return Empty Status on success, io_error on source failure/truncation,
     *         or malformed_structure when the range exceeds the source size.
     */
    virtual Status read_exact(std::uint64_t offset, std::span<std::uint8_t> dst) const = 0;
};

} // namespace libuasset
