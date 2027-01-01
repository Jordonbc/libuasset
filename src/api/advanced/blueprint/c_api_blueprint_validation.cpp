// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_validation.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_internal.h"
#include "api/common/c_api_hook_error.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_reflected.h"
#include "core/error.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"
#include <libuasset/advanced/blueprint/blueprint_graph.h>

/** Owned C ABI validation report. */
struct uasset_blueprint_graph_validation {
    /** Collected diagnostics in scan order. */
    std::vector<uasset_blueprint_validation_diagnostic> diagnostics;
    /** Summary counters. */
    uasset_blueprint_validation_summary summary{};
};

namespace {

using libuasset::BlueprintFormat;
using libuasset::Guid;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::blueprint_reflected::classify_object_path;
using libuasset::c_api_blueprint_detail::find_field_tag;
using libuasset::c_api_blueprint_detail::GraphDeleter;
using libuasset::c_api_blueprint_detail::GuidEntryGuard;
using libuasset::c_api_blueprint_detail::load_guid_bytes;
using libuasset::c_api_blueprint_detail::ObjectDeleter;
using libuasset::c_api_blueprint_detail::PinListDeleter;
using libuasset::c_api_blueprint_detail::store_guid_bytes;
using libuasset::c_api_blueprint_detail::TagInfoGuard;
using libuasset::c_api_blueprint_detail::UassetStringReleaseGuard;
using libuasset::c_api_blueprint_detail::VariableDeleter;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "blueprint-validation";
constexpr uint32_t GNoIndex = UINT32_MAX;

using GuidKey = std::array<std::uint32_t, 4U>;
using GuidIndex = std::map<GuidKey, std::size_t>;
using NameIndex = std::map<std::string, std::size_t>;

GuidKey guid_key(const Guid& guid) noexcept {
    return GuidKey{guid.a, guid.b, guid.c, guid.d};
}

/** One non-null pin reference record. */
struct PinRefInfo {
    int32_t owning_node = 0;
    Guid pin_guid{};
};

/** One decoded pin with its reference graph. */
struct PinInfo {
    int32_t owning_node = 0;
    Guid pin_id{};
    std::vector<PinRefInfo> linked_to;
    std::vector<PinRefInfo> sub_pins;
    std::optional<PinRefInfo> parent_pin;
    std::optional<PinRefInfo> pass_through;
};

/** One decoded node export. */
struct NodeInfo {
    uint32_t export_index = 0U;
    bool has_node_guid = false;
    Guid node_guid{};
    bool pins_available = false;
    std::vector<PinInfo> pins;
    std::set<GuidKey> pin_ids;
};

/** One decoded graph export. */
struct GraphInfo {
    uint32_t export_index = 0U;
    bool has_graph_guid = false;
    Guid graph_guid{};
    bool has_interface_guid = false;
    Guid interface_guid{};
    std::vector<int32_t> node_refs;
    std::vector<int32_t> subgraph_refs;
};

/** One authoritative PropertyGuids map entry copy. */
struct MapEntryInfo {
    std::string name;
    Guid guid{};
};

/** Diagnostic builder. */
struct Diagnostics {
    std::vector<uasset_blueprint_validation_diagnostic> items;

