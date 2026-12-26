#include <libuasset/advanced/property/soft_path.h>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "package/package_tables.h"
#include "property/soft_path_decoded_internal.h"

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "soft-path-compat";
constexpr int32_t GInlineIndex = -1;
constexpr std::size_t GIndexBytes = sizeof(int32_t);

uasset_status malformed(uasset_error* error, const char* message) noexcept {
    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY, message, GSection);
}

uasset_status unsupported(uasset_error* error, const char* message) noexcept {
    return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION, message, GSection);
}

uasset_status normalize_error(uasset_error* error, Error source) {
    if (source.category == ErrorCategory::malformed_structure)
        source.category = ErrorCategory::malformed_property;
    return set_error(error, source);
}

uasset_status render_name(const Package& package, const NameRef& reference, std::string& out,
                      uasset_error* error) {
    if (package.names.is_none(reference))
        return UASSET_OK;
    const ValueResult<std::string> text = package.names.resolve_utf8(reference);
    if (!text)
        return normalize_error(error, text.error());
    out += *text;
    return UASSET_OK;
}

/** Fill a public decoded record from one internal SoftObjectPath. */
uasset_status export_path(const Package& package, const SoftObjectPath& path, int32_t table_index,
                      const VersionView& versions, uasset_soft_path_decoded& out, uasset_error* error) {
    out.encoding = static_cast<uint32_t>(UASSET_SOFT_PATH_ENCODING_MODERN);
    out.table_index = table_index;
    out.package_name = {0, 0};
    out.asset_name = {0, 0};
    out.legacy_asset_path = {0, 0};

    if (path.variant == SoftObjectPath::Variant::modern_direct) {
        out.encoding = static_cast<uint32_t>(UASSET_SOFT_PATH_ENCODING_MODERN);
        if (!versions.soft_object_path_utf8_subpaths())
            out.flags |= UASSET_SOFT_PATH_FLAG_HISTORICAL_SUBPATH;
        if (!path.legacy_raw_sub_path_wire.empty())
            out.flags |= UASSET_SOFT_PATH_FLAG_RAW_SUBPATH_WIRE;
        if (!versions.soft_object_path_trailing_nuls_maintained())
            out.flags |= UASSET_SOFT_PATH_FLAG_TRAILING_NUL_COMPAT;
        out.package_name = {path.package_name.index, path.package_name.number};
        out.asset_name = {path.asset_name.index, path.asset_name.number};
        std::string rendered;
        const uasset_status package_status = render_name(package, path.package_name, rendered, error);
        if (package_status != UASSET_OK)
            return package_status;
        const std::string package_text = rendered;
        const uasset_status asset_status = render_name(package, path.asset_name, rendered, error);
        if (asset_status != UASSET_OK)
            return asset_status;
        if (!package_text.empty() && rendered.size() != package_text.size())
            rendered.insert(package_text.size(), ".");
        if (!path.sub_path.bytes.empty()) {
            if (!rendered.empty())
                rendered.push_back(':');
            rendered += path.sub_path.bytes;
        }
        if (make_uasset_string(path.sub_path.bytes, &out.sub_path, error) != UASSET_OK)
            return error != nullptr ? error->code : UASSET_ERROR_INTERNAL;
        if (!path.legacy_raw_sub_path_wire.empty()) {
            const std::string raw(path.legacy_raw_sub_path_wire.begin(),
                                  path.legacy_raw_sub_path_wire.end());
            if (make_uasset_string(raw, &out.raw_sub_path_wire, error) != UASSET_OK) {
                uasset_string_release(&out.sub_path);
                return error != nullptr ? error->code : UASSET_ERROR_INTERNAL;
            }
        }
        if (make_uasset_string(rendered, &out.rendered_path, error) != UASSET_OK) {
            uasset_string_release(&out.sub_path);
            uasset_string_release(&out.raw_sub_path_wire);
            return error != nullptr ? error->code : UASSET_ERROR_INTERNAL;
        }
        return UASSET_OK;
    }
    if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        out.encoding = static_cast<uint32_t>(UASSET_SOFT_PATH_ENCODING_LEGACY_FNAME_FSTRING);
        out.legacy_asset_path = {path.legacy_asset_path.index, path.legacy_asset_path.number};
        std::string rendered;
        const uasset_status base_status = render_name(package, path.legacy_asset_path, rendered, error);
        if (base_status != UASSET_OK)
            return base_status;
        const std::string sub = path.legacy_sub_path.to_utf8();
        if (!sub.empty()) {
            rendered.push_back(':');
            rendered += sub;
        }
        if (make_uasset_string(sub, &out.sub_path, error) != UASSET_OK)
            return error != nullptr ? error->code : UASSET_ERROR_INTERNAL;
        if (make_uasset_string(rendered, &out.rendered_path, error) != UASSET_OK) {
            uasset_string_release(&out.sub_path);
            return error != nullptr ? error->code : UASSET_ERROR_INTERNAL;
        }
        return UASSET_OK;
    }
    out.encoding = static_cast<uint32_t>(UASSET_SOFT_PATH_ENCODING_LEGACY_FSTRING_ONLY);
    const std::string full = path.legacy_full_path.to_utf8();
    if (make_uasset_string(full, &out.full_path, error) != UASSET_OK)
        return error != nullptr ? error->code : UASSET_ERROR_INTERNAL;
    if (make_uasset_string(full, &out.rendered_path, error) != UASSET_OK) {
        uasset_string_release(&out.full_path);
        return error != nullptr ? error->code : UASSET_ERROR_INTERNAL;
    }
    return UASSET_OK;
}

