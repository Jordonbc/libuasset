// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

#include "core/parse_limits.h"
#include "property/property_values.h"
#include "schema/enum_schema.h"
#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/advanced/property/values.h>

/** Owned immutable decoded property value snapshot. */
struct uasset_property_value {
    libuasset::DecodedPropertyValue document;
};

namespace libuasset::c_api_detail {

/** Adapter-owned state translating one public enum resolver callback for a call. */
struct PublicEnumSchemaResolver {
    /** Opaque public callback user pointer. */
    void* user_data = nullptr;
    /** Public enum schema resolver callback. */
    uasset_value_enum_schema_resolver callback = nullptr;
};

/** Adapts one public enum schema record into the C-neutral private definition. */
ValueResult<EnumSchemaDefinition> adapt_enum_schema(const uasset_enum_schema& schema,
                                                    const ParseLimits& limits, const char* section);

/** Adapts one public type descriptor tree and parses it into an internal type tree. */
ValueResult<PropertyTypeSpec>
parse_public_value_type_descriptor(const uasset_value_type_desc* descriptor,
                                   const ParseLimits& limits);

} // namespace libuasset::c_api_detail

/** Validates public value decode options and extracts the internal resolver context.
 *
 * @param source Optional public options; NULL selects defaults.
 * @param state Receives adapter-owned callback state on success.
 * @param resolver Receives the parsed resolver on success.
 * @param error Optional public error destination.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for malformed options.
 */
uasset_status parse_value_decode_options(const uasset_value_decode_options* source,
                                         libuasset::c_api_detail::PublicEnumSchemaResolver& state,
                                         libuasset::EnumSchemaResolver& resolver,
                                         uasset_error* error);
