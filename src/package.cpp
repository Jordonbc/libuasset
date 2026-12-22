#include "package.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "blake3.h"
#include "section_util.h"

namespace libuasset {

namespace {

std::string lowercase_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (char value : text) {
        result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(value))));
    }
    return result;
}

bool ends_with_ci(std::string_view text, std::string_view suffix) {
    if (suffix.size() > text.size()) {
        return false;
    }
    return lowercase_ascii(text.substr(text.size() - suffix.size())) ==
           lowercase_ascii(suffix);
}

Error add_source_context(Error error, const std::string& source_name) {
    if (!source_name.empty()) {
        error.message = source_name + ": " + error.message;
    }
    if (error.category == ErrorCategory::unsupported_cooked ||
        error.category == ErrorCategory::unsupported_segment ||
        error.category == ErrorCategory::unsupported_unversioned ||
        error.category == ErrorCategory::unsupported_container ||
        error.category == ErrorCategory::unsupported_text_format ||
        error.category == ErrorCategory::unsupported_version ||
        error.category == ErrorCategory::unsupported_compression ||
        error.category == ErrorCategory::hash_mismatch ||
        error.category == ErrorCategory::preservation) {
        error.message += " (no output or partial modification was produced)";
    }
    return error;
}

Status validate_outer_chains(const Package& package) {
    const std::size_t export_count = package.exports.entries().size();
    const std::size_t import_count = package.imports.entries().size();
    const std::size_t node_count = export_count + import_count;
    // 0 = unvisited, 1 = visiting, 2 = done.
    std::vector<std::uint8_t> colors(node_count, 0);

    for (std::size_t start = 0; start < node_count; ++start) {
        if (colors[start] == 2) {
            continue;
        }
        std::vector<std::size_t> path;
        std::size_t current = start;
        while (true) {
            if (current >= node_count) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure,
                               "Outer chain references an out-of-range package index",
                               "object-graph"));
            }
            if (colors[current] == 1) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Circular outer chain detected", "object-graph"));
            }
            if (colors[current] == 2) {
                break;
            }
            colors[current] = 1;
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
                    return std::unexpected(make_error(
                        ErrorCategory::malformed_structure,
                        "Outer index " + std::to_string(outer) +
                            " is outside export table bounds",
                        "object-graph"));
                }
                current = static_cast<std::size_t>(index);
            } else {
                const std::int64_t index = -static_cast<std::int64_t>(outer) - 1;
                if (index < 0 || static_cast<std::size_t>(index) >= import_count) {
                    return std::unexpected(make_error(
                        ErrorCategory::malformed_structure,
                        "Outer index " + std::to_string(outer) +
                            " is outside import table bounds",
                        "object-graph"));
                }
                current = export_count + static_cast<std::size_t>(index);
            }
        }
        for (std::size_t node : path) {
            colors[node] = 2;
        }
    }
    return {};
}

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
        if (entry.class_index == 0) {
            package.diagnostics.info(
                "Export has ClassIndex 0; valid only when the object is itself a UClass object",
                "export-table");
        }
        std::string name;
        ValueResult<std::string> resolved =
            resolve_name_ref(package, entry.object_name);
        if (resolved) {
            name = *resolved;
        }
        const std::pair<std::int32_t, std::string> key(entry.outer_index, name);
        if (seen_names.find(key) != seen_names.end()) {
            package.diagnostics.warning(
                ErrorCategory::malformed_structure,
                "Duplicate export object name '" + name + "' under the same outer index " +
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
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    const std::int64_t preload_size =
        static_cast<std::int64_t>(package.preload_dependencies.size());
    for (std::size_t index = 0; index < package.exports.entries().size(); ++index) {
        const ExportEntry& entry = package.exports.entries()[index];
        if (entry.first_export_dependency < -1 ||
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
        if (entry.first_export_dependency == -1) {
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
        }
        (void)index;
        (void)export_count;
        (void)import_count;
    }
    return {};
}

Status validate_export_ranges(const Package& package, std::uint64_t file_size) {
    const std::uint64_t header_size = static_cast<std::uint64_t>(package.summary.total_header_size);
    const std::uint64_t bulk_start = package.summary.bulk_data_start_offset >= 0
                                         ? static_cast<std::uint64_t>(
                                               package.summary.bulk_data_start_offset)
                                         : 0;
    const std::uint64_t package_data_end = package.end_tag_offset;
    if (header_size > package_data_end) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "TotalHeaderSize exceeds package data end",
                                          "summary"));
    }
    if (bulk_start != 0) {
        if (bulk_start < header_size || bulk_start > package_data_end ||
            bulk_start > file_size) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure, "BulkDataStartOffset is inconsistent with "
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
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Export " + std::to_string(index) + " has negative SerialSize/SerialOffset",
                "export-table"));
        }
        const std::uint64_t offset = static_cast<std::uint64_t>(entry.serial_offset);
        const std::uint64_t size = static_cast<std::uint64_t>(entry.serial_size);
        if (offset < header_size) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Export " + std::to_string(index) + " payload overlaps the package header",
                "export-table", offset));
        }
        if (size > package_data_end - std::min(offset, package_data_end) ||
            offset > package_data_end) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Export " + std::to_string(index) + " payload exceeds package bounds",
                "export-table", offset));
        }
        const std::uint64_t end = offset + size;
        if (bulk_start != 0 && end > bulk_start) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Export " + std::to_string(index) + " payload overlaps the bulk data region",
                "export-table", offset));
        }
        if (entry.has_script_offsets) {
            if (entry.script_serialization_start_offset < 0 ||
                entry.script_serialization_end_offset < 0) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Export " + std::to_string(index) + " has negative script offsets",
                    "export-table"));
            }
            const std::int64_t start = entry.script_serialization_start_offset;
            const std::int64_t finish = entry.script_serialization_end_offset;
            if (!(start == 0 && finish == 0) &&
                !(start <= finish && finish <= entry.serial_size)) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Export " + std::to_string(index) +
                        " script offsets violate 0 <= Start <= End <= SerialSize",
                    "export-table"));
            }
        }
        if (size > 0 || offset != 0) {
            ranges.push_back(Range{offset, end, index});
        }
    }
    std::sort(ranges.begin(), ranges.end(), [](const Range& left, const Range& right) {
        if (left.offset != right.offset) {
            return left.offset < right.offset;
        }
        return left.end < right.end;
    });
    for (std::size_t index = 0; index < ranges.size(); ++index) {
        if (ranges[index].end < ranges[index].offset) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Export range overflow", "export-table"));
        }
        if (index > 0 && ranges[index].offset < ranges[index - 1].end &&
            ranges[index].end > ranges[index].offset) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Export payloads overlap (exports " + std::to_string(ranges[index - 1].index) +
                    " and " + std::to_string(ranges[index].index) + ")",
                "export-table", ranges[index].offset));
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
    const std::uint64_t offset = static_cast<std::uint64_t>(package.summary.preload_dependency_offset);
    const std::uint64_t byte_count = static_cast<std::uint64_t>(count) * 4U;
    if (offset == 0 || offset > header_limit || byte_count > header_limit - offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Preload dependency array is outside header bounds",
                                          "preload-dependencies", offset));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(reader, offset, header_limit,
                                                    "preload-dependencies", byte_count,
                                                    section_reader);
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
        status = validate_package_index(dependency, export_count, import_count,
                                        "preload dependency", section_reader.position() - 4);
        if (!status) {
            return status;
        }
    }
    package.preload_range = SectionRange{offset, offset + byte_count, true};
    return {};
}

