#include "package_validation.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "package_script_span.h"
#include "package_util.h"
#include "properties.h"
#include "property_values.h"
#include "section_util.h"
#include "libuasset/libuasset_values.h"

namespace libuasset {

namespace {

/** Size of an int32 field in bytes. */
constexpr std::uint64_t kInt32Size = 4U;

/** Outer-chain graph color for unvisited nodes. */
constexpr std::uint8_t kColorUnvisited = 0U;

/** Outer-chain graph color for nodes on the current chain. */
constexpr std::uint8_t kColorVisiting = 1U;

/** Outer-chain graph color for fully validated nodes. */
constexpr std::uint8_t kColorVisited = 2U;

/** Sentinel FirstExportDependency value meaning no dependency entries. */
constexpr std::int32_t kNoExportDependency = -1;

/** Folds ASCII letters for case-insensitive object-name duplicate keys. */
std::string fold_object_name(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (char value : text) {
        result.push_back((value >= 'A' && value <= 'Z') ? static_cast<char>(value + ('a' - 'A'))
                                                        : value);
    }
    return result;
}

/** Resolves the class object's short name for one export's ClassIndex. */
ValueResult<std::string> resolve_class_object_name(const Package& package,
                                                   std::int32_t class_index) {
    if (class_index == 0) {
        return std::string("Class");
    }
    if (class_index > 0) {
        const std::int64_t index = static_cast<std::int64_t>(class_index) - 1;
        if (index < 0 || static_cast<std::size_t>(index) >= package.exports.entries().size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "ClassIndex is outside export table bounds",
                                              "export-table"));
        }
        return resolve_name_ref(package,
                                package.exports.entries()[static_cast<std::size_t>(index)]
                                    .object_name);
    }
    const std::int64_t index = -static_cast<std::int64_t>(class_index) - 1;
    if (index < 0 || static_cast<std::size_t>(index) >= package.imports.entries().size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ClassIndex is outside import table bounds",
                                          "export-table"));
    }
    return resolve_name_ref(
        package, package.imports.entries()[static_cast<std::size_t>(index)].object_name);
}

Status validate_outer_chains(const Package& package) {
    const std::size_t export_count = package.exports.entries().size();
    const std::size_t import_count = package.imports.entries().size();
    const std::size_t node_count = export_count + import_count;
    std::vector<std::uint8_t> colors(node_count, kColorUnvisited);

    for (std::size_t start = 0; start < node_count; ++start) {
        if (colors[start] == kColorVisited) {
            continue;
        }
        std::vector<std::size_t> path;
        std::size_t current = start;
        while (true) {
            if (current >= node_count) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Outer chain references an out-of-range package index", "object-graph"));
            }
            if (colors[current] == kColorVisiting) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Circular outer chain detected", "object-graph"));
            }
            if (colors[current] == kColorVisited) {
                break;
            }
            colors[current] = kColorVisiting;
            path.push_back(current);
            std::int32_t outer = 0;
            if (current < export_count) {
                outer = package.exports.entries()[current].outer_index;
            } else {
                outer = package.imports.entries()[current - export_count].outer_index;
            }
            if (outer == 0) {
                break;
            }
            if (outer > 0) {
                const std::int64_t index = static_cast<std::int64_t>(outer) - 1;
                if (index < 0 || static_cast<std::size_t>(index) >= export_count) {
                    return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                      "Outer index " + std::to_string(outer) +
                                                          " is outside export table bounds",
                                                      "object-graph"));
                }
                current = static_cast<std::size_t>(index);
            } else {
                const std::int64_t index = -static_cast<std::int64_t>(outer) - 1;
                if (index < 0 || static_cast<std::size_t>(index) >= import_count) {
                    return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                      "Outer index " + std::to_string(outer) +
                                                          " is outside import table bounds",
                                                      "object-graph"));
                }
                current = export_count + static_cast<std::size_t>(index);
            }
        }
        for (std::size_t node : path) {
            colors[node] = kColorVisited;
        }
    }
    return {};
}

} // namespace

