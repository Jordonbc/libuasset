#include <libuasset/advanced/validation/semantic_validation.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "validation/semantic_consistency_validation.h"

struct lu_semantic_validation_report {
    libuasset::Diagnostics diagnostics;
};

namespace {

using libuasset::Diagnostic;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_strings;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "semantic-validation";

} // namespace

lu_status lu_package_validate_semantic_consistency(const lu_package* package,
                                                   lu_semantic_validation_report** out_report,
                                                   lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and report output are required", GSection);
            }
            std::unique_ptr<lu_semantic_validation_report> report =
                std::make_unique<lu_semantic_validation_report>();
            libuasset::validate_editor_metadata_consistency(package->package, report->diagnostics);
            *out_report = report.release();
            return LU_OK;
        },
        GSection, "Unexpected semantic consistency validation failure");
}

uint32_t lu_semantic_validation_report_count(const lu_semantic_validation_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->diagnostics.items().size());
}

lu_status lu_semantic_validation_report_get(const lu_semantic_validation_report* report,
                                            uint32_t index, lu_severity* out_severity,
                                            lu_string* out_section, lu_string* out_message,
                                            lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out_severity == nullptr || out_section == nullptr ||
                out_message == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Report and output pointers are required", GSection);
            }
            const std::vector<Diagnostic>& diagnostics = report->diagnostics.items();
            if (index >= diagnostics.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Semantic validation report index is out of range", GSection);
            }
            const Diagnostic& diagnostic = diagnostics[index];
            std::string section = diagnostic.section;
            std::string message = diagnostic.message;
            const lu_status status =
                make_lu_strings({{&section, out_section}, {&message, out_message}}, error);
            if (status != LU_OK) {
                return status;
            }
            *out_severity =
                diagnostic.severity == libuasset::Severity::info
                    ? LU_SEVERITY_INFO
                    : (diagnostic.severity == libuasset::Severity::warning ? LU_SEVERITY_WARNING
                                                                           : LU_SEVERITY_ERROR);
            return LU_OK;
        },
        GSection, "Unexpected semantic validation report access failure");
}

void lu_semantic_validation_report_release(lu_semantic_validation_report* report) {
    delete report;
}
