#include "package.h"

#include <cctype>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "package_util.h"

namespace libuasset {

namespace {

/**
 * Describes a cooked split-segment suffix for classification and sibling checks.
 */
struct SplitSegmentSuffix {
    /** Lowercase filename suffix. */
    const char* suffix;
    /** Human-readable segment kind used in error messages. */
    const char* description;
};

/** All recognized cooked split-segment suffixes. */
constexpr SplitSegmentSuffix kSplitSegmentSuffixes[] = {
    {".m.ubulk", "cooked split bulk segment"},
    {".uexp", "cooked split package segment"},
    {".ubulk", "cooked split package segment"},
    {".uptnl", "cooked split package segment"},
};

/**
 * Lowercases ASCII bytes of a string.
 *
 * @param text Input text.
 * @return Lowercased copy.
 */
std::string lowercase_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (char value : text) {
        result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(value))));
    }
    return result;
}

/**
 * Checks whether text ends with suffix ignoring ASCII case.
 *
 * @param text Text to inspect.
 * @param suffix Candidate suffix.
 * @return True when suffix matches the end of text case-insensitively.
 */
bool ends_with_ci(std::string_view text, std::string_view suffix) {
    if (suffix.size() > text.size()) {
        return false;
    }
    return lowercase_ascii(text.substr(text.size() - suffix.size())) ==
           lowercase_ascii(suffix);
}

} // namespace

Status classify_package_path(const std::filesystem::path& path) {
    const std::string filename = lowercase_ascii(path.filename().string());
    for (const SplitSegmentSuffix& segment : kSplitSegmentSuffixes) {
        if (ends_with_ci(filename, segment.suffix)) {
            return std::unexpected(make_error(
                ErrorCategory::unsupported_segment,
                "Input extension " + std::string(segment.suffix) + " identifies a " +
                    segment.description));
        }
    }
    const std::string extension = lowercase_ascii(path.extension().string());
    if (extension == ".utxt" || extension == ".utxtmap") {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_text_format,
            "Input extension " + extension +
                " identifies a text structured-archive package; its grammar is unresolved in the "
                "supplied specification"));
    }
    if (extension == ".pak" || extension == ".utoc" || extension == ".ucas") {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_container,
            "Input extension " + extension + " identifies an unsupported packaged-game container"));
    }
    if (extension == ".upayload") {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_container,
            "A standalone .upayload file is a payload sidecar, not a package file"));
    }
    return {};
}

Status check_split_segments(const std::filesystem::path& path) {
    std::filesystem::path stem = path;
    stem.replace_extension();
    for (const SplitSegmentSuffix& segment : kSplitSegmentSuffixes) {
        std::filesystem::path sibling = stem;
        sibling += segment.suffix;
        std::error_code error;
        if (std::filesystem::exists(sibling, error) && !error) {
            return std::unexpected(make_error(
                ErrorCategory::unsupported_segment,
                "Package has companion cooked split segment '" + sibling.string() +
                    "'; split cooked layouts are unsupported"));
        }
    }
    return {};
}

ValueResult<Package> load_package_from_file(const std::filesystem::path& path,
                                            const OpenOptions& options) {
    OpenOptions effective = options;
    if (effective.source_name.empty()) {
        effective.source_name = path.string();
    }
    const Status classification = classify_package_path(path);
    if (!classification) {
        return std::unexpected(add_source_context(classification.error(), effective.source_name));
    }
    const Status siblings = check_split_segments(path);
    if (!siblings) {
        return std::unexpected(add_source_context(siblings.error(), effective.source_name));
    }
    std::error_code error;
    const std::uintmax_t file_size = std::filesystem::file_size(path, error);
    if (error) {
        return std::unexpected(add_source_context(
            make_error(ErrorCategory::io_error,
                       "Unable to stat package file: " + error.message()),
            effective.source_name));
    }
    if (file_size > static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
        return std::unexpected(add_source_context(
            make_error(ErrorCategory::io_error, "Package file is too large for this platform"),
            effective.source_name));
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return std::unexpected(add_source_context(
            make_error(ErrorCategory::io_error, "Unable to open package file for reading"),
            effective.source_name));
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(file_size));
    if (!bytes.empty()) {
        stream.read(reinterpret_cast<char*>(bytes.data()),
                    static_cast<std::streamsize>(bytes.size()));
        if (!stream || static_cast<std::size_t>(stream.gcount()) != bytes.size()) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::io_error, "Failed to read complete package file"),
                effective.source_name));
        }
    }
    return load_package_from_memory(bytes, effective);
}

} // namespace libuasset
