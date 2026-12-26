#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/advanced/package/name_types.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <span>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/tagged_stock_struct.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "soft-path-property";
constexpr int32_t GInline = -1;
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
    if (path.variant != SoftObjectPath::Variant::modern_direct ||
        !path.legacy_raw_sub_path_wire.empty())
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Soft path has an unverified historical string form", GSection);
    if (path.package_name.number < 0 || path.asset_name.number < 0)
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY, "Invalid soft path name suffix",
                            GSection);
    const ValueResult<std::u16string> valid = utf8_to_utf16(path.sub_path.bytes);
    if (!valid)
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY, "Soft subpath is not valid UTF-8",
                            GSection);
    uasset_soft_path_value result{};
    result.table_index = index;
    result.package_name = {path.package_name.index, path.package_name.number};
    result.asset_name = {path.asset_name.index, path.asset_name.number};
    const uasset_status allocated = make_uasset_string(path.sub_path.bytes, &result.sub_path, error);
    if (allocated == UASSET_OK)
        *out = result;
    return allocated;
}

/** Decode the storage chosen by the package summary count and parsed table
 * (08-Object-References §6.3), never by input length. Table presence is
 * package data; the summary count is validated against the parsed table size
 * without re-applying a separate FileVersionUE5 gate.
 * @param package Source package with stored versions, names, summary and table.
 * @param bytes Caller-bounded soft-path value bytes.
 * @param out Receives the decoded public value on success.
 * @param error Optional error output.
 * @return UASSET_OK or a classified error.
 */
uasset_status decode_value(const Package& package, std::span<const uint8_t> bytes,
                       uasset_soft_path_value* out, uasset_error* error) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    if (!versions.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames) ||
        !versions.soft_object_path_utf8_subpaths() ||
        !versions.soft_object_path_trailing_nuls_maintained())
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_VERSION,
                            "Soft paths require UE5 1007+ and FortniteMain 193+", GSection);

    const int32_t declared = package.summary.soft_object_paths_count;
    const std::vector<SoftObjectPath>& entries = package.soft_object_paths.entries;
    if (declared < 0 || static_cast<size_t>(declared) != entries.size())
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Soft object path table does not match its declared count", GSection);
    BinaryReader reader(bytes, package.byte_swapped);
    if (declared > 0) {
        if (bytes.size() != sizeof(int32_t))
            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Indexed soft path must contain exactly four bytes", GSection);
        int32_t index = 0;
        const Status read = reader.read_i32(index);
        if (!read)
            return report_framing(error, read.error());
        if (index < 0 || index >= declared)
            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Soft path index is outside the package table", GSection);
        return export_path(entries[static_cast<size_t>(index)], index, out, error);
    }

    Diagnostics diagnostics;
    const ValueResult<SoftObjectPath> path =
        read_soft_object_path(reader, versions, package.names, package.limits, diagnostics);
    if (!path)
        return report_framing(error, path.error());
    if (!reader.at_end())
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Inline soft path has trailing bytes", GSection);
    return export_path(*path, GInline, out, error);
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
ValueResult<WritableSoftPath> writable_path(const Package& package,
                                            const uasset_tagged_stream_range& range, uint32_t ordinal) {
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

/** Manage the temporary owned C snapshot produced by the existing decoder. */
struct ScopedPath {
    uasset_soft_path_value value{};
    ScopedPath() = default;
    ScopedPath(const ScopedPath&) = delete;
    ScopedPath& operator=(const ScopedPath&) = delete;
    ~ScopedPath() {
        uasset_string_release(&value.sub_path);
    }
};

/** A dependency-sensitive edit requires present target identities. */
bool named_target(const Package& package, const uasset_soft_path_value& path) noexcept {
    return !package.names.is_none({path.package_name.index, path.package_name.number}) &&
           !package.names.is_none({path.asset_name.index, path.asset_name.number});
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

uasset_status uasset_package_decode_soft_path_value(uasset_package* package, const uint8_t* data, size_t size,
                                            uasset_soft_path_value* out, uasset_error* error) {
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
                                            const uasset_tagged_stream_range* range, uint32_t ordinal,
                                            uasset_soft_path_value* out, uasset_error* error) {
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
                                                  uint32_t ordinal, int32_t replacement_index,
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
            ScopedPath previous;
            uasset_status status = decode_value(p, field->value(), &previous.value, error);
            if (status != UASSET_OK)
                return status;
            if (previous.value.table_index == GInline || !named_target(p, previous.value))
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Expected a non-null indexed soft path", GSection);
            if (replacement_index >= p.summary.soft_object_paths_count)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Replacement soft path index is outside the package table",
                                    GSection);

            BinaryWriter encoded(p.byte_swapped);
            encoded.write_i32(replacement_index);
            ScopedPath next;
            status = decode_value(p, encoded.bytes(), &next.value, error);
            if (status != UASSET_OK)
                return status;
            if (!named_target(p, next.value) ||
                previous.value.package_name.index != next.value.package_name.index ||
                previous.value.package_name.number != next.value.package_name.number)
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Replacement soft path changes its package identity", GSection);
            return replace_soft_path(p, *range, *field, encoded, error);
        },
        GSection, "Unexpected indexed soft path edit failure");
}

