#pragma once

#include <cstdint>

#include "c_api_tagged_internal.h"
#include "libuasset/libuasset_object_properties.h"

namespace libuasset::c_api_detail {

/** Verified UObject framing and the single parse of its exact tag stream.
 *
 * The payload view borrows from the live, unchanged package. Public decoded
 * results own their bytes and do not expose this proof object.
 */
struct FramedTaggedExport {
    lu_object_property_frame frame{};
    ParsedTaggedExport parsed{};
};

/** Preserve the canonical generic decoder's stream-budget diagnostic. */
lu_status tagged_value_stream_limit_error(lu_error* error) noexcept;

/** Read a generic value's bounded UObject frame, without guessing bytes.
 *
 * The maximum counts script bytes through None, not the lazy annotation.
 * Modern stored bounds are checked before tag parsing. An exact pre-offset
 * UObject permits only the known bounded base annotation after the stream.
 * Call inside the guarded C ABI boundary.
 */
lu_status read_bounded_uobject_frame(const Package& package, std::uint32_t export_index,
                                     std::uint64_t maximum_stream_bytes,
                                     FramedTaggedExport& out, lu_error* error);

} // namespace libuasset::c_api_detail
