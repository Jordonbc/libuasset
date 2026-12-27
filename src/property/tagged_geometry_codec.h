// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>

#include "core/error.h"
#include "package/package.h"
#include "property/typed_property_access.h"

namespace libuasset::property_detail {

/** Presence bit for a stored Box2D Min member. */
inline constexpr std::uint32_t GTaggedBox2DMin = 1U << 0;
/** Presence bit for a stored Box2D Max member. */
inline constexpr std::uint32_t GTaggedBox2DMax = 1U << 1;
/** Presence bit for a stored BoxSphereBounds Origin member. */
inline constexpr std::uint32_t GTaggedBoundsOrigin = 1U << 0;
/** Presence bit for a stored BoxSphereBounds BoxExtent member. */
inline constexpr std::uint32_t GTaggedBoundsBoxExtent = 1U << 1;
/** Presence bit for a stored BoxSphereBounds SphereRadius member. */
inline constexpr std::uint32_t GTaggedBoundsSphereRadius = 1U << 2;
/** Presence bit for a stored Transform Rotation member. */
inline constexpr std::uint32_t GTaggedTransformRotation = 1U << 0;
/** Presence bit for a stored Transform Translation member. */
inline constexpr std::uint32_t GTaggedTransformTranslation = 1U << 1;
/** Presence bit for a stored Transform Scale3D member. */
inline constexpr std::uint32_t GTaggedTransformScale3D = 1U << 2;

/** Recognized stock native float-struct layouts. */
enum class FloatStructKind : std::uint32_t {
    Vector = 1U,
    Vector3f = 2U,
    Quat = 3U,
    Quat4f = 4U,
    Vector2d = 5U,
    Vector2f = 6U,
};

/** Stored member count and component width for one float-struct kind. */
struct FloatStructLayout {
    std::uint32_t lanes = 0;
    std::uint32_t width = 0;
};

/** Exact IEEE-754 component bits and export span of one native float struct. */
struct FloatStructWords {
    std::uint32_t kind = 0;
    std::uint32_t width = 0;
    std::array<std::uint64_t, 4> bits{};
    std::size_t export_offset = 0;
    std::size_t export_size = 0;
};

/** Exact stored IEEE-754 word of a bounds SphereRadius scalar. */
struct BoundsScalar {
    std::uint32_t width = 0;
    std::uint64_t bits = 0;
};

/** Decoded stock Box2D/Box2f members. */
struct DecodedTaggedBox2D {
    /** Nonzero selects Box2D; zero selects Box2f. */
    std::uint32_t high_precision = 0U;
    std::uint32_t present = 0U;
    FloatStructWords min;
    FloatStructWords max;
};

/** Decoded stock BoxSphereBounds/BoxSphereBounds3f members. */
struct DecodedBoxSphereBounds {
    /** Nonzero selects BoxSphereBounds; zero selects BoxSphereBounds3f. */
    std::uint32_t high_precision = 0U;
    std::uint32_t present = 0U;
    FloatStructWords origin;
    FloatStructWords box_extent;
    BoundsScalar sphere_radius;
};

/** Decoded stock Transform/Transform3f members with exact export spans. */
struct DecodedTaggedTransform {
    /** Nonzero selects Transform; zero selects Transform3f. */
    std::uint32_t high_precision = 0U;
    std::uint32_t present = 0U;
    FloatStructWords rotation;
    FloatStructWords translation;
    FloatStructWords scale3d;
    std::span<const std::uint8_t> payload;
    std::uint32_t export_index = 0U;
};

/** Reads one exact stock Box2D/Box2f property by zero-based ordinal. */
ValueResult<DecodedTaggedBox2D> read_tagged_box2d_property(const Package& package,
                                                           PropertyStreamRange outer,
                                                           std::uint32_t ordinal);

/** Replaces existing Box2D/Box2f members in place without changing framing. */
Status write_tagged_box2d_property(Package& package, PropertyStreamRange outer,
                                   std::uint32_t ordinal, const DecodedTaggedBox2D& value);

/** Reads one exact stock BoxSphereBounds/BoxSphereBounds3f property. */
ValueResult<DecodedBoxSphereBounds>
read_tagged_box_sphere_bounds_property(const Package& package, PropertyStreamRange outer,
                                       std::uint32_t ordinal);

/** Replaces existing BoxSphereBounds members in place without changing framing.
 * The caller-selected variant must match the stored stock property. */
Status write_tagged_box_sphere_bounds_property(Package& package, PropertyStreamRange outer,
                                               std::uint32_t ordinal, std::uint32_t high_precision,
                                               const DecodedBoxSphereBounds& value);

/** Reads one exact stock Transform/Transform3f property. */
ValueResult<DecodedTaggedTransform> read_tagged_transform_property(const Package& package,
                                                                   PropertyStreamRange outer,
                                                                   std::uint32_t ordinal);

/** Replaces exactly one existing Transform member in place without changing framing. */
Status write_tagged_transform_member(Package& package, PropertyStreamRange outer,
                                     std::uint32_t ordinal, std::uint32_t member,
                                     const FloatStructWords& value);

} // namespace libuasset::property_detail
