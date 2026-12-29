// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/schema/schema_match.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"

#include "api/advanced/schema/c_api_schema_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "package/package_tables.h"
#include "schema/schema_match_service.h"
#include "schema/schema_match_struct_map.h"

namespace {

constexpr const char* GSection = "schema-match";

static_assert(libuasset::schema_match_detail::GSchemaMatchName == UASSET_SCHEMA_MATCH_NAME);
static_assert(libuasset::schema_match_detail::GSchemaMatchType == UASSET_SCHEMA_MATCH_TYPE);
static_assert(libuasset::schema_match_detail::GSchemaMatchArrayIndex ==
              UASSET_SCHEMA_MATCH_ARRAY_INDEX);
static_assert(libuasset::schema_match_detail::GSchemaMatchTypeTree ==
              UASSET_SCHEMA_MATCH_TYPE_TREE);
static_assert(libuasset::schema_match_detail::GSchemaMatchStructPath ==
              UASSET_SCHEMA_MATCH_STRUCT_PATH);
static_assert(libuasset::schema_match_detail::GSchemaMatchStructGuid ==
              UASSET_SCHEMA_MATCH_STRUCT_GUID);
static_assert(libuasset::schema_match_detail::GSchemaMatchStructExpectedGuid ==
              UASSET_SCHEMA_MATCH_STRUCT_EXPECTED_GUID);
static_assert(libuasset::schema_match_detail::GSchemaStructMapPath ==
              UASSET_SCHEMA_MATCH_STRUCT_MAP_PATH);
static_assert(libuasset::schema_match_detail::GSchemaStructMapModernGuid ==
              UASSET_SCHEMA_MATCH_STRUCT_MAP_MODERN_GUID);
static_assert(libuasset::schema_match_detail::GSchemaStructMapLegacyGuid ==
              UASSET_SCHEMA_MATCH_STRUCT_MAP_LEGACY_GUID);
static_assert(libuasset::schema_match_detail::GSchemaStructMapExpectedGuid ==
              UASSET_SCHEMA_MATCH_STRUCT_MAP_EXPECTED_GUID);

using libuasset::NameRef;
using libuasset::Package;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::schema_detail::SchemaNodeView;
using libuasset::schema_match_detail::copy_guid;
using libuasset::schema_match_detail::SchemaPropertyMatchReport;
using libuasset::schema_match_detail::SchemaPropertyMatchTag;
using libuasset::schema_match_detail::SchemaPropertyOmitted;
using libuasset::schema_match_detail::StructMapEntry;
using libuasset::schema_match_detail::StructMapIndex;

/** Owned schema property match report handle. */
struct SchemaMatchReport {
    std::vector<uasset_schema_match_tag_info> tags;
    std::vector<std::string> tag_struct_paths;
    std::vector<std::string> tag_struct_guid_names;
    std::vector<uasset_schema_match_omitted_info> omitted;
};

/** Converts one opaque public report handle to private owned storage. */
SchemaMatchReport* as_storage(const uasset_schema_match_report* report) noexcept {
    return reinterpret_cast<SchemaMatchReport*>(const_cast<uasset_schema_match_report*>(report));
}

/** Releases one opaque public report handle. */
void destroy_report(uasset_schema_match_report* report) noexcept {
    delete as_storage(report);
}

/** Converts one internal name reference to the public C ABI representation. */
uasset_name_ref schema_match_to_public(const NameRef& reference) noexcept {
    uasset_name_ref result{};
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

/** Validates public struct mapping entries before any conversion allocation or traversal. */
libuasset::Status validate_public_struct_map(const uasset_schema_match_struct_map_entry* struct_map,
                                             std::uint32_t struct_map_count,
                                             const libuasset::ParseLimits& limits) {
    const libuasset::Status count_status =
        libuasset::schema_match_detail::validate_struct_map_count(struct_map, struct_map_count,
                                                                  limits);
    if (!count_status) {
        return count_status;
    }
    for (std::uint32_t index = 0U; index < struct_map_count; ++index) {
        const uasset_schema_match_struct_map_entry& entry = struct_map[index];
        const libuasset::Status header_status =
            libuasset::schema_match_detail::validate_struct_map_entry_header(
                entry.struct_size,
                static_cast<std::uint32_t>(sizeof(uasset_schema_match_struct_map_entry)),
                std::span<const std::uint8_t>(entry.reserved));
        if (!header_status) {
            return header_status;
        }
    }
    return {};
}

/** Converts validated public struct mapping entries into the private representation. */
std::vector<StructMapEntry>
convert_public_struct_map(const uasset_schema_match_struct_map_entry* struct_map,
                          std::uint32_t struct_map_count) {
    std::vector<StructMapEntry> converted;
    if (struct_map == nullptr || struct_map_count == 0U) {
        return converted;
    }
    converted.reserve(struct_map_count);
    for (std::uint32_t index = 0U; index < struct_map_count; ++index) {
        const uasset_schema_match_struct_map_entry& source = struct_map[index];
        StructMapEntry entry{};
        entry.struct_size = source.struct_size;
        entry.kind = source.kind;
        entry.stored_text = source.stored_text;
        entry.expected_path = source.expected_path;
        std::memcpy(entry.stored_legacy_guid, source.stored_legacy_guid,
                    sizeof(entry.stored_legacy_guid));
        std::memcpy(entry.reserved, source.reserved, sizeof(entry.reserved));
        entry.expected_modern_guid = source.expected_modern_guid;
        std::memcpy(entry.expected_legacy_guid, source.expected_legacy_guid,
                    sizeof(entry.expected_legacy_guid));
        converted.push_back(entry);
    }
    return converted;
}

/** Packs the private match result into the owned public report layout. */
std::unique_ptr<SchemaMatchReport> pack_report(SchemaPropertyMatchReport&& matches) {
    std::unique_ptr<SchemaMatchReport> report = std::make_unique<SchemaMatchReport>();
    report->tags.reserve(matches.tags.size());
    report->tag_struct_paths.reserve(matches.tags.size());
    report->tag_struct_guid_names.reserve(matches.tags.size());
    for (SchemaPropertyMatchTag& match : matches.tags) {
        uasset_schema_match_tag_info info{};
        info.struct_size = static_cast<std::uint32_t>(sizeof(info));
        info.tag_ordinal = match.tag_ordinal;
        info.schema_node_index = match.schema_node_index;
        info.match_flags = match.match_flags;
        info.is_duplicate = match.is_duplicate ? 1U : 0U;
        info.tag_name = schema_match_to_public(match.tag_name);
        info.tag_root_type = schema_match_to_public(match.tag_root_type);
        info.schema_name = schema_match_to_public(match.schema_name);
        info.array_index = match.array_index;
        info.has_array_index = match.has_array_index ? 1U : 0U;
        info.has_property_guid = match.has_property_guid ? 1U : 0U;
        info.skipped_serialize = match.skipped_serialize ? 1U : 0U;
        if (match.has_property_guid) {
            copy_guid(match.property_guid, info.property_guid);
        }
        if (match.has_struct_identity) {
            info.has_struct_identity = 1U;
            info.tag_struct_name = schema_match_to_public(match.tag_struct_name);
        }
        if (match.has_struct_guid_name) {
            info.has_struct_guid_name = 1U;
            info.tag_struct_guid_name = schema_match_to_public(match.tag_struct_guid_name);
        }
        if (match.has_legacy_struct_guid) {
            info.has_legacy_struct_guid = 1U;
            std::memcpy(info.tag_legacy_struct_guid, match.legacy_struct_guid,
                        sizeof(info.tag_legacy_struct_guid));
        }
        report->tags.push_back(info);
        report->tag_struct_paths.push_back(std::move(match.struct_path));
        report->tag_struct_guid_names.push_back(std::move(match.struct_guid_name_text));
    }
    report->omitted.reserve(matches.omitted.size());
    for (const SchemaPropertyOmitted& omitted : matches.omitted) {
        uasset_schema_match_omitted_info info{};
        info.struct_size = static_cast<std::uint32_t>(sizeof(info));
        info.schema_node_index = omitted.schema_node_index;
        info.property_kind = omitted.property_kind;
        info.array_dim = omitted.array_dim;
        info.name = schema_match_to_public(omitted.name);
        info.type_name = schema_match_to_public(omitted.type_name);
        report->omitted.push_back(info);
    }
    return report;
}

/** Shared schema matching implementation with optional explicit struct mappings. */
uasset_status match_schema_properties_impl(const uasset_package* package,
                                           const SchemaNodeView* schema,
                                           const std::vector<const Package*>* schema_packages,
                                           const uasset_tagged_stream_range* stream,
                                           const uasset_schema_match_struct_map_entry* struct_map,
                                           std::uint32_t struct_map_count,
                                           SchemaMatchReport** out_report, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || schema == nullptr || stream == nullptr ||
                out_report == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, schema, stream and output are required", GSection);
            }
            if (struct_map_count == 0U) {
                struct_map = nullptr;
            }
            const libuasset::Status validated =
                validate_public_struct_map(struct_map, struct_map_count, package->package.limits);
            if (!validated) {
                return set_error(error, validated.error());
            }
            std::vector<StructMapEntry> converted_map =
                convert_public_struct_map(struct_map, struct_map_count);
            StructMapIndex struct_map_index;
            const libuasset::Status mapped = libuasset::schema_match_detail::build_struct_map_index(
                converted_map.empty() ? nullptr : converted_map.data(), struct_map_count,
                package->package.limits, struct_map_index);
            if (!mapped) {
                return set_error(error, mapped.error());
            }
            libuasset::ValueResult<ParsedTaggedExport> parsed_export =
                parse_tagged_export(package->package, *stream);
            if (!parsed_export) {
                return set_error(error, parsed_export.error());
            }
            SchemaPropertyMatchReport matches;
            const libuasset::Status matched =
                libuasset::schema_match_detail::match_schema_properties(
                    package->package, *schema, schema_packages, parsed_export->stream,
                    struct_map_index, matches);
            if (!matched) {
                return set_error(error, matched.error());
            }
            std::unique_ptr<SchemaMatchReport> report = pack_report(std::move(matches));
            *out_report = reinterpret_cast<SchemaMatchReport*>(report.release());
            return UASSET_OK;
        },
        GSection, "Unexpected schema matching failure");
}

} // namespace

