// SPDX-License-Identifier: MPL-2.0

#include "property/soft_path_decoded_internal.h"

#include <utility>

#include "format/binary_types.h"
#include "package/package.h"

namespace libuasset::soft_path_detail {
namespace {

Error context_error(const SoftPathErrorContext& context, ErrorCategory category,
                    std::string message) {
    if (context.offset.has_value())
        return make_error(category, std::move(message), context.section, *context.offset);
    return make_error(category, std::move(message), context.section);
}

Status render_name(const Package& package, const NameRef& reference, std::string& out) {
    if (package.names.is_none(reference))
        return {};
    ValueResult<std::string> text = package.names.resolve_utf8(reference);
    if (!text) {
        Error error = text.error();
        if (error.category == ErrorCategory::malformed_structure)
            error.category = ErrorCategory::malformed_property;
        return std::unexpected(std::move(error));
    }
    out += *text;
    return {};
}

bool named_target(const Package& package, const SoftObjectPath& path) noexcept {
    return !package.names.is_none(path.package_name) && !package.names.is_none(path.asset_name);
}

Status write_inline_soft_path(const Package& package, NameRef package_name, NameRef asset_name,
                              std::span<const std::uint8_t> sub_path, const VersionView& versions,
                              BinaryWriter& writer, const SoftPathErrorContext& error) {
    if (package_name.number < 0 || asset_name.number < 0 ||
        sub_path.size() > package.limits.max_string_characters) {
        return std::unexpected(context_error(error, ErrorCategory::invalid_argument,
                                             "Invalid soft path names or subpath input"));
    }
    if (!package.names.validate_reference(package_name, package.limits) ||
        !package.names.validate_reference(asset_name, package.limits)) {
        return std::unexpected(context_error(error, ErrorCategory::invalid_argument,
                                             "Soft path name lies outside the package name table"));
    }
    SoftObjectPath path{};
    path.variant = SoftObjectPath::Variant::modern_direct;
    path.package_name = package_name;
    path.asset_name = asset_name;
    if (!sub_path.empty()) {
        path.sub_path.bytes.assign(reinterpret_cast<const char*>(sub_path.data()), sub_path.size());
    }
    if (!utf8_to_utf16(path.sub_path.bytes))
        return std::unexpected(context_error(error, ErrorCategory::invalid_argument,
                                             "Soft path subpath is not valid UTF-8"));
    const Status wrote = write_soft_object_path(writer, path, versions);
    if (!wrote)
        return std::unexpected(wrote.error());
    return {};
}

} // namespace

ValueResult<std::int32_t> validate_soft_path_table(const Package& package,
                                                   const SoftPathErrorContext& error) {
    const std::int32_t declared = package.summary.soft_object_paths_count;
    if (declared < 0 ||
        static_cast<std::size_t>(declared) != package.soft_object_paths.entries.size()) {
        return std::unexpected(
            context_error(error, ErrorCategory::malformed_property,
                          "Soft object path table does not match its declared count"));
    }
    return declared;
}

bool inline_soft_path_utf8_versions(const VersionView& versions) noexcept {
    return versions.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames) &&
           versions.soft_object_path_utf8_subpaths();
}

Status require_modern_soft_path_versions(const VersionView& versions,
                                         const SoftPathErrorContext& error) {
    if (!versions.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames) ||
        !versions.soft_object_path_utf8_subpaths() ||
        !versions.soft_object_path_trailing_nuls_maintained()) {
        return std::unexpected(context_error(error, ErrorCategory::unsupported_version,
                                             "Soft paths require UE5 1007+ and FortniteMain 193+"));
    }
    return {};
}

