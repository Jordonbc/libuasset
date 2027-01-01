// SPDX-License-Identifier: MPL-2.0

#include "package/package_comparison.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/ascii_case.h"
#include "core/blake3.h"
#include "core/versioning.h"
#include "package/package_paths_internal.h"
#include "package/package_script_span.h"
#include "package/package_writer.h"
#include "property/properties.h"
#include "property/property_values.h"

namespace libuasset {

namespace {

/** Maximum decoded value recursion depth mirrored from property value limits. */
constexpr std::uint32_t GCanonicalMaxDepth = 64U;

/** Masks out value flags that only describe encoding or conversion. */
constexpr std::uint32_t GCanonicalFlagMask = GValueFlagOptionalPresent |
                                             GValueFlagMapReplacesDefaults | GValueFlagSkipped |
                                             GValueFlagBinaryOrNative | GValueFlagUnknownFlags;

std::string text_value(const DecodedPropertyValue& decoded, ValueTextSpan span) {
    if (span.offset > decoded.text_pool.size() ||
        span.length > decoded.text_pool.size() - span.offset) {
        return {};
    }
    return std::string(decoded.text_pool.data() + span.offset, span.length);
}

std::string hex_bytes(std::span<const std::uint8_t> bytes) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2U);
    for (std::uint8_t byte : bytes) {
        out.push_back(kHex[(byte >> 4U) & 0x0FU]);
        out.push_back(kHex[byte & 0x0FU]);
    }
    return out;
}

std::string numeric_key(const NumericValue& numeric) {
    std::array<std::uint8_t, 8> bytes{};
    std::size_t width = 0U;
    switch (numeric.kind) {
    case NumericKind::int8:
        bytes[0] = static_cast<std::uint8_t>(numeric.value.i8);
        width = 1U;
        break;
    case NumericKind::int16: {
        const std::uint16_t raw = static_cast<std::uint16_t>(numeric.value.i16);
        bytes[0] = static_cast<std::uint8_t>(raw & 0xFFU);
        bytes[1] = static_cast<std::uint8_t>((raw >> 8U) & 0xFFU);
        width = 2U;
        break;
    }
    case NumericKind::int32: {
        const std::uint32_t raw = static_cast<std::uint32_t>(numeric.value.i32);
        for (std::size_t i = 0; i < 4U; ++i) {
            bytes[i] = static_cast<std::uint8_t>((raw >> (i * 8U)) & 0xFFU);
        }
        width = 4U;
        break;
    }
    case NumericKind::int64: {
        const std::uint64_t raw = static_cast<std::uint64_t>(numeric.value.i64);
        for (std::size_t i = 0; i < 8U; ++i) {
            bytes[i] = static_cast<std::uint8_t>((raw >> (i * 8U)) & 0xFFU);
        }
        width = 8U;
        break;
    }
    case NumericKind::uint16: {
        const std::uint16_t raw = numeric.value.u16;
        bytes[0] = static_cast<std::uint8_t>(raw & 0xFFU);
        bytes[1] = static_cast<std::uint8_t>((raw >> 8U) & 0xFFU);
        width = 2U;
        break;
    }
    case NumericKind::uint32: {
        const std::uint32_t raw = numeric.value.u32;
        for (std::size_t i = 0; i < 4U; ++i) {
            bytes[i] = static_cast<std::uint8_t>((raw >> (i * 8U)) & 0xFFU);
        }
        width = 4U;
        break;
    }
    case NumericKind::uint64: {
        const std::uint64_t raw = numeric.value.u64;
        for (std::size_t i = 0; i < 8U; ++i) {
            bytes[i] = static_cast<std::uint8_t>((raw >> (i * 8U)) & 0xFFU);
        }
        width = 8U;
        break;
    }
    case NumericKind::float32: {
        std::uint32_t raw = 0U;
        std::memcpy(&raw, &numeric.value.f32, sizeof(raw));
        for (std::size_t i = 0; i < 4U; ++i) {
            bytes[i] = static_cast<std::uint8_t>((raw >> (i * 8U)) & 0xFFU);
        }
        width = 4U;
        break;
    }
    case NumericKind::float64: {
        std::uint64_t raw = 0U;
        std::memcpy(&raw, &numeric.value.f64, sizeof(raw));
        for (std::size_t i = 0; i < 8U; ++i) {
            bytes[i] = static_cast<std::uint8_t>((raw >> (i * 8U)) & 0xFFU);
        }
        width = 8U;
        break;
    }
    case NumericKind::none:
        break;
    }
    return std::to_string(static_cast<std::uint32_t>(numeric.kind)) + ":" +
           hex_bytes(std::span<const std::uint8_t>(bytes.data(), width));
}

