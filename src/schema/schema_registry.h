#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package.h"
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/schema/schema_registry.h>

namespace libuasset {

/** One validated external extra descriptor copied from a registration. */
struct ExternalExtraSpec {
    /** Extra wire kind. */
    uasset_schema_extra_kind kind = UASSET_SCHEMA_EXTRA_UINT8;
    /** Nested field role. */
    std::uint32_t role = 0U;
    /** Package reference slot policy. */
    std::uint32_t slot = 0U;
};

/** Registered external field type layout. */
struct ExternalFieldSpec {
    /** Serialized type FName text. */
    std::string type_name;
    /** Ordered extra descriptors. */
    std::vector<ExternalExtraSpec> extras;
};

/** Owned registry state behind uasset_schema_registry. */
struct SchemaRegistry {
    /** Registered field layouts. */
    std::vector<ExternalFieldSpec> fields;

    /** Finds a registered layout by exact type name, or nullptr. */
    const ExternalFieldSpec* find(const std::string& type_name) const noexcept;
};

/**
 * Parses a sequence of external extras for one schema field node.
 *
 * @param reader Package-byte-order reader positioned after the FProperty base.
 * @param package Package supplying names and package-index bounds.
 * @param limits Parsing limits.
 * @param spec External layout descriptor sequence.
 * @param node Public node record updated for primary/secondary object refs.
 * @param out_extras Receives decoded extra records in order.
 * @param parse_nested Callback parsing one nested SerializeSingleField child.
 * @return Empty Status on success or a malformed_property error.
 */
Status parse_external_field_extras(
    BinaryReader& reader, const Package& package, const ParseLimits& limits,
    const ExternalFieldSpec& spec, uasset_schema_node_info& node,
    std::vector<uasset_schema_extra_info>& out_extras,
    const std::function<Status(std::uint32_t role, std::uint32_t& child_index)>& parse_nested);

} // namespace libuasset