    /** Appends one diagnostic record. */
    void add(uint32_t kind, uint32_t severity, uint32_t export_index, uint32_t related_export_index,
             int32_t owning_ref, int32_t related_ref, const Guid* guid, const Guid* related_guid) {
        uasset_blueprint_validation_diagnostic item{};
        item.struct_size = static_cast<uint32_t>(sizeof(item));
        item.kind = kind;
        item.severity = severity;
        item.export_index = export_index;
        item.related_export_index = related_export_index;
        item.owning_node_ref = owning_ref;
        item.related_ref = related_ref;
        if (guid != nullptr) {
            store_guid_bytes(*guid, item.guid);
        }
        if (related_guid != nullptr) {
            store_guid_bytes(*related_guid, item.related_guid);
        }
        items.push_back(item);
    }
};

/** Returns true for an all-zero GUID. */
bool is_zero_guid(const Guid& guid) {
    return guid == Guid{};
}

/** Validates the public gate context into internal form. */
uasset_status parse_context(const uasset_blueprint_object_context* context,
                            libuasset::blueprint_objects::ObjectGateContext& out,
                            uasset_error* error) {
    out = {};
    if (context == nullptr) {
        return UASSET_OK;
    }
    if (context->struct_size != 0U &&
        context->struct_size < sizeof(uasset_blueprint_object_context)) {
        return libuasset::c_api_blueprint_detail::fail(
            error, UASSET_ERROR_INVALID_ARGUMENT,
            "uasset_blueprint_object_context struct_size is too small");
    }
    if (context->legacy_regenerating_on_load > 1U || context->sparse_class_data_serializable > 1U ||
        context->sparse_class_data_skipped > 1U ||
        context->sparse_class_data_struct_unavailable > 1U ||
        context->user_defined_struct_status_up_to_date > 1U ||
        context->user_defined_struct_cdo_or_duplicate > 1U ||
        context->sparse_class_data_cooked > 1U ||
        context->sparse_class_data_overrides_archetype > 1U || context->reserved[0] != 0U ||
        context->reserved[1] != 0U || context->reserved[2] != 0U) {
        return libuasset::c_api_blueprint_detail::fail(
            error, UASSET_ERROR_INVALID_ARGUMENT,
            "uasset_blueprint_object_context flags must be 0 or 1 with zero reserved");
    }
    out.legacy_regenerating_on_load = context->legacy_regenerating_on_load != 0U;
    out.sparse_class_data_serializable = context->sparse_class_data_serializable != 0U;
    out.sparse_class_data_cooked = context->sparse_class_data_cooked != 0U;
    out.sparse_class_data_skipped = context->sparse_class_data_skipped != 0U;
    out.sparse_class_data_struct_unavailable = context->sparse_class_data_struct_unavailable != 0U;
    out.sparse_class_data_overrides_archetype =
        context->sparse_class_data_overrides_archetype != 0U;
    out.user_defined_struct_status_up_to_date =
        context->user_defined_struct_status_up_to_date != 0U;
    out.user_defined_struct_cdo_or_duplicate = context->user_defined_struct_cdo_or_duplicate != 0U;
    return UASSET_OK;
}

/** Appends non-null entries of a public pin reference list. */
Status collect_ref_list(const uasset_blueprint_pin_ref_list* list, std::vector<PinRefInfo>& out) {
    const uint32_t count = uasset_blueprint_pin_ref_list_count(list);
    out.reserve(count);
    for (uint32_t index = 0U; index < count; ++index) {
        uasset_blueprint_pin_ref ref{};
        uasset_error error{};
        const uasset_status status = uasset_blueprint_pin_ref_list_get(list, index, &ref, &error);
        if (status != UASSET_OK) {
            return std::unexpected(libuasset::make_error(
                libuasset::ErrorCategory::invalid_argument,
                error.message[0] != '\0' ? error.message : "Invalid pin ref", GSection));
        }
        if (ref.kind == UASSET_BLUEPRINT_PIN_REF_RECORD) {
            PinRefInfo info;
            info.owning_node = ref.owning_node;
            info.pin_guid = load_guid_bytes(ref.pin_id);
            out.push_back(info);
        }
    }
    return {};
}

/** Appends one optional single public pin reference. */
void collect_single_ref(const uasset_blueprint_pin_ref& ref, std::optional<PinRefInfo>& out) {
    if (ref.kind != UASSET_BLUEPRINT_PIN_REF_RECORD) {
        return;
    }
    PinRefInfo info;
    info.owning_node = ref.owning_node;
    info.pin_guid = load_guid_bytes(ref.pin_id);
    out = info;
}

/** Collects pins from a public decoded pin list. */
Status collect_pins(const uasset_blueprint_pin_list* list, std::vector<PinInfo>& out) {
    const uint32_t count = uasset_blueprint_pin_list_count(list);
    out.reserve(count);
    for (uint32_t index = 0U; index < count; ++index) {
        const uasset_blueprint_pin* pin = uasset_blueprint_pin_list_get(list, index);
        if (pin == nullptr || pin->is_null != 0U) {
            continue;
        }
        PinInfo info;
        info.owning_node = pin->owning_node;
        info.pin_id = load_guid_bytes(pin->pin_id);
        const Status linked = collect_ref_list(pin->linked_to, info.linked_to);
        if (!linked) {
            return linked;
        }
        const Status sub = collect_ref_list(pin->sub_pins, info.sub_pins);
        if (!sub) {
            return sub;
        }
        collect_single_ref(pin->parent_pin, info.parent_pin);
        collect_single_ref(pin->reference_pass_through_connection, info.pass_through);
        out.push_back(std::move(info));
    }
    return {};
}

/** Collects authoritative PropertyGuids entries from a decoded object. */
Status collect_guid_map(const uasset_blueprint_object* object, std::vector<MapEntryInfo>& out) {
    const uint32_t count =
        uasset_blueprint_object_guid_map_count(object, UASSET_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS);
    out.reserve(count);
    for (uint32_t index = 0U; index < count; ++index) {
        uasset_blueprint_guid_entry entry{};
        GuidEntryGuard entry_guard(entry);
        uasset_error error{};
        const uasset_status status = uasset_blueprint_object_get_guid_map_entry(
            object, UASSET_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS, index, &entry, &error);
        if (status != UASSET_OK) {
            return std::unexpected(libuasset::make_error(
                libuasset::ErrorCategory::invalid_argument,
                error.message[0] != '\0' ? error.message : "Invalid PropertyGuids entry",
                GSection));
        }
        MapEntryInfo info;
        if (entry.name_text.data != nullptr) {
            info.name.assign(entry.name_text.data, entry.name_text.length);
        }
        info.guid = load_guid_bytes(entry.guid);
        out.push_back(std::move(info));
    }
    return {};
}

/** Builds GUID/name indexes and emits duplicate PropertyGuids map diagnostics. */
void validate_guid_map(const std::vector<MapEntryInfo>& entries, uint32_t export_index,
                       Diagnostics& diagnostics, GuidIndex& guid_index, NameIndex& name_index) {
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        const MapEntryInfo& entry = entries[index];
        const std::pair<NameIndex::iterator, bool> name_seen =
            name_index.emplace(entry.name, index);
        if (!name_seen.second) {
            diagnostics.add(UASSET_BP_VALIDATION_DUPLICATE_PROPERTY_NAME, UASSET_SEVERITY_ERROR,
                            export_index, GNoIndex, 0, static_cast<int32_t>(index), &entry.guid,
                            &entries[name_seen.first->second].guid);
        }
        const GuidKey key = guid_key(entry.guid);
        const std::pair<GuidIndex::iterator, bool> guid_seen = guid_index.emplace(key, index);
        if (!guid_seen.second) {
            diagnostics.add(UASSET_BP_VALIDATION_DUPLICATE_PROPERTY_GUID, UASSET_SEVERITY_ERROR,
                            export_index, GNoIndex, 0, static_cast<int32_t>(index), &entry.guid,
                            nullptr);
        }
    }
}