namespace libuasset::c_api_detail {

uasset_status match_schema_properties_with_schema_packages(
    const uasset_package* package, const schema_detail::SchemaNodeView& schema,
    const std::vector<const libuasset::Package*>* schema_node_packages,
    const uasset_tagged_stream_range* stream,
    const uasset_schema_match_struct_map_entry* struct_map, std::uint32_t struct_map_count,
    uasset_schema_match_report** out_report, uasset_error* error) {
    SchemaMatchReport* internal_report = nullptr;
    const uasset_status status =
        match_schema_properties_impl(package, &schema, schema_node_packages, stream, struct_map,
                                     struct_map_count, &internal_report, error);
    if (status == UASSET_OK) {
        *out_report = reinterpret_cast<uasset_schema_match_report*>(internal_report);
    }
    return status;
}

} // namespace libuasset::c_api_detail

uasset_status uasset_package_match_schema_properties(const uasset_package* package,
                                                     const uasset_schema_list* schema,
                                                     const uasset_tagged_stream_range* stream,
                                                     uasset_schema_match_report** out_report,
                                                     uasset_error* error) {
    const SchemaNodeView view{schema == nullptr
                                  ? std::span<const libuasset::SchemaNodeRecord>{}
                                  : std::span<const libuasset::SchemaNodeRecord>(schema->nodes)};
    SchemaMatchReport* internal_report = nullptr;
    const uasset_status status =
        match_schema_properties_impl(package, schema == nullptr ? nullptr : &view, nullptr, stream,
                                     nullptr, 0U, &internal_report, error);
    if (status == UASSET_OK) {
        *out_report = reinterpret_cast<uasset_schema_match_report*>(internal_report);
    }
    return status;
}