/** Decode one archive soft-path value using the package's stored summary
 * count and parsed table entries to choose indexed or inline storage
 * (08-Object-References §6.3). Table presence is package data; the summary
 * count is validated against the parsed table size without re-applying a
 * separate FileVersionUE5 gate.
 * @param package Source package with stored versions, names, summary and table.
 * @param bytes Caller-bounded soft-path value bytes.
 * @param out Receives the decoded public record on success.
 * @param error Optional error output.
 * @return UASSET_OK or a normalized property error.
 */
uasset_status decode_compat(const Package& package, std::span<const std::uint8_t> bytes,
                        uasset_soft_path_decoded& out, uasset_error* error) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const int32_t declared = package.summary.soft_object_paths_count;
    const std::vector<SoftObjectPath>& entries = package.soft_object_paths.entries;
    if (declared < 0 || static_cast<std::size_t>(declared) != entries.size())
        return malformed(error, "Soft object path table does not match its declared count");

    uasset_soft_path_decoded result{};
    result.struct_size = sizeof(result);
    result.table_index = GInlineIndex;
    if (declared > 0) {
        if (bytes.size() != GIndexBytes)
            return malformed(error, "Indexed soft path value must be exactly four bytes");
        BinaryReader index_reader(bytes, package.byte_swapped);
        std::int32_t index = 0;
        if (!index_reader.read_i32(index))
            return malformed(error, "Truncated indexed soft path value");
        if (index < 0 || index >= declared)
            return malformed(error, "Soft path table index is outside the package table");
        const uasset_status exported = export_path(package, entries[static_cast<std::size_t>(index)],
                                               index, versions, result, error);
        if (exported != UASSET_OK)
            return exported;
        out = result;
        return UASSET_OK;
    }

    BinaryReader reader(bytes, package.byte_swapped);
    Diagnostics diagnostics;
    const ValueResult<SoftObjectPath> path =
        read_soft_object_path(reader, versions, package.names, package.limits, diagnostics);
    if (!path)
        return normalize_error(error, path.error());
    if (!reader.at_end())
        return malformed(error, "Inline soft path has trailing bytes");
    const uasset_status exported = export_path(package, *path, GInlineIndex, versions, result, error);
    if (exported != UASSET_OK)
        return exported;
    out = result;
    return UASSET_OK;
}

uasset_status locate_soft_path_tag(const Package& package, const uasset_tagged_stream_range& range,
                               std::uint32_t ordinal, std::span<const std::uint8_t>& value_out,
                               uasset_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return set_error(error, parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Soft path property ordinal is out of range", GSection);
    const TaggedPropertyTag& tag = tags[ordinal];
    if (tag.has_unknown_flags || tag.has_binary_or_native_serialize || tag.skipped_serialize ||
        tag.bool_true || !tag.has_value_bytes)
        return unsupported(error, "Soft path tag has unsupported flags or no value bytes");
    if (tag.array_index < 0)
        return malformed(error, "Soft path tag array index is negative");
    if (tag.modern) {
        if (tag.type_tree.size() != 1U)
            return unsupported(error, "Modern soft path tag lacks an exact root type");
        const TypeNameNode& root = tag.type_tree.front();
        if (root.name.number != 0 || !root.children.empty())
            return unsupported(error, "Modern soft path tag has unsupported type parameters");
    }
    if (tag.root_type_name != "SoftObjectProperty" && tag.root_type_name != "SoftClassProperty" &&
        tag.root_type_name != "AssetObjectProperty")
        return unsupported(error, "Tag is not a supported soft reference property");
    const std::uint64_t absolute = range.offset + tag.value_offset;
    if (absolute > parsed->payload.size() || tag.value_size > parsed->payload.size() - absolute)
        return malformed(error, "Soft path value exceeds the parsed payload");
    value_out = parsed->payload.subspan(static_cast<std::size_t>(absolute),
                                        static_cast<std::size_t>(tag.value_size));
    return UASSET_OK;
}
} // namespace

namespace libuasset::c_api_detail {

uasset_status export_soft_path_decoded(const Package& package, const SoftObjectPath& path,
                                   int32_t table_index, const VersionView& versions,
                                   uasset_soft_path_decoded& out, uasset_error* error) {
    return export_path(package, path, table_index, versions, out, error);
}

} // namespace libuasset::c_api_detail

void uasset_soft_path_decoded_release(uasset_soft_path_decoded* value) {
    if (value == nullptr)
        return;
    uasset_string_release(&value->sub_path);
    uasset_string_release(&value->raw_sub_path_wire);
    uasset_string_release(&value->full_path);
    uasset_string_release(&value->rendered_path);
    *value = {};
}

uasset_status uasset_package_decode_soft_path_compat(uasset_package* package, const uint8_t* data, size_t size,
                                             uasset_soft_path_decoded* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input and output are required", GSection);
            uasset_soft_path_decoded result{};
            const uasset_status status = decode_compat(
                package->package, std::span<const std::uint8_t>(data, size), result, error);
            if (status != UASSET_OK)
                return status;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected soft path compatibility decode error");
}

uasset_status uasset_package_get_soft_path_property_compat(uasset_package* package,
                                                   const uasset_tagged_stream_range* range,
                                                   uint32_t ordinal, uasset_soft_path_decoded* out,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, range and output are required", GSection);
            std::span<const std::uint8_t> value;
            const uasset_status located =
                locate_soft_path_tag(package->package, *range, ordinal, value, error);
            if (located != UASSET_OK)
                return located;
            uasset_soft_path_decoded result{};
            const uasset_status status = decode_compat(package->package, value, result, error);
            if (status != UASSET_OK)
                return status;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected soft path property compatibility error");
}
