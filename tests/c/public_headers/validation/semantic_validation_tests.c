#include <libuasset/advanced/validation/semantic_validation.h>

int main(void) {
    lu_semantic_validation_report_release(NULL);
    const uint32_t count = lu_semantic_validation_report_count(NULL);
    return count == 0U ? 0 : 1;
}
