// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_ownership_validation.h>

int main(void) {
    uasset_world_ownership_finding_info finding = {0};
    uasset_world_ownership_summary summary = {0};
    finding.struct_size = (uint32_t)sizeof(finding);
    summary.struct_size = (uint32_t)sizeof(summary);
    uasset_world_ownership_report_release(NULL);
    return finding.struct_size == sizeof(finding) && summary.struct_size == sizeof(summary) &&
                   uasset_world_ownership_report_finding_count(NULL) == 0U
               ? 0
               : 1;
}
