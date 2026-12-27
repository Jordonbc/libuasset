// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/struct_property_diagnostics.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/advanced/property/values.h>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "property/property_values.h"
#include "schema/schema_match_struct_map.h"

struct uasset_struct_property_report {
    uasset_struct_property_info info{};
    std::string stored_path;
    std::string stored_guid_name;
    std::string reason;
    std::vector<std::uint8_t> raw_value;
};

namespace {

using libuasset::GValueFlagConverted;
using libuasset::NameRef;
using libuasset::Package;
using libuasset::TaggedPropertyTag;
using libuasset::TypeNameNode;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::schema_match_detail::ExpectedStructIdentity;
using libuasset::schema_match_detail::extract_stored_struct_identity;
using libuasset::schema_match_detail::fold_ascii;
using libuasset::schema_match_detail::StoredStructIdentity;
using libuasset::schema_match_detail::StructMapIndex;

constexpr const char* GSection = "struct-property";
constexpr std::uint32_t GMaxStructMapEntries = 4096U;
constexpr std::size_t GGuidBytes = 16U;
constexpr std::uint32_t GNoNode = 0U;
constexpr std::uint32_t GConversionProbeFlags = GValueFlagConverted;

constexpr std::string_view GStructProperty = "StructProperty";
constexpr std::string_view GClassProperty = "ClassProperty";
constexpr std::string_view GSoftClassProperty = "SoftClassProperty";

/** Adds one validated explicit mapping to the index. */
bool add_mapping(StructMapIndex& index, const uasset_schema_match_struct_map_entry& entry) {
    if (entry.struct_size != sizeof(entry)) {
        return false;
    }
    if (entry.kind != static_cast<std::uint32_t>(UASSET_SCHEMA_MATCH_STRUCT_MAP_PATH) &&
        entry.kind != static_cast<std::uint32_t>(UASSET_SCHEMA_MATCH_STRUCT_MAP_MODERN_GUID) &&
        entry.kind != static_cast<std::uint32_t>(UASSET_SCHEMA_MATCH_STRUCT_MAP_LEGACY_GUID)) {
        return false;
    }
    if (entry.expected_path == nullptr || entry.expected_path[0] == '\0') {
        return false;
    }
    const bool text_kind =
        entry.kind == static_cast<std::uint32_t>(UASSET_SCHEMA_MATCH_STRUCT_MAP_PATH) ||
        entry.kind == static_cast<std::uint32_t>(UASSET_SCHEMA_MATCH_STRUCT_MAP_MODERN_GUID);
    if (text_kind && (entry.stored_text == nullptr || entry.stored_text[0] == '\0')) {
        return false;
    }
    if (!text_kind) {
        bool nonzero = false;
        for (std::size_t byte = 0U; byte < GGuidBytes; ++byte) {
            if (entry.stored_legacy_guid[byte] != 0U) {
                nonzero = true;
                break;
            }
        }
        if (!nonzero) {
            return false;
        }
    }
    const std::string_view stored_text =
        text_kind ? std::string_view(entry.stored_text) : std::string_view();
    return index.add(entry.kind, stored_text, entry.expected_path, entry.stored_legacy_guid);
}

/** Validates and builds the explicit mapping index. */
uasset_status build_struct_map(const uasset_schema_match_struct_map_entry* entries,
                               std::uint32_t count, const libuasset::ParseLimits& limits,
                               StructMapIndex& index, uasset_error* error) {
    if (count != 0U && entries == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Struct map entries are required when count is nonzero", GSection);
    }
    const std::size_t max_entries =
        libuasset::bounded_limit(libuasset::effective_max_entries(limits), GMaxStructMapEntries);
    if (count > max_entries) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Struct map entry count exceeds the configured limit", GSection);
    }
    for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
        if (!add_mapping(index, entries[ordinal])) {
            return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Struct map entry is invalid or ambiguous for one selector",
                                GSection);
        }
    }
    return UASSET_OK;
}

/** Returns the stored root type reference for modern or legacy tags. */
NameRef root_type_ref(const TaggedPropertyTag& tag) noexcept {
    if (tag.modern && !tag.type_tree.empty()) {
        return tag.type_tree.front().name;
    }
    return tag.legacy_type;
}

