// SPDX-License-Identifier: MPL-2.0

#include "package/package_tables.h"

#include "format/section_util.h"

#include <limits>
#include <set>
#include <utility>
#include <vector>

#include "package/package.h"
#include "package/package_section_validation.h"
#include "package/package_soft_path.h"
#include "package/package_util.h"

namespace libuasset {

namespace {

/** Size of an int32 field in bytes. */
constexpr std::uint64_t GInt32Size = 4U;
/** Size of an FName reference in bytes. */
constexpr std::uint64_t GNameRefSize = 8U;
/** Minimum legacy static soft-path size: one FString length prefix. */
constexpr std::uint64_t GLegacyStaticSoftPathMinSize = GInt32Size;
/** Minimum legacy UE4 soft-path size: FName reference plus FString prefix. */
constexpr std::uint64_t GLegacySoftPathMinSize = GNameRefSize + GInt32Size;
/** Minimum modern soft-path size: two FName references plus UTF-8 length prefix. */
constexpr std::uint64_t GModernSoftPathMinSize = 2U * GNameRefSize + GInt32Size;
/** High bit of a UTF-16 FString payload is not part of the unit count. */
constexpr std::uint64_t GUtf16UnitSize = 2U;

/**
 * Reads the pre-Utf8SubPaths modern soft-object-path subpath encoding.
 *
 * Accepts compact positive-length byte payloads and negative-length UTF-16
 * payloads, trimming trailing NULs when the package predates trailing-NUL
 * preservation.
 *
 * @param reader Reader positioned at the subpath length field.
 * @param versions Version view controlling trailing-NUL behavior.
 * @param limits Parsing limits.
 * @return Parsed subpath or a structural Error.
 */
struct CompatibleSubPath {
    FUtf8String logical;
    std::vector<std::uint8_t> raw_wire;
};

ValueResult<CompatibleSubPath> read_legacy_modern_subpath(BinaryReader& reader,
                                                          const VersionView& versions,
                                                          const ParseLimits& limits) {
    const std::uint64_t start = reader.position();
    std::int32_t length = 0;
    Status status = reader.read_i32(length);
    if (!status) {
        return std::unexpected(status.error());
    }
    CompatibleSubPath result;
    const bool trim_trailing_nuls = !versions.custom_at_least(
        kFortniteMainBranchObjectVersionKey,
        custom_version::kFortniteMainSoftObjectPathTrailingNulsMaintained);
    if (length == 0) {
        result.raw_wire.assign(reader.data() + start, reader.data() + reader.position());
        return result;
    }
    if (length > 0) {
        const std::uint64_t count = static_cast<std::uint64_t>(length);
        if (count > limits.max_string_characters || count > reader.remaining()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Compatible soft object subpath length " +
                                                  std::to_string(count) +
                                                  " exceeds configured or remaining bounds",
                                              "soft-object-path", reader.position() - GInt32Size));
        }
        const ValueResult<std::span<const std::uint8_t>> bytes = reader.read_span(count);
        if (!bytes) {
            return std::unexpected(bytes.error());
        }
        result.raw_wire.assign(reader.data() + start, reader.data() + reader.position());
        result.logical.bytes.assign(reinterpret_cast<const char*>(bytes->data()), bytes->size());
        if (trim_trailing_nuls) {
            while (!result.logical.bytes.empty() && result.logical.bytes.back() == '\0') {
                result.logical.bytes.pop_back();
            }
        }
        return result;
    }
    if (length == std::numeric_limits<std::int32_t>::min()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Soft object subpath length INT32_MIN cannot be negated",
                                          "soft-object-path", reader.position() - GInt32Size));
    }
    const std::uint64_t units = static_cast<std::uint64_t>(-static_cast<std::int64_t>(length));
    if (units > limits.max_string_characters || units > reader.remaining() / GUtf16UnitSize) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Compatible wide soft object subpath length " +
                                              std::to_string(units) +
                                              " exceeds configured or remaining bounds",
                                          "soft-object-path", reader.position() - GInt32Size));
    }
    std::u16string wide;
    wide.reserve(static_cast<std::size_t>(units));
    for (std::uint64_t index = 0U; index < units; ++index) {
        std::uint16_t unit = 0;
        status = reader.read_u16(unit);
        if (!status) {
            return std::unexpected(status.error());
        }
        wide.push_back(static_cast<char16_t>(unit));
    }
    result.raw_wire.assign(reader.data() + start, reader.data() + reader.position());
    if (trim_trailing_nuls) {
        while (!wide.empty() && wide.back() == u'\0') {
            wide.pop_back();
        }
    }
    result.logical.bytes = utf16_to_utf8(wide);
    return result;
}

