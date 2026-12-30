// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "property/properties.h"

namespace libuasset::property_mutation_detail {

/** True when property framing stores no value region outside the tag. */
inline bool tag_has_no_value_region(const TaggedPropertyTag& tag) noexcept {
    return tag.root_type_name == "BoolProperty" || tag.skipped_serialize;
}

} // namespace libuasset::property_mutation_detail
