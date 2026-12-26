#include "package/package_validation.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "blueprint/blueprint_reflected.h"
#include "core/versioning.h"
#include "format/section_util.h"
#include "package/package_script_span.h"
#include "package/package_section_validation.h"
#include "package/package_util.h"
#include "property/properties.h"
#include "property/property_values.h"
#include "validation/semantic_consistency_validation.h"
#include <libuasset/advanced/property/values.h>

namespace libuasset {

Status validate_import_entry_names(const NameTable& names, const ImportEntry& entry,
                                   const ParseLimits& limits) {
    const NameRef* refs[] = {&entry.class_package, &entry.class_name, &entry.object_name};
    for (const NameRef* ref : refs) {
        const Status status = names.validate_reference(*ref, limits);
        if (!status) {
            return status;
        }
    }
    return entry.has_package_name ? names.validate_reference(entry.package_name, limits) : Status{};
}

void raise_loaded_name_boundary(Package& package, std::uint32_t name_index) {
    if (!package.loaded_from_source || package.summary.names_referenced_from_export_data_count >
                                           static_cast<std::int32_t>(name_index)) {
        return;
    }
    package.summary.names_referenced_from_export_data_count = package.summary.name_count;
    package.modified = true;
}

void raise_loaded_name_boundary_to_end(Package& package) {
    raise_loaded_name_boundary(package, static_cast<std::uint32_t>(package.summary.name_count));
}

Status validate_loaded_append(const Package& package, std::size_t added_imports,
                              std::size_t added_exports) {
    if (!package.loaded_from_source || package.programmatic) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Loaded append requires a package loaded from source"));
    }
    if (package.summary.versions.legacy_file_version != -9 ||
        package.summary.versions.ue4 != ue4_version::kCorrectLicenseeFlag ||
        package.summary.versions.ue5 != ue5_version::kImportTypeHierarchies ||
        package.summary.versions.licensee != 0 || package.summary.package_flags != 0 ||
        package.original_export_offsets.size() != package.exports.entries().size() ||
        package.original_export_sizes.size() != package.exports.entries().size() ||
        package.export_payload_overrides.size() > package.exports.entries().size() ||
        package.summary.data_resource_offset < -1 || package.summary.data_resource_offset > 0 ||
        package.summary.legacy_unpacked.offset_table_offset != 0 || package.has_trailer ||
        package.summary.payload_toc_offset > 0 || package.bulk_region_override ||
        package.trailer_override || package.world_tile_modified ||
        (package.asset_registry.dependency.present &&
         package.registry_dep_range.offset != package.registry_main_range.end) ||
        (package.asset_registry.dependency.present &&
         (package.asset_registry.dependency.import_used_in_game.num_bits !=
              package.summary.import_count ||
          package.asset_registry.dependency.soft_package_used_in_game.num_bits !=
              package.summary.soft_package_references_count))) {
        return std::unexpected(make_error(
            ErrorCategory::preservation,
            "Loaded table append requires a stock canonical layout with no offset table, "
            "trailer, opaque tail, or relocated opaque section",
            "loaded-append"));
    }
    const std::int64_t old_bulk = package.summary.bulk_data_start_offset;
    const std::uint64_t end = package.end_tag_offset;
    if (old_bulk > 0 && static_cast<std::uint64_t>(old_bulk) != end) {
        return std::unexpected(
            make_error(ErrorCategory::preservation,
                       "Loaded table append refuses opaque bulk data or trailing bytes",
                       "loaded-append", end));
    }
    if (package.original_bytes.size() - end != sizeof(std::uint32_t)) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "Loaded table append refuses extra bytes after the "
                                          "package end tag",
                                          "loaded-append", end));
    }
    Package candidate = package;
    if (candidate.imports.entries().size() + added_imports >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        candidate.exports.entries().size() + added_exports >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Import/export table is full", "loaded-append"));
    }
    candidate.summary.import_count =
        static_cast<std::int32_t>(candidate.imports.entries().size() + added_imports);
    candidate.summary.export_count =
        static_cast<std::int32_t>(candidate.exports.entries().size() + added_exports);
    if (candidate.depends_map.present &&
        candidate.depends_map.export_dependencies.size() != candidate.exports.entries().size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Depends map count does not match ExportCount",
                                          "depends-map"));
    }
    return validate_object_graph(candidate);
}