/**
 * Serializes one DependsMap export dependency list through the shared archive.
 *
 * On load it reads the count (validating negative/limit/remaining bounds with
 * the original diagnostics and offsets), then each dependency validated and
 * warned when null. On save it writes the count and indices.
 */
template <typename Archive, typename Dependencies>
Status transfer_depends_entry(Archive& archive, Dependencies& dependencies,
                              std::int32_t export_count, std::int32_t import_count,
                              Diagnostics* diagnostics) {
    if constexpr (Archive::is_loading) {
        const std::uint64_t count_offset = archive.position();
        std::int32_t count = 0;
        const Status count_status = archive.i32(count);
        if (!count_status) {
            return count_status;
        }
        if (count < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Dependency array count is negative", "depends-map",
                                              count_offset));
        }
        if (static_cast<std::uint64_t>(count) > archive.limits().max_container_elements ||
            static_cast<std::uint64_t>(count) > archive.remaining() / GInt32Size) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Dependency array exceeds remaining input",
                                              "depends-map", count_offset));
        }
        dependencies.resize(static_cast<std::size_t>(count));
        for (std::int32_t& dependency : dependencies) {
            const std::uint64_t dependency_offset = archive.position();
            const Status read_status = archive.i32(dependency);
            if (!read_status) {
                return read_status;
            }
            const Status valid = validate_package_index(dependency, export_count, import_count,
                                                        "depends-map entry", dependency_offset);
            if (!valid) {
                return valid;
            }
            if (dependency == 0 && diagnostics != nullptr) {
                diagnostics->warning(ErrorCategory::none,
                                     "DependsMap contains a null package index", "depends-map",
                                     true, dependency_offset);
            }
        }
        return {};
    } else {
        if (dependencies.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Dependency array too large"));
        }
        const Status count_status = archive.i32(static_cast<std::int32_t>(dependencies.size()));
        if (!count_status) {
            return count_status;
        }
        for (std::int32_t dependency : dependencies) {
            const Status write_status = archive.i32(dependency);
            if (!write_status) {
                return write_status;
            }
        }
        return {};
    }
}

/**
 * Reads a legacy modern soft-object-path subpath using the archive reader.
 *
 * Kept as a load-only escape hatch because the pre-UTF8 subpath form preserves
 * raw wire bytes and applies historical trailing-NUL trimming.
 */
ValueResult<CompatibleSubPath> archive_read_legacy_modern_subpath(LoadArchive& archive,
                                                                  const VersionView& versions,
                                                                  const ParseLimits& limits) {
    return read_legacy_modern_subpath(archive.reader(), versions, limits);
}

/**
 * Serializes one soft object path entry through the shared archive.
 *
 * Order and version gates are defined once. Load applies variant tagging,
 * validation-free field reads (the wrapper validates names after the full
 * record, matching the original order), trailing-NUL trimming and raw-wire
 * preservation; save preserves raw subpath wire and falls back to UTF-8.
 */