bool is_all_zero(std::span<const std::uint8_t> bytes) noexcept {
    for (std::uint8_t byte : bytes) {
        if (byte != 0) {
            return false;
        }
    }
    return true;
}

} // namespace

bool Package::get_export_payload(std::uint32_t export_index,
                                 std::span<const std::uint8_t>& out) const noexcept {
    if (static_cast<std::size_t>(export_index) >= exports.entries().size()) {
        return false;
    }
    if (export_index < export_payload_overrides.size() &&
        export_payload_overrides[export_index].has_value()) {
        const std::vector<std::uint8_t>& bytes = *export_payload_overrides[export_index];
        out = std::span<const std::uint8_t>(bytes.data(), bytes.size());
        return true;
    }
    const ExportEntry& entry = exports.entries()[export_index];
    if (!loaded_from_source || entry.serial_offset < 0 || entry.serial_size < 0) {
        out = {};
        return false;
    }
    const std::uint64_t offset = static_cast<std::uint64_t>(entry.serial_offset);
    const std::uint64_t size = static_cast<std::uint64_t>(entry.serial_size);
    if (offset > original_bytes.size() || size > original_bytes.size() - offset) {
        out = {};
        return false;
    }
    out = std::span<const std::uint8_t>(original_bytes.data() + offset,
                                        static_cast<std::size_t>(size));
    return true;
}