namespace {

/** Size of an int32 field in bytes. */
constexpr std::uint64_t kInt32Size = 4U;

/** Sentinel FirstExportDependency value meaning no dependency entries. */
constexpr std::int32_t kNoExportDependency = -1;

} // namespace

Status validate_preload_dependencies(const Package& package) {
    const std::int64_t preload_size =
        static_cast<std::int64_t>(package.preload_dependencies.size());
    // Each nonempty category group belongs to exactly one export. Ignore empty
    // groups, which may point at the same cursor as another group.
    struct Range {
        std::int64_t begin;
        std::int64_t end;
        std::size_t export_index;
    };
    std::vector<Range> ranges;
    const std::vector<ExportEntry>& exports = package.exports.entries();
    for (std::size_t index = 0; index < exports.size(); ++index) {
        const ExportEntry& entry = exports[index];
        if (entry.first_export_dependency < kNoExportDependency ||
            entry.serialization_before_serialization_dependencies < 0 ||
            entry.create_before_serialization_dependencies < 0 ||
            entry.serialization_before_create_dependencies < 0 ||
            entry.create_before_create_dependencies < 0) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Export dependency counts contain an invalid negative value", "export-table"));
        }
        const std::int64_t total =
            static_cast<std::int64_t>(entry.serialization_before_serialization_dependencies) +
            static_cast<std::int64_t>(entry.create_before_serialization_dependencies) +
            static_cast<std::int64_t>(entry.serialization_before_create_dependencies) +
            static_cast<std::int64_t>(entry.create_before_create_dependencies);
        if (entry.first_export_dependency == kNoExportDependency) {
            if (total != 0) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Export has FirstExportDependency == -1 but nonzero dependency counts",
                    "export-table"));
            }
        } else {
            const std::int64_t first = entry.first_export_dependency;
            if (first < 0 || first > preload_size || total > preload_size - first) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Export dependency range exceeds preload dependency array", "export-table"));
            }
            if (total != 0) {
                ranges.push_back({first, first + total, index});
            }
        }
    }
    std::sort(ranges.begin(), ranges.end(), [](const Range& left, const Range& right) {
        return left.begin < right.begin ||
               (left.begin == right.begin && left.export_index < right.export_index);
    });
    for (std::size_t index = 1; index < ranges.size(); ++index) {
        const Range& previous = ranges[index - 1];
        const Range& current = ranges[index];
        if (current.begin < previous.end) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Preload dependency ranges for export indices " +
                                                  std::to_string(previous.export_index) + " and " +
                                                  std::to_string(current.export_index) + " overlap",
                                              "export-table"));
        }
    }
    return {};
}