/** Builds an expected struct identity from one caller path or short name. */
ExpectedStructIdentity expected_identity(const char* path) {
    ExpectedStructIdentity result;
    if (path == nullptr || path[0] == '\0') {
        return result;
    }
    result.path = path;
    const std::size_t separator = result.path.find_last_of("/.:");
    result.leaf = separator == std::string::npos ? result.path : result.path.substr(separator + 1U);
    result.present = !result.leaf.empty();
    if (!result.present) {
        result.path.clear();
        return result;
    }
    result.folded_path = fold_ascii(result.path);
    result.folded_leaf = fold_ascii(result.leaf);
    return result;
}

/** True when package core version predates the FProperties schema-list layout. */
bool pre_fproperties_schema(const Package& package) {
    const std::optional<std::int32_t> version =
        package.summary.custom_versions.version(libuasset::kCoreObjectVersionKey);
    return version.has_value() && *version < libuasset::custom_version::kCoreFProperties;
}

/** True when the stored tag identity equals the expected short struct name. */
bool direct_identity_match(const StoredStructIdentity& stored,
                           const ExpectedStructIdentity& expected) noexcept {
    return stored.present && expected.present && stored.leaf == expected.leaf;
}

/** Copy one stored identity into public report fields and text. */
void fill_stored_identity(const StoredStructIdentity& stored,
                          uasset_struct_property_report& report) {
    if (stored.present) {
        report.info.has_stored_struct_name = 1U;
        report.info.stored_struct_name = {stored.name.index, stored.name.number};
        report.stored_path = stored.rendered;
    }
    if (stored.has_modern_guid) {
        report.info.has_stored_guid_name = 1U;
        report.info.stored_guid_name = {stored.modern_guid_name.index,
                                        stored.modern_guid_name.number};
        report.stored_guid_name = stored.modern_guid;
    }
    if (stored.has_legacy_guid) {
        report.info.has_stored_legacy_guid = 1U;
        std::memcpy(report.info.stored_legacy_guid, stored.legacy_guid, GGuidBytes);
    }
}

/** Copies exact raw value bytes for a tag carrying a value region. */
uasset_status copy_raw_value(const ParsedTaggedExport& parsed,
                             const uasset_tagged_stream_range& range, const TaggedPropertyTag& tag,
                             uasset_struct_property_report& report, uasset_error* error) {
    if (!tag.has_value_bytes) {
        return UASSET_OK;
    }
    const std::uint64_t absolute =
        static_cast<std::uint64_t>(range.offset) + static_cast<std::uint64_t>(tag.value_offset);
    if (absolute > parsed.payload.size() || tag.value_size > parsed.payload.size() - absolute) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Struct property value region exceeds the export payload", GSection);
    }
    const std::size_t offset = static_cast<std::size_t>(absolute);
    const std::size_t size = static_cast<std::size_t>(tag.value_size);
    report.raw_value.assign(parsed.payload.begin() + static_cast<std::ptrdiff_t>(offset),
                            parsed.payload.begin() + static_cast<std::ptrdiff_t>(offset + size));
    report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_RAW_VALUE_PRESERVED;
    return UASSET_OK;
}

/** Result of probing the existing documented load-time converter. */
struct ConversionProbe {
    uasset_status status = UASSET_OK;
    bool converted = false;
};

/** Probes only the existing documented converter; never guesses custom layouts. */
ConversionProbe probe_conversion(const uasset_package* package,
                                 const uasset_tagged_stream_range* range,
                                 std::uint32_t property_ordinal, const std::string& expected_leaf) {
    ConversionProbe probe;
    uasset_value_type_desc child{};
    child.struct_size = static_cast<std::uint32_t>(sizeof(child));
    child.type_name = expected_leaf.c_str();
    uasset_value_type_desc destination{};
    destination.struct_size = static_cast<std::uint32_t>(sizeof(destination));
    destination.type_name = "StructProperty";
    destination.child_count = 1U;
    destination.children = &child;
    uasset_property_value* value = nullptr;
    probe.status = uasset_package_decode_property_value_as(package, range, property_ordinal,
                                                           &destination, &value, nullptr);
    if (probe.status != UASSET_OK || value == nullptr) {
        return probe;
    }
    uasset_value_node_info node{};
    node.struct_size = static_cast<std::uint32_t>(sizeof(node));
    if (uasset_property_value_get_node(value, GNoNode, &node, nullptr) == UASSET_OK) {
        probe.converted = (node.flags & GConversionProbeFlags) != 0U;
    }
    uasset_property_value_release(value);
    return probe;
}

