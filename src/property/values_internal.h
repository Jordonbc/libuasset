#pragma once

#include "property/property_values.h"
#include <libuasset/advanced/property/values.h>

/** Owned immutable decoded property value snapshot. */
struct lu_property_value {
    libuasset::DecodedPropertyValue document;
};

/** Validates public value decode options and extracts the internal resolver context.
 *
 * @param source Optional public options; NULL selects defaults.
 * @param resolver Receives the parsed resolver on success.
 * @param error Optional public error destination.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT for malformed options.
 */
lu_status parse_value_decode_options(const lu_value_decode_options* source,
                                     libuasset::EnumSchemaResolver& resolver, lu_error* error);