Status Package::set_export_payload(std::uint32_t export_index,
                                   std::span<const std::uint8_t> bytes,
                                   std::int64_t script_start, std::int64_t script_end) {
    if (export_index >= exports.entries().size()) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Export index " + std::to_string(export_index) +
                                              " is out of range"));
    }
    ExportEntry& entry = exports.entries()[export_index];
    if (script_start < 0 || script_end < 0) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Script serialization offsets cannot be negative"));
    }
    if (entry.has_script_offsets) {
        const bool empty = script_start == 0 && script_end == 0;
        if (!empty &&
            !(script_start <= script_end &&
              script_end <= static_cast<std::int64_t>(bytes.size()))) {
            return std::unexpected(make_error(
                ErrorCategory::invalid_argument,
                "Script serialization offsets must satisfy 0 <= start <= end <= payload size"));
        }
        entry.script_serialization_start_offset = script_start;
        entry.script_serialization_end_offset = script_end;
    } else if (script_start != 0 || script_end != 0) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "Package version does not serialize export script offsets; both must be 0"));
    }
    if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export payload is too large"));
    }
    if (export_payload_overrides.size() < exports.entries().size()) {
        export_payload_overrides.resize(exports.entries().size());
    }
    std::vector<std::uint8_t> stored(bytes.begin(), bytes.end());
    export_payload_overrides[export_index] = std::move(stored);
    entry.serial_size = static_cast<std::int64_t>(bytes.size());
    modified = true;
    return {};
}

Status Package::set_package_flags(std::uint32_t flags) {
    if ((flags & package_flags::kUnversionedProperties) != 0U) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_unversioned,
                       "Cannot set PKG_UnversionedProperties on a supported package"));
    }
    const std::uint32_t forbidden =
        flags & (package_flags::kCooked | package_flags::kFilterEditorOnly |
                 package_flags::kLoadUncooked | package_flags::kCookGenerated);
    if (forbidden != 0U) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_cooked,
                       "Cannot set cooked/filtered package flags on a supported package"));
    }
    summary.package_flags = flags;
    modified = true;
    return {};
}

Status Package::add_name(std::string_view utf8, std::uint32_t& out_index) {
    if (!programmatic) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Adding name table entries to a loaded package is not supported without full index "
            "remapping of opaque export data"));
    }
    ValueResult<FString> parsed = FString::from_utf8(utf8);
    if (!parsed) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Name is not valid UTF-8: " + parsed.error().message));
    }
    const std::string utf8_text = parsed->to_utf8();
    for (std::size_t index = 0; index < names.entries().size(); ++index) {
        const NameEntry& entry = names.entries()[index];
        if (entry.name.to_utf8() == utf8_text && entry.name.is_wide() == parsed->is_wide()) {
            out_index = static_cast<std::uint32_t>(index);
            return {};
        }
    }
    if (names.entries().size() >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument, "Name table is full"));
    }
    NameEntry entry;
    entry.name = std::move(*parsed);
    const std::uint32_t index = static_cast<std::uint32_t>(names.entries().size());
    names.entries().push_back(std::move(entry));
    summary.name_count = static_cast<std::int32_t>(names.entries().size());
    out_index = index;
    return {};
}

