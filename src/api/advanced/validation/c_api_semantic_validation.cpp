// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/validation/semantic_validation.h>

#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_object_constants.h"
#include "validation/semantic_consistency_validation.h"

struct uasset_semantic_validation_report {
    libuasset::Diagnostics diagnostics;
};

namespace {

using libuasset::Diagnostic;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_strings;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "semantic-validation";

static_assert(libuasset::blueprint_reflected::object_kind::GBlueprintGeneratedClass ==
              static_cast<std::uint32_t>(UASSET_BLUEPRINT_OBJECT_BLUEPRINT_GENERATED_CLASS));
static_assert(libuasset::blueprint_reflected::object_kind::GAnimBlueprintGeneratedClass ==
              static_cast<std::uint32_t>(UASSET_BLUEPRINT_OBJECT_ANIM_BP_GENERATED_CLASS));
static_assert(libuasset::blueprint_reflected::object_kind::GWidgetBlueprintGeneratedClass ==
              static_cast<std::uint32_t>(UASSET_BLUEPRINT_OBJECT_WIDGET_BP_GENERATED_CLASS));

} // namespace

uasset_status
uasset_package_validate_semantic_consistency(const uasset_package* package,
                                             uasset_semantic_validation_report** out_report,
                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and report output are required", GSection);
            }
            std::unique_ptr<uasset_semantic_validation_report> report =
                std::make_unique<uasset_semantic_validation_report>();
            libuasset::validate_editor_metadata_consistency(package->package, report->diagnostics);
            *out_report = report.release();
            return UASSET_OK;
        },
        GSection, "Unexpected semantic consistency validation failure");
}

uint32_t uasset_semantic_validation_report_count(const uasset_semantic_validation_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->diagnostics.items().size());
}

uasset_status uasset_semantic_validation_report_get(const uasset_semantic_validation_report* report,
                                                    uint32_t index, uasset_severity* out_severity,
                                                    uasset_string* out_section,
                                                    uasset_string* out_message,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out_severity == nullptr || out_section == nullptr ||
                out_message == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Report and output pointers are required", GSection);
            }
            const std::vector<Diagnostic>& diagnostics = report->diagnostics.items();
            if (index >= diagnostics.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Semantic validation report index is out of range", GSection);
            }
            const Diagnostic& diagnostic = diagnostics[index];
            std::string section = diagnostic.section;
            std::string message = diagnostic.message;
            const uasset_status status =
                make_uasset_strings({{&section, out_section}, {&message, out_message}}, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_severity =
                diagnostic.severity == libuasset::Severity::info
                    ? UASSET_SEVERITY_INFO
                    : (diagnostic.severity == libuasset::Severity::warning ? UASSET_SEVERITY_WARNING
                                                                           : UASSET_SEVERITY_ERROR);
            return UASSET_OK;
        },
        GSection, "Unexpected semantic validation report access failure");
}

void uasset_semantic_validation_report_release(uasset_semantic_validation_report* report) {
    delete report;
}
