// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/libuasset.h>

namespace libuasset::c_api_detail {

/**
 * Owns one C-allocated string buffer until it is released or transferred.
 *
 * Construction starts with a null buffer so a C API call may populate the
 * wrapped storage directly and still have any allocated buffer freed when the
 * owner is destroyed. Ownership can be handed back to a caller with release().
 */
class OwnedUassetString {
  public:
    /** Constructs an owner holding a null public string. */
    OwnedUassetString() = default;
    /** Copy construction is disabled to keep single ownership of the buffer. */
    OwnedUassetString(const OwnedUassetString&) = delete;
    /** Copy assignment is disabled to keep single ownership of the buffer. */
    OwnedUassetString& operator=(const OwnedUassetString&) = delete;

    /** Releases any buffer that has not been transferred. */
    ~OwnedUassetString() {
        uasset_string_release(&value_);
    }

    /** Returns writable storage for a C API string output. */
    uasset_string* out() noexcept {
        return &value_;
    }

    /** Returns the currently owned buffer without transferring ownership. */
    const uasset_string& value() const noexcept {
        return value_;
    }

    /** Transfers ownership of the buffer to the caller and resets the owner. */
    uasset_string release() noexcept {
        uasset_string released = value_;
        value_ = uasset_string{nullptr, 0U};
        return released;
    }

  private:
    /** Wrapped public string whose buffer is released on destruction. */
    uasset_string value_{nullptr, 0U};
};

} // namespace libuasset::c_api_detail
