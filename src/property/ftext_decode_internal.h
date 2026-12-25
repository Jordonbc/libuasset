#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/error.h"
#include "package/package.h"
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/libuasset.h>

namespace libuasset::ftext_detail {

/**
 * Decodes one FText buffer using an explicit byte order.
 *
 * @param source Package supplying names and versions.
 * @param byte_swapped True when the record uses byte-swapped encoding.
 * @param data Serialized FText bytes.
 * @param size Number of bytes available.
 * @param gates Optional caller-supplied layout gates.
 * @param property_name Optional property name to attach.
 * @param out_value Receives owned decoded property value on success.
 * @param consumed Receives bytes consumed on success.
 * @param error Optional error output.
 * @return LU_OK or a public status.
 */
lu_status decode_ftext_buffer_for_blueprint(const Package& source, bool byte_swapped,
                                            const std::uint8_t* data, std::size_t size,
                                            const lu_ftext_decode_gates* gates,
                                            const std::string* property_name,
                                            lu_property_value** out_value, std::size_t* consumed,
                                            lu_error* error);

} // namespace libuasset::ftext_detail
