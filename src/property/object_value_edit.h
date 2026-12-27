// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <string>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "property/object_values.h"

namespace libuasset {

/** Private typed replacement for one fixed-width scalar or inline text-like leaf. */
enum class ObjectValueEditKind : std::uint8_t {
    boolean = 0,
    signed_integer = 1,
    unsigned_integer = 2,
    floating_point = 3,
    string = 4,
    name = 5,
    reference = 6,
};

/** Private semantic value; the stored tag selects and validates the exact width/type. */
struct ObjectValueEditValue {
    bool boolean = false;
    std::int64_t signed_integer = 0;
    std::uint64_t unsigned_integer = 0;
    float float_bits = 0.0F;
    double floating_point = 0.0;
    FString string;
    NameRef name{};
    /** True when a reference edit requests the null package index. */
    bool reference_is_null = false;
    /** Canonical package object path resolved against the live package tables. */
    std::string reference_path;
};

/** Typed replacement bound to one discovered ordinal in a retained object snapshot. */
struct ObjectValueEdit {
    /** Selected non-terminating ordinal in the retained snapshot stream. */
    std::uint32_t ordinal = 0;
    /** Independent private semantic discriminator; no public numeric ABI type crosses this seam. */
    ObjectValueEditKind kind = ObjectValueEditKind::boolean;
    ObjectValueEditValue value;
};

/**
 * Applies one fixed-width bool, numeric, FString, FName or package-index
 * reference edit to a selected top-level property.
 *
 * The package is re-read at the snapshot's export. The complete authoritative
 * stream and selected tag+value identity/position must still match the retained
 * snapshot. An unrelated change anywhere in that stream is stale and refused.
 * Unsupported encodings, stale snapshots, mismatched value kinds, unresolved
 * reference paths, lazy retargets without GUID proof and package proof failures
 * leave the package unchanged. Resized FString values use the proof-gated private
 * reconstruction seam; same-size leaves retain the fixed-width path. Nested,
 * container, skipped and extended values are refused. Caller code must
 * independently validate an originating owner token before invoking this seam.
 */
Status apply_object_value_edit(Package& package, const ObjectPropertySnapshot& snapshot,
                               const ObjectValueEdit& edit);

/** Applies one numeric leaf edit inside the proved root struct of a decoded tree. */
Status apply_object_nested_numeric_edit(Package& package, const ObjectPropertySnapshot& snapshot,
                                        const DecodedPropertyValue& document,
                                        std::uint32_t node_index, const ObjectValueEdit& edit);

} // namespace libuasset