Status Package::add_import(const ImportEntry& entry, std::uint32_t& out_index) {
    if (!programmatic) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Adding import entries to a loaded package is not supported without full index "
            "remapping of opaque export data"));
    }
    Status status = names.validate_reference(entry.class_package, ParseLimits{});
    if (!status) {
        return status;
    }
    status = names.validate_reference(entry.class_name, ParseLimits{});
    if (!status) {
        return status;
    }
    status = names.validate_reference(entry.object_name, ParseLimits{});
    if (!status) {
        return status;
    }
    if (entry.has_package_name) {
        status = names.validate_reference(entry.package_name, ParseLimits{});
        if (!status) {
            return status;
        }
    }
    if (imports.entries().size() >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument, "Import table is full"));
    }
    const std::uint32_t index = static_cast<std::uint32_t>(imports.entries().size());
    imports.entries().push_back(entry);
    summary.import_count = static_cast<std::int32_t>(imports.entries().size());
    out_index = index;
    return {};
}

Status Package::add_export(const ExportEntry& entry, std::span<const std::uint8_t> payload,
                           std::uint32_t& out_index) {
    if (!programmatic) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Adding export entries to a loaded package is not supported without full index "
            "remapping of opaque export data"));
    }
    Status status = names.validate_reference(entry.object_name, ParseLimits{});
    if (!status) {
        return status;
    }
    if (entry.has_script_offsets) {
        const bool empty =
            entry.script_serialization_start_offset == 0 &&
            entry.script_serialization_end_offset == 0;
        if (!empty &&
            !(entry.script_serialization_start_offset >= 0 &&
              entry.script_serialization_start_offset <=
                  entry.script_serialization_end_offset &&
              entry.script_serialization_end_offset <= static_cast<std::int64_t>(payload.size()))) {
            return std::unexpected(make_error(
                ErrorCategory::invalid_argument,
                "Export script offsets must satisfy 0 <= start <= end <= payload size"));
        }
    }
    if (exports.entries().size() >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument, "Export table is full"));
    }
    const std::uint32_t index = static_cast<std::uint32_t>(exports.entries().size());
    ExportEntry stored = entry;
    stored.serial_size = static_cast<std::int64_t>(payload.size());
    stored.serial_offset = 0;
    exports.entries().push_back(stored);
    if (export_payload_overrides.size() < exports.entries().size()) {
        export_payload_overrides.resize(exports.entries().size());
    }
    export_payload_overrides[index] =
        std::vector<std::uint8_t>(payload.begin(), payload.end());
    summary.export_count = static_cast<std::int32_t>(exports.entries().size());
    if (depends_map.export_dependencies.size() < exports.entries().size()) {
        depends_map.export_dependencies.resize(exports.entries().size());
    }
    depends_map.present = true;
    out_index = index;
    return {};
}