template <typename Archive, typename Path>
Status transfer_soft_object_path(Archive& archive, Path& path, const VersionView& versions) {
    if (archive.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames)) {
        if constexpr (Archive::is_loading) {
            path.variant = SoftObjectPath::Variant::modern_direct;
        }
        const Status package_status = archive.name_ref(path.package_name);
        if (!package_status) {
            return package_status;
        }
        const Status asset_status = archive.name_ref(path.asset_name);
        if (!asset_status) {
            return asset_status;
        }
        if (versions.soft_object_path_utf8_subpaths()) {
            return archive.utf8_string(path.sub_path);
        }
        if constexpr (Archive::is_loading) {
            ValueResult<CompatibleSubPath> sub_path =
                archive_read_legacy_modern_subpath(archive, versions, archive.limits());
            if (!sub_path) {
                return std::unexpected(sub_path.error());
            }
            path.sub_path = std::move(sub_path->logical);
            path.legacy_raw_sub_path_wire = std::move(sub_path->raw_wire);
            return {};
        } else {
            if (!path.legacy_raw_sub_path_wire.empty()) {
                return archive.bytes(std::span<const std::uint8_t>(
                    path.legacy_raw_sub_path_wire.data(), path.legacy_raw_sub_path_wire.size()));
            }
            return archive.utf8_string(path.sub_path);
        }
    }
    if (archive.ue4_at_least(ue4_version::kSoftObjectPath)) {
        if constexpr (Archive::is_loading) {
            path.variant = SoftObjectPath::Variant::legacy_fname_fstring;
        }
        const Status asset_status = archive.name_ref(path.legacy_asset_path);
        if (!asset_status) {
            return asset_status;
        }
        return archive.fstring(path.legacy_sub_path);
    }
    if constexpr (Archive::is_loading) {
        path.variant = SoftObjectPath::Variant::legacy_fstring_only;
    }
    return archive.fstring(path.legacy_full_path);
}

} // namespace

Status DependsMap::read(BinaryReader& reader, std::int32_t export_count, std::int32_t offset,
                        std::int32_t import_count, std::uint64_t header_limit,
                        const ParseLimits& limits, Diagnostics& diagnostics,
                        std::uint64_t& end_offset) {
    DependsMap parsed;
    parsed.present = offset != 0;
    if (!parsed.present) {
        end_offset = 0;
        *this = std::move(parsed);
        return {};
    }
    Status count_status = validate_section_count_limit(export_count, limits.max_section_entries,
                                                       "depends-map", "ExportCount");
    if (!count_status) {
        return count_status;
    }
    count_status = validate_section_count_limit(import_count, limits.max_section_entries,
                                                "depends-map", "ImportCount");
    if (!count_status) {
        return count_status;
    }
    const Status offset_status =
        validate_section_field_offset(offset, header_limit, "depends-map", "DependsOffset");
    if (!offset_status) {
        return offset_status;
    }
    if (export_count == 0) {
        end_offset = static_cast<std::uint64_t>(offset);
        *this = std::move(parsed);
        return {};
    }
    const std::uint64_t minimum_table_size = static_cast<std::uint64_t>(export_count) * GInt32Size;
    BinaryReader table_reader;
    const Status reader_status =
        make_header_reader(reader, static_cast<std::uint64_t>(offset), header_limit, "depends-map",
                           minimum_table_size, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    parsed.export_dependencies.resize(static_cast<std::size_t>(export_count));
    Diagnostics parsed_diagnostics;
    const SerializationContext context(PackageFileVersion{}, limits, &parsed_diagnostics);
    LoadArchive archive(table_reader, context);
    for (std::int32_t export_index = 0; export_index < export_count; ++export_index) {
        std::vector<std::int32_t>& dependencies =
            parsed.export_dependencies[static_cast<std::size_t>(export_index)];
        const Status entry_status = transfer_depends_entry(archive, dependencies, export_count,
                                                           import_count, &parsed_diagnostics);
        if (!entry_status) {
            return std::unexpected(entry_status.error());
        }
    }
    end_offset = static_cast<std::uint64_t>(offset) + archive.position();
    *this = std::move(parsed);
    diagnostics.merge(parsed_diagnostics);
    return {};
}

Status DependsMap::write(BinaryWriter& writer) const {
    SaveArchive archive(writer, SerializationContext());
    for (const std::vector<std::int32_t>& dependencies : export_dependencies) {
        const Status status = transfer_depends_entry(archive, dependencies, 0, 0, nullptr);
        if (!status) {
            return status;
        }
    }
    return {};
}

namespace {

/**
 * Validates and records diagnostics for one loaded soft object path.
 *
 * Runs after the full record is transferred so name-reference validation
 * ordering matches the original parser.
 */
Status finalize_loaded_soft_path(const SoftObjectPath& path, const NameTable& names,
                                 const ParseLimits& limits, Diagnostics& diagnostics) {
    if (path.variant == SoftObjectPath::Variant::modern_direct) {
        const Status package_status = names.validate_reference(path.package_name, limits);
        if (!package_status) {
            return package_status;
        }
        return names.validate_reference(path.asset_name, limits);
    }
    if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        const Status asset_status = names.validate_reference(path.legacy_asset_path, limits);
        if (!asset_status) {
            return asset_status;
        }
        // Preserve stored subpath bytes exactly rather than applying the
        // historical trailing-NUL trimming workaround; preservation mode keeps
        // the original representation.
        diagnostics.info("Decoded legacy FName+FString soft object path", "soft-object-path");
        return {};
    }
    diagnostics.info("Decoded legacy FString-only soft object path", "soft-object-path");
    return {};
}

} // namespace

