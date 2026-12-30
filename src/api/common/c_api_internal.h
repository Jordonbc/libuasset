// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "package/package.h"
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/libuasset.h>

/** Library-owned immutable raw FString value. */
struct uasset_fstring_value {
    uint32_t form = UASSET_FSTRING_EMPTY;
    std::vector<uint8_t> ansi;
    std::vector<uint16_t> utf16;
};

namespace libuasset::c_api_detail {

/** Creates an owned public FString value from a decoded internal value. */
std::unique_ptr<uasset_fstring_value> make_public_fstring(const FString& value);

/** Encodes one public FString value through the shared internal codec. */
ValueResult<std::vector<std::uint8_t>> encode_public_fstring_wire(const uasset_fstring_value& value,
                                                                  bool byte_swapped);

/**
 * Decodes one exact FString wire region into a newly owned public value.
 *
 * The caller must already have verified the region bounds. Parsing uses the
 * supplied package limits and rejects trailing bytes.
 *
 * @param byte_swapped True when the wire uses byte-swapped encoding.
 * @param data FString wire bytes.
 * @param size Wire byte count.
 * @param limits Package parsing limits applied to the FString.
 * @param out Receives the newly allocated owned value on success.
 * @param error Optional public error output.
 * @return UASSET_OK or the decoding/allocation failure status.
 */
uasset_status decode_fstring_value_with_limits(bool byte_swapped, const std::uint8_t* data,
                                               std::size_t size, const ParseLimits& limits,
                                               uasset_fstring_value** out, uasset_error* error);

/** Unique lifetime marker for one public package handle, not package data. */
struct PackageEditOwner final {};
using PackageEditOwnerToken = std::weak_ptr<const PackageEditOwner>;

} // namespace libuasset::c_api_detail

/**
 * Opaque C handle wrapping an internal libuasset::Package.
 */
struct uasset_package {
    /** Owning package state exposed through the C API. */
    libuasset::Package package;
    /** Allocated only when this handle issues a package-bound edit snapshot. */
    std::shared_ptr<const libuasset::c_api_detail::PackageEditOwner> edit_owner;
    /**
     * True when this handle owns its allocation and may be deleted by
     * uasset_package_release. Transaction-scoped borrowed handles clear this so
     * releasing them is a safe no-op and never deletes an embedded member.
     */
    bool owned = true;
};

/**
 * Internal helpers shared by the C ABI implementation translation units.
 */
namespace libuasset::c_api_detail {

/** Capture the unique lifetime of this live handle without keeping it alive. */
inline PackageEditOwnerToken capture_package_edit_owner(uasset_package& package) {
    if (!package.edit_owner) {
        package.edit_owner = std::make_shared<const PackageEditOwner>();
    }
    return package.edit_owner;
}

/**
 * Reads an enum parameter's raw storage representation without an enum load.
 *
 * C callers can supply any integer bits for an enum ABI parameter; copying the
 * object representation lets validation reject out-of-range values before the
 * value is used as an enum.
 *
 * @tparam Enum Enum type whose representation is read.
 * @param value Enum parameter received across the C ABI boundary.
 * @return Raw underlying integral representation.
 */
template <typename Enum>
std::underlying_type_t<Enum> enum_storage_bits(const Enum& value) noexcept {
    using Underlying = std::underlying_type_t<Enum>;
    static_assert(sizeof(Enum) == sizeof(Underlying));
    Underlying bits{};
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/** Distinguish close/reopen even when allocation reuses the previous address. */
inline bool matches_package_edit_owner(const uasset_package& package,
                                       const PackageEditOwnerToken& token) noexcept {
    const std::shared_ptr<const PackageEditOwner> current = token.lock();
    return current && current == package.edit_owner;
}

/**
 * Reports whether a byte count fits every supported span and offset bound.
 *
 * @param size Byte count to check.
 * @return True when size fits both PTRDIFF_MAX and INT64_MAX.
 */
inline bool supported_byte_count(std::size_t size) noexcept {
    return size <= static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()) &&
           size <= static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max());
}

/**
 * Reports whether a count fits the 32-bit public count field without truncation.
 *
 * @param count Internal count to check.
 * @return True when count is at most UINT32_MAX.
 */