/** Classifies serialization mode for a StructProperty tag. */
uasset_struct_serialization_info classify_mode(const uasset_package* package,
                                               const uasset_tagged_stream_range* range,
                                               std::uint32_t property_ordinal,
                                               bool caller_immutable) {
    uasset_struct_serialization_info serial{};
    serial.struct_size = static_cast<std::uint32_t>(sizeof(serial));
    const uasset_status status = uasset_package_classify_struct_property(
        package, range, property_ordinal, caller_immutable ? 1U : 0U, &serial, nullptr);
    if (status != UASSET_OK) {
        serial = {};
        serial.struct_size = static_cast<std::uint32_t>(sizeof(serial));
        serial.mode = UASSET_STRUCT_SERIALIZATION_UNKNOWN;
    }
    return serial;
}

/** Selects behavior for a tag without a caller-supplied expected struct path. */
void resolve_without_expected(const TaggedPropertyTag& tag,
                              const uasset_struct_serialization_info& serial,
                              uasset_struct_property_report& report) {
    const std::uint32_t mode = serial.mode;
    report.info.serialization_mode = mode;
    if (mode == static_cast<std::uint32_t>(UASSET_STRUCT_SERIALIZATION_NATIVE)) {
        report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_KNOWN_NATIVE;
        report.reason = "Recognized stock struct uses a documented native serializer";
        return;
    }
    if (mode == static_cast<std::uint32_t>(UASSET_STRUCT_SERIALIZATION_TAGGED)) {
        if (serial.core_stock_identity != 0U) {
            report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_KNOWN_TAGGED;
            report.reason = "Recognized stock struct uses documented tagged serialization";
        } else {
            report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_UNKNOWN_TAGGED_SKIP_BY_SIZE;
            report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_SKIP_BY_TAG_SIZE;
            report.reason = "Unknown ordinary tagged struct skips its value by tag Size with raw "
                            "bytes preserved";
        }
        return;
    }
    if (mode == static_cast<std::uint32_t>(UASSET_STRUCT_SERIALIZATION_BINARY)) {
        report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_CUSTOM_SCHEMA_REQUIRED;
        report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_SCHEMA_REQUIRED;
        report.reason =
            "Immutable binary struct requires the caller-declared schema; raw bytes preserved";
        return;
    }
    if (mode == static_cast<std::uint32_t>(UASSET_STRUCT_SERIALIZATION_NATIVE_OR_BINARY) ||
        tag.has_binary_or_native_serialize) {
        report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_UNKNOWN_BINARY_PRESERVE_RAW;
        report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_SCHEMA_REQUIRED;
        report.reason =
            "Unknown binary/native struct cannot be guessed; exact raw bytes are preserved";
        return;
    }
    report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_UNKNOWN_TAGGED_SKIP_BY_SIZE;
    report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_SKIP_BY_TAG_SIZE;
    report.reason =
        "Unresolved ordinary tagged struct skips its value by tag Size with raw bytes preserved";
}

