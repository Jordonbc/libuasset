// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/decode_context.h>

#include <cstdint>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_summary.h"

namespace {

/** Error section for decode context failures. */
constexpr const char* GSection = "decode-context";

/** One stream presence flag paired with its missing-stream code. */
struct StreamPresenceEntry {
    std::uint8_t present;
    std::uint32_t missing;
};

/** Copies one optional custom-version stream value and presence flag. */
void fill_stream(const libuasset::CustomVersionContainer& versions, const libuasset::Guid& key,
                 std::int32_t& out_value, std::uint8_t& out_has) noexcept {
    const std::optional<std::int32_t> stored = versions.version(key);
    out_has = stored.has_value() ? 1U : 0U;
    out_value = stored.value_or(0);
}

/** Reports an error without allocating when returning through the C ABI. */
uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return libuasset::c_api_detail::tagged_error(error, code, message, GSection);
}

} // namespace

uasset_status uasset_package_resolve_decode_context(const uasset_package* package,
                                                    uasset_decode_context* out,
                                                    uint8_t* out_complete, uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr || out_complete == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, decode context and completeness outputs are required");
            }
            const libuasset::Package& p = package->package;
            const libuasset::PackageSummary& summary = p.summary;
            uasset_decode_context context{};
            context.struct_size = static_cast<std::uint32_t>(sizeof(context));
            context.swapped = (p.byte_swapped || summary.byte_swapped) ? 1U : 0U;
            context.file_version_ue4 = summary.versions.ue4;
            context.file_version_ue5 = summary.versions.ue5;
            context.has_file_version_ue4 = 1U;
            context.has_file_version_ue5 = summary.versions.ue5_field_present ? 1U : 0U;
            const libuasset::CustomVersionContainer& versions = summary.custom_versions;
            fill_stream(versions, libuasset::kBlueprintsObjectVersionKey,
                        context.blueprints_object_version, context.has_blueprints_object_version);
            fill_stream(versions, libuasset::kReleaseObjectVersionKey,
                        context.release_object_version, context.has_release_object_version);
            fill_stream(versions, libuasset::kFortniteMainBranchObjectVersionKey,
                        context.fortnite_main_branch_version,
                        context.has_fortnite_main_branch_version);
            fill_stream(versions, libuasset::kFortniteReleaseBranchCustomObjectVersionKey,
                        context.fortnite_release_branch_version,
                        context.has_fortnite_release_branch_version);
            fill_stream(versions, libuasset::kCoreObjectVersionKey, context.core_object_version,
                        context.has_core_object_version);
            fill_stream(versions, libuasset::kEditorObjectVersionKey, context.editor_object_version,
                        context.has_editor_object_version);
            fill_stream(versions, libuasset::kWorldSettingVersionKey, context.world_setting_version,
                        context.has_world_setting_version);
            context.has_editor_only_data = summary.is_filter_editor_only() ? 0U : 1U;

            const bool complete =
                context.has_file_version_ue4 != 0U && context.has_blueprints_object_version != 0U &&
                context.has_framework_object_version != 0U &&
                context.has_release_object_version != 0U &&
                context.has_ue5_main_stream_version != 0U &&
                context.has_ue5_release_stream_version != 0U &&
                context.has_fortnite_main_branch_version != 0U &&
                context.has_fortnite_release_branch_version != 0U &&
                context.has_fortnite_season_branch_version != 0U &&
                context.has_ue5_special_project_version != 0U &&
                context.has_core_object_version != 0U && context.has_editor_object_version != 0U &&
                context.has_world_setting_version != 0U;
            *out = context;
            *out_complete = complete ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected decode context resolution failure");
}

uasset_status uasset_decode_context_find_missing(const uasset_decode_context* context,
                                                 uint32_t* out_first_missing, uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (context == nullptr || out_first_missing == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Decode context and missing-stream output are required");
            }
            if (context->struct_size != 0U &&
                context->struct_size < static_cast<std::uint32_t>(sizeof(*context))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "uasset_decode_context struct_size is smaller than the structure");
            }
            const StreamPresenceEntry order[] = {
                {context->has_file_version_ue4,
                 static_cast<std::uint32_t>(UASSET_DECODE_CONTEXT_MISSING_FILE_VERSION_UE4)},
                {context->has_blueprints_object_version,
                 static_cast<std::uint32_t>(
                     UASSET_DECODE_CONTEXT_MISSING_BLUEPRINTS_OBJECT_VERSION)},
                {context->has_framework_object_version,
                 static_cast<std::uint32_t>(
                     UASSET_DECODE_CONTEXT_MISSING_FRAMEWORK_OBJECT_VERSION)},
                {context->has_release_object_version,
                 static_cast<std::uint32_t>(UASSET_DECODE_CONTEXT_MISSING_RELEASE_OBJECT_VERSION)},
                {context->has_ue5_main_stream_version,
                 static_cast<std::uint32_t>(UASSET_DECODE_CONTEXT_MISSING_UE5_MAIN_STREAM_VERSION)},
                {context->has_ue5_release_stream_version,
                 static_cast<std::uint32_t>(
                     UASSET_DECODE_CONTEXT_MISSING_UE5_RELEASE_STREAM_VERSION)},
                {context->has_fortnite_main_branch_version,
                 static_cast<std::uint32_t>(
                     UASSET_DECODE_CONTEXT_MISSING_FORTNITE_MAIN_BRANCH_VERSION)},
                {context->has_fortnite_release_branch_version,
                 static_cast<std::uint32_t>(
                     UASSET_DECODE_CONTEXT_MISSING_FORTNITE_RELEASE_BRANCH_VERSION)},
                {context->has_fortnite_season_branch_version,
                 static_cast<std::uint32_t>(
                     UASSET_DECODE_CONTEXT_MISSING_FORTNITE_SEASON_BRANCH_VERSION)},
                {context->has_ue5_special_project_version,
                 static_cast<std::uint32_t>(
                     UASSET_DECODE_CONTEXT_MISSING_UE5_SPECIAL_PROJECT_VERSION)},
                {context->has_core_object_version,
                 static_cast<std::uint32_t>(UASSET_DECODE_CONTEXT_MISSING_CORE_OBJECT_VERSION)},
                {context->has_editor_object_version,
                 static_cast<std::uint32_t>(UASSET_DECODE_CONTEXT_MISSING_EDITOR_OBJECT_VERSION)},
                {context->has_world_setting_version,
                 static_cast<std::uint32_t>(UASSET_DECODE_CONTEXT_MISSING_WORLD_SETTING_VERSION)},
            };
            std::uint32_t first_missing =
                static_cast<std::uint32_t>(UASSET_DECODE_CONTEXT_MISSING_NONE);
            for (const StreamPresenceEntry& entry : order) {
                if (entry.present > 1U) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Decode context presence flags must be 0 or 1");
                }
                if (entry.present == 0U &&
                    first_missing ==
                        static_cast<std::uint32_t>(UASSET_DECODE_CONTEXT_MISSING_NONE)) {
                    first_missing = entry.missing;
                }
            }
            *out_first_missing = first_missing;
            return UASSET_OK;
        },
        GSection, "Unexpected decode context missing-stream check failure");
}
