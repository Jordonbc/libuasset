// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/soft_path.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <span>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/soft_path_decoded_internal.h"
#include "property/tagged_stock_struct.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::property_detail;

namespace {

constexpr const char* GSection = "soft-path-property";
constexpr const char* GSoftObjectProperty = "SoftObjectProperty";
constexpr const char* GSoftClassProperty = "SoftClassProperty";
constexpr const char* GAssetObjectProperty = "AssetObjectProperty";

/** Preserve meaningful offsets but describe broken value framing as such. */
uasset_status report_framing(uasset_error* out, const Error& source) {
    Error error = source;
    if (error.category == ErrorCategory::malformed_structure)
        error.category = ErrorCategory::malformed_property;
    return set_error(out, error);
}

/** Resolve schema-visible storage, without interpreting a display path or
 * collapsing numbered FNames into string values. */
uasset_status export_path(const SoftObjectPath& path, int32_t index, uasset_soft_path_value* out,
                          uasset_error* error) {
    soft_path_detail::SoftPathErrorContext context;
    context.section = GSection;
    const Status modern = soft_path_detail::require_modern_soft_path_value(path, context);
    if (!modern)
        return report_framing(error, modern.error());
    uasset_soft_path_value result{};
    result.table_index = index;
    result.package_name = {path.package_name.index, path.package_name.number};
    result.asset_name = {path.asset_name.index, path.asset_name.number};
    const uasset_status allocated =
        make_uasset_string(path.sub_path.bytes, &result.sub_path, error);
    if (allocated == UASSET_OK)
        *out = result;
    return allocated;
}

/** Select one modern value through the shared storage selection rules. */
ValueResult<soft_path_detail::SoftPathSelection> select_field(const Package& package,
                                                              std::span<const uint8_t> bytes) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    BinaryReader reader(bytes, package.byte_swapped);
    Diagnostics diagnostics;
    soft_path_detail::SoftPathReadOptions options;
    options.require_modern_versions = true;
    options.require_end = true;
    options.error.section = GSection;
    ValueResult<soft_path_detail::SoftPathSelection> selected =
        soft_path_detail::read_soft_path_selection(package, reader, versions, package.limits,
                                                   diagnostics, options);
    if (!selected)
        return selected;
    const Status modern =
        soft_path_detail::require_modern_soft_path_value(selected->path, options.error);
    if (!modern)
        return std::unexpected(modern.error());
    return selected;
}

/** Decode one modern soft-path value through the shared selector and translate
 * the selected path into the simple C record. */
uasset_status decode_value(const Package& package, std::span<const uint8_t> bytes,
                           uasset_soft_path_value* out, uasset_error* error) {
    const ValueResult<soft_path_detail::SoftPathSelection> selected = select_field(package, bytes);
    if (!selected)
        return report_framing(error, selected.error());
    return export_path(selected->path, selected->table_index, out, error);
}

/** Two exact, modern type identities share the archive representation. The
 * plain property has no type parameters; the stock struct must be native.
 * Historical soft descriptor tag names are accepted only when requested by a
 * read path; writes keep requiring the canonical SoftObjectProperty name. */
bool soft_path_tag(const TaggedPropertyTag& tag, bool allow_historical_alias) noexcept {
    if (unsupported_stock_struct_semantics(tag) || !tag.has_value_bytes || tag.skipped_serialize ||
        tag.array_index < 0 || !tag.modern || tag.type_tree.size() != 1)
        return false;
    const TypeNameNode& root = tag.type_tree.front();
    if (root.name.number == 0 && root.children.empty()) {
        const bool canonical = root.name_text == GSoftObjectProperty;
        const bool historical = allow_historical_alias && (root.name_text == GSoftClassProperty ||
                                                           root.name_text == GAssetObjectProperty);
        if (canonical || historical)
            return !tag.has_binary_or_native_serialize;
    }
    return tag.has_binary_or_native_serialize && stock_struct_identity(tag) == "SoftObjectPath";
}

/** A writable value in an exact modern tag; span stays borrowed until the
 * mutation commits. Reading additionally supports the existing native path
 * struct, but writes do not infer its ownership or dependency context. */
