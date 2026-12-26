#pragma once

#include <cstdint>
#include <string>

namespace libuasset {

struct Package;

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

} // namespace libuasset