/** Returns a mapped entry by GUID from the built index, or nullptr. */
const MapEntryInfo* find_by_guid(const std::vector<MapEntryInfo>& entries, const GuidIndex& index,
                                 const Guid& guid) {
    const GuidIndex::const_iterator found = index.find(guid_key(guid));
    if (found == index.end() || found->second >= entries.size()) {
        return nullptr;
    }
    return &entries[found->second];
}

/** Returns a mapped entry by name from the built index, or nullptr. */
const MapEntryInfo* find_by_name(const std::vector<MapEntryInfo>& entries, const NameIndex& index,
                                 const std::string& name) {
    const NameIndex::const_iterator found = index.find(name);
    if (found == index.end() || found->second >= entries.size()) {
        return nullptr;
    }
    return &entries[found->second];
}

/** Emits per-tag PropertyGuid matching/redirect diagnostics. */
void validate_tags(const uasset_blueprint_object* object, const std::vector<MapEntryInfo>& entries,
                   const GuidIndex& guid_index, const NameIndex& name_index, uint32_t export_index,
                   Diagnostics& diagnostics) {
    const uint32_t count = uasset_blueprint_object_tag_count(object);
    for (uint32_t index = 0U; index < count; ++index) {
        uasset_blueprint_tag_info tag{};
        TagInfoGuard tag_guard(tag);
        uasset_error error{};
        if (uasset_blueprint_object_get_tag(object, index, &tag, &error) != UASSET_OK) {
            continue;
        }
        if (tag.has_property_guid != 0U) {
            const Guid tag_guid = load_guid_bytes(tag.property_guid);
            const std::string tag_name =
                tag.property_name.data != nullptr
                    ? std::string(tag.property_name.data, tag.property_name.length)
                    : std::string();
            const MapEntryInfo* mapped = find_by_guid(entries, guid_index, tag_guid);
            if (mapped == nullptr) {
                diagnostics.add(UASSET_BP_VALIDATION_UNKNOWN_PROPERTY_GUID, UASSET_SEVERITY_WARNING,
                                export_index, GNoIndex, 0, static_cast<int32_t>(tag.matched_field),
                                &tag_guid, nullptr);
            } else if (mapped->name != tag_name) {
                diagnostics.add(UASSET_BP_VALIDATION_PROPERTY_GUID_REDIRECT, UASSET_SEVERITY_INFO,
                                export_index, GNoIndex, 0, static_cast<int32_t>(tag.matched_field),
                                &tag_guid, nullptr);
            }
            const MapEntryInfo* named = find_by_name(entries, name_index, tag_name);
            if (named != nullptr && named->guid != tag_guid) {
                diagnostics.add(UASSET_BP_VALIDATION_PROPERTY_NAME_GUID_MISMATCH,
                                UASSET_SEVERITY_ERROR, export_index, GNoIndex, 0,
                                static_cast<int32_t>(tag.matched_field), &tag_guid, &named->guid);
            }
        }
    }
}