/** Selects behavior when a caller supplies an expected destination struct path. */
void resolve_with_expected(const uasset_package* package, const uasset_tagged_stream_range* range,
                           std::uint32_t property_ordinal, const TaggedPropertyTag& tag,
                           const uasset_struct_serialization_info& serial,
                           const StoredStructIdentity& stored,
                           const ExpectedStructIdentity& expected, const StructMapIndex& struct_map,
                           uasset_struct_property_report& report) {
    report.info.serialization_mode = serial.mode;
    if (!stored.present) {
        report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_MALFORMED;
        report.reason = "Stored StructProperty lacks a resolvable struct identity";
        return;
    }
    if (direct_identity_match(stored, expected)) {
        report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_MATCHED;
        report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_DIRECT_IDENTITY_MATCH |
                             UASSET_STRUCT_PROPERTY_FLAG_ORIGINAL_IDENTITY_PRESERVED;
        report.reason = "Stored struct identity matches the expected path directly";
        return;
    }
    const std::uint32_t mapping = struct_map.mapping_flags(stored, expected);
    if (mapping != 0U) {
        report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_REDIRECTED;
        report.info.mapping_flags = mapping;
        report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_REDIRECTED_BY_MAP |
                             UASSET_STRUCT_PROPERTY_FLAG_ORIGINAL_IDENTITY_PRESERVED;
        report.reason =
            "Explicit struct mapping redirects the stored identity; source identity is preserved";
        return;
    }
    if (serial.mode == static_cast<std::uint32_t>(UASSET_STRUCT_SERIALIZATION_NATIVE_OR_BINARY) ||
        (serial.mode == static_cast<std::uint32_t>(UASSET_STRUCT_SERIALIZATION_UNKNOWN) &&
         tag.has_binary_or_native_serialize)) {
        report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_UNKNOWN_BINARY_PRESERVE_RAW;
        report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_SCHEMA_REQUIRED;
        report.reason =
            "Binary/native struct mismatch is not guessed; exact raw bytes are preserved";
        return;
    }
    if (serial.mode == static_cast<std::uint32_t>(UASSET_STRUCT_SERIALIZATION_BINARY) ||
        serial.mode == static_cast<std::uint32_t>(UASSET_STRUCT_SERIALIZATION_UNKNOWN)) {
        report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_CUSTOM_SCHEMA_REQUIRED;
        report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_SCHEMA_REQUIRED;
        report.reason =
            "Struct mismatch requires destination schema and conversion rules; raw bytes preserved";
        return;
    }
    const ConversionProbe probe = probe_conversion(package, range, property_ordinal, expected.leaf);
    report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_CONVERSION_ATTEMPTED;
    report.info.conversion_status = static_cast<std::uint32_t>(probe.status);
    if (probe.status == UASSET_OK) {
        report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_CONVERSION_SUPPORTED;
        if (probe.converted) {
            report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_SUPPORTED_CONVERSION;
            report.reason =
                "Documented load-time struct conversion succeeded; exact raw bytes are preserved";
        } else {
            report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_COMPATIBLE_ALIAS;
            report.reason =
                "Struct names are documented compatible aliases without component conversion";
        }
        return;
    }
    if (probe.status == UASSET_ERROR_SCHEMA_UNRESOLVED) {
        report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_CUSTOM_SCHEMA_REQUIRED;
        report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_SCHEMA_REQUIRED;
        report.reason =
            "No documented conversion exists; destination schema and rules are required";
        return;
    }
    if (probe.status == UASSET_ERROR_MALFORMED_PROPERTY) {
        report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_MALFORMED;
        report.reason = "Stored struct value is malformed for read-side conversion";
        return;
    }
    report.info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_CONVERSION_UNSUPPORTED;
    report.info.flags |= UASSET_STRUCT_PROPERTY_FLAG_CONVERSION_REFUSED;
    report.reason =
        "Documented read-side struct conversion was refused; exact raw bytes are preserved";
}

