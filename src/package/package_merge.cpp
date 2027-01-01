// SPDX-License-Identifier: MPL-2.0

#include "package/package_merge.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "package/package_comparison.h"
#include "package/package_script_span.h"
#include "package/package_writer.h"
#include "property/properties.h"

namespace libuasset {

namespace {

/** One raw tag segment from a parsed tagged property stream. */
struct TagSegment {
    /** Slot key (resolved property name + array index). */
    std::string key;
    /** Canonical descriptor of the tag and decoded value. */
    std::string descriptor;
    /** Property name. */
    std::string name;
    /** True when the value could not be decoded. */
    bool opaque = false;
    /** Owned raw bytes of the complete tag (including value). */
    std::vector<std::uint8_t> bytes;
};

/** Parsed script stream plus its tag segments. */
struct ParsedScript {
    TaggedPropertyStream stream;
    std::vector<TagSegment> segments;
    std::map<std::string, TagSegment> by_key;
};

MergeConflict make_conflict(std::string category, std::string object_path,
                            std::string property_path, std::string base_value,
                            std::string ours_value, std::string theirs_value,
                            bool auto_resolved = false, std::string resolution = {}) {
    MergeConflict conflict;
    conflict.category = std::move(category);
    conflict.object_path = std::move(object_path);
    conflict.property_path = std::move(property_path);
    conflict.base_value = std::move(base_value);
    conflict.ours_value = std::move(ours_value);
    conflict.theirs_value = std::move(theirs_value);
    conflict.auto_resolved = auto_resolved;
    conflict.resolution = std::move(resolution);
    return conflict;
}

std::string descriptor_of(const CanonicalPropertySlot& slot) {
    return slot.type + "|" + slot.property_guid + "|" + std::to_string(slot.flags) + "|" +
           (slot.opaque ? ("opaque:" + slot.opaque_descriptor) : ("decoded:" + slot.value));
}

std::string slot_descriptor(const CanonicalExport& export_entry, const std::string& key) {
    const std::map<std::string, CanonicalPropertySlot>::const_iterator found =
        export_entry.properties.find(key);
    return found == export_entry.properties.end() ? std::string() : descriptor_of(found->second);
}

std::string slot_type(const CanonicalExport& export_entry, const std::string& key) {
    const std::map<std::string, CanonicalPropertySlot>::const_iterator found =
        export_entry.properties.find(key);
    return found == export_entry.properties.end() ? std::string() : found->second.type;
}

bool same_versions(const CanonicalPackage& a, const CanonicalPackage& b) {
    return a.versions.legacy_file_version == b.versions.legacy_file_version &&
           a.versions.legacy_ue3_version == b.versions.legacy_ue3_version &&
           a.versions.ue4 == b.versions.ue4 && a.versions.ue5 == b.versions.ue5 &&
           a.versions.licensee == b.versions.licensee && a.custom_versions == b.custom_versions &&
           a.package_flags == b.package_flags;
}

std::string export_shell_descriptor(const CanonicalExport& e) {
    return e.class_path + "|" + e.super_path + "|" + e.template_path + "|" +
           std::to_string(e.object_flags) + "|" + std::to_string(e.package_flags) + "|" +
           std::to_string(e.export_flags) + "|" + e.lazy_guid + "|" +
           std::string(e.tagged_stream ? "tagged" : "raw") + "|" +
           std::to_string(e.root_control_mask) + "|" + canonical_byte_descriptor(e.native_prefix) +
           "|" + canonical_byte_descriptor(e.raw_payload) + "|" +
           canonical_byte_descriptor(e.payload_tail);
}

bool same_shell(const CanonicalPackage& a, const CanonicalPackage& b) {
    if (!same_versions(a, b) || a.names != b.names || a.imports != b.imports ||
        a.depends_map != b.depends_map || a.soft_object_paths != b.soft_object_paths ||
        a.soft_package_references != b.soft_package_references ||
        a.bulk_region_descriptor != b.bulk_region_descriptor ||
        a.trailer_descriptors != b.trailer_descriptors ||
        a.editor_descriptors != b.editor_descriptors) {
        return false;
    }
    if (a.exports.size() != b.exports.size()) {
        return false;
    }
    for (const std::map<std::string, CanonicalExport>::value_type& item : a.exports) {
        const std::string& key = item.first;
        const CanonicalExport& left = item.second;
        const std::map<std::string, CanonicalExport>::const_iterator found = b.exports.find(key);
        if (found == b.exports.end() ||
            export_shell_descriptor(left) != export_shell_descriptor(found->second)) {
            return false;
        }
    }
    return true;
}

std::string shell_difference_category(const CanonicalPackage& base, const CanonicalPackage& ours,
                                      const CanonicalPackage& theirs) {
    if (!same_versions(base, ours) || !same_versions(base, theirs)) {
        return "version/format-conflict";
    }
    if (base.exports.size() != ours.exports.size() ||
        base.exports.size() != theirs.exports.size()) {
        return "property-existence-conflict";
    }
    if (base.imports != ours.imports || base.imports != theirs.imports) {
        return "import/export-removal-vs-dependency";
    }
    if (base.depends_map != ours.depends_map || base.depends_map != theirs.depends_map ||
        base.soft_object_paths != ours.soft_object_paths ||
        base.soft_object_paths != theirs.soft_object_paths) {
        return "import/export-removal-vs-dependency";
    }
    if (base.bulk_region_descriptor != ours.bulk_region_descriptor ||
        base.bulk_region_descriptor != theirs.bulk_region_descriptor ||
        base.trailer_descriptors != ours.trailer_descriptors ||
        base.trailer_descriptors != theirs.trailer_descriptors) {
        return "bulk-payload-conflict";
    }
    if (base.editor_descriptors != ours.editor_descriptors ||
        base.editor_descriptors != theirs.editor_descriptors) {
        return "package-level-metadata-conflict";
    }
    return "object-graph/outer-conflict";
}

ValueResult<std::vector<std::uint8_t>> serialize_validated(const Package& package) {
    WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    ValueResult<WriteResult> written = serialize_package(package, options);
    if (!written) {
        return std::unexpected(written.error());
    }
    return std::move(written->bytes);
}

ValueResult<ParsedScript> parse_script(const Package& package, std::size_t export_index,
                                       const CanonicalExport& canonical_export) {
    const ExportEntry& entry = package.exports[export_index];
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(static_cast<std::uint32_t>(export_index), payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Export payload is unavailable", "export-table"));
    }
    if (!entry.has_script_offsets || entry.script_serialization_start_offset < 0 ||
        entry.script_serialization_end_offset < entry.script_serialization_start_offset ||
        static_cast<std::uint64_t>(entry.script_serialization_end_offset) > payload.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Export script offsets are unavailable", "export-table"));
    }
    const std::uint64_t start = static_cast<std::uint64_t>(entry.script_serialization_start_offset);
    const std::uint64_t end = static_cast<std::uint64_t>(entry.script_serialization_end_offset);
    Diagnostics diagnostics;
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
        payload.subspan(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start)),
        true, versions, package.names, package.limits, diagnostics, package.byte_swapped, true);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->consumed_size != end - start) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Tagged property stream does not consume its script range", "export-table"));
    }
    ParsedScript result;
    result.stream = std::move(*parsed);
    std::size_t index = 0U;
    while (index < result.stream.properties.size()) {
        const TaggedPropertyTag& tag = result.stream.properties[index];
        const std::uint64_t next_offset =
            tag.terminator ? result.stream.consumed_size
                           : (index + 1U < result.stream.properties.size()
                                  ? result.stream.properties[index + 1U].tag_offset
                                  : result.stream.terminator_offset);
        if (tag.terminator) {
            break;
        }
        const std::string key =
            tag.name_text + "#" + std::to_string(tag.has_array_index ? tag.array_index : 0);
        if (tag.tag_offset > next_offset || next_offset > result.stream.raw.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Tagged property segment offsets are out of range",
                                              "property-values"));
        }
        TagSegment segment;
        segment.key = key;
        segment.name = tag.name_text;
        segment.opaque = tag.skipped_serialize || tag.has_binary_or_native_serialize;
        segment.bytes.assign(result.stream.raw.begin() +
                                 static_cast<std::ptrdiff_t>(tag.tag_offset),
                             result.stream.raw.begin() + static_cast<std::ptrdiff_t>(next_offset));
        result.segments.push_back(std::move(segment));
        ++index;
    }
    for (TagSegment& segment : result.segments) {
        const std::string descriptor = slot_descriptor(canonical_export, segment.key);
        if (descriptor.empty()) {
            return std::unexpected(make_error(ErrorCategory::internal_error,
                                              "Canonical property slot could not be matched",
                                              "property-values"));
        }
        segment.descriptor = descriptor;
        result.by_key[segment.key] = segment;
    }
    return result;
}

