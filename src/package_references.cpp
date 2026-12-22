#include "package_tables.h"

#include <limits>
#include <utility>

#include "package_table_util.h"

namespace libuasset {

namespace {

/** Size of an int32 field in bytes. */
constexpr std::uint64_t kInt32Size = 4U;
/** Size of an FName reference in bytes. */
constexpr std::uint64_t kNameRefSize = 8U;
/** Minimum legacy static soft-path size: one FString length prefix. */
constexpr std::uint64_t kLegacyStaticSoftPathMinSize = kInt32Size;
/** Minimum legacy UE4 soft-path size: FName reference plus FString prefix. */
constexpr std::uint64_t kLegacySoftPathMinSize = kNameRefSize + kInt32Size;
/** Minimum modern soft-path size: two FName references plus UTF-8 length prefix. */
constexpr std::uint64_t kModernSoftPathMinSize = 2U * kNameRefSize + kInt32Size;

} // namespace

Status DependsMap::read(BinaryReader& reader, std::int32_t export_count, std::int32_t offset,
                        std::int32_t import_count, std::uint64_t header_limit,
                        const ParseLimits& limits, Diagnostics& diagnostics,
                        std::uint64_t& end_offset) {
    export_dependencies.clear();
    present = offset != 0;
    if (!present) {
        end_offset = 0;
        return {};
    }
    if (export_count == 0) {
        end_offset = static_cast<std::uint64_t>(offset);
        return {};
    }
    if (offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "DependsOffset is negative", "depends-map"));
    }
    BinaryReader table_reader;
    const Status reader_status = read_header_limited_reader(
        reader, static_cast<std::uint64_t>(offset), header_limit, "depends-map", kInt32Size,
        table_reader);
    if (!reader_status) {
        return reader_status;
    }
    export_dependencies.resize(static_cast<std::size_t>(export_count));
    for (std::int32_t export_index = 0; export_index < export_count; ++export_index) {
        std::int32_t count = 0;
        Status status = table_reader.read_i32(count);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (count < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Dependency array count is negative", "depends-map",
                                              table_reader.position() - kInt32Size));
        }
        if (static_cast<std::uint64_t>(count) > limits.max_container_elements ||
            static_cast<std::uint64_t>(count) > table_reader.remaining() / kInt32Size) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Dependency array exceeds remaining input",
                                              "depends-map", table_reader.position() - kInt32Size));
        }
        std::vector<std::int32_t>& dependencies =
            export_dependencies[static_cast<std::size_t>(export_index)];
        dependencies.resize(static_cast<std::size_t>(count));
        for (std::int32_t& dependency : dependencies) {
            status = table_reader.read_i32(dependency);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = validate_package_index(dependency, export_count, import_count,
                                            "depends-map entry",
                                            table_reader.position() - kInt32Size);
            if (!status) {
                return std::unexpected(status.error());
            }
            if (dependency == 0) {
                diagnostics.warning(ErrorCategory::none,
                                    "DependsMap contains a null package index", "depends-map",
                                    true, table_reader.position() - kInt32Size);
            }
        }
    }
    end_offset = static_cast<std::uint64_t>(offset) + table_reader.position();
    return {};
}

Status DependsMap::write(BinaryWriter& writer) const {
    for (const std::vector<std::int32_t>& dependencies : export_dependencies) {
        if (dependencies.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Dependency array too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(dependencies.size()));
        for (std::int32_t dependency : dependencies) {
            writer.write_i32(dependency);
        }
    }
    return {};
}

