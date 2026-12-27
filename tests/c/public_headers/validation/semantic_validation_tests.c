// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/validation/semantic_validation.h>

int main(void) {
    uasset_semantic_validation_report_release(NULL);
    const uint32_t count = uasset_semantic_validation_report_count(NULL);
    return count == 0U ? 0 : 1;
}
