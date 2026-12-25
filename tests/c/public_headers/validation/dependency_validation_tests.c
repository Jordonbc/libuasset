#include <libuasset/advanced/validation/dependency_validation.h>

int main(void) {
    lu_soft_dependency_report_release(NULL);
    const uint32_t count = lu_soft_dependency_report_count(NULL);
    return count == 0U && LU_SOFT_DEPENDENCY_EMPTY_DECLARATION == 1U ? 0 : 1;
}
