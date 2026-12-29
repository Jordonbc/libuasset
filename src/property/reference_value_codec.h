// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "core/error.h"
#include "format/binary_types.h"
#include "property/typed_property_access.h"

namespace libuasset::property_detail {

/** Stored tag type of a generalized four-byte package-index reference property. */
enum class ReferenceFieldKind : std::uint32_t {
    object = 1,
    class_type = 2,
    interface = 3,
    weak = 4,
    lazy = 5,
};

/** Decoded reference property value classified against the package tables. */
struct DecodedReferenceProperty {
    std::uint32_t property_kind = 0U;
    std::int32_t package_index = 0;
    std::int32_t table_index = -1;
    bool modern_tag = false;
    bool valid = false;
    bool null_reference = false;
    bool local_export = false;
    bool imported_reference = false;
    std::uint64_t absolute_value_offset = 0U;
};

/** Decoded optional lazy-object GUID annotation. */
struct DecodedLazyGuidAnnotation {
    bool has_guid = false;
    Guid guid{};
};

/** Exact wire width of one package-index reference value. */
std::size_t reference_value_wire_size() noexcept;

/** Reads one reference property value by ordinal from a verified tagged stream. */
ValueResult<DecodedReferenceProperty> read_reference_property_value(const Package& package,
                                                                    PropertyStreamRange range,
                                                                    std::uint32_t ordinal);

/** Reads one reference value for the narrow stock modern adapter contract: only a
 * root-framing-free modern plain tag (Object/Weak/Lazy) without tag extensions,
 * exposing the export-relative value offset and the stored tag kind. */
ValueResult<DecodedReferenceProperty>
read_stock_modern_reference_property_value(const Package& package, PropertyStreamRange range,
                                           std::uint32_t ordinal);

/** Encodes one package-index reference value after checking the package tables. */
Status encode_reference_value(const Package& package, std::int32_t package_index,
                              std::span<std::uint8_t> wire);

/** Decodes one optional lazy GUID annotation, allowing trailing bytes. */
ValueResult<DecodedLazyGuidAnnotation>
decode_lazy_guid_annotation(const Package& package, std::span<const std::uint8_t> bytes,
                            std::size_t& consumed);

/** Encodes one optional lazy GUID annotation using the package byte order. */
Status encode_lazy_guid_annotation(const Package& package, bool has_guid, const Guid& guid,
                                   std::span<std::uint8_t> wire);

/** Replaces one stored reference value in place, preserving all other bytes. */
Status write_reference_property_value(Package& package, PropertyStreamRange range,
                                      std::uint32_t ordinal, std::uint32_t expected_property_kind,
                                      std::int32_t package_index, bool allow_lazy_retarget);

/** Replaces one lazy reference only after a validated local target GUID proof. */
Status write_lazy_reference_property_value(Package& package, PropertyStreamRange range,
                                           std::uint32_t ordinal, std::int32_t package_index,
                                           const Guid& target_guid);

} // namespace libuasset::property_detail