std::string canonical_node(const DecodedPropertyValue& decoded, const Package& package,
                           std::uint32_t index, std::uint32_t depth, bool& opaque) {
    if (index >= decoded.nodes.size() || depth > GCanonicalMaxDepth) {
        opaque = true;
        return "invalid-node";
    }
    const DecodedValueNode& node = decoded.nodes[index];
    std::string out;
    out += "k=" + std::to_string(node.kind);
    out += ";r=" + std::to_string(node.role);
    out += ";f=" + std::to_string(node.flags & GCanonicalFlagMask);
    out += ";t=" + text_value(decoded, node.type_text);
    out += ";pn=" + text_value(decoded, node.property_name_text);
    out += ";n=" + text_value(decoded, node.name_text);
    out += ";s=" + text_value(decoded, node.string_text);
    out += ";rp=" + text_value(decoded, node.reference_path);
    out += ";sp=" + text_value(decoded, node.sub_path);
    if (node.kind >= GValueKindInt8 && node.kind <= GValueKindDouble) {
        out += ";num=" + numeric_key(node.numeric);
    }
    if (node.kind == GValueKindBool) {
        out += ";b=" + std::to_string(node.boolean);
    }
    if (node.kind == GValueKindUint8) {
        out += ";u8=" + std::to_string(node.byte_value);
    }
    if (node.kind == GValueKindText) {
        out += ";tf=" + std::to_string(node.text_flags & 0x1FU);
        out += ";th=" + std::to_string(node.text_history);
    }
    if (node.has_property_guid) {
        out += ";pg=" + hex_bytes(std::span<const std::uint8_t>(node.property_guid, 16U));
    }
    if (node.has_name_ref) {
        const ValueResult<std::string> resolved = package.names.resolve_utf8(node.name_ref);
        out += ";nr=" + (resolved ? *resolved : std::string("<unresolved>"));
    }
    if (node.has_soft_path_names) {
        out += ";soft=" + text_value(decoded, node.reference_path);
    }
    if (node.kind == GValueKindUnknown || node.kind == GValueKindNone) {
        opaque = true;
        if (node.value_offset <= decoded.value_bytes.size() &&
            node.value_size <= decoded.value_bytes.size() - node.value_offset) {
            out += ";raw=" + hex_bytes(std::span<const std::uint8_t>(
                                 decoded.value_bytes.data() + node.value_offset,
                                 static_cast<std::size_t>(node.value_size)));
        }
        return out;
    }
    std::vector<std::string> children;
    std::uint32_t child = node.first_child;
    std::size_t guard = 0U;
    while (child != UINT32_MAX && guard++ <= decoded.nodes.size()) {
        children.push_back(canonical_node(decoded, package, child, depth + 1U, opaque));
        child = decoded.nodes[child].next_sibling;
    }
    const bool unordered =
        node.kind == GValueKindSet || node.kind == GValueKindMap || node.kind == GValueKindMapPair;
    if (unordered) {
        std::sort(children.begin(), children.end());
    }
    out += ";c=" + std::to_string(children.size());
    for (const std::string& entry : children) {
        out += "|" + std::to_string(entry.size()) + ":" + entry;
    }
    return out;
}

std::string canonical_type_tree(const std::vector<TypeNameNode>& nodes) {
    std::string out;
    out += "(";
    for (const TypeNameNode& node : nodes) {
        out += std::to_string(node.name_text.size()) + ":" + node.name_text;
        out += canonical_type_tree(node.children);
    }
    out += ")";
    return out;
}

std::string canonical_tag_type(const TaggedPropertyTag& tag, const Package& package) {
    if (!tag.type_tree.empty()) {
        return "modern" + canonical_type_tree(tag.type_tree);
    }
    std::string out = "legacy" + tag.root_type_name;
    const auto append_ref = [&](const NameRef& ref, const char* label) {
        const ValueResult<std::string> text = package.names.resolve_utf8(ref);
        out += std::string(";") + label + "=" + (text ? *text : std::string("<invalid>"));
    };
    if (tag.has_legacy_inner_type) {
        append_ref(tag.legacy_inner_type, "inner");
    }
    if (tag.has_legacy_value_type) {
        append_ref(tag.legacy_value_type, "value");
    }
    if (tag.has_legacy_struct_name) {
        append_ref(tag.legacy_struct_name, "struct");
    }
    if (tag.has_legacy_enum_name) {
        append_ref(tag.legacy_enum_name, "enum");
    }
    if (tag.has_legacy_struct_guid) {
        out += ";guid=" + tag.legacy_struct_guid.to_string();
    }
    return out;
}

std::string slot_key(const CanonicalPropertySlot& slot) {
    return slot.name + "#" + std::to_string(slot.array_index);
}