uasset_status uasset_package_match_schema_properties_with_struct_map(
    const uasset_package* package, const uasset_schema_list* schema,
    const uasset_tagged_stream_range* stream,
    const uasset_schema_match_struct_map_entry* struct_map, std::uint32_t struct_map_count,
    uasset_schema_match_report** out_report, uasset_error* error) {
    const SchemaNodeView view{schema == nullptr
                                  ? std::span<const libuasset::SchemaNodeRecord>{}
                                  : std::span<const libuasset::SchemaNodeRecord>(schema->nodes)};
    SchemaMatchReport* internal_report = nullptr;
    const uasset_status status =
        match_schema_properties_impl(package, schema == nullptr ? nullptr : &view, nullptr, stream,
                                     struct_map, struct_map_count, &internal_report, error);
    if (status == UASSET_OK) {
        *out_report = reinterpret_cast<uasset_schema_match_report*>(internal_report);
    }
    return status;
}

uint32_t uasset_schema_match_report_tag_count(const uasset_schema_match_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(as_storage(report)->tags.size());
}

uasset_status uasset_schema_match_report_get_tag(const uasset_schema_match_report* report,
                                                 uint32_t ordinal,
                                                 uasset_schema_match_tag_info* out,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr || ordinal >= as_storage(report)->tags.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid tag match index or output", GSection);
            }
            *out = as_storage(report)->tags[ordinal];
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected tag match read failure");
}

