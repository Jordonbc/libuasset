#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "error.h"
#include "package_sections.h"
#include "parse_limits.h"
#include "section_parse_util.h"

namespace libuasset {

namespace {

/** Serialized size of the shared registry object count field. */
constexpr std::uint64_t kObjectCountFieldSize = 4U;
/** Serialized size of the dependency offset field in the main record. */
constexpr std::uint64_t kDependencyOffsetFieldSize = 8U;
/** Serialized size of one TBitArray NumBits field. */
constexpr std::uint64_t kBitArrayCountFieldSize = 4U;
/** Serialized size of the extra dependency array count field. */
constexpr std::uint64_t kExtraDependencyCountFieldSize = 4U;
/** Serialized size of one extra dependency entry: name reference and flags. */
constexpr std::uint64_t kExtraDependencyEntrySize = 12U;
/** Minimum bytes checked per registry object before record-level validation. */
constexpr std::uint64_t kMinimumRegistryObjectSize = 1U;
/** Minimum serialized size of one registry tag pair. */
constexpr std::uint64_t kMinimumRegistryTagSize = 8U;
/** Sentinel stored for an absent dependency data offset. */
constexpr std::int64_t kAbsentDependencyOffset = -1;
/** Diagnostic section for the embedded asset registry main record. */
constexpr const char* kRegistrySection = "asset-registry";
/** Diagnostic section for the embedded registry dependency record. */
constexpr const char* kDependencySection = "asset-registry-dependencies";
/** Structured field path for the main record dependency offset. */
constexpr const char* kDependencyOffsetPath = "asset-registry.DependencyDataOffset";

/** Builds a malformed registry error with structured diagnostic fields. */
Error registry_error(std::string message, std::string_view section, std::string path,
                     std::string limit, std::uint64_t offset) {
    Error error = make_error(ErrorCategory::malformed_structure, std::move(message),
                             std::string(section), offset);
    error.path = std::move(path);
    error.limit = std::move(limit);
    error.no_output = true;
    return error;
}

/** Adds registry context and an absolute offset to a bounded-reader error. */
Error contextual_reader_error(Error error, std::string_view section, std::string path,
                              std::string limit, std::uint64_t base_offset,
                              std::uint64_t fallback_relative_offset) {
    if (error.has_offset) {
        error.offset += base_offset;
    } else {
        error.offset = base_offset + fallback_relative_offset;
        error.has_offset = true;
    }
    error.section = std::string(section);
    if (error.path.empty()) {
        error.path = std::move(path);
    }
    if (error.limit.empty()) {
        error.limit = std::move(limit);
    }
    error.no_output = true;
    return error;
}

/** Opens a header-bounded reader with structured bounds diagnostics. */
Status open_registry_reader(BinaryReader& source, std::uint64_t offset, std::uint64_t header_limit,
                            std::uint64_t minimum_size, std::string_view section, std::string path,
                            BinaryReader& out) {
    if (header_limit > source.size()) {
        return std::unexpected(
            registry_error(std::string(section) + " header limit " + std::to_string(header_limit) +
                               " exceeds input size " + std::to_string(source.size()),
                           section, std::move(path),
                           "header_limit=" + std::to_string(header_limit) +
                               "|input_size=" + std::to_string(source.size()),
                           offset));
    }
    if (offset >= source.size() || offset >= header_limit) {
        return std::unexpected(
            registry_error(std::string(section) + " offset " + std::to_string(offset) +
                               " is outside the header/input",
                           section, std::move(path),
                           "minimum=1|maximum_exclusive=" + std::to_string(header_limit) +
                               "|input_size=" + std::to_string(source.size()),
                           offset));
    }
    const std::uint64_t remaining = header_limit - offset;
    if (minimum_size > remaining) {
        return std::unexpected(
            registry_error(std::string(section) + " minimum size " + std::to_string(minimum_size) +
                               " exceeds remaining header " + std::to_string(remaining),
                           section, std::move(path),
                           "minimum_size=" + std::to_string(minimum_size) +
                               "|remaining=" + std::to_string(remaining),
                           offset));
    }
    ValueResult<BinaryReader> reader = source.reader_at(offset, remaining);
    if (!reader) {
        Error error = reader.error();
        error.section = std::string(section);
        if (error.path.empty()) {
            error.path = std::move(path);
        }
        if (error.limit.empty()) {
            error.limit = "remaining=" + std::to_string(remaining);
        }
        error.no_output = true;
        return std::unexpected(std::move(error));
    }
    out = *reader;
    return {};
}

/** Reads a bounded collection count with structured offset/path/limit errors. */
Status read_registry_count(BinaryReader& reader, std::int32_t& count,
                           std::uint64_t min_element_bytes, std::size_t max_entries,
                           std::string_view section, std::string path, std::uint64_t base_offset) {
    const std::uint64_t relative_offset = reader.position();
    const Status status =
        read_bounded_collection_count(reader, count, min_element_bytes, max_entries, section);
    if (!status) {
        const std::uint64_t remaining_after = reader.remaining();
        const std::string limit =
            "minimum=0|min_element_bytes=" + std::to_string(min_element_bytes) +
            "|max_entries=" + std::to_string(max_entries) +
            "|remaining=" + std::to_string(remaining_after);
        return std::unexpected(contextual_reader_error(status.error(), section, std::move(path),
                                                       limit, base_offset, relative_offset));
    }
    return {};
}

/** Reads an FString with structured offset/path/limit errors. */
ValueResult<FString> read_registry_fstring(BinaryReader& reader, const ParseLimits& limits,
                                           std::string_view section, std::string path,
                                           std::uint64_t base_offset) {
    const std::uint64_t relative_offset = reader.position();
    const std::uint64_t remaining_before = reader.remaining();
    ValueResult<FString> value = reader.read_fstring(limits);
    if (!value) {
        const std::string limit =
            "max_string_characters=" + std::to_string(limits.max_string_characters) +
            "|remaining=" + std::to_string(remaining_before);
        return std::unexpected(contextual_reader_error(value.error(), section, std::move(path),
                                                       limit, base_offset, relative_offset));
    }
    return value;
}

/** Reads a TBitArray while preserving structured diagnostics for its registry path. */
Status read_registry_bit_array(BinaryReader& reader, BitArray& array, std::int32_t expected_bits,
                               std::string_view parser_section, std::string_view section,
                               std::string path, std::uint64_t base_offset,
                               const ParseLimits& limits, Diagnostics& diagnostics) {
    const std::uint64_t relative_offset = reader.position();
    const std::uint64_t remaining_before = reader.remaining();
    if (expected_bits < 0) {
        return std::unexpected(registry_error(
            std::string(parser_section) + " expected bit count is negative", section,
            std::move(path), "minimum=0|remaining=" + std::to_string(remaining_before),
            base_offset + relative_offset));
    }
    Diagnostics local_diagnostics;
    const Status status =
        read_bit_array(reader, array, expected_bits, parser_section, limits, local_diagnostics);
    if (!status) {
        const std::string limit =
            "minimum=0|expected=" + std::to_string(expected_bits) +
            "|max_container_elements=" + std::to_string(limits.max_container_elements) +
            "|remaining=" + std::to_string(remaining_before);
        return std::unexpected(contextual_reader_error(status.error(), section, std::move(path),
                                                       limit, base_offset, relative_offset));
    }
    for (Diagnostic diagnostic : local_diagnostics.items()) {
        if (diagnostic.path.empty()) {
            diagnostic.path = path;
        }
        if (diagnostic.limit.empty()) {
            diagnostic.limit = "slack-bits=0";
        }
        if (diagnostic.has_offset) {
            diagnostic.offset += base_offset;
        } else {
            diagnostic.offset = base_offset + relative_offset;
            diagnostic.has_offset = true;
        }
        diagnostics.items().push_back(std::move(diagnostic));
    }
    return {};
}

/** Returns the object record path for one registry entry. */
std::string object_path(std::int32_t index) {
    return std::string(kRegistrySection) + ".objects[" + std::to_string(index) + "]";
}

/** Returns the tag pair path for one registry object tag. */
std::string tag_path(const std::string& object, std::int32_t index) {
    return object + ".tags[" + std::to_string(index) + "]";
}

/** Returns the extra dependency entry path for one dependency. */
std::string extra_dependency_path(std::int32_t index) {
    return std::string(kDependencySection) + ".ExtraPackageDependencies[" + std::to_string(index) +
           "]";
}

} // namespace

Status AssetRegistrySection::read(BinaryReader& reader, std::int32_t section_offset,
                                  const PackageFileVersion& versions, std::int32_t import_count,
                                  std::int32_t soft_package_count, const NameTable& names,
                                  std::uint64_t header_limit, const ParseLimits& limits,
                                  Diagnostics& diagnostics, bool filter_editor_only) {
    if (section_offset == 0) {
        *this = AssetRegistrySection{};
        return {};
    }
    if (section_offset < 0) {
        return std::unexpected(registry_error("AssetRegistryDataOffset is negative",
                                              kRegistrySection, kRegistrySection,
                                              "minimum=1|absent-sentinel=0", 0U));
    }
    const std::uint64_t section_start = static_cast<std::uint64_t>(section_offset);
    BinaryReader section_reader;
    Status status = open_registry_reader(reader, section_start, header_limit, kObjectCountFieldSize,
                                         kRegistrySection, kRegistrySection, section_reader);
    if (!status) {
        return status;
    }

    const bool has_dependency_field =
        !filter_editor_only && versions.ue4_at_least(ue4_version::kAssetRegistryDependencyFlags);
    std::int64_t read_dependency_offset = kAbsentDependencyOffset;
    if (has_dependency_field) {
        const std::uint64_t field_relative = section_reader.position();
        const std::uint64_t remaining_before = section_reader.remaining();
        status = section_reader.read_i64(read_dependency_offset);
        if (!status) {
            return std::unexpected(
                contextual_reader_error(status.error(), kRegistrySection, kDependencyOffsetPath,
                                        "minimum=" + std::to_string(kDependencyOffsetFieldSize) +
                                            "|remaining=" + std::to_string(remaining_before),
                                        section_start, field_relative));
        }
        if (read_dependency_offset < kAbsentDependencyOffset) {
            return std::unexpected(registry_error(
                "Asset registry DependencyDataOffset " + std::to_string(read_dependency_offset) +
                    " is below the -1 absent sentinel",
                kRegistrySection, kDependencyOffsetPath, "minimum=-1|absent-sentinel=-1",
                section_start + field_relative));
        }
        if (read_dependency_offset == 0) {
            return std::unexpected(
                registry_error("Asset registry DependencyDataOffset 0 is outside the header/input",
                               kRegistrySection, kDependencyOffsetPath,
                               "minimum=1|absent-sentinel=-1", section_start + field_relative));
        }
    }

    std::int32_t object_count = 0;
    status = read_registry_count(section_reader, object_count, kMinimumRegistryObjectSize,
                                 limits.max_section_entries, kRegistrySection,
                                 "asset-registry.ObjectCount", section_start);
    if (!status) {
        return status;
    }
    std::vector<RegistryObjectEntry> parsed_objects;
    parsed_objects.reserve(static_cast<std::size_t>(object_count));
    for (std::int32_t index = 0; index < object_count; ++index) {
        RegistryObjectEntry entry;
        const std::string object = object_path(index);
        ValueResult<FString> path = read_registry_fstring(section_reader, limits, kRegistrySection,
                                                          object + ".ObjectPath", section_start);
        if (!path) {
            return std::unexpected(path.error());
        }
        entry.object_path = std::move(*path);
        ValueResult<FString> class_name = read_registry_fstring(
            section_reader, limits, kRegistrySection, object + ".ObjectClassName", section_start);
        if (!class_name) {
            return std::unexpected(class_name.error());
        }
        entry.object_class_name = std::move(*class_name);
        std::int32_t tag_count = 0;
        status = read_registry_count(section_reader, tag_count, kMinimumRegistryTagSize,
                                     limits.max_section_entries, kRegistrySection,
                                     object + ".TagCount", section_start);
        if (!status) {
            return status;
        }
        entry.tags.reserve(static_cast<std::size_t>(tag_count));
        for (std::int32_t tag_index = 0; tag_index < tag_count; ++tag_index) {
            RegistryTag tag;
            const std::string tag_prefix = tag_path(object, tag_index);
            ValueResult<FString> key = read_registry_fstring(
                section_reader, limits, kRegistrySection, tag_prefix + ".Key", section_start);
            if (!key) {
                return std::unexpected(key.error());
            }
            tag.key = std::move(*key);
            ValueResult<FString> value = read_registry_fstring(
                section_reader, limits, kRegistrySection, tag_prefix + ".Value", section_start);
            if (!value) {
                return std::unexpected(value.error());
            }
            tag.value = std::move(*value);
            entry.tags.push_back(std::move(tag));
        }
        parsed_objects.push_back(std::move(entry));
    }
    const std::uint64_t main_end_offset = section_start + section_reader.position();

    RegistryDependencyData parsed_dependency;
    if (has_dependency_field && read_dependency_offset >= 0) {
        const std::uint64_t dependency_start = static_cast<std::uint64_t>(read_dependency_offset);
        BinaryReader dependency_reader;
        status =
            open_registry_reader(reader, dependency_start, header_limit, kBitArrayCountFieldSize,
                                 kDependencySection, kDependencyOffsetPath, dependency_reader);
        if (!status) {
            return status;
        }
        parsed_dependency.present = true;
        parsed_dependency.offset = dependency_start;
        status = read_registry_bit_array(
            dependency_reader, parsed_dependency.import_used_in_game, import_count,
            "registry-import-used-in-game", kDependencySection,
            "asset-registry-dependencies.ImportUsedInGame", dependency_start, limits, diagnostics);
        if (!status) {
            return status;
        }
        status = read_registry_bit_array(
            dependency_reader, parsed_dependency.soft_package_used_in_game, soft_package_count,
            "registry-soft-package-used-in-game", kDependencySection,
            "asset-registry-dependencies.SoftPackageUsedInGame", dependency_start, limits,
            diagnostics);
        if (!status) {
            return status;
        }
        if (versions.ue5_at_least(ue5_version::kAssetRegistryPackageBuildDependencies)) {
            std::int32_t extra_count = 0;
            status = read_registry_count(
                dependency_reader, extra_count, kExtraDependencyEntrySize,
                limits.max_section_entries, kDependencySection,
                "asset-registry-dependencies.ExtraPackageDependencies.Count", dependency_start);
            if (!status) {
                return status;
            }
            parsed_dependency.extra_package_dependencies.reserve(
                static_cast<std::size_t>(extra_count));
            for (std::int32_t index = 0; index < extra_count; ++index) {
                ExtraPackageDependency extra;
                const std::string path = extra_dependency_path(index);
                const std::uint64_t entry_relative = dependency_reader.position();
                const std::uint64_t name_remaining = dependency_reader.remaining();
                status = dependency_reader.read_name_ref(extra.name);
                if (!status) {
                    return std::unexpected(
                        contextual_reader_error(status.error(), kDependencySection, path + ".Name",
                                                "remaining=" + std::to_string(name_remaining),
                                                dependency_start, entry_relative));
                }
                const std::uint64_t flags_relative = dependency_reader.position();
                const std::uint64_t flags_remaining = dependency_reader.remaining();
                status = dependency_reader.read_u32(extra.flags);
                if (!status) {
                    return std::unexpected(
                        contextual_reader_error(status.error(), kDependencySection, path + ".Flags",
                                                "remaining=" + std::to_string(flags_remaining),
                                                dependency_start, flags_relative));
                }
                status = names.validate_reference(extra.name, limits);
                if (!status) {
                    return std::unexpected(
                        contextual_reader_error(status.error(), kDependencySection, path + ".Name",
                                                "name_count=" + std::to_string(names.size()),
                                                dependency_start, entry_relative));
                }
                parsed_dependency.extra_package_dependencies.push_back(extra);
            }
        }
        parsed_dependency.end_offset = dependency_start + dependency_reader.position();
    }

    present = true;
    offset = section_start;
    end_offset = main_end_offset;
    has_dependency_offset_field = has_dependency_field;
    dependency_data_offset = read_dependency_offset;
    objects = std::move(parsed_objects);
    dependency = std::move(parsed_dependency);
    return {};
}

} // namespace libuasset
