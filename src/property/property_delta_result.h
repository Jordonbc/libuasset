#pragma once

#include <vector>

#include <libuasset/advanced/property/property_delta.h>

/** Owned logical property delta result. */
struct lu_property_delta_result {
    lu_property_delta_summary summary{};
    lu_property_delta_filter_summary filter_summary{};
    std::vector<lu_property_delta_field_result> fields;
    std::vector<lu_property_value*> values;

    ~lu_property_delta_result();
};