uasset_status
uasset_schema_match_report_get_tag_struct_path(const uasset_schema_match_report* report,
                                               uint32_t ordinal, uasset_string* out,
                                               uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Struct path output is required",
                            GSection);
    }
    if (report == nullptr || ordinal >= as_storage(report)->tag_struct_paths.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid report or tag ordinal for struct path", GSection);
    }
    const std::string& path = as_storage(report)->tag_struct_paths[ordinal];
    if (path.empty()) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Tag has no stored struct path", GSection);
    }
    return guard_tagged_operation(
        error, [&]() -> uasset_status { return make_uasset_string(path, out, error); }, GSection,
        "Unexpected struct path copy failure");
}

uasset_status
uasset_schema_match_report_get_tag_struct_guid_name(const uasset_schema_match_report* report,
                                                    uint32_t ordinal, uasset_string* out,
                                                    uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Struct GUID name output is required", GSection);
    }
    if (report == nullptr || ordinal >= as_storage(report)->tag_struct_guid_names.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid report or tag ordinal for struct GUID name", GSection);
    }
    const std::string& name = as_storage(report)->tag_struct_guid_names[ordinal];
    if (name.empty()) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Tag has no stored modern struct GUID child", GSection);
    }
    return guard_tagged_operation(
        error, [&]() -> uasset_status { return make_uasset_string(name, out, error); }, GSection,
        "Unexpected struct GUID name copy failure");
}

uint32_t uasset_schema_match_report_omitted_count(const uasset_schema_match_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(as_storage(report)->omitted.size());
}

uasset_status uasset_schema_match_report_get_omitted(const uasset_schema_match_report* report,
                                                     uint32_t ordinal,
                                                     uasset_schema_match_omitted_info* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr ||
                ordinal >= as_storage(report)->omitted.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid omitted property index or output", GSection);
            }
            *out = as_storage(report)->omitted[ordinal];
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected omitted property read failure");
}

void uasset_schema_match_report_release(uasset_schema_match_report* report) {
    destroy_report(report);
}