ValueResult<SoftObjectPath> read_soft_object_path(BinaryReader& reader, const VersionView& versions,
                                                  const NameTable& names, const ParseLimits& limits,
                                                  Diagnostics& diagnostics) {
    SoftObjectPath path;
    LoadArchive archive(reader, SerializationContext(versions, limits, &diagnostics));
    const Status transfer = transfer_soft_object_path(archive, path, versions);
    if (!transfer) {
        return std::unexpected(transfer.error());
    }
    const Status finalize = finalize_loaded_soft_path(path, names, limits, diagnostics);
    if (!finalize) {
        return std::unexpected(finalize.error());
    }
    return path;
}

Status write_soft_object_path(BinaryWriter& writer, const SoftObjectPath& path,
                              const VersionView& versions) {
    SaveArchive archive(writer, SerializationContext(versions));
    return transfer_soft_object_path(archive, path, versions);
}

Status SoftObjectPathTable::read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                                 const VersionView& versions, const NameTable& names,
                                 std::uint64_t header_limit, const ParseLimits& limits,
                                 Diagnostics& diagnostics, std::uint64_t& end_offset) {
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "SoftObjectPathsCount is negative",
                                          "soft-object-path-list"));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "SoftObjectPathsCount exceeds configured limit",
                                          "soft-object-path-list"));
    }
    const Status offset_status = validate_section_field_offset(
        offset, header_limit, "soft-object-path-list", "SoftObjectPathsOffset");
    if (!offset_status) {
        return offset_status;
    }
    if (count == 0) {
        entries.clear();
        end_offset = static_cast<std::uint64_t>(offset);
        return {};
    }
    if (offset <= 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Nonzero SoftObjectPathsCount has zero/negative offset",
                                          "soft-object-path-list"));
    }
    BinaryReader table_reader;
    const Status reader_status =
        make_header_reader(reader, static_cast<std::uint64_t>(offset), header_limit,
                           "soft-object-path-list", GInt32Size, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    const std::uint64_t minimum_path_size =
        versions.soft_object_path_utf8_subpaths()
            ? GModernSoftPathMinSize
            : (versions.ue4_at_least(ue4_version::kSoftObjectPath) ? GLegacySoftPathMinSize
                                                                   : GLegacyStaticSoftPathMinSize);
    if (static_cast<std::uint64_t>(count) > table_reader.remaining() / minimum_path_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Soft object path count exceeds remaining input",
                                          "soft-object-path-list", table_reader.position()));
    }
    std::vector<SoftObjectPath> parsed_entries;
    parsed_entries.reserve(static_cast<std::size_t>(count));
    Diagnostics parsed_diagnostics;
    LoadArchive archive(table_reader, SerializationContext(versions, limits, &parsed_diagnostics));
    for (std::int32_t index = 0; index < count; ++index) {
        SoftObjectPath path;
        const Status transfer = transfer_soft_object_path(archive, path, versions);
        if (!transfer) {
            return std::unexpected(transfer.error());
        }
        const Status finalize = finalize_loaded_soft_path(path, names, limits, parsed_diagnostics);
        if (!finalize) {
            return std::unexpected(finalize.error());
        }
        parsed_entries.push_back(std::move(path));
    }
    end_offset = static_cast<std::uint64_t>(offset) + archive.position();
    entries = std::move(parsed_entries);
    diagnostics.merge(parsed_diagnostics);
    return {};
}