Status canonical_properties(const Package& package, const ExportEntry& entry,
                            std::span<const std::uint8_t> payload, CanonicalExport& out) {
    out.tagged_stream = false;
    out.properties.clear();
    out.native_prefix.clear();
    out.raw_payload.clear();
    out.payload_tail.clear();
    const bool stores_offsets =
        package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset);
    if (entry.script_serialization_start_offset < 0 ||
        entry.script_serialization_end_offset < entry.script_serialization_start_offset ||
        static_cast<std::uint64_t>(entry.script_serialization_end_offset) > payload.size()) {
        return {};
    }
    if (!stores_offsets) {
        out.raw_payload.assign(payload.begin(), payload.end());
        return {};
    }
    const std::uint64_t start = static_cast<std::uint64_t>(entry.script_serialization_start_offset);
    const std::uint64_t end = static_cast<std::uint64_t>(entry.script_serialization_end_offset);
    if (end == start) {
        out.raw_payload.assign(payload.begin(), payload.end());
        return {};
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    const std::span<const std::uint8_t> script =
        payload.subspan(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start));
    ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(script, true, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, false);
    if (!parsed || parsed->consumed_size != script.size()) {
        out.raw_payload.assign(payload.begin(), payload.end());
        return {};
    }
    out.tagged_stream = true;
    out.root_control_mask = parsed->root_control_mask;
    out.native_prefix.assign(payload.begin(), payload.begin() + static_cast<std::ptrdiff_t>(start));
    out.payload_tail.assign(payload.begin() + static_cast<std::ptrdiff_t>(end), payload.end());
    if (end + 4U <= payload.size()) {
        BinaryReader reader(payload.subspan(static_cast<std::size_t>(end)), package.byte_swapped);
        bool has_guid = false;
        if (reader.read_bool32(has_guid) && has_guid) {
            Guid guid;
            if (reader.read_guid(guid) && !guid.is_zero()) {
                out.lazy_guid = guid.to_string();
            }
        }
    }
    for (const TaggedPropertyTag& tag : parsed->properties) {
        if (tag.terminator) {
            continue;
        }
        CanonicalPropertySlot slot;
        slot.name = tag.name_text;
        slot.array_index = tag.has_array_index ? tag.array_index : 0;
        slot.type = canonical_tag_type(tag, package);
        if (tag.has_property_guid) {
            slot.property_guid = tag.property_guid.to_string();
        }
        const std::uint8_t flags = static_cast<std::uint8_t>(
            (tag.bool_true ? 0x10U : 0U) | (tag.skipped_serialize ? 0x01U : 0U) |
            (tag.has_binary_or_native_serialize ? 0x04U : 0U));
        slot.flags = flags;
        if (tag.has_binary_or_native_serialize || tag.skipped_serialize || !tag.has_value_bytes) {
            slot.opaque = !tag.skipped_serialize;
            const std::uint64_t value_size = tag.value_size;
            if (tag.value_offset <= script.size() &&
                value_size <= script.size() - tag.value_offset) {
                slot.opaque_descriptor =
                    hex_bytes(script.subspan(static_cast<std::size_t>(tag.value_offset),
                                             static_cast<std::size_t>(value_size)));
            }
            slot.summary =
                "bool=" + std::string(tag.bool_true ? "1" : "0") +
                ";skipped=" + std::string(tag.skipped_serialize ? "1" : "0") +
                ";binary=" + std::string(tag.has_binary_or_native_serialize ? "1" : "0") +
                ";opaque=" + slot.opaque_descriptor;
        } else if (tag.value_offset <= script.size() &&
                   tag.value_size <= script.size() - tag.value_offset) {
            const std::span<const std::uint8_t> value =
                script.subspan(static_cast<std::size_t>(tag.value_offset),
                               static_cast<std::size_t>(tag.value_size));
            ValueResult<DecodedPropertyValue> decoded =
                decode_tagged_property_value(package, tag, value, package.limits);
            if (decoded) {
                bool opaque = false;
                slot.value = canonicalize_decoded_value(package, *decoded);
                slot.opaque = opaque;
                slot.summary = slot.value;
            } else {
                slot.opaque = true;
                slot.opaque_descriptor = hex_bytes(value);
                slot.summary = "decode-error=" + slot.opaque_descriptor;
            }
        } else {
            slot.opaque = true;
            slot.summary = "value-bounds-invalid";
        }
        out.properties[slot_key(slot)] = std::move(slot);
    }
    return {};
}

std::string resolve_optional_path(const Package& package, std::int32_t index) {
    if (index == 0) {
        return {};
    }
    const ValueResult<std::string> path = resolve_object_path(package, index, {});
    return path ? *path : std::string("<invalid-index:") + std::to_string(index) + ">";
}

std::string read_section_descriptor(const Package& package, const SectionRange& range) {
    if (!range.present || range.end < range.offset) {
        return "absent";
    }
    if (!package.loaded_from_source || range.end > package.original_bytes.size()) {
        return "present-unavailable";
    }
    const std::span<const std::uint8_t> bytes(package.original_bytes.data() +
                                                  static_cast<std::size_t>(range.offset),
                                              static_cast<std::size_t>(range.size()));
    return canonical_byte_descriptor(bytes);
}

std::string version_key(const PackageFileVersion& versions) {
    return std::to_string(versions.legacy_file_version) + "/" +
           std::to_string(versions.legacy_ue3_version) + "/" + std::to_string(versions.ue4) + "/" +
           std::to_string(versions.ue5) + "/" + std::to_string(versions.licensee);
}