Status validate_header_section_ranges(const Package& package,
                                      const OffsetTableValidationScope& scope) {
    struct NamedRange {
        const char* name;
        std::uint64_t offset;
        std::uint64_t end;
    };
    struct RangeSource {
        const char* name;
        const SectionRange* range;
    };
    const std::uint64_t header_limit =
        static_cast<std::uint64_t>(package.summary.total_header_size);
    const Status thumbnail_status = validate_thumbnail_section_structure(package.thumbnails);
    if (!thumbnail_status) {
        return thumbnail_status;
    }
    std::vector<NamedRange> intervals;
    std::vector<RangeSource> sources = {
        {"name table", &package.name_range},
        {"soft object paths", &package.soft_path_range},
        {"gatherable text", &package.gatherable_range},
        {"metadata", &package.metadata_range},
        {"import table", &package.import_range},
        {"export table", &package.export_range},
        {"depends map", &package.depends_range},
        {"soft package references", &package.soft_ref_range},
        {"searchable names", &package.searchable_range},
        {"import type hierarchies", &package.ith_range},
        {"thumbnail table", &package.thumbnail_table_range},
        {"asset registry", &package.registry_main_range},
        {"asset registry dependencies", &package.registry_dep_range},
        {"world tile info", &package.world_tile_range},
        {"preload dependencies", &package.preload_range},
    };
    for (const RangeSource& source : sources) {
        const SectionRange& range = *source.range;
        if (range.end < range.offset) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              std::string(source.name) + " range is inverted",
                                              "header-sections", range.offset));
        }
        if (range.end == range.offset) {
            continue;
        }
        if (range.offset < package.summary.summary_end_offset || range.end > header_limit) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              std::string(source.name) +
                                                  " range extends outside header section bounds",
                                              "header-sections", range.offset));
        }
        intervals.push_back(NamedRange{source.name, range.offset, range.end});
    }
    for (const SectionRange& range : package.thumbnail_payload_ranges) {
        if (range.end < range.offset) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "thumbnail payload range is inverted",
                                              "header-sections", range.offset));
        }
        if (range.end == range.offset) {
            continue;
        }
        if (range.offset < package.summary.summary_end_offset || range.end > header_limit) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "thumbnail payload range extends outside header section bounds",
                           "header-sections", range.offset));
        }
        intervals.push_back(NamedRange{"thumbnail payload", range.offset, range.end});
    }
    if (package.offset_table.present &&
        package.offset_table.end_offset > package.offset_table.offset) {
        if (package.offset_table.offset < package.summary.summary_end_offset ||
            package.offset_table.end_offset > header_limit) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "Primary offset table extends outside header section bounds",
                           "header-sections", package.offset_table.offset));
        }
        intervals.push_back(NamedRange{"primary offset table", package.offset_table.offset,
                                       package.offset_table.end_offset});
    }
    if (package.summary.summary_end_offset > header_limit) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Summary extends beyond header section bounds",
                                          "header-sections"));
    }
    std::sort(intervals.begin(), intervals.end(),
              [](const NamedRange& left, const NamedRange& right) {
                  if (left.offset != right.offset) {
                      return left.offset < right.offset;
                  }
                  return left.end < right.end;
              });
    for (std::size_t index = 1; index < intervals.size(); ++index) {
        if (intervals[index].offset < intervals[index - 1].end &&
            intervals[index - 1].end > intervals[index - 1].offset) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              std::string("Header sections overlap: ") +
                                                  intervals[index - 1].name + " and " +
                                                  intervals[index].name,
                                              "header-sections", intervals[index].offset));
        }
    }
    const Status table_physical_status = validate_offset_table_physical_ranges(package);
    if (!table_physical_status) {
        return table_physical_status;
    }
    return validate_offset_table_row_spans(package, scope);
}

Status validate_export_ranges(const Package& package, std::uint64_t file_size) {
    const std::uint64_t header_size = static_cast<std::uint64_t>(package.summary.total_header_size);
    const std::uint64_t bulk_start =
        package.summary.bulk_data_start_offset >= 0
            ? static_cast<std::uint64_t>(package.summary.bulk_data_start_offset)
            : 0;
    const std::uint64_t package_data_end = package.end_tag_offset;
    if (header_size > package_data_end) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "TotalHeaderSize exceeds package data end", "summary"));
    }
    if (package_data_end > file_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package data end exceeds file size", "summary"));
    }
    if (bulk_start != 0) {
        if (bulk_start < header_size || bulk_start > package_data_end || bulk_start > file_size) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "BulkDataStartOffset is inconsistent with "
                                              "the package layout",
                                              "summary"));
        }
    }
    struct Range {
        std::uint64_t offset;
        std::uint64_t end;
        std::size_t index;
    };
    std::vector<Range> ranges;
    ranges.reserve(package.exports.entries().size());
    for (std::size_t index = 0; index < package.exports.entries().size(); ++index) {
        const ExportEntry& entry = package.exports.entries()[index];
        if (entry.serial_size < 0 || entry.serial_offset < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Export " + std::to_string(index) +
                                                  " has negative SerialSize/SerialOffset",
                                              "export-table"));
        }
        const std::uint64_t offset = static_cast<std::uint64_t>(entry.serial_offset);
        const std::uint64_t size = static_cast<std::uint64_t>(entry.serial_size);
        if (offset < header_size) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Export " + std::to_string(index) +
                                                  " payload overlaps the package header",
                                              "export-table", offset));
        }
        if (size > package_data_end - std::min(offset, package_data_end) ||
            offset > package_data_end) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "Export " + std::to_string(index) + " payload exceeds package bounds",
                           "export-table", offset));
        }
        const std::uint64_t end = offset + size;
        if (bulk_start != 0 && end > bulk_start) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Export " + std::to_string(index) +
                                                  " payload overlaps the bulk data region",
                                              "export-table", offset));
        }
        const bool stores_offsets =
            package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset);
        if (const char* problem =
                export_script_span_error(stores_offsets, entry.script_serialization_start_offset,
                                         entry.script_serialization_end_offset, size)) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Export " + std::to_string(index) + ": " + problem,
                                              "export-table"));
        }
        if (size > 0) {
            ranges.push_back(Range{offset, end, index});
        }
    }
    std::sort(ranges.begin(), ranges.end(), [](const Range& left, const Range& right) {
        if (left.offset != right.offset) {
            return left.offset < right.offset;
        }
        return left.end < right.end;
    });
    std::uint64_t max_end = 0;
    std::size_t max_end_index = 0;
    for (std::size_t index = 0; index < ranges.size(); ++index) {
        if (ranges[index].end < ranges[index].offset) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Export range overflow", "export-table"));
        }
        if (index > 0 && ranges[index].offset < max_end) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Export payloads overlap (exports " +
                                                  std::to_string(max_end_index) + " and " +
                                                  std::to_string(ranges[index].index) + ")",
                                              "export-table", ranges[index].offset));
        }
        if (ranges[index].end > max_end) {
            max_end = ranges[index].end;
            max_end_index = ranges[index].index;
        }
    }
    return {};
}

