// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

#include "package/package.h"
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/libuasset.h>

#include "core/error.h"
#include "property/ftext_value_internal.h"

/** Adapter bridges between public FText ABI handles/callbacks and private decode. */
namespace libuasset::c_api_detail {

/** Translates a validated public NamedFormat key hook into a C-neutral decoder. */
ftext_detail::NamedFormatKeyDecoder
bind_named_format_key_decoder(const uasset_ftext_named_format_hook* hook);

/**
 * Decodes one FText buffer into a newly owned public value snapshot.
 *
 * @param source Package supplying names and versions.
 * @param byte_swapped True when the record uses byte-swapped encoding.
 * @param data Serialized FText bytes.
 * @param size Number of bytes available.
 * @param gates Optional caller-supplied layout gates.
 * @param property_name Optional property name to attach.
 * @param out_value Receives the newly owned public snapshot on success.
 * @param consumed Receives bytes consumed on success.
 * @param error Optional public error output.
 * @return UASSET_OK or a public status.
 */
uasset_status decode_ftext_buffer_for_blueprint(const Package& source, bool byte_swapped,
                                                const std::uint8_t* data, std::size_t size,
                                                const uasset_ftext_decode_gates* gates,
                                                const std::string* property_name,
                                                uasset_property_value** out_value,
                                                std::size_t* consumed, uasset_error* error);

} // namespace libuasset::c_api_detail