inline bool supported_u32_count(std::size_t count) noexcept {
    return count <= static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max());
}

/**
 * Copies source into destination with NUL termination, truncating as needed.
 *
 * @param destination Target buffer.
 * @param capacity Target buffer size in bytes; does nothing if null or zero.
 * @param source Text to copy.
 */
void copy_c_string(char* destination, std::size_t capacity, std::string_view source);
/**
 * Clears a public error and fills a non-allocating failure record.
 *
 * Sets the status code, error severity, category name, bounded message and
 * section, and the no-output indication. All remaining error fields are
 * cleared so stale diagnostics cannot leak through the C ABI.
 *
 * @param error Optional destination error struct; NULL is ignored.
 * @param status Public failure status code to return.
 * @param message Human-readable failure description.
 * @param section Logical section associated with the failure.
 * @return The supplied status code.
 */
inline uasset_status set_bounded_error(uasset_error* error, uasset_status status,
                                       std::string_view message,
                                       std::string_view section = {}) noexcept {
    uasset_error_clear(error);
    if (error != nullptr) {
        error->code = status;
        error->severity = UASSET_SEVERITY_ERROR;
        copy_c_string(error->category, sizeof(error->category), uasset_status_name(status));
        copy_c_string(error->message, sizeof(error->message), message);
        copy_c_string(error->section, sizeof(error->section), section);
        error->no_output = 1U;
    }
    return status;
}
/**
 * Maps an internal ErrorCategory to the public uasset_status code.
 */
uasset_status status_from_category(ErrorCategory category);
/**
 * Converts an internal Error into a uasset_error struct and returns its status.
 *
 * Clears and fills the struct when error is non-NULL; always returns the
 * mapped status code.
 *
 * @param error Optional destination error struct.
 * @param source Internal error to convert.
 * @return Public status code corresponding to source.category.
 */
uasset_status set_error(uasset_error* error, const Error& source);
/**
 * Builds a uasset_error from ad-hoc status/category/message/section values.
 *
 * @param error Optional destination error struct.
 * @param status Public status code to return.
 * @param category Internal category stored in the error struct.
 * @param message Human-readable message.
 * @param section Optional section name.
 * @return The supplied status code.
 */
uasset_status make_error_status(uasset_error* error, uasset_status status, ErrorCategory category,
                                std::string message, std::string section = {});
/**
 * Parses a public uasset_validation_mode value into the internal policy enum.
 *
 * @param raw Raw public enum value from an options structure.
 * @param out Receives the corresponding internal validation mode on success.
 * @return True for a defined uasset_validation_mode value, false otherwise.
 */
bool parse_validation_mode_value(std::uint8_t raw, ValidationMode& out) noexcept;
/**
 * Resolves a package-local FName reference to UTF-8 text.
 *
 * @param package Package supplying the name table.
 * @param reference FName reference to resolve.
 * @param out Receives resolved text on success; unchanged on failure.
 * @return Empty Status on success or the name-table resolution error.
 */
Status resolve_name_ref_text(const Package& package, const NameRef& reference, std::string& out);
/**
 * Resolves a package-local FName reference to UTF-8 text when possible.
 *
 * @param package Package supplying the name table.
 * @param reference FName reference to resolve.
 * @return Resolved text, or an empty string when the reference cannot be resolved.
 */
std::string resolve_name_text_or_empty(const Package& package, const NameRef& reference);
/**
 * Allocates a library-owned uasset_string copy of text.
 *
 * @param text Bytes to copy.
 * @param out Destination string; receives malloc'd NUL-terminated buffer.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for NULL out, or UASSET_ERROR_INTERNAL
 * on allocation failure.
 */
uasset_status make_uasset_string(const std::string& text, uasset_string* out, uasset_error* error);
/**
 * Allocates a library-owned byte buffer copy of encoded output.
 *
 * Empty input allocates a single byte so the returned pointer is non-null and
 * consistent across callers. Outputs remain unchanged on failure.
 *
 * @param bytes Encoded bytes to copy.
 * @param out_data Receives malloc-owned output storage.
 * @param out_size Receives the byte count.
 * @param message Diagnostic used when allocation fails.
 * @param section Logical section for allocation diagnostics.
 * @param error Optional error output.
 * @return UASSET_OK or UASSET_ERROR_INTERNAL on allocation failure.
 */