ValueResult<Package> load_package_from_memory(std::span<const std::uint8_t> bytes,
                                              const OpenOptions& options) {
    OpenOptions effective = options;
    if (bytes.size() < 32) {
        return std::unexpected(add_source_context(
            make_error(ErrorCategory::malformed_structure,
                       "Package is shorter than the advisory 32-byte minimum", "summary", 0),
            effective.source_name));
    }
    Package package;
    package.loaded_from_source = true;
    package.original_bytes.assign(bytes.begin(), bytes.end());
    BinaryReader reader(package.original_bytes);

    ValueResult<PackageSummary> summary_result =
        read_package_summary(reader, effective.limits, SummaryReadOptions{false, effective.source_name});
    if (!summary_result) {
        return std::unexpected(add_source_context(summary_result.error(), effective.source_name));
    }
    package.summary = std::move(*summary_result);
    package.byte_swapped = package.summary.byte_swapped;

    Status status = validate_custom_version_container(package.summary.custom_versions,
                                                      package.diagnostics);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    status = validate_package_summary(package.summary,
                                      static_cast<std::uint64_t>(package.original_bytes.size()),
                                      effective.limits, package.diagnostics);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    package.summary_range = SectionRange{0, package.summary.summary_end_offset, true};

    const std::uint64_t file_size = static_cast<std::uint64_t>(package.original_bytes.size());
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const std::uint64_t header_limit = static_cast<std::uint64_t>(package.summary.total_header_size);

    if (package.summary.payload_toc_offset > 0) {
        const std::uint64_t trailer_offset =
            static_cast<std::uint64_t>(package.summary.payload_toc_offset);
        if (trailer_offset < 4 || trailer_offset > file_size) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::malformed_structure,
                           "PayloadTocOffset is outside file bounds", "trailer", trailer_offset),
                effective.source_name));
        }
        BinaryReader end_tag_reader;
        status = make_reader_at(reader, trailer_offset - 4, 4, "end-tag", end_tag_reader);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        std::uint32_t end_tag = 0;
        status = end_tag_reader.read_u32(end_tag);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        if (end_tag != kPackageFileTag) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::malformed_structure,
                           "Ordinary package end tag precedes trailer but has invalid value",
                           "end-tag", trailer_offset - 4),
                effective.source_name));
        }
        package.end_tag_offset = trailer_offset - 4;
        ValueResult<PackageTrailerInfo> trailer = PackageTrailerInfo{};
        PackageTrailerInfo info;
        status = info.read(reader, trailer_offset, file_size, effective.limits, package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.trailer = std::move(info);
        package.has_trailer = true;
    } else {
        if (file_size < 4) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::malformed_structure, "Package has no end tag", "end-tag"),
                effective.source_name));
        }
        package.end_tag_offset = file_size - 4;
        BinaryReader end_tag_reader;
        status = make_reader_at(reader, package.end_tag_offset, 4, "end-tag", end_tag_reader);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        std::uint32_t end_tag = 0;
        status = end_tag_reader.read_u32(end_tag);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        if (end_tag != kPackageFileTag) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::malformed_structure,
                           "Final 4 bytes of package do not match the package end tag",
                           "end-tag", package.end_tag_offset),
                effective.source_name));
        }
    }

    if (package.summary.legacy_unpacked.offset_table_offset > 0) {
        const std::uint64_t table_offset =
            static_cast<std::uint64_t>(package.summary.legacy_unpacked.offset_table_offset);
        if (table_offset < package.summary.summary_end_offset || table_offset > header_limit) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::malformed_structure,
                           "Packed offset-table location is outside the header", "offset-table",
                           table_offset),
                effective.source_name));
        }
        status = package.offset_table.read(reader, table_offset, header_limit, effective.limits,
                                           package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
    }

    std::uint64_t name_end = 0;
    status = package.names.read(reader, package.summary.name_count, package.summary.name_offset,
                                package.summary.versions, header_limit, effective.limits,
                                package.diagnostics, name_end);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    package.name_range = SectionRange{static_cast<std::uint64_t>(package.summary.name_offset),
                                      name_end, package.summary.name_count != 0};

    if (versions.ue5_at_least(ue5_version::kAddSoftObjectPathList)) {
        std::uint64_t end = static_cast<std::uint64_t>(package.summary.soft_object_paths_offset);
        status = package.soft_object_paths.read(
            reader, package.summary.soft_object_paths_count,
            package.summary.soft_object_paths_offset, versions, package.names, header_limit,
            effective.limits, package.diagnostics, end);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.soft_path_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.soft_object_paths_offset), end,
                         package.summary.soft_object_paths_count != 0};
    }

    if (versions.ue4_at_least(ue4_version::kSerializeTextInPackages)) {
        status = package.gatherable_text.read(
            reader, package.summary.gatherable_text_data_count,
            package.summary.gatherable_text_data_offset, versions, header_limit, effective.limits,
            package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.gatherable_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.gatherable_text_data_offset),
                         package.gatherable_text.end_offset,
                         package.summary.gatherable_text_data_count != 0};
    }

    if (versions.ue5_at_least(ue5_version::kMetadataSerializationOffset)) {
        status = package.metadata.read(reader, package.summary.metadata_offset, versions,
                                       package.names, header_limit, effective.limits,
                                       package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.metadata_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.metadata_offset),
                         package.metadata.end_offset, package.metadata.present};
    }

    std::uint64_t import_end = 0;
    status = package.imports.read(reader, package.summary.import_count,
                                  package.summary.import_offset, package.summary.versions,
                                  package.names, header_limit, effective.limits,
                                  package.diagnostics, import_end);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    package.import_range = SectionRange{static_cast<std::uint64_t>(package.summary.import_offset),
                                        import_end, package.summary.import_count != 0};

    package.original_export_offsets.clear();
    package.original_export_sizes.clear();
    std::uint64_t export_end = 0;
    status = package.exports.read(reader, package.summary.export_count,
                                  package.summary.export_offset, package.summary.versions,
                                  package.names, header_limit, effective.limits,
                                  package.diagnostics, export_end);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    package.export_range = SectionRange{static_cast<std::uint64_t>(package.summary.export_offset),
                                        export_end, package.summary.export_count != 0};
    package.original_export_offsets.reserve(package.exports.entries().size());
    package.original_export_sizes.reserve(package.exports.entries().size());
    for (const ExportEntry& entry : package.exports.entries()) {
        package.original_export_offsets.push_back(entry.serial_offset);
        package.original_export_sizes.push_back(entry.serial_size);
    }

    std::uint64_t depends_end = 0;
    status = package.depends_map.read(reader, package.summary.export_count,
                                      package.summary.depends_offset, package.summary.import_count,
                                      header_limit, effective.limits, package.diagnostics,
                                      depends_end);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    package.depends_range =
        SectionRange{static_cast<std::uint64_t>(package.summary.depends_offset), depends_end,
                     package.depends_map.present};

    if (versions.ue4_at_least(ue4_version::kSoftPackageReferences)) {
        std::uint64_t end = static_cast<std::uint64_t>(package.summary.soft_package_references_offset);
        status = package.soft_package_references.read(
            reader, package.summary.soft_package_references_count,
            package.summary.soft_package_references_offset, package.names, header_limit,
            effective.limits, package.diagnostics, end);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.soft_ref_range = SectionRange{
            static_cast<std::uint64_t>(package.summary.soft_package_references_offset), end,
            package.soft_package_references.present};
    }

    if (versions.ue4_at_least(ue4_version::kSearchableNames)) {
        status = package.searchable_names.read(
            reader, static_cast<std::uint64_t>(package.summary.searchable_names_offset),
            package.summary.export_count, package.summary.import_count, package.names,
            header_limit, effective.limits, package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.searchable_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.searchable_names_offset),
                         package.searchable_names.end_offset, package.searchable_names.present};
    }

    if (versions.ue5_at_least(ue5_version::kImportTypeHierarchies)) {
        status = package.import_type_hierarchies.read(
            reader, package.summary.import_type_hierarchies_offset,
            package.summary.import_type_hierarchies_count, package.summary.export_count,
            package.summary.import_count, package.names, header_limit, effective.limits,
            package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.ith_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.import_type_hierarchies_offset),
                         package.import_type_hierarchies.end_offset,
                         package.import_type_hierarchies.present};
    }

    if (package.summary.thumbnail_table_offset != 0) {
        status = package.thumbnails.read(reader, package.summary.thumbnail_table_offset,
                                         header_limit, effective.limits, package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.thumbnail_table_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.thumbnail_table_offset),
                         package.thumbnails.end_offset, package.thumbnails.present};
        for (const ThumbnailTableEntry& entry : package.thumbnails.entries) {
            package.thumbnail_payload_ranges.push_back(SectionRange{
                entry.original_payload_offset,
                entry.original_payload_offset + entry.original_payload_size, true});
        }
    }

    if (package.summary.asset_registry_data_offset != 0) {
        status = package.asset_registry.read(
            reader, package.summary.asset_registry_data_offset, package.summary.versions,
            package.summary.import_count, package.summary.soft_package_references_count,
            package.names, header_limit, effective.limits, package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.registry_main_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.asset_registry_data_offset),
                         package.asset_registry.end_offset, package.asset_registry.present};
        if (package.asset_registry.dependency.present) {
            package.registry_dep_range = SectionRange{
                package.asset_registry.dependency.offset,
                package.asset_registry.dependency.end_offset, true};
        }
    }

    if (versions.ue4_at_least(ue4_version::kWorldLevelInfo) &&
        package.summary.world_tile_info_data_offset != 0) {
        status = package.world_tile_info.read(reader, package.summary.world_tile_info_data_offset,
                                              package.summary.versions, header_limit,
                                              effective.limits, package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.world_tile_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.world_tile_info_data_offset),
                         package.world_tile_info.end_offset, package.world_tile_info.present};
    }

    status = load_preload_dependencies(package, reader, header_limit, effective.limits);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }

    status = validate_object_graph(package);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    status = validate_preload_dependencies(package);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    status = validate_export_ranges(package, file_size);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }

    package.export_payload_overrides.resize(package.exports.entries().size());

    if (effective.verify_saved_hash && package.summary.has_saved_hash) {
        const std::uint64_t hash_end = package.summary.payload_toc_offset > 0
                                           ? static_cast<std::uint64_t>(
                                                 package.summary.payload_toc_offset)
                                           : file_size;
        if (hash_end > file_size ||
            package.summary.saved_hash_offset + 20U > hash_end) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::hash_mismatch,
                           "SavedHash coverage range or hash field is outside package bounds",
                           "saved-hash"),
                effective.source_name));
        }
        const std::array<std::uint8_t, 20> computed = blake3_20_with_zeroed_range(
            std::span<const std::uint8_t>(package.original_bytes.data(),
                                          static_cast<std::size_t>(hash_end)),
            static_cast<std::size_t>(package.summary.saved_hash_offset), 20U);
        if (computed != package.summary.saved_hash) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::hash_mismatch,
                           "SavedHash mismatch: recomputed Blake3 digest does not match stored value",
                           "saved-hash", package.summary.saved_hash_offset),
                effective.source_name));
        }
        package.saved_hash_verified = true;
    } else if (package.summary.has_saved_hash &&
               is_all_zero(std::span<const std::uint8_t>(package.summary.saved_hash.data(),
                                                         package.summary.saved_hash.size()))) {
        package.diagnostics.warning(
            ErrorCategory::hash_mismatch,
            "SavedHash is all zero (placeholder or uncomputed); use verify_saved_hash when a "
            "computed hash is required",
            "saved-hash", true, package.summary.saved_hash_offset);
    }

    return package;
}

