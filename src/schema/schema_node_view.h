// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "package/package.h"
#include "package/package_tables.h"
#include "package/package_util.h"
#include "schema/schema_list.h"

namespace libuasset::schema_detail {

/** Borrowed immutable view over one decoded schema node list. */
struct SchemaNodeView {
    /** Node records in depth-first order, starting with the root. */
    std::span<const SchemaNodeRecord> nodes;
};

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

} // namespace libuasset::schema_detail
