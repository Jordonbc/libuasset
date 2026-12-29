// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

#include "core/error.h"
#include "format/serialization_archive.h"
#include "objects/native_object_wire.h"

namespace libuasset::object_payload_wire {

/** Serialized size in bytes of the lazy marker bool32 prefix. */
inline constexpr std::size_t GLazyMarkerBoolBytes = 4U;
/** Serialized size in bytes of the optional lazy marker GUID. */
inline constexpr std::size_t GLazyMarkerGuidBytes = 16U;

/**
 * Computes the serialized lazy-object marker size for a GUID presence flag.
 *
 * @param has_guid True when the marker carries a 16-byte GUID.
 * @return Serialized marker byte count (4 without GUID, 20 with GUID).
 */
inline constexpr std::size_t lazy_marker_size(bool has_guid) noexcept {
    return has_guid ? GLazyMarkerBoolBytes + GLazyMarkerGuidBytes : GLazyMarkerBoolBytes;
}

/**
 * Tests whether all four lazy GUID words are zero.
 *
 * @param words Lazy GUID words in native host order.
 * @return True when every word is zero.
 */
inline bool lazy_guid_words_all_zero(const std::array<std::uint32_t, 4>& words) noexcept {
    for (std::uint32_t word : words) {
        if (word != 0U) {
            return false;
        }
    }
    return true;
}

/**
 * Tests whether stored script offsets encode the documented empty range.
 *
 * @param start Stored script serialization start offset.
 * @param end Stored script serialization end offset.
 * @return True when both offsets are zero.
 */
inline bool script_offset_range_empty(std::int64_t start, std::int64_t end) noexcept {
    return start == 0 && end == 0;
}

/**
 * Validates a nonempty stored script offset range against the payload size.
 *
 * @param start Stored script serialization start offset.
 * @param end Stored script serialization end offset.
 * @param payload_size Complete payload byte length.
 * @return True when the range is nonnegative, nonempty and within the payload.
 */
inline bool script_offset_range_valid(std::int64_t start, std::int64_t end,
                                      std::uint64_t payload_size) noexcept {
    return start >= 0 && end > start && static_cast<std::uint64_t>(end) <= payload_size;
}

/**
 * Tests whether a compose request describes an exact-UClass marker frame.
 *
 * Exact-UClass frames carry no script stream and begin with the lazy marker at
 * payload byte zero, so an opaque prefix is forbidden.
 *
 * @param has_script True when a script region is present.
 * @param include_marker True when the lazy marker is emitted.
 * @return True when the request is an exact-UClass marker frame.
 */
inline bool exact_uclass_marker_frame(bool has_script, bool include_marker) noexcept {
    return include_marker && !has_script;
}

/**
 * Computes and overflow-checks a composed payload byte total.
 *
 * @param prefix_size Opaque prefix byte count.
 * @param script_size Script stream byte count.
 * @param marker_size Lazy marker byte count.
 * @param tail_size Opaque tail byte count.
 * @param out_total Receives the checked total when the addition succeeds.
 * @return True when the total did not overflow size_t.
 */
inline bool compose_payload_size(std::size_t prefix_size, std::size_t script_size,
                                 std::size_t marker_size, std::size_t tail_size,
                                 std::size_t& out_total) noexcept {
    const std::size_t maximum = std::numeric_limits<std::size_t>::max();
    std::size_t total = prefix_size;
    if (script_size > maximum - total) {
        return false;
    }
    total += script_size;
    if (marker_size > maximum - total) {
        return false;
    }
    total += marker_size;
    if (tail_size > maximum - total) {
        return false;
    }
    total += tail_size;
    out_total = total;
    return true;
}

/** Hooks applying object-payload diagnostics to shared lazy marker loading. */
struct LazyMarkerDecodeHooks {
    /** Logical section recorded on malformed errors. */
    const char* section = "object-payload";