/** Fills common tag, identity and raw-value fields for one report. */
uasset_status fill_report(const uasset_package* package_handle, const Package& package,
                          const ParsedTaggedExport& parsed, const uasset_tagged_stream_range& range,
                          const TaggedPropertyTag& tag, std::uint32_t property_ordinal,
                          const char* expected_struct_path, const StructMapIndex& struct_map,
                          bool caller_immutable, uasset_struct_property_report& report,
                          uasset_error* error) {
    uasset_struct_property_info& info = report.info;
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.kind = UASSET_STRUCT_PROPERTY_KIND_OTHER;
    info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_NON_STRUCT_PROPERTY;
    info.property_name = {tag.name.index, tag.name.number};
    const NameRef root = root_type_ref(tag);
    info.root_type = {root.index, root.number};
    info.tag_offset = static_cast<std::uint64_t>(range.offset) + tag.tag_offset;
    info.tag_size = tag.tag_size;
    if (tag.has_value_bytes) {
        info.value_offset = static_cast<std::uint64_t>(range.offset) + tag.value_offset;
        info.value_size = tag.value_size;
    }
    info.declared_size = tag.size;
    info.array_index = tag.has_array_index ? tag.array_index : 0;
    info.has_array_index = tag.has_array_index ? 1U : 0U;
    info.has_value_bytes = tag.has_value_bytes ? 1U : 0U;
    info.modern = tag.modern ? 1U : 0U;
    info.binary_or_native_serialize = tag.has_binary_or_native_serialize ? 1U : 0U;
    info.skipped_serialize = tag.skipped_serialize ? 1U : 0U;
    info.flags = UASSET_STRUCT_PROPERTY_FLAG_TAG_METADATA_PRESERVED;
    if (tag.modern) {
        info.flags |= UASSET_STRUCT_PROPERTY_FLAG_MODERN_TAG;
    }
    if (tag.has_binary_or_native_serialize) {
        info.flags |= UASSET_STRUCT_PROPERTY_FLAG_BINARY_OR_NATIVE;
    }
    if (tag.skipped_serialize) {
        info.flags |= UASSET_STRUCT_PROPERTY_FLAG_SKIPPED_SERIALIZE;
    }
    const uasset_status raw_status = copy_raw_value(parsed, range, tag, report, error);
    if (raw_status != UASSET_OK) {
        return raw_status;
    }

    const StoredStructIdentity stored = extract_stored_struct_identity(package, tag);
    fill_stored_identity(stored, report);

    if (tag.root_type_name != GStructProperty) {
        if (tag.root_type_name == GClassProperty || tag.root_type_name == GSoftClassProperty) {
            info.kind = UASSET_STRUCT_PROPERTY_KIND_CLASS_PROPERTY;
            info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_NON_STRUCT_CLASS_PROPERTY;
            info.flags |= UASSET_STRUCT_PROPERTY_FLAG_CLASS_VS_STRUCT_DISTINGUISHED;
            report.reason =
                "Class/soft-class property is a class reference, not a struct instance value";
        } else {
            report.reason = "Non-struct property tag is not treated as a struct instance value";
        }
        return UASSET_OK;
    }

    info.kind = UASSET_STRUCT_PROPERTY_KIND_STRUCT;
    info.flags |= UASSET_STRUCT_PROPERTY_FLAG_INSTANCE_VALUE |
                  UASSET_STRUCT_PROPERTY_FLAG_CLASS_VS_STRUCT_DISTINGUISHED;
    if (pre_fproperties_schema(package)) {
        info.flags |= UASSET_STRUCT_PROPERTY_FLAG_LEGACY_PRE_FPROPERTIES_SCHEMA;
    }
    if (!tag.has_value_bytes && !tag.skipped_serialize) {
        info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_MALFORMED;
        report.reason = "StructProperty tag has no value region and is not skipped";
        return UASSET_OK;
    }
    if (tag.skipped_serialize) {
        info.resolution = UASSET_STRUCT_PROPERTY_RESOLUTION_SKIPPED_SERIALIZE;
        report.reason = "StructProperty tag records skipped serialization with no value bytes";
        return UASSET_OK;
    }
    const uasset_struct_serialization_info serial =
        classify_mode(package_handle, &range, property_ordinal, caller_immutable);
    if (expected_struct_path == nullptr) {
        resolve_without_expected(tag, serial, report);
        return UASSET_OK;
    }
    const ExpectedStructIdentity expected = expected_identity(expected_struct_path);
    if (!expected.present) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Expected struct path must resolve to a nonempty struct name",
                            GSection);
    }
    resolve_with_expected(package_handle, &range, property_ordinal, tag, serial, stored, expected,
                          struct_map, report);
    return UASSET_OK;
}

