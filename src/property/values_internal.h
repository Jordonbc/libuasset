#pragma once

#include "property/property_values.h"
#include <libuasset/advanced/property/values.h>

/** Owned immutable decoded property value snapshot. */
struct uasset_property_value {
    libuasset::DecodedPropertyValue document;
};

/** Validates public value decode options and extracts the internal resolver context.
 *
 * @param source Optional public options; NULL selects defaults.
 * @param resolver Receives the parsed resolver on success.
 * @param error Optional public error destination.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for malformed options.
 */
uasset_status parse_value_decode_options(const uasset_value_decode_options* source,
                                     libuasset::EnumSchemaResolver& resolver, uasset_error* error);
