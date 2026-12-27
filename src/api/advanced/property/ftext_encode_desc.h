// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "property/ftext_encode_internal.h"

/** Opaque caller encoding description holding the internal tree. */
struct uasset_ftext_encode_desc {
    libuasset::ftext_encode_detail::EncodeDesc value;
};
