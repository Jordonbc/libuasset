// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <libuasset/advanced/package/summary_metadata.h>
#include <string>

#include "metadata_snapshot.h"

namespace cli {

/**
 * Formats a 32-bit value as 0x-prefixed uppercase hexadecimal.
 *
 * @param value Value to format.
 * @return Formatted hexadecimal string.
 */
std::string format_hex32(std::uint32_t value);

/**
 * Formats a compact two-part byte size with human units and exact bytes.
 *
 * @param bytes Byte count.
 * @return Compact display string.
 */
std::string format_size_compact(std::uint64_t bytes);

/**
 * Formats an engine version for display.
 *
 * @param version Engine version metadata.
 * @return Human-readable version or "absent"/"empty".
 */
std::string format_engine_version(const EngineVersionMetadata& version);

/**
 * Returns a stable display label for a uasset_metadata_state value.
 *
 * @param state Metadata state value.
 * @return Display label.
 */
std::string metadata_state_name(std::uint8_t state);

/**
 * Formats a metadata value together with its extraction state.
 *
 * @param state Metadata state value.
 * @param value Decoded value when present.
 * @return Display string such as "present value", "absent", or "unavailable".
 */
std::string format_state_value(std::uint8_t state, const std::string& value);

/**
 * Returns a display label for the file's package type.
 *
 * @param snapshot Package snapshot.
 * @return Package type label.
 */
std::string package_type_label(const PackageSnapshot& snapshot);

/**
 * Summarizes asset classes from marked asset exports or registry objects.
 *
 * @param snapshot Package snapshot.
 * @return Comma-separated class list or "not marked".
 */
std::string asset_class_summary(const PackageSnapshot& snapshot);

/**
 * Summarizes the primary asset information for the dashboard.
 *
 * @param snapshot Package snapshot.
 * @return Compact asset summary string.
 */
std::string asset_summary_text(const PackageSnapshot& snapshot);

/**
 * Returns "yes" or "no" for a boolean flag.
 *
 * @param value Boolean value.
 * @return Lowercase yes/no string.
 */
std::string yes_no(bool value);

/**
 * Returns a display label for diagnostic severity.
 *
 * @param severity Severity value.
 * @return "info", "warning", or "error".
 */
std::string severity_name(uasset_severity severity);

/**
 * Concatenates a label and value with aligned spacing for plain text output.
 *
 * @param label Field label.
 * @param value Field value.
 * @param label_width Desired label field width.
 * @return Aligned "label: value" string.
 */
std::string aligned_field(const std::string& label, const std::string& value,
                          std::size_t label_width);

/**
 * Returns the saved hash as lowercase hexadecimal, or empty when absent.
 *
 * @param info Package info snapshot.
 * @return Hexadecimal hash string.
 */
std::string saved_hash_hex(const uasset_package_info& info);

} // namespace cli
