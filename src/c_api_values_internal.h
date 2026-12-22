#pragma once

#include "property_values.h"

/** Owned immutable decoded property value snapshot. */
struct lu_property_value {
    libuasset::DecodedPropertyValue document;
};