Status validate_object_graph(Package& package) {
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());

    std::map<std::pair<std::int32_t, std::string>, std::size_t> seen_names;
    for (std::size_t index = 0; index < package.exports.entries().size(); ++index) {
        const ExportEntry& entry = package.exports.entries()[index];
        Status status = validate_package_index(entry.class_index, export_count, import_count,
                                               "export ClassIndex", 0);
        if (!status) {
            return status;
        }
        status = validate_package_index(entry.super_index, export_count, import_count,
                                        "export SuperIndex", 0);
        if (!status) {
            return status;
        }
        status = validate_package_index(entry.template_index, export_count, import_count,
                                        "export TemplateIndex", 0);
        if (!status) {
            return status;
        }
        status = validate_package_index(entry.outer_index, export_count, import_count,
                                        "export OuterIndex", 0);
        if (!status) {
            return status;
        }
        std::string name;
        ValueResult<std::string> resolved = resolve_name_ref(package, entry.object_name);
        if (resolved) {
            name = *resolved;
        }
        if (entry.class_index == 0) {
            // Specifications/07-Export-Table.md section 5: ClassIndex 0 is
            // valid only for the class object class itself (UClass / "Class").
            if (!object_paths_equal(name, "Class")) {
                package.diagnostics.warning(
                    ErrorCategory::malformed_structure,
                    "Export '" + name +
                        "' has ClassIndex 0 but does not resolve to the UClass object class "
                        "('Class'); valid only for the class object class itself",
                    "export-table");
            } else {
                package.diagnostics.info(
                    "Export has ClassIndex 0 for the UClass object class itself", "export-table");
            }
        }
        if (entry.super_index != 0) {
            if (entry.super_index == static_cast<std::int32_t>(index + 1U)) {
                package.diagnostics.warning(ErrorCategory::malformed_structure,
                                            "Export '" + name +
                                                "' SuperIndex references itself",
                                            "export-table");
            }
            ValueResult<std::string> class_name =
                resolve_class_object_name(package, entry.class_index);
            if (class_name &&
                (object_paths_equal(*class_name, "Object") ||
                 object_paths_equal(*class_name, "Package"))) {
                package.diagnostics.warning(
                    ErrorCategory::malformed_structure,
                    "Export '" + name + "' has SuperIndex " +
                        std::to_string(entry.super_index) + " but its resolved class '" +
                        *class_name + "' is not a struct/class export",
                    "export-table");
            }
        }
        const std::pair<std::int32_t, std::string> key(entry.outer_index, fold_object_name(name));
        if (seen_names.find(key) != seen_names.end()) {
            package.diagnostics.warning(ErrorCategory::malformed_structure,
                                        "Duplicate export object name '" + name +
                                            "' under the same outer index " +
                                            std::to_string(entry.outer_index),
                                        "export-table");
        } else {
            seen_names.emplace(key, index);
        }
    }
    for (std::size_t index = 0; index < package.imports.entries().size(); ++index) {
        const ImportEntry& entry = package.imports.entries()[index];
        Status status = validate_package_index(entry.outer_index, export_count, import_count,
                                               "import OuterIndex", 0);
        if (!status) {
            return status;
        }
    }
    return validate_outer_chains(package);
}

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
    const auto& exports = package.exports.entries();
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
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Preload dependency ranges for export indices " +
                    std::to_string(previous.export_index) + " and " +
                    std::to_string(current.export_index) + " overlap",
                "export-table"));
        }
    }
    return {};
}

