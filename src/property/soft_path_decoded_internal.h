// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "core/error.h"
#include "core/versioning.h"
#include "package/package_tables.h"

namespace libuasset {

/** Private soft-path encoding identifiers; public ABI parity is tested at the adapter. */
inline constexpr std::uint32_t GSoftPathEncodingModern = 1U;
inline constexpr std::uint32_t GSoftPathEncodingLegacyFnameFstring = 2U;
inline constexpr std::uint32_t GSoftPathEncodingLegacyFstringOnly = 3U;
/** Private soft-path historical compatibility flags. */
inline constexpr std::uint32_t GSoftPathFlagHistoricalSubpath = 1U << 0;
inline constexpr std::uint32_t GSoftPathFlagRawSubpathWire = 1U << 1;
inline constexpr std::uint32_t GSoftPathFlagTrailingNulCompat = 1U << 2;

struct Package;

/** Private decoded soft-object-path metadata before public string allocation. */
struct DecodedSoftPath {
    /** One of the three documented soft-path encodings. */
    std::uint32_t encoding = 0U;
    /** Historical compatibility flag bitmask. */
    std::uint32_t flags = 0U;
    /** Soft-object-path table index, or -1 for inline storage. */
    std::int32_t table_index = -1;
    /** Modern package-name FName reference. */
    NameRef package_name{};
    /** Modern asset-name FName reference. */
    NameRef asset_name{};
    /** Legacy FName+FString asset-path FName reference. */
    NameRef legacy_asset_path{};
    /** Logical UTF-8 subpath for modern and legacy FName forms. */
    std::string sub_path;
    /** Legacy raw modern subpath wire bytes, including length prefix/terminator. */
    std::string raw_sub_path_wire;
    /** Legacy single-FString full path. */
    std::string full_path;
    /** Rendered display path. */
    std::string rendered_path;
};

} // namespace libuasset