uasset_status uasset_package_encode_soft_path_value(const uasset_package* package,
                                            const uasset_soft_path_value* path, uint8_t** out_data,
                                            size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || path == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, soft path and outputs are required", GSection);
            }
            const Package& source = package->package;
            const VersionView versions(source.summary.versions, source.summary.custom_versions);
            if (!versions.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames) ||
                !versions.soft_object_path_utf8_subpaths() ||
                !versions.soft_object_path_trailing_nuls_maintained()) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_VERSION,
                                    "Soft path encoding requires UE5 1007+ and FortniteMain 193+",
                                    GSection);
            }
            const std::int32_t declared = source.summary.soft_object_paths_count;
            const std::vector<SoftObjectPath>& entries = source.soft_object_paths.entries;
            if (declared < 0 || static_cast<size_t>(declared) != entries.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "Soft object path table does not match its declared count",
                                    GSection);
            }
            BinaryWriter writer(source.byte_swapped);
            if (path->table_index >= 0) {
                if (declared == 0 || path->table_index >= declared) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Soft path index is outside the package table", GSection);
                }
                writer.write_i32(path->table_index);
            } else if (path->table_index == GInline) {
                if (declared != 0) {
                    return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                        "Inline soft path requires an empty package table",
                                        GSection);
                }
                if (path->package_name.number < 0 || path->asset_name.number < 0 ||
                    path->sub_path.length > source.limits.max_string_characters ||
                    (path->sub_path.length != 0U && path->sub_path.data == nullptr)) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Invalid soft path names or subpath input", GSection);
                }
                const NameRef package_name{path->package_name.index, path->package_name.number};
                const NameRef asset_name{path->asset_name.index, path->asset_name.number};
                if (!source.names.validate_reference(package_name, source.limits) ||
                    !source.names.validate_reference(asset_name, source.limits)) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Soft path name lies outside the package name table",
                                        GSection);
                }
                SoftObjectPath resolved{};
                resolved.variant = SoftObjectPath::Variant::modern_direct;
                resolved.package_name = package_name;
                resolved.asset_name = asset_name;
                if (path->sub_path.length != 0U) {
                    resolved.sub_path.bytes.assign(path->sub_path.data, path->sub_path.length);
                }
                if (!utf8_to_utf16(resolved.sub_path.bytes)) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Soft path subpath is not valid UTF-8", GSection);
                }
                const Status wrote = write_soft_object_path(writer, resolved, versions);
                if (!wrote)
                    return report_framing(error, wrote.error());
            } else {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid soft path table index", GSection);
            }
            const std::vector<uint8_t> bytes = writer.take_bytes();
            return publish_uasset_bytes(bytes, out_data, out_size, "Soft path output allocation failed",
                                    GSection, error);
        },
        GSection, "Unexpected soft path encode failure");
}

uasset_status uasset_package_set_soft_path_property_inline(uasset_package* package,
                                                   const uasset_tagged_stream_range* range,
                                                   uint32_t ordinal, uasset_name_ref asset_name,
                                                   const uint8_t* sub_path, size_t sub_path_length,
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
            ScopedPath previous;
            uasset_status status = decode_value(p, field->value(), &previous.value, error);
            if (status != UASSET_OK)
                return status;
            if (previous.value.table_index != GInline || !named_target(p, previous.value))
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Expected a non-null inline soft path", GSection);
            if (sub_path_length != previous.value.sub_path.length)
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Inline soft path must keep its exact encoded width", GSection);
            const NameRef replacement{asset_name.index, asset_name.number};
            if (replacement.number < 0 || p.names.is_none(replacement) ||
                !p.names.validate_reference(replacement, p.limits))
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid inline soft path replacement asset FName", GSection);

            SoftObjectPath path{};
            path.package_name = {previous.value.package_name.index,
                                 previous.value.package_name.number};
            path.asset_name = replacement;
            if (sub_path_length != 0)
                path.sub_path.bytes.assign(reinterpret_cast<const char*>(sub_path),
                                           sub_path_length);
            if (!utf8_to_utf16(path.sub_path.bytes))
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Replacement soft subpath is not valid UTF-8", GSection);
            const VersionView versions(p.summary.versions, p.summary.custom_versions);
            BinaryWriter encoded(p.byte_swapped);
            const Status wrote = write_soft_object_path(encoded, path, versions);
            if (!wrote)
                return report_framing(error, wrote.error());
            return replace_soft_path(p, *range, *field, encoded, error);
        },
        GSection, "Unexpected inline soft path edit failure");
}

uasset_status uasset_package_clear_soft_path_property_to_null(uasset_package* package,
                                                      const uasset_tagged_stream_range* range,
                                                      uint32_t ordinal, int32_t null_table_index,
                                                      uasset_error* error) {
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
            ScopedPath previous;
            uasset_status status = decode_value(p, field->value(), &previous.value, error);
            if (status != UASSET_OK)
                return status;
            if (previous.value.table_index == GInline || !named_target(p, previous.value))
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Expected a non-null indexed soft path", GSection);
            if (null_table_index >= p.summary.soft_object_paths_count)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Null soft path index is outside the package table", GSection);
            BinaryWriter encoded(p.byte_swapped);
            encoded.write_i32(null_table_index);
            ScopedPath next;
            status = decode_value(p, encoded.bytes(), &next.value, error);
            if (status != UASSET_OK)
                return status;
            const bool null_path =
                p.names.is_none({next.value.package_name.index, next.value.package_name.number}) &&
                p.names.is_none({next.value.asset_name.index, next.value.asset_name.number}) &&
                next.value.sub_path.length == 0U;
            if (!null_path)
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Replacement index does not name a null soft path", GSection);
            return replace_soft_path(p, *range, *field, encoded, error);
        },
        GSection, "Unexpected null soft path clear failure");
}