Status validate_header_section_ranges(const Package& package) {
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
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                std::string(source.name) + " range is inverted", "header-sections", range.offset));
        }
        if (range.end == range.offset) {
            continue;
        }
        if (range.offset < package.summary.summary_end_offset || range.end > header_limit) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                std::string(source.name) + " range extends outside header section bounds",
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
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "thumbnail payload range extends outside header section bounds",
                "header-sections", range.offset));
        }
        intervals.push_back(NamedRange{"thumbnail payload", range.offset, range.end});
    }
    if (package.offset_table.present && package.offset_table.end_offset > package.offset_table.offset) {
        if (package.offset_table.offset < package.summary.summary_end_offset ||
            package.offset_table.end_offset > header_limit) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Primary offset table extends outside header section bounds", "header-sections",
                package.offset_table.offset));
        }
        intervals.push_back(NamedRange{"primary offset table", package.offset_table.offset,
                                       package.offset_table.end_offset});
    }
    if (package.summary.summary_end_offset > header_limit) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Summary extends beyond header section bounds",
                                          "header-sections"));
    }
    std::sort(intervals.begin(), intervals.end(), [](const NamedRange& left, const NamedRange& right) {
        if (left.offset != right.offset) {
            return left.offset < right.offset;
        }
        return left.end < right.end;
    });
    for (std::size_t index = 1; index < intervals.size(); ++index) {
        if (intervals[index].offset < intervals[index - 1].end &&
            intervals[index - 1].end > intervals[index - 1].offset) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                std::string("Header sections overlap: ") + intervals[index - 1].name + " and " +
                    intervals[index].name,
                "header-sections", intervals[index].offset));
        }
    }
    return {};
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
        if (const char* problem = export_script_span_error(
                stores_offsets, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset, size)) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Export " + std::to_string(index) + ": " + problem, "export-table"));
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
    if (count > static_cast<std::int32_t>(limits.max_section_entries)) {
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

/** Serialized canonical bytes of a GUID used as a duplicate-detection key. */
std::array<std::uint8_t, 16U> guid_bytes(const Guid& guid) noexcept {
    std::array<std::uint8_t, 16U> out{};
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0; word < 4U; ++word) {
        for (std::size_t byte = 0; byte < 4U; ++byte) {
            out[word * 4U + byte] =
                static_cast<std::uint8_t>((words[word] >> (byte * 8U)) & 0xFFU);
        }
    }
    return out;
}