struct WritableSoftPath {
    std::span<const uint8_t> export_payload;
    size_t value_offset;
    size_t value_size;

    std::span<const uint8_t> value() const {
        return export_payload.subspan(value_offset, value_size);
    }
};

/** Locate a plain tagged soft property conservatively, without guessing at
 * an alternative serialized type or overloaded extension semantics. */
ValueResult<WritableSoftPath>
writable_path(const Package& package, const uasset_tagged_stream_range& range, uint32_t ordinal) {
    if (!package.summary.versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName))
        return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                          "Soft paths require complete-type property tags",
                                          GSection));
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Soft path property index is outside the stream",
                                          GSection));
    const TaggedPropertyTag& tag = tags[ordinal];
    if (parsed->stream.root_control_mask != 0 || !understood_struct_framing(parsed->stream) ||
        !soft_path_tag(tag, false) || tag.has_binary_or_native_serialize || tag.has_extensions)
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Not a verified plain modern soft path property",
                                          GSection));
    return WritableSoftPath{parsed->payload, static_cast<size_t>(range.offset + tag.value_offset),
                            tag.value_size};
}

/** Commit only the selected value span; no relocation and no partial writes. */
uasset_status replace_soft_path(Package& package, const uasset_tagged_stream_range& range,
                                const WritableSoftPath& field, const BinaryWriter& encoded,
                                uasset_error* error) {
    const std::span<const uint8_t> proposed(encoded.bytes());
    if (proposed.size() != field.value_size)
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Soft path replacement has a different encoded size", GSection);
    if (std::equal(proposed.begin(), proposed.end(), field.value().begin()))
        return UASSET_OK;
    std::vector<uint8_t> replacement(field.export_payload.begin(), field.export_payload.end());
    std::copy(proposed.begin(), proposed.end(),
              replacement.begin() + static_cast<ptrdiff_t>(field.value_offset));
    const ExportEntry& e = package.exports.entries()[range.export_index];
    const Status status = package.set_export_payload(range.export_index, replacement,
                                                     e.script_serialization_start_offset,
                                                     e.script_serialization_end_offset);
    return status ? UASSET_OK : report_framing(error, status.error());
}

} // namespace

uasset_status uasset_package_decode_soft_path_value(uasset_package* package, const uint8_t* data,
                                                    size_t size, uasset_soft_path_value* out,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !data || !out)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, input or output", GSection);
            return decode_value(package->package, {data, size}, out, error);
        },
        GSection, "Unexpected soft path decode failure");
}

uasset_status uasset_package_get_soft_path_property(uasset_package* package,
                                                    const uasset_tagged_stream_range* range,
                                                    uint32_t ordinal, uasset_soft_path_value* out,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, stream or output", GSection);
            if (!package->package.summary.versions.ue5_at_least(
                    ue5_version::kPropertyTagCompleteTypeName))
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_VERSION,
                                    "Tagged soft paths require complete-type property tags",
                                    GSection);
            const ValueResult<ParsedTaggedExport> parsed =
                parse_tagged_export(package->package, *range);
            if (!parsed)
                return report_framing(error, parsed.error());
            const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
            if (ordinal >= tags.size() || tags[ordinal].terminator)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Soft path property index is outside the stream", GSection);
            const TaggedPropertyTag& tag = tags[ordinal];
            if (!understood_struct_framing(parsed->stream) || !soft_path_tag(tag, true))
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Not a verified modern soft path property", GSection);
            const size_t offset = static_cast<size_t>(range->offset + tag.value_offset);
            return decode_value(package->package, parsed->payload.subspan(offset, tag.value_size),
                                out, error);
        },
        GSection, "Unexpected soft path property failure");
}

