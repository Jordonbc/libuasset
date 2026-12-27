// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace libuasset {

/**
 * Error taxonomy shared by parsing, validation, and the C API.
 *
 * Error taxonomy follows Specifications/27-Validation.md section 5 and
 * Specifications/22-Unsupported-And-Cooked-Inputs.md section 5. Each value maps
 * to one public uasset_status code.
 */
enum class ErrorCategory {
    /** No error; succeeds and carries an empty diagnostic. */
    none = 0,
    /** Caller supplied an invalid argument, index, or option. */
    invalid_argument,
    /** Filesystem or stream operation failed. */
    io_error,
    /** Package or custom version is unsupported. */
    unsupported_version,
    /** Cooked package content or cooked flags are unsupported. */
    unsupported_cooked,
    /** Cooked split segment input is unsupported. */
    unsupported_segment,
    /** Unversioned package content is unsupported. */
    unsupported_unversioned,
    /** Container format or sidecar input is unsupported. */
    unsupported_container,
    /** Text structured-archive format is unsupported. */
    unsupported_text_format,
    /** Legacy compression fields or chunks are unsupported. */
    unsupported_compression,
    /** Input violates package structure or bounds. */
    malformed_structure,
    /** Tagged property stream violates property encoding rules. */
    malformed_property,
    /** Required schema is unavailable to interpret the property data. */
    schema_unresolved,
    /** Recomputed SavedHash differs from the stored value. */
    hash_mismatch,
    /** Serialization would not preserve opaque or original bytes. */
    preservation,
    /** Requested operation is unsupported for this package. */
    unsupported_operation,
    /** Internal inconsistency or allocation failure. */
    internal_error,
};

/**
 * Structured context for a custom-version validation failure or warning.
 *
 * Stores the custom-version GUID key words in serialized A..D order, the
 * stored revision that was rejected or diagnosed, and the allowed bound when
 * the failure was a bounds violation (minimum zero for negative values or the
 * registered latest supported revision for newer values).
 */
struct CustomVersionContext {
    /** True when this error or diagnostic describes one custom-version entry. */
    bool present = false;
    /** Custom-version key GUID words A..D. */
    std::uint32_t key_words[4] = {0U, 0U, 0U, 0U};
    /** Stored revision value from the package summary. */
    std::int32_t stored_version = 0;
    /** Allowed revision bound when has_allowed_bound is true. */
    std::int32_t allowed_bound = 0;
    /** True when allowed_bound is meaningful. */
    bool has_allowed_bound = false;
};

/**
 * Maps an error category to its stable kebab-case machine-readable name.
 *
 * @param category Category to name.
 * @return Static string_view naming the category.
 */
std::string_view error_category_name(ErrorCategory category) noexcept;

/**
 * Bounded failure description propagated through internal APIs.
 */
struct Error {
    /** Failure taxonomy; defaults to internal_error on default construction. */
    ErrorCategory category = ErrorCategory::internal_error;
    /** Human-readable description of the failure. */
    std::string message;
    /** Logical package section or component where the failure occurred. */
    std::string section;
    /** Byte offset associated with the failure when has_offset is true. */
    std::uint64_t offset = 0;
    /** True when offset is meaningful. */
    bool has_offset = false;
    /** Logical object/property/section path when known. */
    std::string path;
    /** Offending value limit or bound when known. */
    std::string limit;
    /** True when the failure guarantees no output or partial modification. */
    bool no_output = true;
    /** Structured custom-version context when the failure concerns one entry. */
    CustomVersionContext custom_version;

    /** Returns true when no failure is recorded. */
    bool empty() const noexcept {
        return category == ErrorCategory::none && message.empty();
    }
};

/** Success-or-Error result for operations that produce no value. */
using Status = std::expected<void, Error>;
/** Alias for Status for call sites that name the result explicitly. */

/** Success-or-Error result carrying a value of type T. */
template <typename T> using ValueResult = std::expected<T, Error>;

