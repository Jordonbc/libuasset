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
class OwnedLuString {
  public:
    /** Constructs an owner holding a null public string. */
    OwnedLuString() = default;
    /** Copy construction is disabled to keep single ownership of the buffer. */
    OwnedLuString(const OwnedLuString&) = delete;
    /** Copy assignment is disabled to keep single ownership of the buffer. */
    OwnedLuString& operator=(const OwnedLuString&) = delete;

    /** Releases any buffer that has not been transferred. */
    ~OwnedLuString() {
        lu_string_release(&value_);
    }

    /** Returns writable storage for a C API string output. */
    lu_string* out() noexcept {
        return &value_;
    }

    /** Returns the currently owned buffer without transferring ownership. */
    const lu_string& value() const noexcept {
        return value_;
    }

    /** Transfers ownership of the buffer to the caller and resets the owner. */
    lu_string release() noexcept {
        lu_string released = value_;
        value_ = lu_string{nullptr, 0U};
        return released;
    }

  private:
    /** Wrapped public string whose buffer is released on destruction. */
    lu_string value_{nullptr, 0U};
};

} // namespace libuasset::c_api_detail
