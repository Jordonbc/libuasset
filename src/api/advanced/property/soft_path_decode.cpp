// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/soft_path.h>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "api/advanced/property/soft_path_decode_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "package/package_tables.h"
#include "property/soft_path_decoded_internal.h"

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "soft-path-compat";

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

/** Fill a public decoded record from one internal SoftObjectPath. */
uasset_status export_path(const Package& package, const SoftObjectPath& path, int32_t table_index,
                          const VersionView& versions, uasset_soft_path_decoded& out,
                          uasset_error* error) {
    const ValueResult<DecodedSoftPath> decoded =
        soft_path_detail::decode_soft_path_decoded(package, path, table_index, versions);
    if (!decoded)
        return normalize_error(error, decoded.error());

    out.encoding = decoded->encoding;
    out.flags = decoded->flags;
    out.table_index = decoded->table_index;
    out.package_name = {decoded->package_name.index, decoded->package_name.number};
    out.asset_name = {decoded->asset_name.index, decoded->asset_name.number};
    out.legacy_asset_path = {decoded->legacy_asset_path.index, decoded->legacy_asset_path.number};
    out.sub_path = {0, 0};
    out.raw_sub_path_wire = {0, 0};
    out.full_path = {0, 0};
    out.rendered_path = {0, 0};

    const bool has_raw = !decoded->raw_sub_path_wire.empty();
    const bool fstring_only = decoded->encoding == GSoftPathEncodingLegacyFstringOnly;
    const auto fail = [error]() -> uasset_status {
        return error != nullptr ? error->code : UASSET_ERROR_INTERNAL;
    };
    if (!fstring_only && make_uasset_string(decoded->sub_path, &out.sub_path, error) != UASSET_OK)
        return fail();
    if (has_raw && make_uasset_string(decoded->raw_sub_path_wire, &out.raw_sub_path_wire, error) !=
                       UASSET_OK) {
        uasset_string_release(&out.sub_path);
        return fail();
    }
    if (fstring_only &&
        make_uasset_string(decoded->full_path, &out.full_path, error) != UASSET_OK) {
        uasset_string_release(&out.sub_path);
        uasset_string_release(&out.raw_sub_path_wire);
        return fail();
    }
    if (make_uasset_string(decoded->rendered_path, &out.rendered_path, error) != UASSET_OK) {
        uasset_string_release(&out.sub_path);
        uasset_string_release(&out.raw_sub_path_wire);
        uasset_string_release(&out.full_path);
        return fail();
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
    BinaryReader reader(bytes, package.byte_swapped);
    Diagnostics diagnostics;
    soft_path_detail::SoftPathReadOptions options;
    options.require_end = true;
    options.error.section = GSection;
    const ValueResult<soft_path_detail::SoftPathSelection> selected =
        soft_path_detail::read_soft_path_selection(package, reader, versions, package.limits,
                                                   diagnostics, options);
    if (!selected)
        return normalize_error(error, selected.error());

    uasset_soft_path_decoded result{};
    result.struct_size = sizeof(result);
    const uasset_status exported =
        export_path(package, selected->path, selected->table_index, versions, result, error);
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
                                       std::int32_t table_index, const VersionView& versions,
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

uasset_status uasset_package_decode_soft_path_compat(uasset_package* package, const uint8_t* data,
                                                     size_t size, uasset_soft_path_decoded* out,
                                                     uasset_error* error) {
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
                                                           uint32_t ordinal,
                                                           uasset_soft_path_decoded* out,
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