/** Builds a conservative equality key for one decoded value node. */
std::string value_node_key(const DecodedPropertyValue& decoded, const DecodedValueNode& node) {
    std::string key;
    key.resize(8U);
    for (std::size_t byte = 0; byte < 4U; ++byte) {
        key[byte] = static_cast<char>((node.kind >> (byte * 8U)) & 0xFFU);
    }
    if (node.kind == LU_VALUE_BOOL) {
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

/** Finds and reports duplicate keys/elements inside decoded map/set nodes. */
void check_container_duplicates(Package& package, const DecodedPropertyValue& decoded,
                                std::uint32_t export_index, const TaggedPropertyTag& tag,
                                std::uint64_t script_start) {
    const std::string path = "export[" + std::to_string(export_index) + "]." + tag.name_text;
    const std::uint64_t wire_offset = script_start + tag.value_offset;
    for (std::uint32_t node_index = 0U; node_index < decoded.nodes.size(); ++node_index) {
        const DecodedValueNode& node = decoded.nodes[node_index];
        if (node.kind == LU_VALUE_SET) {
            std::set<std::string> seen_set;
            for (std::uint32_t child = node.first_child; child != UINT32_MAX;) {
                const DecodedValueNode& element = decoded.nodes[child];
                if (element.role == LU_VALUE_ROLE_SET_ELEMENT) {
                    const std::string key = value_node_key(decoded, element);
                    if (!seen_set.insert(key).second) {
                        package.diagnostics.add(Severity::warning,
                                                ErrorCategory::malformed_property,
                                                "Duplicate set element preserved in property '" +
                                                    tag.name_text + "'",
                                                "property-values", true, wire_offset, path);
                    }
                }
                child = element.next_sibling;
            }
        } else if (node.kind == LU_VALUE_MAP) {
            std::set<std::string> seen_keys;
            for (std::uint32_t child = node.first_child; child != UINT32_MAX;) {
                const DecodedValueNode& pair = decoded.nodes[child];
                if (pair.kind == LU_VALUE_MAP_PAIR && pair.role == LU_VALUE_ROLE_MAP_ENTRY &&
                    pair.first_child != UINT32_MAX) {
                    const DecodedValueNode& key_node = decoded.nodes[pair.first_child];
                    const std::string key = value_node_key(decoded, key_node);
                    if (!seen_keys.insert(key).second) {
                        package.diagnostics.add(Severity::warning,
                                                ErrorCategory::malformed_property,
                                                "Duplicate map key preserved in property '" +
                                                    tag.name_text + "'",
                                                "property-values", true, wire_offset, path);
                    }
                }
                child = pair.next_sibling;
            }
        }
    }
}

} // namespace

Status validate_semantic_property_constraints(Package& package, const ParseLimits& limits) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    std::map<std::array<std::uint8_t, 16U>, std::string> seen_property_guids;
    std::map<std::array<std::uint8_t, 16U>, std::string> seen_lazy_guids;
    std::uint64_t package_script_bytes = 0U;
    std::size_t package_decoded_tags = 0U;
    std::uint64_t package_decoded_bytes = 0U;
    const std::vector<ExportEntry>& exports = package.exports.entries();
    for (std::size_t export_index = 0U; export_index < exports.size(); ++export_index) {
        const ExportEntry& entry = exports[export_index];
        if (!entry.has_script_offsets || entry.script_serialization_start_offset < 0 ||
            entry.script_serialization_end_offset <= entry.script_serialization_start_offset) {
            continue;
        }
        bool script_validated = false;
        const std::uint64_t start = static_cast<std::uint64_t>(
            entry.script_serialization_start_offset);
        const std::uint64_t end = static_cast<std::uint64_t>(
            entry.script_serialization_end_offset);
        std::span<const std::uint8_t> payload;
        if (!package.get_export_payload(static_cast<std::uint32_t>(export_index), payload) ||
            end > payload.size()) {
            continue;
        }
        const std::span<const std::uint8_t> script = payload.subspan(
            static_cast<std::size_t>(start), static_cast<std::size_t>(end - start));
        const std::uint64_t script_size = static_cast<std::uint64_t>(script.size());
        if (script_size <= kMaxSemanticScriptBytes &&
            package_script_bytes <= kMaxSemanticScriptBytesPerPackage - script_size) {
            package_script_bytes += script_size;
            Diagnostics parse_diagnostics;
            ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
                script, true, versions, package.names, limits, parse_diagnostics,
                package.byte_swapped, false);
            if (parsed && parsed->consumed_size == script.size()) {
                script_validated = true;
                std::size_t decoded_tags = 0U;
                std::uint64_t decoded_bytes = 0U;
                for (const TaggedPropertyTag& tag : parsed->properties) {
                    if (tag.terminator) {
                        continue;
                    }
                    if (tag.has_property_guid && !tag.property_guid.is_zero()) {
                        const std::array<std::uint8_t, 16U> key = guid_bytes(tag.property_guid);
                        const std::string path =
                            "export[" + std::to_string(export_index) + "]." + tag.name_text;
                        if (seen_property_guids.find(key) != seen_property_guids.end()) {
                            package.diagnostics.add(
                                Severity::warning, ErrorCategory::malformed_property,
                                "Duplicate property GUID preserved for property '" + tag.name_text +
                                    "' (also used at " + seen_property_guids[key] + ")",
                                "property-values", true, start + tag.tag_offset, path);
                        } else {
                            seen_property_guids.emplace(key, path);
                        }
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
                    const std::span<const std::uint8_t> value = script.subspan(
                        static_cast<std::size_t>(tag.value_offset),
                        static_cast<std::size_t>(tag.value_size));
                    ValueResult<DecodedPropertyValue> decoded =
                        decode_tagged_property_value(package, tag, value, limits);
                    if (!decoded) {
                        if (decoded.error().category == ErrorCategory::malformed_property ||
                            decoded.error().category == ErrorCategory::schema_unresolved) {
                            const std::string path = "export[" +
                                                     std::to_string(export_index) + "]." +
                                                     tag.name_text;
                            package.diagnostics.add(
                                Severity::warning, ErrorCategory::malformed_property,
                                "Property value semantic decode failed (" +
                                    decoded.error().message + "); raw bytes preserved",
                                "property-values", true, start + tag.value_offset, path);
                        }
                        continue;
                    }
                    check_container_duplicates(package, *decoded,
                                               static_cast<std::uint32_t>(export_index), tag,
                                               start);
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
                    const std::array<std::uint8_t, 16U> key = guid_bytes(guid);
                    const std::string path =
                        "export[" + std::to_string(export_index) + "].lazy-guid";
                    if (seen_lazy_guids.find(key) != seen_lazy_guids.end()) {
                        package.diagnostics.add(
                            Severity::warning, ErrorCategory::malformed_property,
                            "Duplicate lazy-object GUID annotation preserved (also used at " +
                                seen_lazy_guids[key] + ")",
                            "object-graph", true, end, path);
                    } else {
                        seen_lazy_guids.emplace(key, path);
                    }
                }
            }
        }
    }
    return {};
}

} // namespace libuasset