Status build_canonical_package_impl(const Package& package, CanonicalPackage& out) {
    out = CanonicalPackage{};
    out.versions = package.summary.versions;
    out.package_flags = package.summary.effective_package_flags();
    out.saved_by_engine_version = package.summary.saved_by_engine_version;
    out.compatible_with_engine_version = package.summary.compatible_with_engine_version;
    for (const CustomVersionEntry& entry : package.summary.custom_versions.entries()) {
        out.custom_versions[entry.key.to_string()] = entry.version;
    }
    for (std::size_t index = 0; index < package.names.size(); ++index) {
        const ValueResult<std::string> text =
            package.names.resolve_utf8(NameRef{static_cast<std::int32_t>(index), 0});
        if (!text) {
            return std::unexpected(text.error());
        }
        out.names.insert(*text);
        out.name_order.push_back(*text);
    }
    for (std::size_t index = 0; index < package.imports.size(); ++index) {
        const ImportEntry& entry = package.imports[index];
        const std::int32_t import_index = -static_cast<std::int32_t>(index) - 1;
        const ValueResult<std::string> path = resolve_object_path(package, import_index, {});
        if (!path) {
            return std::unexpected(path.error());
        }
        const ValueResult<std::string> class_package =
            package.names.resolve_utf8(entry.class_package);
        const ValueResult<std::string> class_name = package.names.resolve_utf8(entry.class_name);
        std::string descriptor;
        descriptor += "class_package=" + (class_package ? *class_package : std::string());
        descriptor += ";class_name=" + (class_name ? *class_name : std::string());
        const ValueResult<std::string> outer = resolve_object_path(package, entry.outer_index, {});
        descriptor += ";outer=" + (outer ? *outer : std::string());
        descriptor += ";optional=" + std::string(entry.import_optional ? "1" : "0");
        out.imports[canonical_identity_key(*path)] = descriptor;
        out.import_order.push_back(canonical_identity_key(*path) + "|" + descriptor);
    }
    for (std::size_t index = 0; index < package.exports.size(); ++index) {
        const ExportEntry& entry = package.exports[index];
        const ValueResult<std::string> path =
            resolve_object_path(package, static_cast<std::int32_t>(index + 1U), {});
        if (!path) {
            return std::unexpected(path.error());
        }
        CanonicalExport canonical;
        canonical.object_path = *path;
        canonical.key = canonical_identity_key(*path);
        canonical.class_path = resolve_optional_path(package, entry.class_index);
        canonical.super_path = resolve_optional_path(package, entry.super_index);
        canonical.template_path = resolve_optional_path(package, entry.template_index);
        canonical.object_flags = entry.object_flags;
        canonical.package_flags = entry.package_flags;
        canonical.export_flags =
            (entry.forced_export ? 1U : 0U) | (entry.not_for_client ? 2U : 0U) |
            (entry.not_for_server ? 4U : 0U) | (entry.is_inherited_instance ? 8U : 0U) |
            (entry.not_always_loaded_for_editor_game ? 16U : 0U) | (entry.is_asset ? 32U : 0U) |
            (entry.generate_public_hash ? 64U : 0U);
        std::span<const std::uint8_t> payload;
        if (!package.get_export_payload(static_cast<std::uint32_t>(index), payload)) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Export payload is unavailable", "export-table"));
        }
        const Status properties = canonical_properties(package, entry, payload, canonical);
        if (!properties) {
            return properties;
        }
        out.export_indices[canonical.key] = index;
        out.export_order.push_back(canonical.key);
        out.exports[canonical.key] = std::move(canonical);
    }
    for (std::size_t index = 0; index < package.exports.size(); ++index) {
        const ValueResult<std::string> path =
            resolve_object_path(package, static_cast<std::int32_t>(index + 1U), {});
        if (!path) {
            return std::unexpected(path.error());
        }
        std::set<std::string> targets;
        if (index < package.depends_map.export_dependencies.size()) {
            for (std::int32_t raw_index : package.depends_map.export_dependencies[index]) {
                const ValueResult<std::string> target = resolve_object_path(package, raw_index, {});
                if (!target) {
                    return std::unexpected(target.error());
                }
                targets.insert(canonical_identity_key(*target));
            }
        }
        out.depends_map[canonical_identity_key(*path)] = std::move(targets);
    }
    for (const SoftObjectPath& path : package.soft_object_paths.entries) {
        const std::string formatted = format_soft_object_path(package, path);
        out.soft_object_paths.insert(formatted);
        out.soft_object_path_order.push_back(formatted);
    }
    for (const NameRef& ref : package.soft_package_references.references) {
        const ValueResult<std::string> text = package.names.resolve_utf8(ref);
        if (!text) {
            return std::unexpected(text.error());
        }
        out.soft_package_references.insert(*text);
    }
    if (package.loaded_from_source && package.summary.total_header_size >= 0 &&
        static_cast<std::uint64_t>(package.summary.total_header_size) <=
            package.original_bytes.size() &&
        package.end_tag_offset <= package.original_bytes.size() &&
        package.end_tag_offset >= static_cast<std::uint64_t>(package.summary.total_header_size)) {
        // Export payload bytes are compared per export; the bulk descriptor
        // covers only non-export regions (pre-bulk gap and bulk payloads).
        std::uint64_t exports_end = static_cast<std::uint64_t>(package.summary.total_header_size);
        for (std::size_t index = 0; index < package.original_export_offsets.size() &&
                                    index < package.original_export_sizes.size();
             ++index) {
            if (package.original_export_offsets[index] >= 0 &&
                package.original_export_sizes[index] >= 0) {
                const std::uint64_t end =
                    static_cast<std::uint64_t>(package.original_export_offsets[index]) +
                    static_cast<std::uint64_t>(package.original_export_sizes[index]);
                exports_end = std::max(exports_end, end);
            }
        }
        const std::uint64_t bulk_start =
            package.summary.bulk_data_start_offset >= 0
                ? std::max(exports_end,
                           static_cast<std::uint64_t>(package.summary.bulk_data_start_offset))
                : exports_end;
        if (exports_end < bulk_start && bulk_start <= package.end_tag_offset) {
            out.bulk_region_descriptor += canonical_byte_descriptor(std::span<const std::uint8_t>(
                package.original_bytes.data() + static_cast<std::size_t>(exports_end),
                static_cast<std::size_t>(bulk_start - exports_end)));
        }
        if (bulk_start < package.end_tag_offset) {
            out.bulk_region_descriptor +=
                "|" + canonical_byte_descriptor(std::span<const std::uint8_t>(
                          package.original_bytes.data() + static_cast<std::size_t>(bulk_start),
                          static_cast<std::size_t>(package.end_tag_offset - bulk_start)));
        }
    } else if (package.bulk_region_override) {
        out.bulk_region_descriptor = canonical_byte_descriptor(package.staged_bulk_region);
    }
    if (package.loaded_from_source && package.has_trailer &&
        package.summary.payload_toc_offset >= 0 &&
        static_cast<std::uint64_t>(package.summary.payload_toc_offset) <
            package.original_bytes.size()) {
        const std::span<const std::uint8_t> trailer(
            package.original_bytes.data() +
                static_cast<std::size_t>(package.summary.payload_toc_offset),
            package.original_bytes.size() -
                static_cast<std::size_t>(package.summary.payload_toc_offset));
        out.trailer_descriptors.insert(canonical_byte_descriptor(trailer));
    } else if (!package.authored_trailer_payloads.empty()) {
        for (const TrailerPayloadStage& stage : package.authored_trailer_payloads) {
            out.trailer_descriptors.insert(canonical_byte_descriptor(stage.encoded_payload));
        }
    }
    out.editor_descriptors["gatherable"] =
        read_section_descriptor(package, package.gatherable_range);
    out.editor_descriptors["metadata"] = read_section_descriptor(package, package.metadata_range);
    out.editor_descriptors["searchable_names"] =
        read_section_descriptor(package, package.searchable_range);
    out.editor_descriptors["thumbnails"] =
        read_section_descriptor(package, package.thumbnail_table_range);
    out.editor_descriptors["asset_registry"] =
        read_section_descriptor(package, package.registry_main_range);
    out.editor_descriptors["world_tile"] =
        read_section_descriptor(package, package.world_tile_range);
    out.editor_descriptors["import_type_hierarchies"] =
        read_section_descriptor(package, package.ith_range);
    out.opaque_tail = !out.bulk_region_descriptor.empty();
    return {};
}

