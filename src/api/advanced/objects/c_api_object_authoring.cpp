// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_authoring.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "objects/object_authoring.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "object-authoring";

uasset_status invalid(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             message, GSection);
}

} // namespace

extern "C" {

uasset_status uasset_package_author_object_payload(const uasset_package* package,
                                                   const uasset_object_payload_authoring_desc* desc,
                                                   uint8_t** out_data, size_t* out_size,
                                                   uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected object payload authoring failure", [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return invalid(error, "Package, desc and outputs must be non-NULL");
            }
            if (desc->struct_size != sizeof(*desc)) {
                return invalid(error, "Object payload authoring desc struct_size is invalid");
            }
            if (desc->reserved[0] != 0U || desc->reserved[1] != 0U) {
                return invalid(error, "Object payload authoring desc reserved bytes must be zero");
            }
            if (desc->script == nullptr && desc->script_size != 0U) {
                return invalid(error,
                               "Script pointer must be non-NULL when script_size is nonzero");
            }
            if (!supported_byte_count(desc->script_size)) {
                return invalid(error, "Script size exceeds supported bounds");
            }
            libuasset::OrdinaryObjectPayloadRequest request;
            if (desc->script_size != 0U) {
                request.script = std::span<const std::uint8_t>(desc->script, desc->script_size);
            }
            request.class_default_object = desc->class_default_object != 0U;
            if (desc->has_lazy_guid != 0U) {
                libuasset::Guid guid;
                guid.a = desc->lazy_guid_words[0];
                guid.b = desc->lazy_guid_words[1];
                guid.c = desc->lazy_guid_words[2];
                guid.d = desc->lazy_guid_words[3];
                request.lazy_guid = guid;
            }
            libuasset::ValueResult<std::vector<std::uint8_t>> authored =
                libuasset::author_ordinary_object_payload(package->package, request);
            if (!authored) {
                set_error(error, authored.error());
                return status_from_category(authored.error().category);
            }
            return publish_uasset_bytes(*authored, out_data, out_size,
                                        "Failed to allocate authored payload bytes", GSection,
                                        error);
        });
}

} // extern "C"