    /**
     * Maps a malformed lazy marker bool32 to the object-payload diagnostic.
     *
     * @param status Ignored underlying reader error.
     * @param offset Marker start offset.
     * @return malformed_property Error with the documented message.
     */
    Status marker_bool_failed(const Status& /*status*/, std::uint64_t offset) const {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Missing or malformed lazy GUID marker", section,
                                          offset));
    }

    /**
     * Performs no load-side pre-GUID validation.
     *
     * @param marker Decoded marker currently carrying only the bool32.
     * @param offset GUID start offset.
     * @return Empty Status.
     */
    Status before_marker_guid(const native_wire::LazyMarkerWire& /*marker*/,
                              std::uint64_t /*offset*/) const {
        return {};
    }

    /**
     * Maps a truncated lazy GUID read to the object-payload diagnostic.
     *
     * @param status Ignored underlying reader error.
     * @param offset GUID start offset.
     * @return malformed_property Error with the documented message.
     */
    Status marker_guid_failed(const Status& /*status*/, std::uint64_t offset) const {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Truncated lazy GUID annotation", section, offset));
    }

    /**
     * Rejects a zero lazy GUID annotation after it is read.
     *
     * @param marker Decoded marker carrying the GUID.
     * @param offset GUID start offset.
     * @return malformed_property Error when the GUID is zero, else success.
     */
    Status after_marker_guid(const native_wire::LazyMarkerWire& marker,
                             std::uint64_t offset) const {
        if (marker.guid.is_zero()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Lazy GUID annotation is zero", section, offset));
        }
        return {};
    }
};

/** Hooks propagating save-side lazy marker statuses unchanged. */
struct LazyMarkerEncodeHooks {
    /**
     * Propagates a failed lazy marker bool32 write.
     *
     * @param status Underlying writer status.
     * @param offset Marker start offset.
     * @return Unchanged writer status.
     */
    Status marker_bool_failed(const Status& status, std::uint64_t /*offset*/) const {
        return status;
    }

    /**
     * Performs no save-side pre-GUID validation.
     *
     * @param marker Marker fields about to be written.
     * @param offset GUID start offset.
     * @return Empty Status.
     */
    Status before_marker_guid(const native_wire::LazyMarkerWire& /*marker*/,
                              std::uint64_t /*offset*/) const {
        return {};
    }

    /**
     * Propagates a failed lazy GUID write.
     *
     * @param status Underlying writer status.
     * @param offset GUID start offset.
     * @return Unchanged writer status.
     */
    Status marker_guid_failed(const Status& status, std::uint64_t /*offset*/) const {
        return status;
    }

    /**
     * Performs no save-side post-GUID validation.
     *
     * @param marker Written marker fields.
     * @param offset GUID start offset.
     * @return Empty Status.
     */
    Status after_marker_guid(const native_wire::LazyMarkerWire& /*marker*/,
                             std::uint64_t /*offset*/) const {
        return {};
    }
};

/**
 * Serializes the lazy-object marker through direction-specific hooks.
 *
 * The bool32 prefix and optional GUID use the shared native marker transfer so
 * load and save share one wire layout and byte-order implementation.
 *
 * @tparam Archive Shared archive direction.
 * @param archive Archive positioned at the marker start.
 * @param marker In/out marker fields.
 * @param section Logical section recorded on load diagnostics.
 * @return Empty Status or the mapped marker Error.
 */
template <SerializationArchive Archive>
Status serialize_lazy_marker(Archive& archive, native_wire::LazyMarkerWire& marker,
                             const char* section) {
    if constexpr (Archive::is_loading) {
        LazyMarkerDecodeHooks hooks{section};
        return native_wire::serialize_lazy_marker(archive, marker, hooks);
    } else {
        LazyMarkerEncodeHooks hooks{};
        return native_wire::serialize_lazy_marker(archive, marker, hooks);
    }
}

} // namespace libuasset::object_payload_wire