Status require_modern_soft_path_value(const SoftObjectPath& path,
                                      const SoftPathErrorContext& error) {
    if (path.variant != SoftObjectPath::Variant::modern_direct ||
        !path.legacy_raw_sub_path_wire.empty()) {
        return std::unexpected(context_error(error, ErrorCategory::unsupported_operation,
                                             "Soft path has an unverified historical string form"));
    }
    if (path.package_name.number < 0 || path.asset_name.number < 0) {
        return std::unexpected(context_error(error, ErrorCategory::malformed_property,
                                             "Invalid soft path name suffix"));
    }
    if (!utf8_to_utf16(path.sub_path.bytes)) {
        return std::unexpected(context_error(error, ErrorCategory::malformed_property,
                                             "Soft subpath is not valid UTF-8"));
    }
    return {};
}

ValueResult<SoftPathSelection>
read_soft_path_selection(const Package& package, BinaryReader& reader, const VersionView& versions,
                         const ParseLimits& limits, Diagnostics& diagnostics,
                         const SoftPathReadOptions& options) {
    if (options.require_modern_versions) {
        const Status modern = require_modern_soft_path_versions(versions, options.error);
        if (!modern)
            return std::unexpected(modern.error());
    }
    const ValueResult<std::int32_t> declared = validate_soft_path_table(package, options.error);
    if (!declared)
        return std::unexpected(declared.error());
    const std::vector<SoftObjectPath>& entries = package.soft_object_paths.entries;
    SoftPathSelection selection{};
    if (*declared > 0) {
        if (options.require_end && reader.remaining() != sizeof(std::int32_t)) {
            return std::unexpected(
                context_error(options.error, ErrorCategory::malformed_property,
                              "Indexed soft path must contain exactly four bytes"));
        }
        std::int32_t index = 0;
        const Status read = reader.read_i32(index);
        if (!read)
            return std::unexpected(read.error());
        if (index < 0 || index >= *declared) {
            return std::unexpected(context_error(options.error, ErrorCategory::malformed_property,
                                                 "Soft path index is outside the package table"));
        }
        selection.table_index = index;
        selection.path = entries[static_cast<std::size_t>(index)];
        return selection;
    }
    const ValueResult<SoftObjectPath> path =
        read_soft_object_path(reader, versions, package.names, limits, diagnostics);
    if (!path)
        return std::unexpected(path.error());
    if (options.require_end && !reader.at_end()) {
        return std::unexpected(context_error(options.error, ErrorCategory::malformed_property,
                                             "Inline soft path has trailing bytes"));
    }
    selection.table_index = GSoftPathInlineIndex;
    selection.path = *path;
    return selection;
}

Status encode_soft_path_value(const Package& package, const SoftPathValue& value,
                              BinaryWriter& writer, const SoftPathErrorContext& error) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const Status modern = require_modern_soft_path_versions(versions, error);
    if (!modern)
        return std::unexpected(modern.error());
    const ValueResult<std::int32_t> declared = validate_soft_path_table(package, error);
    if (!declared)
        return std::unexpected(declared.error());
    if (value.table_index >= 0) {
        if (*declared == 0 || value.table_index >= *declared) {
            return std::unexpected(context_error(error, ErrorCategory::invalid_argument,
                                                 "Soft path index is outside the package table"));
        }
        writer.write_i32(value.table_index);
        return {};
    }
    if (value.table_index != GSoftPathInlineIndex) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument, "Invalid soft path table index"));
    }
    if (*declared != 0) {
        return std::unexpected(context_error(error, ErrorCategory::unsupported_operation,
                                             "Inline soft path requires an empty package table"));
    }
    return write_inline_soft_path(package, value.package_name, value.asset_name, value.sub_path,
                                  versions, writer, error);
}