/** Emits duplicate and alignment diagnostics for blueprint variables. */
void validate_variables(const uasset_blueprint_object* object,
                        const std::vector<MapEntryInfo>& entries, const GuidIndex& guid_index,
                        const NameIndex& name_index, bool has_map, uint32_t export_index,
                        Diagnostics& diagnostics, std::map<GuidKey, uint32_t>& seen,
                        uint32_t& variable_count) {
    const uint32_t collections[2] = {UASSET_BLUEPRINT_FIELD_NEW_VARIABLES,
                                     UASSET_BLUEPRINT_FIELD_GENERATED_VARIABLES};
    for (const uint32_t collection : collections) {
        const uint32_t count = uasset_blueprint_object_variable_count(object, collection);
        for (uint32_t index = 0U; index < count; ++index) {
            uasset_blueprint_variable* raw_variable = nullptr;
            uasset_error error{};
            if (uasset_blueprint_object_get_variable(object, collection, index, &raw_variable,
                                                     &error) != UASSET_OK) {
                continue;
            }
            std::unique_ptr<uasset_blueprint_variable, VariableDeleter> variable(raw_variable);
            ++variable_count;
            uasset_blueprint_variable_info info{};
            if (uasset_blueprint_variable_get_info(variable.get(), &info, &error) == UASSET_OK &&
                info.has_var_guid != 0U) {
                const Guid var_guid = load_guid_bytes(info.var_guid);
                std::string var_name;
                uasset_string name_text{};
                UassetStringReleaseGuard name_guard(name_text);
                if (info.has_var_name != 0U &&
                    uasset_blueprint_variable_get_string(variable.get(),
                                                         UASSET_BLUEPRINT_VAR_STRING_VAR_NAME,
                                                         &name_text, &error) == UASSET_OK) {
                    if (name_text.data != nullptr) {
                        var_name.assign(name_text.data, name_text.length);
                    }
                }
                if (is_zero_guid(var_guid)) {
                    diagnostics.add(UASSET_BP_VALIDATION_VAR_GUID_ZERO, UASSET_SEVERITY_ERROR,
                                    export_index, GNoIndex, 0, static_cast<int32_t>(index),
                                    &var_guid, nullptr);
                }
                const std::map<GuidKey, uint32_t>::const_iterator prior =
                    seen.find(guid_key(var_guid));
                if (prior != seen.end()) {
                    diagnostics.add(UASSET_BP_VALIDATION_DUPLICATE_VAR_GUID, UASSET_SEVERITY_ERROR,
                                    export_index, prior->second, 0, static_cast<int32_t>(index),
                                    &var_guid, nullptr);
                } else {
                    seen.emplace(guid_key(var_guid), export_index);
                }
                if (!entries.empty() || has_map) {
                    const MapEntryInfo* mapped = find_by_guid(entries, guid_index, var_guid);
                    if (mapped == nullptr) {
                        diagnostics.add(UASSET_BP_VALIDATION_VAR_GUID_UNMAPPED,
                                        UASSET_SEVERITY_WARNING, export_index, GNoIndex, 0,
                                        static_cast<int32_t>(index), &var_guid, nullptr);
                    } else if (!var_name.empty() && mapped->name != var_name) {
                        diagnostics.add(UASSET_BP_VALIDATION_VAR_GUID_MISMATCH,
                                        UASSET_SEVERITY_ERROR, export_index, GNoIndex, 0,
                                        static_cast<int32_t>(index), &var_guid, nullptr);
                    }
                    const MapEntryInfo* named = find_by_name(entries, name_index, var_name);
                    if (named != nullptr && named->guid != var_guid) {
                        diagnostics.add(UASSET_BP_VALIDATION_VAR_GUID_MISMATCH,
                                        UASSET_SEVERITY_ERROR, export_index, GNoIndex, 0,
                                        static_cast<int32_t>(index), &var_guid, &named->guid);
                    }
                }
            }
        }
    }
}