Status package_bytes_for_compare(const Package& package, std::vector<std::uint8_t>& out) {
    if (package.loaded_from_source && !package.modified && !package.programmatic) {
        out = package.original_bytes.copy();
        return {};
    }
    WriteOptions options;
    options.verify_after_write = false;
    ValueResult<WriteResult> written = serialize_package(package, options);
    if (!written) {
        return std::unexpected(written.error());
    }
    out = std::move(written->bytes);
    return {};
}

std::string section_for_offset(const Package& package, std::uint64_t offset) {
    struct Entry {
        const char* name;
        const SectionRange* range;
    };
    const Entry entries[] = {
        {"summary", &package.summary_range},
        {"name-table", &package.name_range},
        {"soft-paths", &package.soft_path_range},
        {"gatherable", &package.gatherable_range},
        {"metadata", &package.metadata_range},
        {"import-table", &package.import_range},
        {"export-table", &package.export_range},
        {"depends-map", &package.depends_range},
        {"soft-refs", &package.soft_ref_range},
        {"searchable", &package.searchable_range},
        {"ith", &package.ith_range},
        {"registry", &package.registry_main_range},
        {"world-tile", &package.world_tile_range},
        {"preload", &package.preload_range},
    };
    for (const Entry& entry : entries) {
        if (entry.range->present && offset >= entry.range->offset && offset < entry.range->end) {
            return entry.name;
        }
    }
    if (!package.exports.empty()) {
        for (const ExportEntry& export_entry : package.exports) {
            if (export_entry.serial_offset >= 0 && export_entry.serial_size > 0) {
                const std::uint64_t start = static_cast<std::uint64_t>(export_entry.serial_offset);
                const std::uint64_t end =
                    start + static_cast<std::uint64_t>(export_entry.serial_size);
                if (offset >= start && offset < end) {
                    return "export-payload";
                }
            }
        }
    }
    if (offset >= package.end_tag_offset) {
        return "trailer-or-tail";
    }
    return "body";
}

void add_difference(ComparisonResult& result, std::string category, std::string section,
                    std::string object_path, std::string property_path, std::string left,
                    std::string right, std::string message, bool representational = false,
                    bool opaque = false, std::optional<std::uint64_t> offset = std::nullopt) {
    ComparisonDifference difference;
    difference.category = std::move(category);
    difference.section = std::move(section);
    difference.object_path = std::move(object_path);
    difference.property_path = std::move(property_path);
    difference.left = std::move(left);
    difference.right = std::move(right);
    difference.message = std::move(message);
    difference.representational = representational;
    difference.opaque = opaque;
    difference.offset = offset;
    result.differences.push_back(std::move(difference));
}

template <typename Range> std::string join_range(const Range& values) {
    std::string out;
    for (const std::string& value : values) {
        if (!out.empty()) {
            out += ",";
        }
        out += value;
    }
    return out;
}