Status encode_soft_path_index_edit(const Package& package, const SoftPathSelection& current,
                                   std::int32_t replacement_index, const VersionView& versions,
                                   BinaryWriter& writer, const SoftPathErrorContext& error) {
    const Status modern = require_modern_soft_path_versions(versions, error);
    if (!modern)
        return std::unexpected(modern.error());
    const Status current_value = require_modern_soft_path_value(current.path, error);
    if (!current_value)
        return std::unexpected(current_value.error());
    const ValueResult<std::int32_t> declared = validate_soft_path_table(package, error);
    if (!declared)
        return std::unexpected(declared.error());
    if (current.table_index == GSoftPathInlineIndex || !named_target(package, current.path)) {
        return std::unexpected(context_error(error, ErrorCategory::unsupported_operation,
                                             "Expected a non-null indexed soft path"));
    }
    if (replacement_index < 0 || replacement_index >= *declared) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument,
                          "Replacement soft path index is outside the package table"));
    }
    writer.write_i32(replacement_index);
    BinaryReader next_reader(writer.bytes(), package.byte_swapped);
    Diagnostics diagnostics;
    SoftPathReadOptions options;
    options.require_modern_versions = true;
    options.require_end = true;
    options.error = error;
    const ValueResult<SoftPathSelection> next = read_soft_path_selection(
        package, next_reader, versions, package.limits, diagnostics, options);
    if (!next)
        return std::unexpected(next.error());
    const Status next_value = require_modern_soft_path_value(next->path, error);
    if (!next_value)
        return std::unexpected(next_value.error());
    if (!named_target(package, next->path) ||
        next->path.package_name != current.path.package_name) {
        return std::unexpected(context_error(error, ErrorCategory::unsupported_operation,
                                             "Replacement soft path changes its package identity"));
    }
    return {};
}

Status encode_soft_path_clear_edit(const Package& package, const SoftPathSelection& current,
                                   std::int32_t null_table_index, const VersionView& versions,
                                   BinaryWriter& writer, const SoftPathErrorContext& error) {
    const Status modern = require_modern_soft_path_versions(versions, error);
    if (!modern)
        return std::unexpected(modern.error());
    const Status current_value = require_modern_soft_path_value(current.path, error);
    if (!current_value)
        return std::unexpected(current_value.error());
    const ValueResult<std::int32_t> declared = validate_soft_path_table(package, error);
    if (!declared)
        return std::unexpected(declared.error());
    if (current.table_index == GSoftPathInlineIndex || !named_target(package, current.path)) {
        return std::unexpected(context_error(error, ErrorCategory::unsupported_operation,
                                             "Expected a non-null indexed soft path"));
    }
    if (null_table_index < 0 || null_table_index >= *declared) {
        return std::unexpected(context_error(error, ErrorCategory::invalid_argument,
                                             "Null soft path index is outside the package table"));
    }
    writer.write_i32(null_table_index);
    BinaryReader next_reader(writer.bytes(), package.byte_swapped);
    Diagnostics diagnostics;
    SoftPathReadOptions options;
    options.require_modern_versions = true;
    options.require_end = true;
    options.error = error;
    const ValueResult<SoftPathSelection> next = read_soft_path_selection(
        package, next_reader, versions, package.limits, diagnostics, options);
    if (!next)
        return std::unexpected(next.error());
    const Status next_value = require_modern_soft_path_value(next->path, error);
    if (!next_value)
        return std::unexpected(next_value.error());
    const bool null_path = package.names.is_none(next->path.package_name) &&
                           package.names.is_none(next->path.asset_name) &&
                           next->path.sub_path.bytes.empty();
    if (!null_path) {
        return std::unexpected(context_error(error, ErrorCategory::unsupported_operation,
                                             "Replacement index does not name a null soft path"));
    }
    return {};
}