Status load_preload_dependencies(Package& package, BinaryReader& reader, std::uint64_t header_limit,
                                 const ParseLimits& limits) {
    const std::int32_t count = package.summary.preload_dependency_count;
    if (count <= 0) {
        package.preload_dependencies.clear();
        return {};
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "PreloadDependencyCount exceeds configured limit",
                                          "preload-dependencies"));
    }
    const std::uint64_t offset =
        static_cast<std::uint64_t>(package.summary.preload_dependency_offset);
    const std::uint64_t byte_count = static_cast<std::uint64_t>(count) * kInt32Size;
    if (offset == 0 || offset > header_limit || byte_count > header_limit - offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Preload dependency array is outside header bounds",
                                          "preload-dependencies", offset));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, offset, header_limit, "preload-dependencies", byte_count, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    package.preload_dependencies.resize(static_cast<std::size_t>(count));
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    for (std::int32_t& dependency : package.preload_dependencies) {
        Status status = section_reader.read_i32(dependency);
        if (!status) {
            return status;
        }
        status =
            validate_package_index(dependency, export_count, import_count, "preload dependency",
                                   section_reader.position() - kInt32Size);
        if (!status) {
            return status;
        }
    }
    package.preload_range = SectionRange{offset, offset + byte_count, true};
    return {};
}

