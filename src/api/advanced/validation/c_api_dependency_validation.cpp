#include <libuasset/advanced/validation/dependency_validation.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "validation/soft_dependency_validation.h"

struct lu_soft_dependency_report {
    std::vector<libuasset::SoftDependencyFinding> findings;
};

namespace {

using libuasset::SoftDependencyFinding;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_strings;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "soft-dependencies";

} // namespace

lu_status lu_package_validate_soft_dependencies(const lu_package* package,
                                                lu_soft_dependency_report** out_report,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and report output are required", GSection);
            }
            libuasset::ValueResult<std::vector<SoftDependencyFinding>> findings =
                libuasset::collect_soft_dependency_findings(package->package);
            if (!findings) {
                return set_error(error, findings.error());
            }
            std::unique_ptr<lu_soft_dependency_report> report =
                std::make_unique<lu_soft_dependency_report>();
            report->findings = std::move(*findings);
            *out_report = report.release();
            return LU_OK;
        },
        GSection, "Unexpected soft dependency validation failure");
}

uint32_t lu_soft_dependency_report_count(const lu_soft_dependency_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->findings.size());
}

lu_status lu_soft_dependency_report_get(const lu_soft_dependency_report* report, uint32_t index,
                                        lu_soft_dependency_finding_info* out_info,
                                        lu_string* out_package_name, lu_string* out_detail,
                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out_info == nullptr || out_package_name == nullptr ||
                out_detail == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Report and output pointers are required", GSection);
            }
            if (index >= report->findings.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Soft dependency finding index is out of range", GSection);
            }
            const SoftDependencyFinding& finding = report->findings[index];
            std::string package_name = finding.package_name;
            std::string detail = finding.detail;
            const lu_status status =
                make_lu_strings({{&package_name, out_package_name}, {&detail, out_detail}}, error);
            if (status != LU_OK) {
                return status;
            }
            std::memset(out_info, 0, sizeof(*out_info));
            out_info->struct_size = static_cast<std::uint32_t>(sizeof(*out_info));
            out_info->kind = static_cast<std::uint32_t>(finding.kind);
            out_info->source_flags = finding.source_flags;
            out_info->entry_index = finding.entry_index;
            return LU_OK;
        },
        GSection, "Unexpected soft dependency report access failure");
}

void lu_soft_dependency_report_release(lu_soft_dependency_report* report) {
    delete report;
}