void compare_canonical(const CanonicalPackage& left, const CanonicalPackage& right,
                       ComparisonProfile profile, ComparisonResult& result) {
    const bool compatibility_only = profile == ComparisonProfile::compatibility;
    const bool full_editor = profile == ComparisonProfile::full_editor;

    if (version_key(left.versions) != version_key(right.versions)) {
        add_difference(result, "summary/version", "summary", {}, {}, version_key(left.versions),
                       version_key(right.versions), "Stored global versions differ");
    }
    if (left.custom_versions != right.custom_versions) {
        add_difference(result, "summary/version", "summary", {}, {}, "custom-versions",
                       "custom-versions", "Stored custom-version entries differ");
    }
    if (left.package_flags != right.package_flags) {
        add_difference(result, "summary/version", "summary", {}, {},
                       std::to_string(left.package_flags), std::to_string(right.package_flags),
                       "Persistent package flags differ");
    }
    if (compatibility_only) {
        return;
    }
    if (left.saved_by_engine_version != right.saved_by_engine_version ||
        left.compatible_with_engine_version != right.compatible_with_engine_version) {
        add_difference(result, "summary/version", "summary", {}, {}, "engine-version",
                       "engine-version",
                       "Engine build metadata differs (ignored for content profile)", true);
    }
    if (left.names != right.names) {
        std::vector<std::string> only_left;
        std::vector<std::string> only_right;
        std::set_difference(left.names.begin(), left.names.end(), right.names.begin(),
                            right.names.end(), std::back_inserter(only_left));
        std::set_difference(right.names.begin(), right.names.end(), left.names.begin(),
                            left.names.end(), std::back_inserter(only_right));
        add_difference(result, "name-table", "name-table", {}, {}, join_range(only_left),
                       join_range(only_right), "Name-table entry sets differ", false, false);
    }
    for (const std::map<std::string, std::string>::value_type& item : left.imports) {
        const std::string& key = item.first;
        const std::string& left_import = item.second;
        const std::map<std::string, std::string>::const_iterator found = right.imports.find(key);
        if (found == right.imports.end()) {
            add_difference(result, "import-table", "import-table", key, {}, left_import, {},
                           "Import exists only in left package");
        } else if (found->second != left_import) {
            add_difference(result, "import-table", "import-table", key, {}, left_import,
                           found->second, "Import descriptor differs");
        }
    }
    for (const std::map<std::string, std::string>::value_type& item : right.imports) {
        const std::string& key = item.first;
        const std::string& right_import = item.second;
        if (left.imports.find(key) == left.imports.end()) {
            add_difference(result, "import-table", "import-table", key, {}, {}, right_import,
                           "Import exists only in right package");
        }
    }
    for (const std::map<std::string, CanonicalExport>::value_type& item : left.exports) {
        const std::string& key = item.first;
        const CanonicalExport& left_export = item.second;
        const std::map<std::string, CanonicalExport>::const_iterator found =
            right.exports.find(key);
        if (found == right.exports.end()) {
            add_difference(result, "object-graph-membership", "export-table",
                           left_export.object_path, {}, "present", "absent",
                           "Export exists only in left package");
            continue;
        }
        const CanonicalExport& right_export = found->second;
        if (left_export.class_path != right_export.class_path) {
            add_difference(result, "object-class/flags", "export-table", left_export.object_path,
                           "ClassIndex", left_export.class_path, right_export.class_path,
                           "Export class differs");
        }
        if (left_export.super_path != right_export.super_path) {
            add_difference(result, "object-class/flags", "export-table", left_export.object_path,
                           "SuperIndex", left_export.super_path, right_export.super_path,
                           "Export superclass differs");
        }
        if (left_export.template_path != right_export.template_path) {
            add_difference(result, "object-class/flags", "export-table", left_export.object_path,
                           "TemplateIndex", left_export.template_path, right_export.template_path,
                           "Export template differs");
        }
        if (left_export.object_flags != right_export.object_flags ||
            left_export.package_flags != right_export.package_flags ||
            left_export.export_flags != right_export.export_flags) {
            add_difference(result, "object-class/flags", "export-table", left_export.object_path,
                           "ObjectFlags", std::to_string(left_export.object_flags),
                           std::to_string(right_export.object_flags), "Export flags differ");
        }
        if (left_export.lazy_guid != right_export.lazy_guid) {
            add_difference(result, "object-graph-membership", "export-payload",
                           left_export.object_path, "lazy-guid", left_export.lazy_guid,
                           right_export.lazy_guid, "Lazy-object GUID annotation differs");
        }
        if (left_export.root_control_mask != right_export.root_control_mask) {
            add_difference(result, "unknown-opaque-region", "export-payload",
                           left_export.object_path, "root-control",
                           std::to_string(left_export.root_control_mask),
                           std::to_string(right_export.root_control_mask),
                           "Root class-control mask differs", false, true);
        }
        if (left_export.native_prefix != right_export.native_prefix) {
            add_difference(result, "unknown-opaque-region", "export-payload",
                           left_export.object_path, "native-prefix",
                           canonical_byte_descriptor(left_export.native_prefix),
                           canonical_byte_descriptor(right_export.native_prefix),
                           "Native payload prefix bytes differ", false, true);
        }
        if (!left_export.tagged_stream && !right_export.tagged_stream) {
            if (left_export.raw_payload != right_export.raw_payload) {
                add_difference(result, "unknown-opaque-region", "export-payload",
                               left_export.object_path, "payload",
                               canonical_byte_descriptor(left_export.raw_payload),
                               canonical_byte_descriptor(right_export.raw_payload),
                               "Untagged export payload bytes differ", false, true);
            }
            continue;
        }
        if (left_export.tagged_stream != right_export.tagged_stream) {
            add_difference(result, "property-value/type/guid", "export-payload",
                           left_export.object_path, "payload",
                           left_export.tagged_stream ? "tagged" : "opaque-raw",
                           right_export.tagged_stream ? "tagged" : "opaque-raw",
                           "One side is tagged and the other is opaque", false, true);
            continue;
        }
        if (left_export.payload_tail != right_export.payload_tail) {
            add_difference(result, "unknown-opaque-region", "export-payload",
                           left_export.object_path, "payload-tail",
                           canonical_byte_descriptor(left_export.payload_tail),
                           canonical_byte_descriptor(right_export.payload_tail),
                           "Export payload tail bytes differ", false, true);
        }
        for (const std::map<std::string, CanonicalPropertySlot>::value_type& item :
             left_export.properties) {
            const std::string& property_key = item.first;
            const CanonicalPropertySlot& left_property = item.second;
            const std::map<std::string, CanonicalPropertySlot>::const_iterator right_property =
                right_export.properties.find(property_key);
            if (right_property == right_export.properties.end()) {
                add_difference(result, "property-value/type/guid", "export-payload",
                               left_export.object_path, left_property.name, left_property.summary,
                               "absent", "Property exists only in left package");
                continue;
            }
            const CanonicalPropertySlot& rp = right_property->second;
            if (left_property.type != rp.type) {
                add_difference(result, "property-value/type/guid", "export-payload",
                               left_export.object_path, left_property.name, left_property.type,
                               rp.type, "Property type tree differs");
            } else if (left_property.property_guid != rp.property_guid) {
                add_difference(result, "property-value/type/guid", "export-payload",
                               left_export.object_path, left_property.name,
                               left_property.property_guid, rp.property_guid,
                               "Property GUID differs");
            } else if (left_property.flags != rp.flags) {
                add_difference(result, "property-value/type/guid", "export-payload",
                               left_export.object_path, left_property.name,
                               std::to_string(left_property.flags), std::to_string(rp.flags),
                               "Property tag flags differ");
            } else if (left_property.value != rp.value ||
                       left_property.opaque_descriptor != rp.opaque_descriptor) {
                const bool opaque = left_property.opaque || rp.opaque;
                add_difference(
                    result, opaque ? "unknown-opaque-region" : "property-value/type/guid",
                    "export-payload", left_export.object_path, left_property.name,
                    left_property.opaque ? left_property.opaque_descriptor : left_property.value,
                    rp.opaque ? rp.opaque_descriptor : rp.value,
                    opaque ? "Opaque property value bytes differ"
                           : "Decoded property values differ",
                    false, opaque);
            }
        }
        for (const std::map<std::string, CanonicalPropertySlot>::value_type& item :
             right_export.properties) {
            const std::string& property_key = item.first;
            const CanonicalPropertySlot& right_property = item.second;
            if (left_export.properties.find(property_key) == left_export.properties.end()) {
                add_difference(result, "property-value/type/guid", "export-payload",
                               left_export.object_path, right_property.name, "absent",
                               right_property.summary, "Property exists only in right package");
            }
        }
    }
    for (const std::map<std::string, CanonicalExport>::value_type& item : right.exports) {
        const std::string& key = item.first;
        const CanonicalExport& right_export = item.second;
        if (left.exports.find(key) == left.exports.end()) {
            add_difference(result, "object-graph-membership", "export-table",
                           right_export.object_path, {}, "absent", "present",
                           "Export exists only in right package");
        }
    }
    if (left.depends_map != right.depends_map) {
        add_difference(result, "dependency", "depends-map", {}, {}, "depends-map", "depends-map",
                       "Resolved dependency sets differ");
    }
    if (left.soft_object_paths != right.soft_object_paths) {
        add_difference(result, "dependency", "soft-paths", {}, {}, "soft-paths", "soft-paths",
                       "Resolved soft object path sets differ");
    }
    if (left.soft_package_references != right.soft_package_references) {
        add_difference(result, "dependency", "soft-package-references", {}, {}, "soft-refs",
                       "soft-refs", "Soft package reference sets differ");
    }
    if (left.bulk_region_descriptor != right.bulk_region_descriptor) {
        add_difference(result, "bulk-payload", "bulk-region", {}, {}, left.bulk_region_descriptor,
                       right.bulk_region_descriptor, "Bulk/tail region bytes differ", false,
                       left.opaque_tail || right.opaque_tail);
    }
    if (left.trailer_descriptors != right.trailer_descriptors) {
        add_difference(result, "trailer", "trailer", {}, {}, "trailer", "trailer",
                       "Trailer payload descriptors differ");
    }
    if (full_editor && left.editor_descriptors != right.editor_descriptors) {
        for (const std::map<std::string, std::string>::value_type& item : left.editor_descriptors) {
            const std::string& section = item.first;
            const std::string& descriptor = item.second;
            const std::map<std::string, std::string>::const_iterator found =
                right.editor_descriptors.find(section);
            const std::string right_descriptor =
                found == right.editor_descriptors.end() ? "absent" : found->second;
            if (descriptor != right_descriptor) {
                add_difference(result, "metadata/thumbnails/registry/searchable", section, section,
                               {}, descriptor, right_descriptor,
                               "Editor metadata section bytes differ");
            }
        }
        for (const std::map<std::string, std::string>::value_type& item :
             right.editor_descriptors) {
            const std::string& section = item.first;
            const std::string& descriptor = item.second;
            if (left.editor_descriptors.find(section) == left.editor_descriptors.end()) {
                add_difference(result, "metadata/thumbnails/registry/searchable", section, section,
                               {}, "absent", descriptor,
                               "Editor metadata section exists only in right package");
            }
        }
    }
}

} // namespace