Status classify_package_path(const std::filesystem::path& path) {
    const std::string filename = lowercase_ascii(path.filename().string());
    if (ends_with_ci(filename, ".m.ubulk")) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_segment,
                       "Input extension .m.ubulk identifies a cooked split bulk segment"));
    }
    const std::string extension = lowercase_ascii(path.extension().string());
    if (extension == ".utxt" || extension == ".utxtmap") {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_text_format,
            "Input extension " + extension +
                " identifies a text structured-archive package; its grammar is unresolved in the "
                "supplied specification"));
    }
    if (extension == ".uexp" || extension == ".ubulk" || extension == ".uptnl") {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_segment,
            "Input extension " + extension + " identifies a cooked split package segment"));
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
    const char* suffixes[] = {".uexp", ".ubulk", ".uptnl", ".m.ubulk"};
    for (const char* suffix : suffixes) {
        std::filesystem::path sibling = stem;
        sibling += suffix;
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

ValueResult<Package> create_empty_package() {
    Package package;
    package.programmatic = true;
    package.loaded_from_source = false;
    package.summary = make_default_summary();
    package.summary.total_header_size = 0;
    package.summary.generation_count = 1;
    package.summary.generations = {GenerationInfo{0, 0}};
    package.summary.preload_dependency_count = -1;
    package.summary.names_referenced_from_export_data_count = 0;
    package.summary.payload_toc_offset = -1;
    package.summary.data_resource_offset = -1;
    package.summary.has_saved_hash = true;
    package.summary.saved_hash.fill(0);
    package.summary.has_persistent_guid = true;

    // Name table starts with the conventional index-0 "None" entry.
    NameEntry none_entry;
    none_entry.name = FString::from_ascii("None");
    package.names.entries().push_back(std::move(none_entry));
    package.summary.name_count = 1;
    package.summary.names_referenced_from_export_data_count = 1;

    package.metadata.present = true;
    package.searchable_names.present = true;
    package.import_type_hierarchies.present = true;
    package.asset_registry.present = true;
    package.asset_registry.has_dependency_offset_field = true;
    package.asset_registry.dependency.present = true;
    package.asset_registry.dependency.import_used_in_game.num_bits = 0;
    package.asset_registry.dependency.soft_package_used_in_game.num_bits = 0;
    package.depends_map.present = true;
    package.soft_package_references.present = true;
    return package;
}

ValueResult<std::string> resolve_name_ref(const Package& package, const NameRef& reference) {
    return package.names.resolve_utf8(reference);
}

ValueResult<std::string> resolve_object_path(const Package& package, std::int32_t package_index,
                                             std::string_view package_path_hint) {
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    const PackageIndexClassification classification =
        classify_package_index(package_index, export_count, import_count);
    if (!classification.valid) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Package index " + std::to_string(package_index) + " is out of range",
            "object-reference"));
    }
    if (classification.kind == PackageIndexKind::null_reference) {
        return std::string();
    }

    std::vector<std::string> names; // leaf to root
    std::string package_segment;
    bool use_hint = !package_path_hint.empty();
    if (use_hint) {
        package_segment.assign(package_path_hint.begin(), package_path_hint.end());
    }
    std::set<std::size_t> visited;

    std::int32_t current = package_index;
    bool first = true;
    while (true) {
        if (current == 0) {
            break;
        }
        if (current > 0) {
            const std::size_t index = static_cast<std::size_t>(current - 1);
            if (index >= package.exports.entries().size() || visited.count(index) != 0) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Invalid or cyclic export outer chain",
                                                  "object-reference"));
            }
            visited.insert(index);
            const ExportEntry& entry = package.exports.entries()[index];
            ValueResult<std::string> name = resolve_name_ref(package, entry.object_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            names.push_back(std::move(*name));
            current = entry.outer_index;
        } else {
            const std::size_t index = static_cast<std::size_t>(-static_cast<std::int64_t>(current) - 1);
            const std::size_t node_id = package.exports.entries().size() + index;
            if (index >= package.imports.entries().size() || visited.count(node_id) != 0) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Invalid or cyclic import outer chain",
                                                  "object-reference"));
            }
            visited.insert(node_id);
            const ImportEntry& entry = package.imports.entries()[index];
            if (!package_segment.empty() && use_hint) {
                // Caller-provided package path hint applies only to local exports.
            }
            if (entry.has_package_name && !package.names.is_none(entry.package_name)) {
                ValueResult<std::string> package_name =
                    resolve_name_ref(package, entry.package_name);
                if (!package_name) {
                    return std::unexpected(package_name.error());
                }
                if (package_segment.empty() || !use_hint) {
                    package_segment = std::move(*package_name);
                    use_hint = true;
                }
            }
            ValueResult<std::string> name = resolve_name_ref(package, entry.object_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            if (entry.outer_index == 0) {
                if (!package_segment.empty()) {
                    if (!use_hint && *name == package_segment) {
                        current = 0;
                        first = false;
                        continue;
                    }
                    names.push_back(std::move(*name));
                } else {
                    package_segment = std::move(*name);
                }
                current = 0;
            } else {
                names.push_back(std::move(*name));
                current = entry.outer_index;
            }
        }
        first = false;
        (void)first;
    }

    if (package_segment.empty() && !package.summary.package_name.is_semantically_empty()) {
        package_segment = package.summary.package_name.to_utf8();
    }

    std::reverse(names.begin(), names.end());
    std::string result;
    if (!package_segment.empty()) {
        result = package_segment;
        if (!names.empty()) {
            result.push_back('.');
        }
    }
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (index > 0) {
            result.push_back(':');
        }
        result += names[index];
    }
    return result;
}

} // namespace libuasset