uasset_status uasset_package_set_soft_path_property_index(uasset_package* package,
                                                          const uasset_tagged_stream_range* range,
                                                          uint32_t ordinal,
                                                          int32_t replacement_index,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || replacement_index < 0)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid package, range or replacement index", GSection);
            Package& p = package->package;
            const ValueResult<WritableSoftPath> field = writable_path(p, *range, ordinal);
            if (!field)
                return report_framing(error, field.error());
            ValueResult<soft_path_detail::SoftPathSelection> selected =
                select_field(p, field->value());
            if (!selected)
                return report_framing(error, selected.error());
            const VersionView versions(p.summary.versions, p.summary.custom_versions);
            BinaryWriter encoded(p.byte_swapped);
            soft_path_detail::SoftPathErrorContext context;
            context.section = GSection;
            const Status edit = soft_path_detail::encode_soft_path_index_edit(
                p, *selected, replacement_index, versions, encoded, context);
            if (!edit)
                return report_framing(error, edit.error());
            return replace_soft_path(p, *range, *field, encoded, error);
        },
        GSection, "Unexpected indexed soft path edit failure");
}

uasset_status uasset_package_encode_soft_path_value(const uasset_package* package,
                                                    const uasset_soft_path_value* path,
                                                    uint8_t** out_data, size_t* out_size,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || path == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, soft path and outputs are required", GSection);
            }
            if (path->sub_path.length != 0U && path->sub_path.data == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid soft path names or subpath input", GSection);
            }
            soft_path_detail::SoftPathValue value;
            value.table_index = path->table_index;
            value.package_name = {path->package_name.index, path->package_name.number};
            value.asset_name = {path->asset_name.index, path->asset_name.number};
            value.sub_path = {reinterpret_cast<const uint8_t*>(path->sub_path.data),
                              path->sub_path.length};
            const Package& source = package->package;
            BinaryWriter writer(source.byte_swapped);
            soft_path_detail::SoftPathErrorContext context;
            context.section = GSection;
            const Status encoded =
                soft_path_detail::encode_soft_path_value(source, value, writer, context);
            if (!encoded)
                return report_framing(error, encoded.error());
            const std::vector<uint8_t> bytes = writer.take_bytes();
            return publish_uasset_bytes(bytes, out_data, out_size,
                                        "Soft path output allocation failed", GSection, error);
        },
        GSection, "Unexpected soft path encode failure");
}

uasset_status uasset_package_set_soft_path_property_inline(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    uasset_name_ref asset_name, const uint8_t* sub_path, size_t sub_path_length,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || (!sub_path && sub_path_length != 0))
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid package, range or replacement UTF-8 input", GSection);
            Package& p = package->package;
            const ValueResult<WritableSoftPath> field = writable_path(p, *range, ordinal);
            if (!field)
                return report_framing(error, field.error());
            ValueResult<soft_path_detail::SoftPathSelection> selected =
                select_field(p, field->value());
            if (!selected)
                return report_framing(error, selected.error());
            const VersionView versions(p.summary.versions, p.summary.custom_versions);
            BinaryWriter encoded(p.byte_swapped);
            soft_path_detail::SoftPathErrorContext context;
            context.section = GSection;
            const Status edit = soft_path_detail::encode_soft_path_inline_edit(
                p, *selected, {asset_name.index, asset_name.number}, {sub_path, sub_path_length},
                versions, encoded, context);
            if (!edit)
                return report_framing(error, edit.error());
            return replace_soft_path(p, *range, *field, encoded, error);
        },
        GSection, "Unexpected inline soft path edit failure");
}

uasset_status uasset_package_clear_soft_path_property_to_null(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    int32_t null_table_index, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || null_table_index < 0)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid package, range or null table index", GSection);
            Package& p = package->package;
            const ValueResult<WritableSoftPath> field = writable_path(p, *range, ordinal);
            if (!field)
                return report_framing(error, field.error());
            ValueResult<soft_path_detail::SoftPathSelection> selected =
                select_field(p, field->value());
            if (!selected)
                return report_framing(error, selected.error());
            const VersionView versions(p.summary.versions, p.summary.custom_versions);
            BinaryWriter encoded(p.byte_swapped);
            soft_path_detail::SoftPathErrorContext context;
            context.section = GSection;
            const Status edit = soft_path_detail::encode_soft_path_clear_edit(
                p, *selected, null_table_index, versions, encoded, context);
            if (!edit)
                return report_framing(error, edit.error());
            return replace_soft_path(p, *range, *field, encoded, error);
        },
        GSection, "Unexpected null soft path clear failure");
}
