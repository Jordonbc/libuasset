#pragma once

#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "package/package_util.h"
#include "schema/schema_list.h"
#include <libuasset/advanced/schema/schema_match.h>

/** Opaque C handle owning decoded schema nodes and metadata strings. */
struct lu_schema_list {
    /** Node records in depth-first order, starting with the root. */
    std::vector<libuasset::SchemaNodeRecord> nodes;
};

namespace libuasset::c_api_detail {

/** Returns the schema package owning one node, or fallback when unspecified. */
inline const Package& schema_package_for_node(const std::vector<const Package*>* schema_packages,
                                              std::uint32_t node_index, const Package& fallback) {
    if (schema_packages != nullptr && node_index < schema_packages->size() &&
        (*schema_packages)[node_index] != nullptr) {
        return *(*schema_packages)[node_index];
    }
    return fallback;
}

/** Returns true when two package-local references name the same FName identity. */
inline bool name_refs_match(const Package& schema_package, const NameRef& schema_name,
                            const Package& payload_package, const NameRef& tag_name) {
    if (&schema_package == &payload_package) {
        return schema_name.index == tag_name.index && schema_name.number == tag_name.number;
    }
    if (schema_name.number != tag_name.number) {
        return false;
    }
    const NameEntry* schema_entry = schema_package.names.get(schema_name.index);
    const NameEntry* tag_entry = payload_package.names.get(tag_name.index);
    if (schema_entry == nullptr || tag_entry == nullptr) {
        return false;
    }
    const std::string schema_text = schema_entry->name.to_utf8();
    const std::string tag_text = tag_entry->name.to_utf8();
    return object_paths_equal(schema_text, tag_text);
}

/**
 * Matches a tagged stream against a schema whose nodes may originate in
 * different schema packages than the payload package.
 *
 * schema_node_packages is aligned with schema->nodes; a NULL vector or entry
 * falls back to package (the payload package). The returned status/error
 * behavior matches lu_package_match_schema_properties.
 */
lu_status match_schema_properties_with_schema_packages(
    const lu_package* package, const lu_schema_list* schema,
    const std::vector<const libuasset::Package*>* schema_node_packages,
    const lu_tagged_stream_range* stream, const lu_schema_match_struct_map_entry* struct_map,
    std::uint32_t struct_map_count, lu_schema_match_report** out_report, lu_error* error);

} // namespace libuasset::c_api_detail
