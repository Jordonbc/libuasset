// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>

#include "package/package.h"
#include "property/properties.h"

namespace libuasset {

/**
 * Extraction state of one derived export metadata field.
 */
enum class ExportMetadataState : std::uint8_t {
    /** Field is known to be absent. */
    absent = 0,
    /** Field is present and decoded. */
    present = 1,
    /** Field requires an unsupported feature or layout. */
    unsupported = 2,
    /** Field could not be decoded because parsing or resolution failed. */
    unavailable = 3,
};

/**
 * Derived ParentClass and GeneratedClass metadata for one export.
 */
struct ExportClassMetadata {
    /** State of the ParentClass field. */
    ExportMetadataState parent_class_state = ExportMetadataState::absent;
    /** State of the GeneratedClass field. */
    ExportMetadataState generated_class_state = ExportMetadataState::absent;
    /** Resolved ParentClass object path when present. */
    std::string parent_class_path;
    /** Resolved GeneratedClass object path when present. */
    std::string generated_class_path;
};

/**
 * Extracts derived ParentClass and GeneratedClass metadata from an export.
 *
 * Validates the stored script span, parses the bounded tagged stream with an
 * exact None-terminated end, and resolves reference values through the package
 * tables. A missing export is reported as unavailable.
 *
 * @param package Package supplying tables, versions and export payloads.
 * @param export_index Zero-based export table index.
 * @return Derived states and optional resolved object paths.
 */
ExportClassMetadata extract_export_class_metadata(const Package& package,
                                                  std::uint32_t export_index);

/**
 * Parses one class tagged script stream and requires its None terminator.
 *
 * Trailing bytes after the terminator are left unconsumed; callers compare
 * consumed_size with their exact script range.
 *
 * @param package Package supplying versions, names, limits and byte order.
 * @param script_bytes Script bytes to parse.
 * @return Parsed stream or malformed_property when no None terminator ends it.
 */
ValueResult<TaggedPropertyStream>
parse_terminated_script_stream(const Package& package, std::span<const std::uint8_t> script_bytes);

/** Decoded lazy-object GUID marker framing. */
struct LazyObjectMarker {
    /** Offset immediately after the marker (bool32, optional 16-byte GUID). */
    std::uint64_t end_offset = 0U;
    /** True when the marker carries a nonzero GUID. */
    bool has_guid = false;
    /** GUID words in native host order; zero when absent. */
    std::array<std::uint32_t, 4> words{};
};

/** Caller-specific diagnostics for one lazy-object GUID marker reader. */
struct LazyMarkerMessages {
    /** Logical section recorded on malformed_property errors. */
    const char* section = "export-prefix";
    /** Message when the marker starts beyond the payload. */
    const char* beyond_payload = "Lazy GUID marker starts beyond export payload";
    /** Message when the bool32 marker is truncated or invalid. */
    const char* invalid_bool = "Missing or invalid 32-bit lazy GUID marker";
    /** Message when the optional 16-byte GUID is truncated. */
    const char* truncated_guid = "Truncated lazy GUID annotation";
    /** Message when the optional GUID is all zeros. */
    const char* zero_guid = "Lazy GUID annotation is zero";
    /** True when an out-of-range start offset is recorded on the error. */
    bool beyond_payload_has_offset = true;
};

/**
 * Reads and validates a lazy-object GUID marker at a payload offset.
 *
 * @param payload Export payload bytes.
 * @param offset Marker start offset within payload.
 * @param byte_swapped True for byte-swapped payload encoding.
 * @param messages Caller-specific diagnostic strings and section.
 * @return Marker framing or malformed_property with caller diagnostics.
 */
ValueResult<LazyObjectMarker> read_lazy_object_marker(std::span<const std::uint8_t> payload,
                                                      std::uint64_t offset, bool byte_swapped,
                                                      const LazyMarkerMessages& messages = {});

} // namespace libuasset
