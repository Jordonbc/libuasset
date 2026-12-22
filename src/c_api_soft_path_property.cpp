#include "libuasset/libuasset_soft_path_property.h"

#include <span>

#include "c_api_tagged_internal.h"
#include "tagged_stock_struct.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "soft-path-property";
constexpr int32_t GInline = -1;

/** Preserve meaningful offsets but describe broken value framing as such. */
lu_status report_framing(lu_error* out, const Error& source) {
    Error error = source;
    if (error.category == ErrorCategory::malformed_structure)
        error.category = ErrorCategory::malformed_property;
    return set_error(out, error);
}

/** Resolve schema-visible storage, without interpreting a display path or
 * collapsing numbered FNames into string values. */
lu_status export_path(const SoftObjectPath& path, int32_t index, lu_soft_path_value* out,
                      lu_error* error) {
    if (path.variant != SoftObjectPath::Variant::modern_direct ||
        !path.legacy_raw_sub_path_wire.empty())
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Soft path has an unverified historical string form", GSection);
    if (path.package_name.number < 0 || path.asset_name.number < 0)
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY, "Invalid soft path name suffix",
                            GSection);
    const ValueResult<std::u16string> valid = utf8_to_utf16(path.sub_path.bytes);
    if (!valid)
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY, "Soft subpath is not valid UTF-8",
                            GSection);
    lu_soft_path_value result{};
    result.table_index = index;
    result.package_name = {path.package_name.index, path.package_name.number};
    result.asset_name = {path.asset_name.index, path.asset_name.number};
    const lu_status allocated = make_lu_string(path.sub_path.bytes, &result.sub_path, error);
    if (allocated == LU_OK)
        *out = result;
    return allocated;
}

/** Decode the storage chosen by the package archive, never by input length. */
lu_status decode_value(const Package& package, std::span<const uint8_t> bytes,
                       lu_soft_path_value* out, lu_error* error) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    if (!versions.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames) ||
        !versions.soft_object_path_utf8_subpaths() ||
        !versions.soft_object_path_trailing_nuls_maintained())
        return tagged_error(error, LU_ERROR_UNSUPPORTED_VERSION,
                            "Soft paths require UE5 1007+ and FortniteMain 193+", GSection);

    const int32_t declared = package.summary.soft_object_paths_count;
    const std::vector<SoftObjectPath>& entries = package.soft_object_paths.entries;
    const bool table_available = versions.ue5_at_least(ue5_version::kAddSoftObjectPathList);
    if (declared < 0 || static_cast<size_t>(declared) != entries.size() ||
        (!table_available && declared != 0))
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Soft object path table does not match its declared count", GSection);
    BinaryReader reader(bytes, package.byte_swapped);
    if (declared > 0) {
        if (bytes.size() != sizeof(int32_t))
            return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                "Indexed soft path must contain exactly four bytes", GSection);
        int32_t index = 0;
        const Status read = reader.read_i32(index);
        if (!read)
            return report_framing(error, read.error());
        if (index < 0 || index >= declared)
            return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                "Soft path index is outside the package table", GSection);
        return export_path(entries[static_cast<size_t>(index)], index, out, error);
    }

    Diagnostics diagnostics;
    const ValueResult<SoftObjectPath> path =
        read_soft_object_path(reader, versions, package.names, ParseLimits{}, diagnostics);
    if (!path)
        return report_framing(error, path.error());
    if (!reader.at_end())
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Inline soft path has trailing bytes", GSection);
    return export_path(*path, GInline, out, error);
}

/** Two exact, modern type identities share the archive representation. The
 * plain property has no type parameters; the stock struct must be native. */
bool soft_path_tag(const TaggedPropertyTag& tag) noexcept {
    if (unsupported_stock_struct_semantics(tag) || !tag.has_value_bytes || tag.skipped_serialize ||
        tag.array_index < 0 || !tag.modern || tag.type_tree.size() != 1)
        return false;
    const TypeNameNode& root = tag.type_tree.front();
    if (root.name_text == "SoftObjectProperty" && root.name.number == 0 && root.children.empty())
        return !tag.has_binary_or_native_serialize;
    return tag.has_binary_or_native_serialize && stock_struct_identity(tag) == "SoftObjectPath";
}

} // namespace

lu_status lu_package_decode_soft_path_value(lu_package* package, const uint8_t* data, size_t size,
                                            lu_soft_path_value* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !data || !out)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing package, input or output", GSection);
            return decode_value(package->package, {data, size}, out, error);
        },
        GSection, "Unexpected soft path decode failure");
}

lu_status lu_package_get_soft_path_property(lu_package* package,
                                            const lu_tagged_stream_range* range, uint32_t ordinal,
                                            lu_soft_path_value* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing package, stream or output", GSection);
            if (!package->package.summary.versions.ue5_at_least(
                    ue5_version::kPropertyTagCompleteTypeName))
                return tagged_error(error, LU_ERROR_UNSUPPORTED_VERSION,
                                    "Tagged soft paths require complete-type property tags",
                                    GSection);
            const ValueResult<ParsedTaggedExport> parsed =
                parse_tagged_export(package->package, *range);
            if (!parsed)
                return report_framing(error, parsed.error());
            const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
            if (ordinal >= tags.size() || tags[ordinal].terminator)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Soft path property index is outside the stream", GSection);
            const TaggedPropertyTag& tag = tags[ordinal];
            if (!understood_struct_framing(parsed->stream) || !soft_path_tag(tag))
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Not a verified modern soft path property", GSection);
            const size_t offset = static_cast<size_t>(range->offset + tag.value_offset);
            return decode_value(package->package, parsed->payload.subspan(offset, tag.value_size),
                                out, error);
        },
        GSection, "Unexpected soft path property failure");
}
