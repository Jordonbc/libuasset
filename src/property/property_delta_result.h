#pragma once

#include <vector>

#include <libuasset/advanced/property/property_delta.h>

/** Owned logical property delta result. */
struct uasset_property_delta_result {
    uasset_property_delta_summary summary{};
    uasset_property_delta_filter_summary filter_summary{};
    std::vector<uasset_property_delta_field_result> fields;
    std::vector<uasset_property_value*> values;

    ~uasset_property_delta_result();
};
