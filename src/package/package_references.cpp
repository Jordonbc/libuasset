// SPDX-License-Identifier: MPL-2.0

#include "package/package_tables.h"

#include "format/section_util.h"

#include <limits>
#include <set>
#include <utility>
#include <vector>

#include "package/package.h"
#include "package/package_dependencies.h"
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
        ValueResult<std::vector<std::uint8_t>> raw =
            reader.copy_at(start, reader.position() - start);
        if (!raw) {
            return std::unexpected(raw.error());
        }
        result.raw_wire = std::move(*raw);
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
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(count));
        const Status bytes_status = reader.read_into(bytes);
        if (!bytes_status) {
            return std::unexpected(bytes_status.error());
        }
        ValueResult<std::vector<std::uint8_t>> raw =
            reader.copy_at(start, reader.position() - start);
        if (!raw) {
            return std::unexpected(raw.error());
        }
        result.raw_wire = std::move(*raw);
        result.logical.bytes.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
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
    ValueResult<std::vector<std::uint8_t>> raw = reader.copy_at(start, reader.position() - start);
    if (!raw) {
        return std::unexpected(raw.error());
    }
    result.raw_wire = std::move(*raw);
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

/** Copies aggregated dependency classes into the public full-package set. */
PackageDependencySet to_dependency_set(DependencyCollection&& collection) {
    PackageDependencySet result;
    result.hard_packages = std::move(collection.classes[0]);
    result.soft_package_declarations = std::move(collection.classes[1]);
    result.soft_object_path_packages = std::move(collection.classes[2]);
    result.registry_used_import_packages = std::move(collection.classes[3]);
    result.registry_used_soft_packages = std::move(collection.classes[4]);
    result.registry_extra_packages = std::move(collection.classes[5]);
    result.preload_edges = std::move(collection.preload_edges);
    return result;
}

} // namespace

ValueResult<PackageDependencySet> collect_package_dependencies(const Package& package) {
    ValueResult<DependencyCollection> collection = collect_dependencies(
        make_package_dependency_table_view(package), GDependencyAllSources, nullptr);
    if (!collection) {
        return std::unexpected(collection.error());
    }
    return to_dependency_set(std::move(*collection));
}

} // namespace libuasset
