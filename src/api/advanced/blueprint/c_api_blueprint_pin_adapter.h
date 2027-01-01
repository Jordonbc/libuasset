// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"

/** Owned C ABI pin reference list. */
struct uasset_blueprint_pin_ref_list {
    /** Decoded pin reference entries in wire order. */
    std::vector<uasset_blueprint_pin_ref> entries;
};

namespace libuasset::c_api_blueprint_detail {

/** Fills a public pin reference from a decoded internal reference. */
void copy_pin_ref(const DecodedBlueprintPinRef& source, uasset_blueprint_pin_ref& target);

/** Copies one internal FText span record into the public structure. */
void copy_text_span(const DecodedBlueprintTextSpan& source, uasset_blueprint_text_span& target);

/** Builds an owned pin reference list from internal decoded entries. */
uasset_status allocate_ref_list(const DecodedBlueprintPinRefList& source,
                                uasset_blueprint_pin_ref_list** out, uasset_error* error);

/** Fills an owned public pin from internal decoded fields. */
uasset_status fill_pin(const DecodedBlueprintPin& source, uasset_blueprint_pin& target,
                       uasset_error* error);

} // namespace libuasset::c_api_blueprint_detail