std::string canonical_identity_key(std::string_view text) {
    std::string out(text.begin(), text.end());
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return out;
}

std::string canonical_byte_descriptor(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) {
        return {};
    }
    const std::array<std::uint8_t, 32> digest = blake3_32(bytes);
    return std::to_string(bytes.size()) + ":" +
           hex_bytes(std::span<const std::uint8_t>(digest.data(), 16U));
}

std::string canonicalize_decoded_value(const Package& package,
                                       const DecodedPropertyValue& decoded) {
    bool opaque = false;
    std::string out = canonical_node(decoded, package, 0U, 0U, opaque);
    if (opaque) {
        out += ";opaque=1";
    }
    return out;
}

Status build_canonical_package(const Package& package, CanonicalPackage& out) {
    return build_canonical_package_impl(package, out);
}

ValueResult<ComparisonResult> compare_packages(const Package& left, const Package& right,
                                               ComparisonProfile profile) {
    ComparisonResult result;
    result.profile = profile;

    std::vector<std::uint8_t> left_bytes;
    std::vector<std::uint8_t> right_bytes;
    Status status = package_bytes_for_compare(left, left_bytes);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = package_bytes_for_compare(right, right_bytes);
    if (!status) {
        return std::unexpected(status.error());
    }
    result.byte_identical = left_bytes == right_bytes;
    if (!result.byte_identical) {
        const std::size_t common = std::min(left_bytes.size(), right_bytes.size());
        std::size_t first = common;
        for (std::size_t index = 0; index < common; ++index) {
            if (left_bytes[index] != right_bytes[index]) {
                first = index;
                break;
            }
        }
        result.first_differing_offset = first;
        std::size_t index = first;
        const std::size_t limit = std::max(left_bytes.size(), right_bytes.size());
        constexpr std::size_t GMaxByteDifferenceRanges = 256U;
        while (index < limit) {
            const bool differs = index >= left_bytes.size() || index >= right_bytes.size() ||
                                 left_bytes[index] != right_bytes[index];
            if (!differs) {
                ++index;
                continue;
            }
            const std::size_t start = index;
            const std::string section = section_for_offset(left, start);
            while (index < limit) {
                const bool next_differs = index >= left_bytes.size() ||
                                          index >= right_bytes.size() ||
                                          left_bytes[index] != right_bytes[index];
                if (!next_differs) {
                    break;
                }
                if (section_for_offset(left, index) != section &&
                    result.byte_ranges.size() < GMaxByteDifferenceRanges) {
                    break;
                }
                ++index;
            }
            if (result.byte_ranges.size() < GMaxByteDifferenceRanges) {
                result.byte_ranges.push_back(ByteDifferenceRange{
                    static_cast<std::uint64_t>(start), static_cast<std::uint64_t>(index), section});
            } else {
                // shortcut: remaining differing runs fold into the final range;
                // upgrade with an overflow-count field when the C ABI changes.
                result.byte_ranges.back().end = static_cast<std::uint64_t>(index);
            }
        }
    }

    if (profile == ComparisonProfile::byte) {
        result.semantic_equal = result.byte_identical;
        if (!result.byte_identical) {
            add_difference(result, "byte", "package", {}, {}, canonical_byte_descriptor(left_bytes),
                           canonical_byte_descriptor(right_bytes), "Package bytes differ", true);
        }
        return result;
    }

    CanonicalPackage canonical_left;
    CanonicalPackage canonical_right;
    status = build_canonical_package_impl(left, canonical_left);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = build_canonical_package_impl(right, canonical_right);
    if (!status) {
        return std::unexpected(status.error());
    }
    compare_canonical(canonical_left, canonical_right, profile, result);

    // Opaque markers for regions that could not be decoded completely.
    for (const std::map<std::string, CanonicalExport>::value_type& item : canonical_left.exports) {
        const std::string& key = item.first;
        const CanonicalExport& export_left = item.second;
        const std::map<std::string, CanonicalExport>::const_iterator found =
            canonical_right.exports.find(key);
        if (found == canonical_right.exports.end()) {
            continue;
        }
        const CanonicalExport& export_right = found->second;
        const bool any_opaque =
            !export_left.tagged_stream || !export_right.tagged_stream ||
            export_left.root_control_mask != export_right.root_control_mask ||
            std::any_of(export_left.properties.begin(), export_left.properties.end(),
                        [](const auto& item) { return item.second.opaque; }) ||
            std::any_of(export_right.properties.begin(), export_right.properties.end(),
                        [](const auto& item) { return item.second.opaque; });
        if (any_opaque) {
            const bool equal =
                !export_left.tagged_stream
                    ? export_left.raw_payload == export_right.raw_payload
                    : export_left.payload_tail == export_right.payload_tail &&
                          export_left.lazy_guid == export_right.lazy_guid &&
                          export_left.root_control_mask == export_right.root_control_mask;
            const std::vector<std::uint8_t>& opaque_bytes =
                !export_left.tagged_stream ? export_left.raw_payload : export_right.raw_payload;
            result.opaque_markers.push_back(
                ComparisonOpaqueMarker{"property-or-payload", export_left.object_path, equal,
                                       canonical_byte_descriptor(opaque_bytes)});
        }
    }

    result.semantic_equal = std::none_of(
        result.differences.begin(), result.differences.end(),
        [](const ComparisonDifference& difference) { return !difference.representational; });
    if (result.semantic_equal && !result.byte_identical) {
        const auto add_reason = [&](const char* reason) {
            if (std::find(result.normalization_reasons.begin(), result.normalization_reasons.end(),
                          reason) == result.normalization_reasons.end()) {
                result.normalization_reasons.emplace_back(reason);
            }
        };
        add_reason("offsets-and-hash");
        if (canonical_left.saved_by_engine_version != canonical_right.saved_by_engine_version ||
            canonical_left.compatible_with_engine_version !=
                canonical_right.compatible_with_engine_version) {
            add_reason("engine-build-metadata");
        }
        if (canonical_left.names != canonical_right.names) {
            add_reason("table-order");
        }
        if (canonical_left.soft_object_paths != canonical_right.soft_object_paths) {
            add_reason("soft-path-storage");
        }
    } else if (!result.byte_identical) {
        // Classify observed representation-only causes even when semantic differences exist.
        if (!result.differences.empty()) {
            result.normalization_reasons.emplace_back("structured-differences-present");
        }
    }
    return result;
}

} // namespace libuasset