namespace libuasset::soft_path_detail {

/** Soft-path table index used when a value encodes its path inline. */
inline constexpr std::int32_t GSoftPathInlineIndex = -1;

/** Error section/offset used for failures produced by the shared codec. */
struct SoftPathErrorContext {
    /** Section reported on codec-generated errors. */
    const char* section = "soft-path";
    /** Optional absolute byte offset reported on codec-generated errors. */
    std::optional<std::uint64_t> offset;
};

/** Options controlling shared soft-path archive value selection. */
struct SoftPathReadOptions {
    /** Require the modern direct layout before selecting indexed or inline storage. */
    bool require_modern_versions = false;
    /** Require indexed and inline values to consume the whole reader buffer. */
    bool require_end = false;
    /** Error context for codec-generated failures. */
    SoftPathErrorContext error;
};

/** One selected archive soft-object-path value and its storage location. */
struct SoftPathSelection {
    /** Decoded internal path; indexed entries keep their stored variant. */
    SoftObjectPath path;
    /** Table index, or GSoftPathInlineIndex for inline storage. */
    std::int32_t table_index = GSoftPathInlineIndex;
};

/** C-neutral modern inline component description used for encoding. */
struct SoftPathValue {
    /** Table index, or GSoftPathInlineIndex for inline storage. */
    std::int32_t table_index = GSoftPathInlineIndex;
    /** Modern package-name FName reference. */
    NameRef package_name{};
    /** Modern asset-name FName reference. */
    NameRef asset_name{};
    /** Counted UTF-8 subpath bytes. */
    std::span<const std::uint8_t> sub_path;
};

/**
 * Decodes one internal soft-object-path value into C-neutral owned fields.
 *
 * @param package Source package supplying the name table.
 * @param path Parsed internal soft-object-path value.
 * @param table_index Soft-object-path table index, or -1 for inline storage.
 * @param versions Stored package versions controlling compatibility flags.
 * @return Decoded private metadata or an internal error.
 */
ValueResult<DecodedSoftPath> decode_soft_path_decoded(const Package& package,
                                                      const SoftObjectPath& path,
                                                      std::int32_t table_index,
                                                      const VersionView& versions);

/**
 * Validates that the summary soft-object-path count matches the parsed table.
 *
 * @param package Source package supplying summary and table.
 * @param error Error context for failures.
 * @return The validated table size or an error.
 */
ValueResult<std::int32_t> validate_soft_path_table(const Package& package,
                                                   const SoftPathErrorContext& error);

/**
 * Returns true when stored versions permit inline two-FName UTF-8 soft paths.
 *
 * @param versions Stored package versions.
 * @return True for UE5 1007+ and FortniteMain 192+.
 */
bool inline_soft_path_utf8_versions(const VersionView& versions) noexcept;

/**
 * Requires modern direct soft-path versions (UE5 1007+, FortniteMain 193+).
 *
 * @param versions Stored package versions.
 * @param error Error context for failures.
 * @return Empty Status when modern versions are present.
 */
Status require_modern_soft_path_versions(const VersionView& versions,
                                         const SoftPathErrorContext& error);

/**
 * Validates that a path can be represented by the modern direct layout.
 *
 * @param path Parsed internal modern path.
 * @param error Error context for failures.
 * @return Empty Status when the path is direct modern UTF-8.
 */
Status require_modern_soft_path_value(const SoftObjectPath& path,
                                      const SoftPathErrorContext& error);

/**
 * Selects indexed or inline storage and reads one soft-path value.
 *
 * Table presence is package data; version selection of the inline form happens
 * only when modern versions are required by the caller.
 *
 * @param package Source package supplying summary, table, names and limits.
 * @param reader Caller-bounded reader positioned at the value.
 * @param versions Stored package versions.
 * @param limits Parsing limits applied to inline subpaths.
 * @param diagnostics Receives non-fatal inline decoding diagnostics.
 * @param options Selection, end-of-buffer and error context options.
 * @return Selected path and storage location or an error.
 */
ValueResult<SoftPathSelection>
read_soft_path_selection(const Package& package, BinaryReader& reader, const VersionView& versions,
                         const ParseLimits& limits, Diagnostics& diagnostics,
                         const SoftPathReadOptions& options);

/**
 * Encodes one modern soft-path storage value using the package storage rules.
 *
 * @param package Source package supplying versions, names, limits and table.
 * @param value Component description to encode.
 * @param writer Receives the encoded value bytes.
 * @param error Error context for failures.
 * @return Empty Status on success.
 */
Status encode_soft_path_value(const Package& package, const SoftPathValue& value,
                              BinaryWriter& writer, const SoftPathErrorContext& error);

/**
 * Encodes a replacement table index for a non-null indexed soft path.
 *
 * @param package Source package supplying versions, names and table.
 * @param current Currently selected property value.
 * @param replacement_index Existing table index to select.
 * @param versions Stored package versions.
 * @param writer Receives the encoded index bytes.
 * @param error Error context for failures.
 * @return Empty Status on success.
 */
Status encode_soft_path_index_edit(const Package& package, const SoftPathSelection& current,
                                   std::int32_t replacement_index, const VersionView& versions,
                                   BinaryWriter& writer, const SoftPathErrorContext& error);

/**
 * Encodes a replacement table index that selects an existing null path.
 *
 * @param package Source package supplying versions, names and table.
 * @param current Currently selected property value.
 * @param null_table_index Existing null table index to select.
 * @param versions Stored package versions.
 * @param writer Receives the encoded index bytes.
 * @param error Error context for failures.
 * @return Empty Status on success.
 */
Status encode_soft_path_clear_edit(const Package& package, const SoftPathSelection& current,
                                   std::int32_t null_table_index, const VersionView& versions,
                                   BinaryWriter& writer, const SoftPathErrorContext& error);

/**
 * Encodes an inline modern soft path replacement with an unchanged width.
 *
 * @param package Source package supplying versions, names, limits and table.
 * @param current Currently selected inline property value.
 * @param asset_name Replacement asset FName.
 * @param sub_path Replacement UTF-8 subpath bytes.
 * @param versions Stored package versions.
 * @param writer Receives the encoded inline path bytes.
 * @param error Error context for failures.
 * @return Empty Status on success.
 */
Status encode_soft_path_inline_edit(const Package& package, const SoftPathSelection& current,
                                    NameRef asset_name, std::span<const std::uint8_t> sub_path,
                                    const VersionView& versions, BinaryWriter& writer,
                                    const SoftPathErrorContext& error);

} // namespace libuasset::soft_path_detail
