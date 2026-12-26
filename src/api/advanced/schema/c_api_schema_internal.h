#pragma once

#include <cstdint>
#include <vector>

#include <libuasset/advanced/schema/schema_match.h>
#include <libuasset/libuasset.h>

#include "schema/schema_node_view.h"

/** Opaque C handle owning decoded schema nodes and metadata strings. */
struct uasset_schema_list {
    /** Node records in depth-first order, starting with the root. */
    std::vector<libuasset::SchemaNodeRecord> nodes;
};

namespace libuasset::c_api_detail {

/**
 * Matches a tagged stream against a schema whose nodes may originate in
 * different schema packages than the payload package.
 *
 * schema_node_packages is aligned with schema.nodes; a NULL vector or entry
 * falls back to package (the payload package). The returned status/error
 * behavior matches uasset_package_match_schema_properties.
 */
uasset_status match_schema_properties_with_schema_packages(
    const uasset_package* package, const schema_detail::SchemaNodeView& schema,
    const std::vector<const libuasset::Package*>* schema_node_packages,
    const uasset_tagged_stream_range* stream, const uasset_schema_match_struct_map_entry* struct_map,
    std::uint32_t struct_map_count, uasset_schema_match_report** out_report, uasset_error* error);

} // namespace libuasset::c_api_detail
