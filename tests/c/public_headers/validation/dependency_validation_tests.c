// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/validation/dependency_validation.h>

int main(void) {
    uasset_soft_dependency_report_release(NULL);
    const uint32_t count = uasset_soft_dependency_report_count(NULL);
    return count == 0U && UASSET_SOFT_DEPENDENCY_EMPTY_DECLARATION == 1U ? 0 : 1;
}
