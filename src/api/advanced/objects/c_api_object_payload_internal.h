// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/advanced/objects/object_payload.h>

#include "objects/object_payload.h"

namespace libuasset::c_api_detail {

/**
 * Projects one private payload framing record into the public C ABI layout.
 *
 * @param info Private framing fields.
 * @return Public framing record with struct_size and reserved fields zeroed.
 */
uasset_object_payload_info project_object_payload_info(const ObjectPayloadInfo& info) noexcept;

} // namespace libuasset::c_api_detail