Status SoftObjectPathTable::write(BinaryWriter& writer, const VersionView& versions) const {
    SaveArchive archive(writer, SerializationContext(versions));
    for (const SoftObjectPath& path : entries) {
        const Status status = transfer_soft_object_path(archive, path, versions);
        if (!status) {
            return status;
        }
    }
    return {};
}

namespace {

/** Appends name to list unless empty or already present ignoring case. */
void add_dependency_name(std::vector<std::string>& list, const std::string& name,
                         const std::string& self_name) {
    if (name.empty() || name == "None") {
        return;
    }
    if (!self_name.empty() && object_paths_equal(name, self_name)) {
        return;
    }
    for (const std::string& existing : list) {
        if (object_paths_equal(existing, name)) {
            return;
        }
    }
    list.push_back(name);
}

/** Resolves the containing package name for an import package index. */
Status resolve_import_containing_package(const Package& package, int import_index,
                                         std::string& out_package) {
    out_package.clear();
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.size());
    if (import_index < 0 || import_index >= import_count) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Import index is outside import table bounds",
                                          "object-reference"));
    }
    std::set<std::int32_t> visited;
    std::int32_t current = -import_index - 1;
    while (current < 0) {
        const std::int32_t index = -current - 1;
        if (index < 0 || index >= import_count) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Import outer chain is out of range",
                                              "object-reference"));
        }
        if (!visited.insert(current).second) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Import outer chain cycles", "object-reference"));
        }
        const ImportEntry& entry = package.imports[static_cast<std::size_t>(index)];
        if (entry.has_package_name && !package.names.is_none(entry.package_name)) {
            ValueResult<std::string> name = resolve_name_ref(package, entry.package_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            out_package = std::move(*name);
            return {};
        }
        if (entry.outer_index == 0) {
            ValueResult<std::string> name = resolve_name_ref(package, entry.object_name);
            if (!name) {
                return std::unexpected(name.error());
            }
            out_package = std::move(*name);
            return {};
        }
        current = entry.outer_index;
    }
    // An import nested under a local export is part of this package's object
    // graph; report no external package dependency.
    return {};
}

} // namespace

