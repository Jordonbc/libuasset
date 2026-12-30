// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/property_mutation.h>

#include <cstdint>

#include "api/advanced/property/c_api_property_adapter_internal.h"
#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "property/object_values.h"
#include "property/property_mutation.h"
#include "property/property_mutation_internal.h"

namespace {

constexpr const char* GSection = "property-mutation";

using libuasset::ErrorCategory;
using libuasset::ObjectPropertySnapshot;
using libuasset::Package;
using libuasset::PropertyMutation;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_c_api_operation;
using libuasset::c_api_detail::PublicEnumSchemaResolver;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::translate_public_mutation_context;
using libuasset::c_api_detail::translate_public_mutation_request;

} // namespace

uasset_status uasset_package_apply_property_mutation(
    uasset_package* package, std::uint32_t export_index, const uasset_property_mutation* mutation,
    const uasset_property_mutation_context* context, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected property mutation failure", [&]() -> uasset_status {
            if (package == nullptr || mutation == nullptr) {
                return set_error(error, libuasset::make_error(ErrorCategory::invalid_argument,
                                                              "Package and mutation are required",
                                                              GSection));
            }
            PropertyMutation internal;
            const Status translated =
                translate_public_mutation_request(*mutation, GSection, internal);
            if (!translated) {
                return set_error(error, translated.error());
            }
            PublicEnumSchemaResolver enum_state;
            const Status context_status = translate_public_mutation_context(
                package->package, context, GSection, enum_state, internal);
            if (!context_status) {
                return set_error(error, context_status.error());
            }
            const std::uint64_t context_digest =
                libuasset::property_mutation_detail::mutation_context_digest(internal);
            ValueResult<ObjectPropertySnapshot> snapshot = libuasset::read_object_property_snapshot(
                package->package, export_index, context_digest);
            if (!snapshot) {
                return set_error(error, snapshot.error());
            }
            const Status applied =
                libuasset::mutate_object_property(package->package, *snapshot, internal);
            if (!applied) {
                return set_error(error, applied.error());
            }
            return UASSET_OK;
        });
}