uasset_status publish_uasset_bytes(std::span<const std::uint8_t> bytes, std::uint8_t** out_data,
                                   std::size_t* out_size, const char* message, const char* section,
                                   uasset_error* error);
/**
 * Copies one public owned FString into internal raw form.
 *
 * A null value maps to a canonical empty string. Invalid forms, invalid unit
 * counts and missing unit bytes are rejected without modifying out.
 *
 * @param value Public FString handle or NULL.
 * @param out Receives the converted FString on success.
 * @param section Logical section for conversion diagnostics.
 * @param error Optional error output.
 * @return UASSET_OK or a classified conversion error.
 */
uasset_status copy_public_fstring(const uasset_fstring_value* value, FString& out,
                                  const char* section, uasset_error* error);
/**
 * Allocates multiple uasset_string outputs from a list of string/output pairs.
 *
 * Outputs remain unchanged until every allocation succeeds. Any allocation
 * failure or exception releases all staged buffers and leaves outputs untouched.
 *
 * @param outputs Ordered list of source strings and destination outputs.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, or UASSET_ERROR_INTERNAL.
 */
uasset_status
make_uasset_strings(std::initializer_list<std::pair<const std::string*, uasset_string*>> outputs,
                    uasset_error* error);
/**
 * Allocates multiple uasset_string outputs using stack staging for fixed arity.
 *
 * Applies the same validation, rollback, and commit behavior as
 * make_uasset_strings. Fixed-size output lists use a 16-slot stack buffer so
 * no heap container allocation precedes individual C-string buffers, preserving
 * the per-string allocation failure surface for adapter callers. Larger lists
 * fall back to heap staging.
 *
 * @param outputs Ordered list of source strings and destination outputs.
 * @param error Optional error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, or UASSET_ERROR_INTERNAL.
 */
uasset_status make_uasset_strings_stack(
    std::initializer_list<std::pair<const std::string*, uasset_string*>> outputs,
    uasset_error* error);

/**
 * Fills a public import info aggregate from a parsed import entry.
 *
 * The output is zero-initialized before fields are copied, including reserved
 * padding.
 *
 * @param entry Parsed internal import entry.
 * @param out_info Destination public aggregate.
 */
void fill_import_info(const ImportEntry& entry, uasset_import_info& out_info) noexcept;

/**
 * Fills a public export info aggregate from a parsed export entry.
 *
 * The output is zero-initialized before fields are copied, including the legacy
 * PackageGuid words and presence flag.
 *
 * @param entry Parsed internal export entry.
 * @param out_info Destination public aggregate.
 */
void fill_export_info(const ExportEntry& entry, uasset_export_info& out_info) noexcept;

/**
 * Converts and validates a public import info aggregate into an internal entry.
 *
 * Rejects nonzero reserved padding with UASSET_ERROR_INVALID_ARGUMENT.
 *
 * @param info Public import description to validate and convert.
 * @param out Receives the internal import entry on success.
 * @param section Logical section for invalid-argument diagnostics.
 * @param error Optional error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for nonzero reserved bytes.
 */
uasset_status import_entry_from_info(const uasset_import_info& info, ImportEntry& out,
                                     const char* section, uasset_error* error);

/**
 * Converts and validates a public export info aggregate into an internal entry.
 *
 * Rejects nonzero reserved padding with UASSET_ERROR_INVALID_ARGUMENT and sets
 * script offset presence from stores_offsets.
 *
 * @param info Public export description to validate and convert.
 * @param stores_offsets True when the package version serializes script offsets.
 * @param out Receives the internal export entry on success.
 * @param section Logical section for invalid-argument diagnostics.
 * @param error Optional error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for nonzero reserved bytes.
 */
uasset_status export_entry_from_info(const uasset_export_info& info, bool stores_offsets,
                                     ExportEntry& out, const char* section, uasset_error* error);

} // namespace libuasset::c_api_detail