/** Resolves a package reference to an export index when it is a local export. */
std::optional<uint32_t> local_export_ref(const libuasset::Package& package, std::int32_t raw) {
    const libuasset::PackageIndexClassification classified =
        libuasset::classify_package_index_for(package, raw);
    if (!classified.valid || classified.kind != libuasset::PackageIndexKind::local_export ||
        classified.resolved_index < 0) {
        return std::nullopt;
    }
    return static_cast<uint32_t>(classified.resolved_index);
}

/** Validates one non-null pin reference record. */
void validate_pin_ref(const libuasset::Package& package, const PinRefInfo& ref,
                      uint32_t source_export, uint32_t source_pin_index, Diagnostics& diagnostics,
                      const std::vector<NodeInfo>& nodes,
                      const std::vector<int>& node_slot_by_export, uint32_t& ref_count) {
    ++ref_count;
    if (is_zero_guid(ref.pin_guid)) {
        diagnostics.add(UASSET_BP_VALIDATION_PIN_GUID_ZERO, UASSET_SEVERITY_ERROR, source_export,
                        GNoIndex, ref.owning_node, static_cast<int32_t>(source_pin_index),
                        &ref.pin_guid, nullptr);
    }
    const std::optional<uint32_t> target_export = local_export_ref(package, ref.owning_node);
    if (!target_export.has_value() || *target_export >= node_slot_by_export.size() ||
        node_slot_by_export[*target_export] < 0) {
        diagnostics.add(UASSET_BP_VALIDATION_PIN_REF_MISSING_NODE, UASSET_SEVERITY_ERROR,
                        source_export, target_export.value_or(GNoIndex), ref.owning_node,
                        static_cast<int32_t>(source_pin_index), &ref.pin_guid, nullptr);
        return;
    }
    const NodeInfo& target_node =
        nodes[static_cast<std::size_t>(node_slot_by_export[*target_export])];
    if (!target_node.pins_available) {
        return;
    }
    if (target_node.pin_ids.find(guid_key(ref.pin_guid)) != target_node.pin_ids.end()) {
        return;
    }
    diagnostics.add(UASSET_BP_VALIDATION_PIN_REF_MISSING_PIN, UASSET_SEVERITY_ERROR, source_export,
                    *target_export, ref.owning_node, static_cast<int32_t>(source_pin_index),
                    &ref.pin_guid, nullptr);
}

} // namespace

