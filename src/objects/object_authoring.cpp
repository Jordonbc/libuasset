// SPDX-License-Identifier: MPL-2.0

#include "objects/object_authoring.h"

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "objects/object_payload.h"
#include "property/properties.h"
#include "property/tagged_reconstruction_proof.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "object-authoring";

Error authoring_error(ErrorCategory category, std::string message) {
    return make_error(category, std::move(message), GSection);
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
author_ordinary_object_payload(const Package& package,
                               const OrdinaryObjectPayloadRequest& request) {
    if (request.script.empty()) {
        return std::unexpected(
            authoring_error(ErrorCategory::invalid_argument, "Object script stream is empty"));
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    const ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(request.script, true, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, false);
    if (!parsed) {
        return std::unexpected(
            authoring_error(ErrorCategory::malformed_property,
                            std::string("Script stream is malformed: ") + parsed.error().message));
    }
    if (parsed->consumed_size != request.script.size()) {
        return std::unexpected(authoring_error(ErrorCategory::malformed_property,
                                               "Script stream does not end exactly at None"));
    }
    const Status proved = prove_reconstructable_tagged_stream(package, *parsed, request.script);
    if (!proved) {
        return std::unexpected(authoring_error(
            ErrorCategory::unsupported_operation,
            std::string("Script stream is not completely supported for authoring: ") +
                proved.error().message));
    }
    ObjectPayloadFrameInput frame;
    frame.has_script = true;
    frame.script = request.script;
    frame.include_marker = !request.class_default_object;
    if (request.lazy_guid.has_value()) {
        if (request.class_default_object) {
            return std::unexpected(authoring_error(
                ErrorCategory::invalid_argument,
                "A class default object payload cannot carry a lazy GUID annotation"));
        }
        if (request.lazy_guid->is_zero()) {
            return std::unexpected(
                authoring_error(ErrorCategory::invalid_argument, "Lazy GUID must be nonzero"));
        }
        frame.has_lazy_guid = true;
        frame.lazy_guid_words = {request.lazy_guid->a, request.lazy_guid->b, request.lazy_guid->c,
                                 request.lazy_guid->d};
    }
    return compose_object_payload(package, frame);
}

} // namespace libuasset
