// SPDX-License-Identifier: MPL-2.0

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

struct uasset_soft_dependency_report {
    std::vector<libuasset::SoftDependencyFinding> findings;
};

namespace {

using libuasset::SoftDependencyFinding;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_strings;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "soft-dependencies";

/** Maps one private finding kind to its stable public enumeration value. */
std::uint32_t public_finding_kind(libuasset::SoftDependencyFindingKind kind) noexcept {
    switch (kind) {
    case libuasset::SoftDependencyFindingKind::empty_declaration:
        return UASSET_SOFT_DEPENDENCY_EMPTY_DECLARATION;
    case libuasset::SoftDependencyFindingKind::duplicate_declaration:
        return UASSET_SOFT_DEPENDENCY_DUPLICATE_DECLARATION;
    case libuasset::SoftDependencyFindingKind::self_reference:
        return UASSET_SOFT_DEPENDENCY_SELF_REFERENCE;
    case libuasset::SoftDependencyFindingKind::path_without_package:
        return UASSET_SOFT_DEPENDENCY_PATH_WITHOUT_PACKAGE;
    case libuasset::SoftDependencyFindingKind::undeclared_path_package:
        return UASSET_SOFT_DEPENDENCY_UNDECLARED_PATH_PACKAGE;
    case libuasset::SoftDependencyFindingKind::unresolved_target:
        return UASSET_SOFT_DEPENDENCY_UNRESOLVED_TARGET;
    }
    return UASSET_SOFT_DEPENDENCY_EMPTY_DECLARATION;
}

} // namespace

uasset_status uasset_package_validate_soft_dependencies(const uasset_package* package,
                                                        uasset_soft_dependency_report** out_report,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and report output are required", GSection);
            }
            libuasset::ValueResult<std::vector<SoftDependencyFinding>> findings =
                libuasset::collect_soft_dependency_findings(package->package);
            if (!findings) {
                return set_error(error, findings.error());
            }
            std::unique_ptr<uasset_soft_dependency_report> report =
                std::make_unique<uasset_soft_dependency_report>();
            report->findings = std::move(*findings);
            *out_report = report.release();
            return UASSET_OK;
        },
        GSection, "Unexpected soft dependency validation failure");
}

uint32_t uasset_soft_dependency_report_count(const uasset_soft_dependency_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->findings.size());
}

uasset_status uasset_soft_dependency_report_get(const uasset_soft_dependency_report* report,
                                                uint32_t index,
                                                uasset_soft_dependency_finding_info* out_info,
                                                uasset_string* out_package_name,
                                                uasset_string* out_detail, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out_info == nullptr || out_package_name == nullptr ||
                out_detail == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Report and output pointers are required", GSection);
            }
            if (index >= report->findings.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Soft dependency finding index is out of range", GSection);
            }
            const SoftDependencyFinding& finding = report->findings[index];
            std::string package_name = finding.package_name;
            std::string detail = finding.detail;
            const uasset_status status = make_uasset_strings(
                {{&package_name, out_package_name}, {&detail, out_detail}}, error);
            if (status != UASSET_OK) {
                return status;
            }
            std::memset(out_info, 0, sizeof(*out_info));
            out_info->struct_size = static_cast<std::uint32_t>(sizeof(*out_info));
            out_info->kind = public_finding_kind(finding.kind);
            out_info->source_flags = finding.source_flags;
            out_info->entry_index = finding.entry_index;
            return UASSET_OK;
        },
        GSection, "Unexpected soft dependency report access failure");
}

void uasset_soft_dependency_report_release(uasset_soft_dependency_report* report) {
    delete report;
}