uasset_status uasset_blueprint_validate_package_graphs(
    uasset_package* package, const uasset_blueprint_format* format,
    const uasset_blueprint_object_context* context, uasset_blueprint_graph_validation** out,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || out == nullptr) {
                return libuasset::c_api_blueprint_detail::fail(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Package, format and output are required");
            }
            ValueResult<BlueprintFormat> parsed_format =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            libuasset::blueprint_objects::ObjectGateContext gate_context;
            const uasset_status context_status = parse_context(context, gate_context, error);
            if (context_status != UASSET_OK) {
                return context_status;
            }
            const libuasset::Package& source = package->package;
            const std::size_t export_count = source.exports.size();
            if (export_count > static_cast<std::size_t>(INT32_MAX)) {
                return libuasset::c_api_blueprint_detail::fail(
                    error, UASSET_ERROR_INTERNAL, "Package export count exceeds validation range");
            }
            Diagnostics diagnostics;
            std::vector<NodeInfo> nodes;
            std::vector<GraphInfo> graphs;
            std::vector<int> node_slot_by_export(export_count, -1);
            std::vector<int> graph_slot_by_export(export_count, -1);
            std::map<GuidKey, uint32_t> seen_var_guids;
            uint32_t blueprint_count = 0U;
            uint32_t variable_count = 0U;

            for (uint32_t export_index = 0U; export_index < export_count; ++export_index) {
                const libuasset::ExportEntry& entry = source.exports[export_index];
                const uint32_t kind = classify_object_path(source, entry.class_index);
                if (kind == UASSET_BLUEPRINT_OBJECT_UNKNOWN) {
                    continue;
                }
                if (kind == UASSET_BLUEPRINT_OBJECT_ED_GRAPH ||
                    kind == UASSET_BLUEPRINT_OBJECT_ED_GRAPH_NODE) {
                    uasset_blueprint_graph* raw_graph = nullptr;
                    const uasset_status graph_status = uasset_blueprint_decode_graph(
                        package, export_index, format, &raw_graph, error);
                    if (graph_status != UASSET_OK) {
                        return graph_status;
                    }
                    std::unique_ptr<uasset_blueprint_graph, GraphDeleter> graph(raw_graph);
                    uasset_blueprint_graph_info info{};
                    const uasset_status info_status =
                        uasset_blueprint_graph_get_info(graph.get(), &info, error);
                    if (info_status != UASSET_OK) {
                        return info_status;
                    }
                    if (info.kind == UASSET_BLUEPRINT_GRAPH_ED_GRAPH) {
                        GraphInfo record;
                        record.export_index = export_index;
                        record.has_graph_guid = info.has_graph_guid != 0U;
                        record.graph_guid = load_guid_bytes(info.graph_guid);
                        record.has_interface_guid = info.has_interface_guid != 0U;
                        record.interface_guid = load_guid_bytes(info.interface_guid);
                        uint32_t ref_count = 0U;
                        if (uasset_blueprint_graph_ref_array_count(
                                graph.get(), UASSET_BLUEPRINT_FIELD_NODES, &ref_count, error) ==
                            UASSET_OK) {
                            for (uint32_t index = 0U; index < ref_count; ++index) {
                                int32_t ref = 0;
                                if (uasset_blueprint_graph_ref_array_get(
                                        graph.get(), UASSET_BLUEPRINT_FIELD_NODES, index, &ref,
                                        error) != UASSET_OK) {
                                    return UASSET_ERROR_INVALID_ARGUMENT;
                                }
                                record.node_refs.push_back(ref);
                            }
                        }
                        if (uasset_blueprint_graph_ref_array_count(
                                graph.get(), UASSET_BLUEPRINT_FIELD_SUBGRAPHS, &ref_count, error) ==
                            UASSET_OK) {
                            for (uint32_t index = 0U; index < ref_count; ++index) {
                                int32_t ref = 0;
                                if (uasset_blueprint_graph_ref_array_get(
                                        graph.get(), UASSET_BLUEPRINT_FIELD_SUBGRAPHS, index, &ref,
                                        error) != UASSET_OK) {
                                    return UASSET_ERROR_INVALID_ARGUMENT;
                                }
                                record.subgraph_refs.push_back(ref);
                            }
                        }
                        graph_slot_by_export[export_index] = static_cast<int>(graphs.size());
                        graphs.push_back(std::move(record));
                    } else {
                        NodeInfo record;
                        record.export_index = export_index;
                        record.has_node_guid = info.has_node_guid != 0U;
                        record.node_guid = load_guid_bytes(info.node_guid);
                        uasset_blueprint_pin_list* pins = nullptr;
                        uint64_t pins_offset = 0U;
                        uasset_error pins_error{};
                        const uasset_status pins_status = uasset_blueprint_decode_node_pins_auto(
                            package, export_index, format, &pins, &pins_offset, &pins_error);
                        std::unique_ptr<uasset_blueprint_pin_list, PinListDeleter> owned_pins(pins);
                        if (pins_status == UASSET_OK) {
                            const Status collected = collect_pins(owned_pins.get(), record.pins);
                            if (!collected) {
                                return set_error(error, collected.error());
                            }
                            record.pins_available = true;
                            for (const PinInfo& pin : record.pins) {
                                record.pin_ids.insert(guid_key(pin.pin_id));
                            }
                        } else if (pins_status == UASSET_ERROR_UNSUPPORTED_OPERATION) {
                            diagnostics.add(UASSET_BP_VALIDATION_NODE_PINS_UNAVAILABLE,
                                            UASSET_SEVERITY_WARNING, export_index, GNoIndex, 0, 0,
                                            nullptr, nullptr);
                        } else {
                            const libuasset::Error converted =
                                libuasset::c_api_detail::hook_error_from_status(
                                    pins_status, pins_error, GSection, 0U);
                            return set_error(error, converted);
                        }
                        node_slot_by_export[export_index] = static_cast<int>(nodes.size());
                        nodes.push_back(std::move(record));
                    }
                    continue;
                }
                uasset_blueprint_object* raw_object = nullptr;
                const uasset_status object_status = uasset_blueprint_decode_object(
                    package, export_index, format, context, &raw_object, error);
                if (object_status != UASSET_OK) {
                    return object_status;
                }
                std::unique_ptr<uasset_blueprint_object, ObjectDeleter> object(raw_object);
                ++blueprint_count;
                std::vector<MapEntryInfo> entries;
                const Status map_status = collect_guid_map(object.get(), entries);
                if (!map_status) {
                    return set_error(error, map_status.error());
                }
                GuidIndex guid_index;
                NameIndex name_index;
                validate_guid_map(entries, export_index, diagnostics, guid_index, name_index);
                validate_tags(object.get(), entries, guid_index, name_index, export_index,
                              diagnostics);
                const bool has_map =
                    find_field_tag(object->data, UASSET_BLUEPRINT_FIELD_PROPERTY_GUIDS) != nullptr;
                validate_variables(object.get(), entries, guid_index, name_index, has_map,
                                   export_index, diagnostics, seen_var_guids, variable_count);
            }

            /* Validate duplicate node/node-pin/owning-node identity. */
            std::map<GuidKey, std::size_t> seen_node_guids;
            for (std::size_t index = 0U; index < nodes.size(); ++index) {
                const NodeInfo& node = nodes[index];
                if (node.has_node_guid && !is_zero_guid(node.node_guid)) {
                    const GuidKey key = guid_key(node.node_guid);
                    const std::pair<std::map<GuidKey, std::size_t>::iterator, bool> inserted =
                        seen_node_guids.emplace(key, index);
                    if (!inserted.second) {
                        const NodeInfo& earlier = nodes[inserted.first->second];
                        diagnostics.add(UASSET_BP_VALIDATION_DUPLICATE_NODE_GUID,
                                        UASSET_SEVERITY_ERROR, node.export_index,
                                        earlier.export_index, 0, static_cast<int32_t>(index),
                                        &node.node_guid, &earlier.node_guid);
                    }
                }
                std::map<GuidKey, std::uint32_t> seen_pin_ids;
                for (std::size_t pin_index = 0U; pin_index < node.pins.size(); ++pin_index) {
                    const PinInfo& pin = node.pins[pin_index];
                    if (is_zero_guid(pin.pin_id)) {
                        diagnostics.add(UASSET_BP_VALIDATION_PIN_GUID_ZERO, UASSET_SEVERITY_ERROR,
                                        node.export_index, GNoIndex, pin.owning_node,
                                        static_cast<int32_t>(pin_index), &pin.pin_id, nullptr);
                    }
                    if (pin.owning_node != static_cast<int32_t>(node.export_index + 1U)) {
                        diagnostics.add(UASSET_BP_VALIDATION_PIN_OWNING_NODE_MISMATCH,
                                        UASSET_SEVERITY_ERROR, node.export_index, GNoIndex,
                                        pin.owning_node, static_cast<int32_t>(pin_index),
                                        &pin.pin_id, nullptr);
                    }
                    if (!is_zero_guid(pin.pin_id)) {
                        const GuidKey key = guid_key(pin.pin_id);
                        const std::pair<std::map<GuidKey, std::uint32_t>::iterator, bool> inserted =
                            seen_pin_ids.emplace(key, static_cast<std::uint32_t>(pin_index));
                        if (!inserted.second) {
                            diagnostics.add(UASSET_BP_VALIDATION_DUPLICATE_PIN_ID,
                                            UASSET_SEVERITY_ERROR, node.export_index, GNoIndex,
                                            pin.owning_node, static_cast<int32_t>(pin_index),
                                            &pin.pin_id, &node.pins[inserted.first->second].pin_id);
                        }
                    }
                }
            }

            /* Validate pin references and graph references. */
            uint32_t pin_count = 0U;
            uint32_t pin_reference_count = 0U;
            for (const NodeInfo& node : nodes) {
                pin_count += static_cast<uint32_t>(node.pins.size());
                for (std::size_t pin_index = 0U; pin_index < node.pins.size(); ++pin_index) {
                    const PinInfo& pin = node.pins[pin_index];
                    for (const PinRefInfo& ref : pin.linked_to) {
                        validate_pin_ref(source, ref, node.export_index,
                                         static_cast<uint32_t>(pin_index), diagnostics, nodes,
                                         node_slot_by_export, pin_reference_count);
                    }
                    for (const PinRefInfo& ref : pin.sub_pins) {
                        validate_pin_ref(source, ref, node.export_index,
                                         static_cast<uint32_t>(pin_index), diagnostics, nodes,
                                         node_slot_by_export, pin_reference_count);
                    }
                    if (pin.parent_pin.has_value()) {
                        validate_pin_ref(source, *pin.parent_pin, node.export_index,
                                         static_cast<uint32_t>(pin_index), diagnostics, nodes,
                                         node_slot_by_export, pin_reference_count);
                    }
                    if (pin.pass_through.has_value()) {
                        validate_pin_ref(source, *pin.pass_through, node.export_index,
                                         static_cast<uint32_t>(pin_index), diagnostics, nodes,
                                         node_slot_by_export, pin_reference_count);
                    }
                }
            }
            for (const GraphInfo& graph : graphs) {
                for (const int32_t raw_ref : graph.node_refs) {
                    const std::optional<uint32_t> target = local_export_ref(source, raw_ref);
                    if (!target.has_value() || *target >= export_count) {
                        diagnostics.add(UASSET_BP_VALIDATION_GRAPH_NODE_REF_INVALID,
                                        UASSET_SEVERITY_ERROR, graph.export_index, GNoIndex,
                                        raw_ref, 0, nullptr, nullptr);
                    } else if (node_slot_by_export[*target] < 0) {
                        diagnostics.add(UASSET_BP_VALIDATION_GRAPH_NODE_REF_NOT_NODE,
                                        UASSET_SEVERITY_ERROR, graph.export_index, *target, raw_ref,
                                        0, nullptr, nullptr);
                    }
                }
                for (const int32_t raw_ref : graph.subgraph_refs) {
                    const std::optional<uint32_t> target = local_export_ref(source, raw_ref);
                    if (!target.has_value() || *target >= export_count ||
                        graph_slot_by_export[*target] < 0) {
                        diagnostics.add(UASSET_BP_VALIDATION_GRAPH_SUBGRAPH_REF_INVALID,
                                        UASSET_SEVERITY_ERROR, graph.export_index,
                                        target.value_or(GNoIndex), raw_ref, 0, nullptr, nullptr);
                    }
                }
            }

            try {
                std::unique_ptr<uasset_blueprint_graph_validation> report =
                    std::make_unique<uasset_blueprint_graph_validation>();
                report->diagnostics = std::move(diagnostics.items);
                uasset_blueprint_validation_summary& summary = report->summary;
                summary.struct_size = static_cast<uint32_t>(sizeof(summary));
                summary.blueprint_count = blueprint_count;
                summary.graph_count = static_cast<uint32_t>(graphs.size());
                summary.node_count = static_cast<uint32_t>(nodes.size());
                summary.pin_count = pin_count;
                summary.pin_reference_count = pin_reference_count;
                summary.variable_count = variable_count;
                summary.diagnostic_count = static_cast<uint32_t>(report->diagnostics.size());
                for (const uasset_blueprint_validation_diagnostic& item : report->diagnostics) {
                    if (item.severity == UASSET_SEVERITY_ERROR) {
                        ++summary.error_count;
                    } else if (item.severity == UASSET_SEVERITY_WARNING) {
                        ++summary.warning_count;
                    } else {
                        ++summary.info_count;
                    }
                }
                *out = report.release();
                return UASSET_OK;
            } catch (const std::bad_alloc&) {
                return libuasset::c_api_blueprint_detail::fail(
                    error, UASSET_ERROR_INTERNAL, "Failed to allocate validation report");
            }
        },
        GSection, "Unexpected Blueprint graph validation failure");
}

uasset_status
uasset_blueprint_graph_validation_get_summary(const uasset_blueprint_graph_validation* validation,
                                              uasset_blueprint_validation_summary* out,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (validation == nullptr || out == nullptr) {
                return libuasset::c_api_blueprint_detail::fail(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Validation report and output are required");
            }
            *out = validation->summary;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint validation summary failure");
}

uint32_t uasset_blueprint_graph_validation_diagnostic_count(
    const uasset_blueprint_graph_validation* validation) {
    if (validation == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(validation->diagnostics.size());
}

uasset_status uasset_blueprint_graph_validation_get_diagnostic(
    const uasset_blueprint_graph_validation* validation, uint32_t index,
    uasset_blueprint_validation_diagnostic* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (validation == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= validation->diagnostics.size()) {
                return libuasset::c_api_blueprint_detail::fail(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Validation report, index or output is invalid");
            }
            *out = validation->diagnostics[index];
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint validation diagnostic failure");
}

void uasset_blueprint_graph_validation_release(uasset_blueprint_graph_validation* validation) {
    delete validation;
}