std::string classify_property_conflict(const std::optional<TagSegment>& base,
                                       const std::optional<TagSegment>& ours,
                                       const std::optional<TagSegment>& theirs,
                                       const std::string& ours_type,
                                       const std::string& theirs_type) {
    if (base.has_value() != ours.has_value() || base.has_value() != theirs.has_value()) {
        return "property-existence-conflict";
    }
    if (ours && theirs && ours_type != theirs_type) {
        return "property-type/schema-change";
    }
    if ((ours && ours->opaque) || (theirs && theirs->opaque)) {
        return "deferred/opaque-property-or-struct";
    }
    return "same-property-different-values";
}

} // namespace

ValueResult<MergeResult> merge_packages(const Package& base, const Package& ours,
                                        const Package& theirs) {
    MergeResult result;
    const auto reject = [](std::string message) -> ValueResult<MergeResult> {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation, std::move(message), "package-merge"));
    };
    const auto reject_flag = [](const PackageSummary& summary) -> bool {
        return (summary.package_flags & package_flags::kForbiddenMask) != 0U ||
               summary.versions.is_unversioned_native() || summary.compression_flags != 0U ||
               !summary.compressed_chunks.empty();
    };
    if (reject_flag(base.summary) || reject_flag(ours.summary) || reject_flag(theirs.summary)) {
        return reject("Unsupported cooked, unversioned or compressed input cannot be merged");
    }
    const std::string base_name = base.summary.package_name.to_utf8();
    const std::string ours_name = ours.summary.package_name.to_utf8();
    const std::string theirs_name = theirs.summary.package_name.to_utf8();
    if ((!ours_name.empty() && !base_name.empty() && ours_name != base_name) ||
        (!theirs_name.empty() && !base_name.empty() && theirs_name != base_name) ||
        (!ours_name.empty() && !theirs_name.empty() && ours_name != theirs_name)) {
        return reject("Merge inputs have different package identities");
    }

    CanonicalPackage cb;
    CanonicalPackage co;
    CanonicalPackage ct;
    Status status = build_canonical_package(base, cb);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = build_canonical_package(ours, co);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = build_canonical_package(theirs, ct);
    if (!status) {
        return std::unexpected(status.error());
    }

    const bool ours_shell_equal = same_shell(cb, co);
    const bool theirs_shell_equal = same_shell(cb, ct);

    if (!same_versions(cb, co) || !same_versions(cb, ct)) {
        if (same_versions(co, ct)) {
            result.auto_resolved.push_back(
                make_conflict("version/format-conflict", {}, {}, "stored", "identical-change",
                              "identical-change", true, "accepted-identical-version-change"));
        } else if (!same_versions(cb, co) && same_versions(cb, ct)) {
            result.auto_resolved.push_back(make_conflict("version/format-conflict", {}, {}, "base",
                                                         "changed", "base", true,
                                                         "fast-forward-ours-version-change"));
        } else if (same_versions(cb, co) && !same_versions(cb, ct)) {
            result.auto_resolved.push_back(make_conflict("version/format-conflict", {}, {}, "base",
                                                         "base", "changed", true,
                                                         "fast-forward-theirs-version-change"));
        } else {
            result.conflicts.push_back(make_conflict("version/format-conflict", {}, {}, "base",
                                                     "changed", "changed", false, {}));
        }
    }

    if (ours_shell_equal && theirs_shell_equal) {
        // Fast-forward and identical changes.
        const bool content_equal = co.exports == ct.exports;
        if (content_equal) {
            ValueResult<std::vector<std::uint8_t>> bytes = serialize_validated(ours);
            if (!bytes) {
                return std::unexpected(bytes.error());
            }
            result.output_produced = true;
            result.output_bytes = std::move(*bytes);
            result.summary = "semantically identical packages";
            return result;
        }
        // Raw tag grafting copies embedded FName/package/soft-path indices, so
        // every index-bearing table must have identical index order on all sides.
        if (base.byte_swapped != ours.byte_swapped || base.byte_swapped != theirs.byte_swapped ||
            cb.name_order != co.name_order || cb.name_order != ct.name_order ||
            cb.import_order != co.import_order || cb.import_order != ct.import_order ||
            cb.export_order != co.export_order || cb.export_order != ct.export_order ||
            cb.soft_object_path_order != co.soft_object_path_order ||
            cb.soft_object_path_order != ct.soft_object_path_order) {
            result.conflicts.push_back(make_conflict("index-table/mapping-conflict", {}, {},
                                                     "ordered-tables", "ordered-tables",
                                                     "ordered-tables"));
            result.summary = "index-bearing tables differ; refusing raw tag grafting";
            return result;
        }
        // Compute three-way property merge using canonical descriptors.
        Package merged = base;
        std::map<std::string, std::vector<std::uint8_t>> replacement_payloads;
        for (const std::map<std::string, CanonicalExport>::value_type& item : cb.exports) {
            const std::string& key = item.first;
            const CanonicalExport& base_export = item.second;
            const CanonicalExport& ours_export = co.exports.at(key);
            const CanonicalExport& theirs_export = ct.exports.at(key);
            const std::map<std::string, std::size_t>::const_iterator base_index =
                cb.export_indices.find(key);
            const std::map<std::string, std::size_t>::const_iterator ours_index_entry =
                co.export_indices.find(key);
            const std::map<std::string, std::size_t>::const_iterator theirs_index_entry =
                ct.export_indices.find(key);
            if (base_index == cb.export_indices.end() ||
                ours_index_entry == co.export_indices.end() ||
                theirs_index_entry == ct.export_indices.end()) {
                result.conflicts.push_back(make_conflict("object-graph/outer-conflict",
                                                         base_export.object_path, {}, "index-map",
                                                         "index-map", "index-map"));
                continue;
            }
            const std::size_t export_index = base_index->second;
            const std::size_t ours_index = ours_index_entry->second;
            const std::size_t theirs_index = theirs_index_entry->second;
            const bool ours_changed = ours_export.properties != base_export.properties;
            const bool theirs_changed = theirs_export.properties != base_export.properties;
            if (!ours_changed && !theirs_changed) {
                continue;
            }
            ValueResult<ParsedScript> base_script = parse_script(base, export_index, base_export);
            ValueResult<ParsedScript> ours_script = parse_script(ours, ours_index, ours_export);
            ValueResult<ParsedScript> theirs_script =
                parse_script(theirs, theirs_index, theirs_export);
            if (!base_script || !ours_script || !theirs_script) {
                result.conflicts.push_back(make_conflict("deferred/opaque-property-or-struct",
                                                         base_export.object_path, {}, "opaque",
                                                         "opaque", "opaque"));
                continue;
            }
            if (base_script->stream.root_control_mask != ours_script->stream.root_control_mask ||
                base_script->stream.root_control_mask != theirs_script->stream.root_control_mask) {
                result.conflicts.push_back(make_conflict(
                    "deferred/opaque-property-or-struct", base_export.object_path, "root-control",
                    std::to_string(base_script->stream.root_control_mask),
                    std::to_string(ours_script->stream.root_control_mask),
                    std::to_string(theirs_script->stream.root_control_mask)));
                continue;
            }
            std::set<std::string> all_keys;
            for (const std::pair<const std::string, TagSegment>& item : base_script->by_key) {
                all_keys.insert(item.first);
            }
            for (const std::pair<const std::string, TagSegment>& item : ours_script->by_key) {
                all_keys.insert(item.first);
            }
            for (const std::pair<const std::string, TagSegment>& item : theirs_script->by_key) {
                all_keys.insert(item.first);
            }
            std::map<std::string, TagSegment> chosen;
            bool export_conflict = false;
            for (const std::string& slot_key : all_keys) {
                const std::map<std::string, TagSegment>::const_iterator b =
                    base_script->by_key.find(slot_key);
                const std::map<std::string, TagSegment>::const_iterator o =
                    ours_script->by_key.find(slot_key);
                const std::map<std::string, TagSegment>::const_iterator t =
                    theirs_script->by_key.find(slot_key);
                const std::optional<TagSegment> bs = b != base_script->by_key.end()
                                                         ? std::optional<TagSegment>(b->second)
                                                         : std::nullopt;
                const std::optional<TagSegment> os = o != ours_script->by_key.end()
                                                         ? std::optional<TagSegment>(o->second)
                                                         : std::nullopt;
                const std::optional<TagSegment> ts = t != theirs_script->by_key.end()
                                                         ? std::optional<TagSegment>(t->second)
                                                         : std::nullopt;
                const std::string bv = bs ? bs->descriptor : std::string("absent");
                const std::string ov = os ? os->descriptor : std::string("absent");
                const std::string tv = ts ? ts->descriptor : std::string("absent");
                const bool ours_equal = ov == bv;
                const bool theirs_equal = tv == bv;
                const std::string property_path =
                    os ? os->name : (ts ? ts->name : (bs ? bs->name : slot_key));
                if (ours_equal && theirs_equal) {
                    if (bs) {
                        chosen[slot_key] = b->second;
                    }
                } else if (!ours_equal && theirs_equal) {
                    result.auto_resolved.push_back(make_conflict(
                        "same-property-different-values", base_export.object_path, property_path,
                        bv, ov, tv, true, "choose-ours-disjoint-property-change"));
                    if (os) {
                        chosen[slot_key] = o->second;
                    }
                } else if (ours_equal && !theirs_equal) {
                    result.auto_resolved.push_back(make_conflict(
                        "same-property-different-values", base_export.object_path, property_path,
                        bv, ov, tv, true, "choose-theirs-disjoint-property-change"));
                    if (ts) {
                        chosen[slot_key] = t->second;
                    }
                } else if (ov == tv) {
                    result.auto_resolved.push_back(make_conflict(
                        "same-property-different-values", base_export.object_path, property_path,
                        bv, ov, tv, true, "identical-change-on-both-sides"));
                    if (os) {
                        chosen[slot_key] = o->second;
                    }
                } else {
                    result.conflicts.push_back(make_conflict(
                        classify_property_conflict(bs, os, ts, slot_type(ours_export, slot_key),
                                                   slot_type(theirs_export, slot_key)),
                        base_export.object_path, property_path, bv, ov, tv));
                    export_conflict = true;
                }
            }
            if (export_conflict) {
                continue;
            }
            // Assemble merged tagged script in base/ours order plus theirs-only additions.
            const std::vector<std::uint8_t>& base_raw = base_script->stream.raw;
            std::vector<std::uint8_t> merged_script;
            const std::uint64_t first_tag_offset =
                base_script->stream.properties.empty()
                    ? base_script->stream.consumed_size
                    : base_script->stream.properties.front().tag_offset;
            merged_script.insert(merged_script.end(), base_raw.begin(),
                                 base_raw.begin() + static_cast<std::ptrdiff_t>(first_tag_offset));
            const std::vector<std::string> order = [&]() {
                std::vector<std::string> keys;
                for (const TagSegment& segment : base_script->segments) {
                    keys.push_back(segment.key);
                }
                for (const TagSegment& segment : ours_script->segments) {
                    if (chosen.find(segment.key) != chosen.end() &&
                        std::find(keys.begin(), keys.end(), segment.key) == keys.end()) {
                        keys.push_back(segment.key);
                    }
                }
                for (const TagSegment& segment : theirs_script->segments) {
                    if (chosen.find(segment.key) != chosen.end() &&
                        std::find(keys.begin(), keys.end(), segment.key) == keys.end()) {
                        keys.push_back(segment.key);
                    }
                }
                return keys;
            }();
            for (const std::string& key : order) {
                const std::map<std::string, TagSegment>::const_iterator found = chosen.find(key);
                if (found != chosen.end()) {
                    merged_script.insert(merged_script.end(), found->second.bytes.begin(),
                                         found->second.bytes.end());
                }
            }
            merged_script.insert(merged_script.end(),
                                 base_raw.begin() + static_cast<std::ptrdiff_t>(
                                                        base_script->stream.terminator_offset),
                                 base_raw.end());
            std::span<const std::uint8_t> base_payload;
            if (!base.get_export_payload(static_cast<std::uint32_t>(export_index), base_payload)) {
                return std::unexpected(make_error(ErrorCategory::internal_error,
                                                  "Base export payload unavailable",
                                                  "export-table"));
            }
            const std::size_t script_start = static_cast<std::size_t>(
                base.exports[export_index].script_serialization_start_offset);
            std::vector<std::uint8_t> payload;
            payload.assign(base_payload.begin(),
                           base_payload.begin() + static_cast<std::ptrdiff_t>(script_start));
            payload.insert(payload.end(), merged_script.begin(), merged_script.end());
            payload.insert(payload.end(),
                           base_payload.begin() +
                               static_cast<std::ptrdiff_t>(
                                   base.exports[export_index].script_serialization_end_offset),
                           base_payload.end());
            replacement_payloads[base_export.key] = std::move(payload);
        }
        if (result.conflicts.empty()) {
            for (const std::map<std::string, std::vector<std::uint8_t>>::value_type& item :
                 replacement_payloads) {
                const std::string& key = item.first;
                const std::vector<std::uint8_t>& payload = item.second;
                const std::map<std::string, std::size_t>::const_iterator index_entry =
                    cb.export_indices.find(key);
                if (index_entry == cb.export_indices.end()) {
                    return std::unexpected(make_error(ErrorCategory::internal_error,
                                                      "Merged export index mapping is missing",
                                                      "export-table"));
                }
                const std::size_t index = index_entry->second;
                const std::int64_t start = base.exports[index].script_serialization_start_offset;
                const std::size_t script_length =
                    payload.size() - static_cast<std::size_t>(start) -
                    static_cast<std::size_t>(cb.exports.at(key).payload_tail.size());
                // set_export_payload expects an absolute end offset, not a span length.
                const std::int64_t script_end = start + static_cast<std::int64_t>(script_length);
                status = merged.set_export_payload(static_cast<std::uint32_t>(index), payload,
                                                   start, script_end);
                if (!status) {
                    return std::unexpected(status.error());
                }
            }
            ValueResult<std::vector<std::uint8_t>> bytes = serialize_validated(merged);
            if (!bytes) {
                return std::unexpected(bytes.error());
            }
            result.output_produced = true;
            result.output_bytes = std::move(*bytes);
            result.summary = "disjoint tagged property changes merged";
            return result;
        }
        result.summary = "unresolved conflicts";
        return result;
    }

    // Outside the common-shell property-merge case, permit only fast-forward or
    // identical changes; divergent structural changes conflict fail closed.
    const bool ours_equals_base = same_shell(cb, co) && co.exports == cb.exports;
    const bool theirs_equals_base = same_shell(cb, ct) && ct.exports == cb.exports;
    const bool sides_identical = same_shell(co, ct) && co.exports == ct.exports;
    if (ours_equals_base && !theirs_equals_base) {
        ValueResult<std::vector<std::uint8_t>> bytes = serialize_validated(theirs);
        if (!bytes) {
            return std::unexpected(bytes.error());
        }
        result.auto_resolved.push_back(make_conflict("fast-forward", {}, {}, "base", "base",
                                                     "changed", true, "choose-theirs"));
        result.output_produced = true;
        result.output_bytes = std::move(*bytes);
        result.metadata_stale = co.editor_descriptors != ct.editor_descriptors;
        result.summary = "fast-forward to theirs";
        return result;
    }
    if (theirs_equals_base && !ours_equals_base) {
        ValueResult<std::vector<std::uint8_t>> bytes = serialize_validated(ours);
        if (!bytes) {
            return std::unexpected(bytes.error());
        }
        result.auto_resolved.push_back(
            make_conflict("fast-forward", {}, {}, "base", "changed", "base", true, "choose-ours"));
        result.output_produced = true;
        result.output_bytes = std::move(*bytes);
        result.metadata_stale = ct.editor_descriptors != co.editor_descriptors;
        result.summary = "fast-forward to ours";
        return result;
    }
    if (sides_identical) {
        ValueResult<std::vector<std::uint8_t>> bytes = serialize_validated(ours);
        if (!bytes) {
            return std::unexpected(bytes.error());
        }
        result.auto_resolved.push_back(make_conflict("identical-changes", {}, {}, "base", "changed",
                                                     "changed", true,
                                                     "accepted-identical-changes"));
        result.output_produced = true;
        result.output_bytes = std::move(*bytes);
        result.summary = "identical changes on both sides";
        return result;
    }
    result.conflicts.push_back(make_conflict(result.conflicts.empty()
                                                 ? shell_difference_category(cb, co, ct)
                                                 : "version/format-conflict",
                                             {}, {}, "base", "changed", "changed"));
    result.summary = "unresolved conflicts; no output produced";
    return result;
}

} // namespace libuasset