ValueResult<SoftObjectPath> read_soft_object_path(BinaryReader& reader, const VersionView& versions,
                                                  const NameTable& names,
                                                  const ParseLimits& limits,
                                                  Diagnostics& diagnostics) {
    SoftObjectPath path;
    if (versions.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames)) {
        if (!versions.soft_object_path_utf8_subpaths()) {
            return std::unexpected(make_error(
                ErrorCategory::unsupported_operation,
                "Soft object path uses the FMB<192 compatibility subpath encoding, which is not "
                "fully specified (Specifications/08-Object-References.md section 6.2)",
                "soft-object-path", reader.position()));
        }
        path.variant = SoftObjectPath::Variant::modern_direct;
        Status status = reader.read_name_ref(path.package_name);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_name_ref(path.asset_name);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<FUtf8String> sub_path = reader.read_utf8_string(limits);
        if (!sub_path) {
            return std::unexpected(sub_path.error());
        }
        path.sub_path = std::move(*sub_path);
        status = names.validate_reference(path.package_name, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = names.validate_reference(path.asset_name, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        return path;
    }
    if (versions.ue4_at_least(ue4_version::kSoftObjectPath)) {
        path.variant = SoftObjectPath::Variant::legacy_fname_fstring;
        Status status = reader.read_name_ref(path.legacy_asset_path);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<FString> sub_path = reader.read_fstring(limits);
        if (!sub_path) {
            return std::unexpected(sub_path.error());
        }
        path.legacy_sub_path = std::move(*sub_path);
        status = names.validate_reference(path.legacy_asset_path, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        // Preserve stored subpath bytes exactly rather than applying the
        // historical trailing-NUL trimming workaround; preservation mode keeps
        // the original representation.
        diagnostics.info("Decoded legacy FName+FString soft object path", "soft-object-path");
        return path;
    }
    path.variant = SoftObjectPath::Variant::legacy_fstring_only;
    ValueResult<FString> full_path = reader.read_fstring(limits);
    if (!full_path) {
        return std::unexpected(full_path.error());
    }
    path.legacy_full_path = std::move(*full_path);
    diagnostics.info("Decoded legacy FString-only soft object path", "soft-object-path");
    return path;
}

Status write_soft_object_path(BinaryWriter& writer, const SoftObjectPath& path,
                              const VersionView& versions) {
    if (versions.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames)) {
        writer.write_name_ref(path.package_name);
        writer.write_name_ref(path.asset_name);
        return writer.write_utf8_string(path.sub_path);
    }
    if (versions.ue4_at_least(ue4_version::kSoftObjectPath)) {
        writer.write_name_ref(path.legacy_asset_path);
        return writer.write_fstring(path.legacy_sub_path);
    }
    return writer.write_fstring(path.legacy_full_path);
}

Status SoftObjectPathTable::read(BinaryReader& reader, std::int32_t count, std::int32_t offset,
                                 const VersionView& versions, const NameTable& names,
                                 std::uint64_t header_limit, const ParseLimits& limits,
                                 Diagnostics& diagnostics, std::uint64_t& end_offset) {
    entries.clear();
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
    if (count == 0) {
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
        read_header_limited_reader(reader, static_cast<std::uint64_t>(offset), header_limit,
                                   "soft-object-path-list", kInt32Size, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    const std::uint64_t minimum_path_size =
        versions.soft_object_path_utf8_subpaths()
            ? kModernSoftPathMinSize
            : (versions.ue4_at_least(ue4_version::kSoftObjectPath) ? kLegacySoftPathMinSize
                                                                   : kLegacyStaticSoftPathMinSize);
    if (static_cast<std::uint64_t>(count) >
        table_reader.remaining() / minimum_path_size) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Soft object path count exceeds remaining input", "soft-object-path-list",
            table_reader.position()));
    }
    entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        ValueResult<SoftObjectPath> path =
            read_soft_object_path(table_reader, versions, names, limits, diagnostics);
        if (!path) {
            return std::unexpected(path.error());
        }
        entries.push_back(std::move(*path));
    }
    end_offset = static_cast<std::uint64_t>(offset) + table_reader.position();
    return {};
}

Status SoftObjectPathTable::write(BinaryWriter& writer, const VersionView& versions) const {
    for (const SoftObjectPath& path : entries) {
        const Status status = write_soft_object_path(writer, path, versions);
        if (!status) {
            return status;
        }
    }
    return {};
}

} // namespace libuasset