/** Shared analyzer implementation with guarded output commit. */
uasset_status analyze_impl(const uasset_package* package, const uasset_tagged_stream_range* range,
                           std::uint32_t property_ordinal, const char* expected_struct_path,
                           const uasset_schema_match_struct_map_entry* struct_map,
                           std::uint32_t struct_map_count, bool caller_immutable,
                           uasset_struct_property_report** out_report, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out_report == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, tagged range and output report are required",
                                    GSection);
            }
            if (expected_struct_path != nullptr && expected_struct_path[0] == '\0') {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Expected struct path must be NULL or nonempty", GSection);
            }
            StructMapIndex struct_map_index;
            const uasset_status map_status = build_struct_map(
                struct_map, struct_map_count, package->package.limits, struct_map_index, error);
            if (map_status != UASSET_OK) {
                return map_status;
            }
            libuasset::ValueResult<ParsedTaggedExport> parsed =
                parse_tagged_export(package->package, *range);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
            if (property_ordinal >= tags.size() || tags[property_ordinal].terminator) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Property ordinal is outside the tagged stream", GSection);
            }
            const TaggedPropertyTag& tag = tags[property_ordinal];
            const StoredStructIdentity stored =
                extract_stored_struct_identity(package->package, tag);
            if (!struct_map_index.targets_consistent(stored)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Struct mappings are ambiguous for one stored identity",
                                    GSection);
            }
            std::unique_ptr<uasset_struct_property_report> report =
                std::make_unique<uasset_struct_property_report>();
            const uasset_status fill_status = fill_report(
                package, package->package, *parsed, *range, tag, property_ordinal,
                expected_struct_path, struct_map_index, caller_immutable, *report, error);
            if (fill_status != UASSET_OK) {
                return fill_status;
            }
            *out_report = report.release();
            return UASSET_OK;
        },
        GSection, "Unexpected struct property diagnostic failure");
}

} // namespace

uasset_status uasset_package_analyze_struct_property(
    const uasset_package* package, const uasset_tagged_stream_range* range,
    std::uint32_t property_ordinal, const char* expected_struct_path,
    const uasset_schema_match_struct_map_entry* struct_map, std::uint32_t struct_map_count,
    std::uint8_t caller_declares_immutable_schema, uasset_struct_property_report** out_report,
    uasset_error* error) {
    return analyze_impl(package, range, property_ordinal, expected_struct_path, struct_map,
                        struct_map_count, caller_declares_immutable_schema != 0U, out_report,
                        error);
}

uasset_status uasset_struct_property_report_get_info(const uasset_struct_property_report* report,
                                                     uasset_struct_property_info* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Report and info output are required", GSection);
            }
            *out = report->info;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return UASSET_OK;
        },
        GSection, "Unexpected struct property info read failure");
}

uasset_status
uasset_struct_property_report_get_stored_path(const uasset_struct_property_report* report,
                                              uasset_string* out, uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Stored path output is required",
                            GSection);
    }
    if (report == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Struct property report is required", GSection);
    }
    if (report->stored_path.empty()) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Property has no stored struct path", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status { return make_uasset_string(report->stored_path, out, error); },
        GSection, "Unexpected stored struct path copy failure");
}

uasset_status
uasset_struct_property_report_get_stored_guid_name(const uasset_struct_property_report* report,
                                                   uasset_string* out, uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Stored GUID name output is required", GSection);
    }
    if (report == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Struct property report is required", GSection);
    }
    if (report->stored_guid_name.empty()) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Property has no modern stored struct GUID name", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status { return make_uasset_string(report->stored_guid_name, out, error); },
        GSection, "Unexpected stored struct GUID name copy failure");
}

uasset_status uasset_struct_property_report_get_reason(const uasset_struct_property_report* report,
                                                       uasset_string* out, uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Reason output is required",
                            GSection);
    }
    if (report == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Struct property report is required", GSection);
    }
    return guard_tagged_operation(
        error, [&]() -> uasset_status { return make_uasset_string(report->reason, out, error); },
        GSection, "Unexpected struct diagnostic reason copy failure");
}

uasset_status
uasset_struct_property_report_get_raw_value(const uasset_struct_property_report* report,
                                            const std::uint8_t** out_data, std::size_t* out_size,
                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Report and raw value outputs are required", GSection);
            }
            *out_data = report->raw_value.empty() ? nullptr : report->raw_value.data();
            *out_size = report->raw_value.size();
            return UASSET_OK;
        },
        GSection, "Unexpected struct property raw value read failure");
}

void uasset_struct_property_report_release(uasset_struct_property_report* report) {
    delete report;
}