/**
 * Constructs an Error without section or offset information.
 *
 * @param category Failure category.
 * @param message Human-readable failure description.
 * @return Error carrying the supplied fields.
 */
inline Error make_error(ErrorCategory category, std::string message) {
    Error error;
    error.category = category;
    error.message = std::move(message);
    return error;
}

/**
 * Constructs an Error with section context and no byte offset.
 *
 * @param category Failure category.
 * @param message Human-readable failure description.
 * @param section Logical section associated with the failure.
 * @return Error carrying the supplied fields.
 */
inline Error make_error(ErrorCategory category, std::string message, std::string section) {
    Error error;
    error.category = category;
    error.message = std::move(message);
    error.section = std::move(section);
    return error;
}

/**
 * Constructs an Error with section and byte offset context.
 *
 * @param category Failure category.
 * @param message Human-readable failure description.
 * @param section Logical section associated with the failure.
 * @param offset Byte offset within the section/input.
 * @return Error carrying the supplied fields with has_offset set.
 */
inline Error make_error(ErrorCategory category, std::string message, std::string section,
                        std::uint64_t offset) {
    Error error;
    error.category = category;
    error.message = std::move(message);
    error.section = std::move(section);
    error.offset = offset;
    error.has_offset = true;
    return error;
}

/**
 * Constructs an Error with section, offset, path, limit and no-output context.
 *
 * @param category Failure category.
 * @param message Human-readable failure description.
 * @param section Logical section associated with the failure.
 * @param offset Byte offset within the section/input.
 * @param path Logical object/property/section path when known.
 * @param limit Offending value/limit description when known.
 * @param no_output True when the failure guarantees no output or partial modification.
 * @return Error carrying the supplied fields with has_offset set.
 */
inline Error make_error(ErrorCategory category, std::string message, std::string section,
                        std::uint64_t offset, std::string path, std::string limit,
                        bool no_output = true) {
    Error error = make_error(category, std::move(message), std::move(section), offset);
    error.path = std::move(path);
    error.limit = std::move(limit);
    error.no_output = no_output;
    return error;
}

/**
 * Wraps an existing Error as an unexpected result for propagation.
 *
 * @tparam T Value type of the surrounding ValueResult.
 * @param error Error to propagate.
 * @return Unexpected Error copy suitable for returning from a ValueResult<T>.
 */
template <typename T> inline std::unexpected<Error> propagate_error(const Error& error) {
    return std::unexpected<Error>(error);
}

/**
 * Diagnostic severity attached to package diagnostics.
 */
enum class Severity {
    /** Informational observation, not a defect. */
    info,
    /** Recoverable anomaly or suspicious structure. */
    warning,
    /** Error-level diagnostic. */
    error,
};

/**
 * Non-fatal observation collected while reading or validating a package.
 */
struct Diagnostic {
    /** Diagnostic severity. */
    Severity severity = Severity::info;
    /** Related error category, or none for pure informational diagnostics. */
    ErrorCategory category = ErrorCategory::none;
    /** Human-readable message. */
    std::string message;
    /** Logical section where the observation was made. */
    std::string section;
    /** Byte offset associated with the observation when has_offset is true. */
    std::uint64_t offset = 0;
    /** True when offset is meaningful. */
    bool has_offset = false;
    /** Logical object/property/section path when known. */
    std::string path;
    /** Offending value limit or bound when known. */
    std::string limit;
    /** True when the diagnostic corresponds to a no-output failure. */
    bool no_output = false;
    /** Structured custom-version context when the diagnostic concerns one entry. */
    CustomVersionContext custom_version;
};

/**
 * Ordered collection of package diagnostics.
 *
 * Diagnostics are stored in insertion order and copied into the C API on
 * demand. Methods do not throw except on allocation failure.
 */