Status encode_soft_path_inline_edit(const Package& package, const SoftPathSelection& current,
                                    NameRef asset_name, std::span<const std::uint8_t> sub_path,
                                    const VersionView& versions, BinaryWriter& writer,
                                    const SoftPathErrorContext& error) {
    const Status modern = require_modern_soft_path_versions(versions, error);
    if (!modern)
        return std::unexpected(modern.error());
    const Status current_value = require_modern_soft_path_value(current.path, error);
    if (!current_value)
        return std::unexpected(current_value.error());
    const ValueResult<std::int32_t> declared = validate_soft_path_table(package, error);
    if (!declared)
        return std::unexpected(declared.error());
    if (current.table_index != GSoftPathInlineIndex || !named_target(package, current.path)) {
        return std::unexpected(context_error(error, ErrorCategory::unsupported_operation,
                                             "Expected a non-null inline soft path"));
    }
    if (sub_path.size() != current.path.sub_path.bytes.size()) {
        return std::unexpected(context_error(error, ErrorCategory::unsupported_operation,
                                             "Inline soft path must keep its exact encoded width"));
    }
    if (asset_name.number < 0 || package.names.is_none(asset_name) ||
        !package.names.validate_reference(asset_name, package.limits)) {
        return std::unexpected(context_error(error, ErrorCategory::invalid_argument,
                                             "Invalid inline soft path replacement asset FName"));
    }
    SoftObjectPath path{};
    path.variant = SoftObjectPath::Variant::modern_direct;
    path.package_name = current.path.package_name;
    path.asset_name = asset_name;
    if (!sub_path.empty()) {
        path.sub_path.bytes.assign(reinterpret_cast<const char*>(sub_path.data()), sub_path.size());
    }
    if (!utf8_to_utf16(path.sub_path.bytes)) {
        return std::unexpected(context_error(error, ErrorCategory::invalid_argument,
                                             "Replacement soft subpath is not valid UTF-8"));
    }
    const Status wrote = write_soft_object_path(writer, path, versions);
    if (!wrote)
        return std::unexpected(wrote.error());
    return {};
}

ValueResult<DecodedSoftPath> decode_soft_path_decoded(const Package& package,
                                                      const SoftObjectPath& path,
                                                      std::int32_t table_index,
                                                      const VersionView& versions) {
    DecodedSoftPath out{};
    out.encoding = GSoftPathEncodingModern;
    out.table_index = table_index;

    if (path.variant == SoftObjectPath::Variant::modern_direct) {
        if (!versions.soft_object_path_utf8_subpaths())
            out.flags |= GSoftPathFlagHistoricalSubpath;
        if (!path.legacy_raw_sub_path_wire.empty())
            out.flags |= GSoftPathFlagRawSubpathWire;
        if (!versions.soft_object_path_trailing_nuls_maintained())
            out.flags |= GSoftPathFlagTrailingNulCompat;
        out.package_name = path.package_name;
        out.asset_name = path.asset_name;
        std::string rendered;
        const Status package_status = render_name(package, path.package_name, rendered);
        if (!package_status)
            return std::unexpected(package_status.error());
        const std::string package_text = rendered;
        const Status asset_status = render_name(package, path.asset_name, rendered);
        if (!asset_status)
            return std::unexpected(asset_status.error());
        if (!package_text.empty() && rendered.size() != package_text.size())
            rendered.insert(package_text.size(), ".");
        if (!path.sub_path.bytes.empty()) {
            if (!rendered.empty())
                rendered.push_back(':');
            rendered += path.sub_path.bytes;
        }
        out.sub_path = path.sub_path.bytes;
        out.raw_sub_path_wire.assign(path.legacy_raw_sub_path_wire.begin(),
                                     path.legacy_raw_sub_path_wire.end());
        out.rendered_path = std::move(rendered);
        return out;
    }
    if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        out.encoding = GSoftPathEncodingLegacyFnameFstring;
        out.legacy_asset_path = path.legacy_asset_path;
        std::string rendered;
        const Status base_status = render_name(package, path.legacy_asset_path, rendered);
        if (!base_status)
            return std::unexpected(base_status.error());
        const std::string sub = path.legacy_sub_path.to_utf8();
        if (!sub.empty()) {
            rendered.push_back(':');
            rendered += sub;
        }
        out.sub_path = sub;
        out.rendered_path = std::move(rendered);
        return out;
    }
    out.encoding = GSoftPathEncodingLegacyFstringOnly;
    const std::string full = path.legacy_full_path.to_utf8();
    out.full_path = full;
    out.rendered_path = full;
    return out;
}

} // namespace libuasset::soft_path_detail