ValueResult<PackageDependencySet> collect_package_dependencies(const Package& package) {
    PackageDependencySet result;
    const std::string self_name = package.summary.package_name.to_utf8();
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.size());

    // Hard imports: resolve each import's containing package and its class
    // package name.
    for (std::int32_t import_index = 0; import_index < import_count; ++import_index) {
        std::string containing;
        const Status status = resolve_import_containing_package(package, import_index, containing);
        if (!status) {
            return std::unexpected(status.error());
        }
        add_dependency_name(result.hard_packages, containing, self_name);
        const ImportEntry& entry = package.imports[static_cast<std::size_t>(import_index)];
        if (!package.names.is_none(entry.class_package)) {
            ValueResult<std::string> class_package = resolve_name_ref(package, entry.class_package);
            if (!class_package) {
                return std::unexpected(class_package.error());
            }
            add_dependency_name(result.hard_packages, *class_package, self_name);
        }
    }

    // Export-local DependsMap entries: imports contribute their package.
    for (const std::vector<std::int32_t>& dependencies : package.depends_map.export_dependencies) {
        for (std::int32_t dependency : dependencies) {
            if (dependency >= 0) {
                continue;
            }
            const std::int32_t import_index = -dependency - 1;
            if (import_index < 0 || import_index >= import_count) {
                continue;
            }
            std::string containing;
            const Status status =
                resolve_import_containing_package(package, import_index, containing);
            if (!status) {
                return std::unexpected(status.error());
            }
            add_dependency_name(result.hard_packages, containing, self_name);
        }
    }

    // Soft package reference declarations.
    for (const NameRef& reference : package.soft_package_references.references) {
        if (package.names.is_none(reference)) {
            continue;
        }
        ValueResult<std::string> name = resolve_name_ref(package, reference);
        if (!name) {
            return std::unexpected(name.error());
        }
        add_dependency_name(result.soft_package_declarations, *name, self_name);
    }

    // Soft object path table package parts.
    for (const SoftObjectPath& path : package.soft_object_paths.entries) {
        std::string package_part;
        const Status status = package_extract_soft_path_package(package, path, false, package_part);
        if (!status) {
            return std::unexpected(status.error());
        }
        add_dependency_name(result.soft_object_path_packages, package_part, self_name);
    }

    // Registry-derived metadata sets.
    const BitArray& import_bits = package.asset_registry.dependency.import_used_in_game;
    for (std::int32_t bit = 0; bit < import_bits.num_bits && bit < import_count; ++bit) {
        if (!import_bits.get(bit)) {
            continue;
        }
        std::string containing;
        const Status status = resolve_import_containing_package(package, bit, containing);
        if (!status) {
            return std::unexpected(status.error());
        }
        add_dependency_name(result.registry_used_import_packages, containing, self_name);
    }
    const BitArray& soft_bits = package.asset_registry.dependency.soft_package_used_in_game;
    const std::size_t soft_declaration_count = package.soft_package_references.references.size();
    for (std::int32_t bit = 0;
         bit < soft_bits.num_bits && static_cast<std::size_t>(bit) < soft_declaration_count;
         ++bit) {
        if (!soft_bits.get(bit)) {
            continue;
        }
        const NameRef reference =
            package.soft_package_references.references[static_cast<std::size_t>(bit)];
        if (package.names.is_none(reference)) {
            continue;
        }
        ValueResult<std::string> name = resolve_name_ref(package, reference);
        if (!name) {
            return std::unexpected(name.error());
        }
        add_dependency_name(result.registry_used_soft_packages, *name, self_name);
    }
    for (const ExtraPackageDependency& extra :
         package.asset_registry.dependency.extra_package_dependencies) {
        if (package.names.is_none(extra.name)) {
            continue;
        }
        ValueResult<std::string> name = resolve_name_ref(package, extra.name);
        if (!name) {
            return std::unexpected(name.error());
        }
        add_dependency_name(result.registry_extra_packages, *name, self_name);
    }

    // Preload dependency edges, preserving ordering categories.
    const std::int64_t preload_size =
        static_cast<std::int64_t>(package.preload_dependencies.size());
    const ExportTable& exports = package.exports;
    for (std::size_t export_index = 0; export_index < exports.size(); ++export_index) {
        const ExportEntry& entry = exports[export_index];
        if (entry.first_export_dependency < 0) {
            continue;
        }
        const std::int32_t counts[4] = {entry.serialization_before_serialization_dependencies,
                                        entry.create_before_serialization_dependencies,
                                        entry.serialization_before_create_dependencies,
                                        entry.create_before_create_dependencies};
        for (std::int32_t category_index = 0; category_index < 4; ++category_index) {
            if (counts[category_index] < 0) {
                continue;
            }
            for (std::int32_t item = 0; item < counts[category_index]; ++item) {
                std::int64_t cursor = entry.first_export_dependency;
                for (std::int32_t skipped = 0; skipped <= category_index; ++skipped) {
                    if (skipped == category_index) {
                        cursor += item;
                    } else {
                        if (counts[skipped] < 0) {
                            cursor = -1;
                            break;
                        }
                        cursor += counts[skipped];
                    }
                }
                if (cursor < 0 || cursor >= preload_size) {
                    continue;
                }
                const std::int32_t target =
                    package.preload_dependencies[static_cast<std::size_t>(cursor)];
                if (target == 0) {
                    continue;
                }
                PackagePreloadDependencyEdge edge;
                edge.source_export_index = static_cast<std::int32_t>(export_index);
                edge.category = category_index + 1;
                edge.target_package_index = target;
                if (target < 0) {
                    const std::int32_t import_index = -target - 1;
                    if (import_index >= 0 && import_index < import_count) {
                        const Status status = resolve_import_containing_package(
                            package, import_index, edge.target_package_name);
                        if (!status) {
                            return std::unexpected(status.error());
                        }
                    }
                }
                result.preload_edges.push_back(std::move(edge));
            }
        }
    }
    return result;
}

} // namespace libuasset
