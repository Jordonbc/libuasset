// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_class_ancestry.h>

#include <cstdint>
#include <cstring>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/error.h"
#include "package/package.h"
#include "world/class_ancestry.h"

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = libuasset::GClassAncestrySection;

/** Reports a non-allocating public argument error. */
uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/** Accepts zero as current size or any size at least the current struct size. */
bool accept_input_size(std::uint32_t size, std::size_t expected) noexcept {
    return size == 0U || size >= expected;
}

/** Validates shared call arguments before invoking the private resolver. */
uasset_status validate_call(const uasset_package* package, const char* base_class_path,
                            const uasset_class_ancestry_info* out, uasset_error* error) {
    if (package == nullptr || base_class_path == nullptr || out == nullptr) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Package, base class path and output are required");
    }
    if (!accept_input_size(out->struct_size, sizeof(uasset_class_ancestry_info))) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Class ancestry info struct_size is too small");
    }
    return UASSET_OK;
}

/** Converts one private resolution result into the fixed public output. */
uasset_status commit_result(uasset_error* error, const libuasset::ClassAncestryResult& resolved,
                            uasset_class_ancestry_info* out) {
    if (resolved.error.category != libuasset::ErrorCategory::none) {
        return set_error(error, resolved.error);
    }
    uasset_class_ancestry_info info;
    std::memset(&info, 0, sizeof(info));
    info.struct_size = sizeof(info);
    info.state = static_cast<std::uint32_t>(resolved.state);
    info.reason = static_cast<std::uint32_t>(resolved.reason);
    info.depth = resolved.depth;
    info.terminal_export_index = resolved.terminal_export_index;
    info.terminal_package_id = resolved.terminal_package_id;
    info.terminal_package = static_cast<const uasset_package*>(resolved.terminal_handle);
    info.matched_via_import_path = resolved.matched_via_import_path ? 1U : 0U;
    info.used_table_super = resolved.used_table_super ? 1U : 0U;
    info.used_payload_super = resolved.used_payload_super ? 1U : 0U;
    info.payload_verified = resolved.payload_verified ? 1U : 0U;
    info.terminal_is_import = resolved.terminal_is_import ? 1U : 0U;
    *out = info;
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_resolve_class_ancestry(
    const uasset_package* package, int32_t class_reference, const char* base_class_path,
    uasset_external_schema_context* context, uasset_class_ancestry_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status checked = validate_call(package, base_class_path, out, error);
            if (checked != UASSET_OK) {
                return checked;
            }
            const libuasset::ClassAncestryResult resolved = libuasset::resolve_class_ancestry(
                package->package, package, class_reference, base_class_path, context);
            return commit_result(error, resolved, out);
        },
        GSection, "Unexpected class ancestry resolution failure");
}

uasset_status uasset_package_resolve_export_class_ancestry(
    const uasset_package* package, uint32_t export_index, const char* base_class_path,
    uasset_external_schema_context* context, uasset_class_ancestry_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status checked = validate_call(package, base_class_path, out, error);
            if (checked != UASSET_OK) {
                return checked;
            }
            const libuasset::ClassAncestryResult resolved =
                libuasset::resolve_export_class_ancestry(package->package, package, export_index,
                                                         base_class_path, context);
            return commit_result(error, resolved, out);
        },
        GSection, "Unexpected export class ancestry resolution failure");
}