namespace {

/** Conservative bounds keeping load-time semantic validation cheap. */
constexpr std::uint64_t kMaxSemanticScriptBytes = 256U * 1024U;
constexpr std::size_t kMaxSemanticValueTagsPerStream = 256U;
constexpr std::uint64_t kMaxSemanticDecodedValueBytes = 64U * 1024U;
constexpr std::uint64_t kMaxSemanticScriptBytesPerPackage = 4U * 1024U * 1024U;
constexpr std::size_t kMaxSemanticValueTagsPerPackage = 4096U;
constexpr std::uint64_t kMaxSemanticDecodedValueBytesPerPackage = 4U * 1024U * 1024U;
constexpr std::uint32_t kClassDefaultObjectFlag = 0x00000010U;
/** Default ArrayIndex used when a property tag omits the optional field. */
constexpr std::int32_t kDefaultPropertyArrayIndex = 0;
/** Field identity of a serialized property tag, independent of array slot. */
struct PropertyFieldIdentity {
    /** Name table index of the property name. */
    std::int32_t name_index = 0;
    /** FName instance number of the property name. */
    std::int32_t name_number = 0;
    /** Returns true when both name components match. */
    bool operator==(const PropertyFieldIdentity& other) const noexcept = default;
};
/** Serialized property slot identity: field plus static array index. */
struct PropertySlotIdentity {
    /** Property field identity. */
    PropertyFieldIdentity field;
    /** Effective static array index (zero when the tag omits ArrayIndex). */
    std::int32_t array_index = kDefaultPropertyArrayIndex;
    /** Orders slots deterministically by field name and array index. */
    bool operator<(const PropertySlotIdentity& other) const noexcept {
        if (field.name_index != other.field.name_index) {
            return field.name_index < other.field.name_index;
        }
        if (field.name_number != other.field.name_number) {
            return field.name_number < other.field.name_number;
        }
        return array_index < other.array_index;
    }
};
/** Returns the export-local property path for a parsed tag. */
std::string property_tag_path(std::size_t export_index, const TaggedPropertyTag& tag) {
    return "export[" + std::to_string(export_index) + "]." + tag.name_text;
}

/** Returns the effective static array index for a parsed tag. */
std::int32_t effective_array_index(const TaggedPropertyTag& tag) noexcept {
    return tag.has_array_index ? tag.array_index : kDefaultPropertyArrayIndex;
}

/** Builds a conservative equality key for one decoded value node. */
std::string value_node_key(const DecodedPropertyValue& decoded, const DecodedValueNode& node) {
    std::string key;
    key.resize(8U);
    for (std::size_t byte = 0; byte < 4U; ++byte) {
        key[byte] = static_cast<char>((node.kind >> (byte * 8U)) & 0xFFU);
    }
    if (node.kind == UASSET_VALUE_BOOL) {
        key.push_back(static_cast<char>(node.boolean));
        return key;
    }
    if (node.value_offset <= decoded.value_bytes.size() &&
        node.value_size <= decoded.value_bytes.size() - node.value_offset) {
        key.append(reinterpret_cast<const char*>(decoded.value_bytes.data() + node.value_offset),
                   static_cast<std::size_t>(node.value_size));
    }
    return key;
}

/**
 * Records one semantic property anomaly through the shared validation policy.
 *
 * Lenient mode publishes a warning, strict mode returns a structured
 * no_output error, and suppress mode retains the warning internally for later
 * strict or lenient layered reports.
 */
Status record_property_anomaly(Package& package, ValidationMode mode, const char* section,
                               ErrorCategory category, std::string message, bool has_offset,
                               std::uint64_t offset, std::string path, std::string limit) {
    Diagnostic diagnostic;
    diagnostic.severity = Severity::warning;
    diagnostic.category = category;
    diagnostic.message = std::move(message);
    diagnostic.section = section;
    diagnostic.has_offset = has_offset;
    diagnostic.offset = offset;
    diagnostic.path = std::move(path);
    diagnostic.limit = std::move(limit);
    return retain_semantic_warning(package, mode, std::move(diagnostic));
}

/** Finds and reports duplicate keys/elements inside decoded map/set nodes. */
Status check_container_duplicates(Package& package, ValidationMode mode,
                                  const DecodedPropertyValue& decoded, std::uint32_t export_index,
                                  const TaggedPropertyTag& tag, std::uint64_t script_start) {
    const std::string path = "export[" + std::to_string(export_index) + "]." + tag.name_text;
    const std::uint64_t wire_offset = script_start + tag.value_offset;
    for (std::uint32_t node_index = 0U; node_index < decoded.nodes.size(); ++node_index) {
        const DecodedValueNode& node = decoded.nodes[node_index];
        if (node.kind == UASSET_VALUE_SET) {
            std::set<std::string> seen_set;
            for (std::uint32_t child = node.first_child; child != UINT32_MAX;) {
                const DecodedValueNode& element = decoded.nodes[child];
                if (element.role == UASSET_VALUE_ROLE_SET_ELEMENT) {
                    const std::string key = value_node_key(decoded, element);
                    if (!seen_set.insert(key).second) {
                        const Status status = record_property_anomaly(
                            package, mode, "property-values", ErrorCategory::malformed_property,
                            "Duplicate set element preserved in property '" + tag.name_text + "'",
                            true, wire_offset, path, "unique-set-element");
                        if (!status) {
                            return status;
                        }
                    }
                }
                child = element.next_sibling;
            }
        } else if (node.kind == UASSET_VALUE_MAP) {
            std::set<std::string> seen_keys;
            for (std::uint32_t child = node.first_child; child != UINT32_MAX;) {
                const DecodedValueNode& pair = decoded.nodes[child];
                if (pair.kind == UASSET_VALUE_MAP_PAIR && pair.role == UASSET_VALUE_ROLE_MAP_ENTRY &&
                    pair.first_child != UINT32_MAX) {
                    const DecodedValueNode& key_node = decoded.nodes[pair.first_child];
                    const std::string key = value_node_key(decoded, key_node);
                    if (!seen_keys.insert(key).second) {
                        const Status status = record_property_anomaly(
                            package, mode, "property-values", ErrorCategory::malformed_property,
                            "Duplicate map key preserved in property '" + tag.name_text + "'", true,
                            wire_offset, path, "unique-map-key");
                        if (!status) {
                            return status;
                        }
                    }
                }
                child = pair.next_sibling;
            }
        }
    }
    return {};
}

} // namespace