class Diagnostics {
  public:
    /**
     * Appends a diagnostic with explicit fields.
     *
     * @param severity Diagnostic severity.
     * @param category Related error category.
     * @param message Human-readable message.
     * @param section Logical section, or empty.
     * @param has_offset Whether offset is meaningful.
     * @param offset Byte offset when has_offset is true.
     * @param path Logical object/property/section path when known.
     * @param limit Offending value/limit description when known.
     * @param no_output True when the diagnostic corresponds to a no-output failure.
     * @param custom_version Structured custom-version context when applicable.
     */
    void add(Severity severity, ErrorCategory category, std::string message,
             std::string section = {}, bool has_offset = false, std::uint64_t offset = 0,
             std::string path = {}, std::string limit = {}, bool no_output = false,
             CustomVersionContext custom_version = {}) {
        Diagnostic diagnostic;
        diagnostic.severity = severity;
        diagnostic.category = category;
        diagnostic.message = std::move(message);
        diagnostic.section = std::move(section);
        diagnostic.offset = offset;
        diagnostic.has_offset = has_offset;
        diagnostic.path = std::move(path);
        diagnostic.limit = std::move(limit);
        diagnostic.no_output = no_output;
        diagnostic.custom_version = custom_version;
        items_.push_back(std::move(diagnostic));
    }

    /**
     * Appends an informational diagnostic with category none.
     *
     * @param message Human-readable message.
     * @param section Logical section, or empty.
     */
    void info(std::string message, std::string section = {}) {
        add(Severity::info, ErrorCategory::none, std::move(message), std::move(section));
    }

    /**
     * Appends a warning diagnostic with optional structured context.
     *
     * @param category Related error category.
     * @param message Human-readable message.
     * @param section Logical section, or empty.
     * @param has_offset Whether offset is meaningful.
     * @param offset Byte offset when has_offset is true.
     * @param path Logical object/property/section path when known.
     * @param limit Offending value/limit description when known.
     * @param no_output True when the diagnostic corresponds to a no-output failure.
     * @param custom_version Structured custom-version context when applicable.
     */
    void warning(ErrorCategory category, std::string message, std::string section = {},
                 bool has_offset = false, std::uint64_t offset = 0, std::string path = {},
                 std::string limit = {}, bool no_output = false,
                 CustomVersionContext custom_version = {}) {
        add(Severity::warning, category, std::move(message), std::move(section), has_offset, offset,
            std::move(path), std::move(limit), no_output, custom_version);
    }

    /**
     * Appends an error diagnostic with structured context.
     *
     * @param category Failure category.
     * @param message Human-readable failure description.
     * @param section Logical section, or empty.
     * @param has_offset Whether offset is meaningful.
     * @param offset Byte offset when has_offset is true.
     * @param path Logical object/property/section path when known.
     * @param limit Offending value/limit description when known.
     * @param no_output True when the failure guarantees no output or partial modification.
     * @param custom_version Structured custom-version context when applicable.
     */
    void error(ErrorCategory category, std::string message, std::string section = {},
               bool has_offset = false, std::uint64_t offset = 0, std::string path = {},
               std::string limit = {}, bool no_output = true,
               CustomVersionContext custom_version = {}) {
        add(Severity::error, category, std::move(message), std::move(section), has_offset, offset,
            std::move(path), std::move(limit), no_output, custom_version);
    }

    /**
     * Appends all diagnostics from another collection.
     *
     * @param other Diagnostics to append; unmodified.
     */
    void merge(const Diagnostics& other) {
        items_.insert(items_.end(), other.items_.begin(), other.items_.end());
    }

    /** Returns the diagnostics in insertion order. */
    const std::vector<Diagnostic>& items() const noexcept {
        return items_;
    }
    /** Returns mutable access to the diagnostics in insertion order. */
    std::vector<Diagnostic>& items() noexcept {
        return items_;
    }
    /** Returns true when any warning or error diagnostic is present. */
    bool has_warnings() const noexcept {
        for (const Diagnostic& diagnostic : items_) {
            if (diagnostic.severity == Severity::warning ||
                diagnostic.severity == Severity::error) {
                return true;
            }
        }
        return false;
    }
    /** Removes all diagnostics. */
    void clear() noexcept {
        items_.clear();
    }

  private:
    std::vector<Diagnostic> items_;
};

} // namespace libuasset
