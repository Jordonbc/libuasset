// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

#include <libuasset/advanced/property/property_delta.h>

#include "package/package.h"
#include "property/property_delta_internal.h"
#include "schema/schema_node_view.h"

namespace libuasset::c_api_detail {

/**
 * Validates public delta context and translation at the adapter boundary,
 * resolves through private property-delta code, and publishes the result.
 */
uasset_status
resolve_property_delta_boundary(const Package& source, std::uint32_t export_index,
                                const schema_detail::SchemaNodeView& schema,
                                const uasset_property_delta_context* context,
                                const property_delta_detail::PropertyDeltaInternalOptions& options,
                                uasset_property_delta_result** out_result, uasset_error* error);

} // namespace libuasset::c_api_detail