Status validate_strict_data_resource_offset(const PackageSummary& summary) {
    if (summary.data_resource_offset < 0) {
        return {};
    }
    Error error = make_error(
        ErrorCategory::unsupported_cooked,
        "DataResourceOffset is non-negative (" + std::to_string(summary.data_resource_offset) +
            "), indicating a cooked-only data resource table; strict validation requires the "
            "-1 absent sentinel",
        "summary");
    error.path = "summary.DataResourceOffset";
    error.limit = "strict-required=-1";
    if (summary.summary_end_offset >= kInt32Size) {
        error.offset = summary.summary_end_offset - kInt32Size;
        error.has_offset = true;
    }
    return std::unexpected(std::move(error));
}

Status validate_semantic_property_constraints(Package& package, const ParseLimits& limits,
                                              ValidationMode mode) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    std::map<std::size_t, PropertySchemaEvidence> schema_by_owner;
    std::vector<PropertyGuidObservation> guid_observations;
    std::map<std::array<std::uint8_t, 16U>, std::string> seen_lazy_guids;
    std::uint64_t package_script_bytes = 0U;
    std::size_t package_decoded_tags = 0U;
    std::uint64_t package_decoded_bytes = 0U;
    const std::vector<ExportEntry>& exports = package.exports.entries();
    for (std::size_t export_index = 0U; export_index < exports.size(); ++export_index) {
        const ExportEntry& entry = exports[export_index];
        const std::optional<std::size_t> schema_owner =
            generated_class_schema_owner(package, export_index);
        const bool owns_schema = schema_owner.has_value() && *schema_owner == export_index;
        if (!entry.has_script_offsets || entry.script_serialization_start_offset < 0 ||
            entry.script_serialization_end_offset <= entry.script_serialization_start_offset) {
            continue;
        }
        bool script_validated = false;
        const std::uint64_t start =
            static_cast<std::uint64_t>(entry.script_serialization_start_offset);
        const std::uint64_t end = static_cast<std::uint64_t>(entry.script_serialization_end_offset);
        std::span<const std::uint8_t> payload;
        if (!package.get_export_payload(static_cast<std::uint32_t>(export_index), payload) ||
            end > payload.size()) {
            continue;
        }
        const std::span<const std::uint8_t> script =
            payload.subspan(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start));
        const std::uint64_t script_size = static_cast<std::uint64_t>(script.size());
        if (script_size <= kMaxSemanticScriptBytes &&
            package_script_bytes <= kMaxSemanticScriptBytesPerPackage - script_size) {
            package_script_bytes += script_size;
            Diagnostics parse_diagnostics;
            ValueResult<TaggedPropertyStream> parsed =
                parse_tagged_property_stream(script, true, versions, package.names, limits,
                                             parse_diagnostics, package.byte_swapped, false);
            if (parsed && parsed->consumed_size == script.size()) {
                script_validated = true;
                std::size_t decoded_tags = 0U;
                std::uint64_t decoded_bytes = 0U;
                std::set<PropertySlotIdentity> seen_slots;
                for (const TaggedPropertyTag& tag : parsed->properties) {
                    if (tag.terminator) {
                        continue;
                    }
                    const std::string path = property_tag_path(export_index, tag);
                    const PropertyFieldIdentity field{tag.name.index, tag.name.number};
                    const PropertySlotIdentity slot{field, effective_array_index(tag)};
                    if (!seen_slots.insert(slot).second) {
                        const Status status = record_property_anomaly(
                            package, mode, "property-values", ErrorCategory::malformed_property,
                            "Duplicate serialized property slot preserved for property '" +
                                tag.name_text + "' array index " + std::to_string(slot.array_index),
                            true, start + tag.tag_offset, path, "unique-property-slot");
                        if (!status) {
                            return status;
                        }
                    }
                    if (tag.has_property_guid && !tag.property_guid.is_zero() &&
                        schema_owner.has_value()) {
                        PropertyGuidObservation observation;
                        observation.owner_class = schema_owner;
                        observation.guid_key = serialized_guid_bytes(tag.property_guid);
                        observation.field_key = fold_property_field_name(tag.name_text);
                        observation.name_text = tag.name_text;
                        observation.path = path;
                        observation.offset = start + tag.tag_offset;
                        guid_observations.push_back(std::move(observation));
                    }
                    if (!tag.has_value_bytes || tag.value_offset > script.size() ||
                        tag.value_size > script.size() - tag.value_offset) {
                        continue;
                    }
                    // Bound per-open semantic value decoding so hostile or huge
                    // streams cannot make package opening quadratic/slow.
                    if (decoded_tags >= kMaxSemanticValueTagsPerStream ||
                        decoded_bytes > kMaxSemanticDecodedValueBytes ||
                        tag.value_size > kMaxSemanticDecodedValueBytes - decoded_bytes ||
                        package_decoded_tags >= kMaxSemanticValueTagsPerPackage ||
                        package_decoded_bytes > kMaxSemanticDecodedValueBytesPerPackage ||
                        tag.value_size >
                            kMaxSemanticDecodedValueBytesPerPackage - package_decoded_bytes) {
                        continue;
                    }
                    ++decoded_tags;
                    ++package_decoded_tags;
                    decoded_bytes += tag.value_size;
                    package_decoded_bytes += tag.value_size;
                    const std::span<const std::uint8_t> value =
                        script.subspan(static_cast<std::size_t>(tag.value_offset),
                                       static_cast<std::size_t>(tag.value_size));
                    ValueResult<DecodedPropertyValue> decoded =
                        decode_tagged_property_value(package, tag, value, limits);
                    if (!decoded) {
                        if (decoded.error().category == ErrorCategory::malformed_property ||
                            decoded.error().category == ErrorCategory::schema_unresolved) {
                            const Status status = record_property_anomaly(
                                package, mode, "property-values", ErrorCategory::malformed_property,
                                "Property value semantic decode failed (" +
                                    decoded.error().message + "); raw bytes preserved",
                                true, start + tag.value_offset, path, "semantic-decode");
                            if (!status) {
                                return status;
                            }
                        }
                        continue;
                    }
                    if (owns_schema && tag.name_text == "PropertyGuids" &&
                        tag.root_type_name == "MapProperty") {
                        PropertySchemaEvidence& schema = schema_by_owner[export_index];
                        const Status schema_status = collect_property_schema_map(
                            package, mode, path, start + tag.tag_offset, *decoded, schema);
                        if (!schema_status) {
                            return schema_status;
                        }
                    }
                    const Status duplicate_status = check_container_duplicates(
                        package, mode, *decoded, static_cast<std::uint32_t>(export_index), tag,
                        start);
                    if (!duplicate_status) {
                        return duplicate_status;
                    }
                }
            }
        }
        // Lazy-object GUID annotation follows the script range when present.
        // Class default objects omit the marker entirely.
        const bool is_cdo = (entry.object_flags & kClassDefaultObjectFlag) != 0U;
        if (script_validated && !is_cdo && end + 4U <= payload.size()) {
            BinaryReader marker_reader(payload.subspan(static_cast<std::size_t>(end)),
                                       package.byte_swapped);
            bool has_guid = false;
            if (marker_reader.read_bool32(has_guid) && has_guid) {
                Guid guid;
                if (marker_reader.read_guid(guid) && !guid.is_zero()) {
                    const std::array<std::uint8_t, 16U> key = serialized_guid_bytes(guid);
                    const std::string path =
                        "export[" + std::to_string(export_index) + "].lazy-guid";
                    if (seen_lazy_guids.find(key) != seen_lazy_guids.end()) {
                        const Status status = record_property_anomaly(
                            package, mode, "object-graph", ErrorCategory::malformed_property,
                            "Duplicate lazy-object GUID annotation preserved (also used at " +
                                seen_lazy_guids[key] + ")",
                            true, end, path, "unique-lazy-guid");
                        if (!status) {
                            return status;
                        }
                    } else {
                        seen_lazy_guids.emplace(key, path);
                    }
                }
            }
        }
    }
    return validate_property_guid_observations(package, mode, schema_by_owner, guid_observations);
}

} // namespace libuasset
