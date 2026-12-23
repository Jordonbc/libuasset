#include <libuasset/libuasset_offset_table.h>

#include <new>
#include <stdexcept>

#include "c_api_internal.h"
#include "package_writer_spot_authoring.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

lu_status lu_package_set_primary_offset_table(lu_package* package, uint8_t enabled,
                                              lu_error* error) try {
    lu_error_clear(error);
    if (package == nullptr || enabled > 1U) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                                 "A package and a 0/1 primary offset table setting are required",
                                 "offset-table");
    }
    Package& target = package->package;
    const Status supported = validate_primary_spot_authoring(target);
    if (!supported) {
        return set_error(error, supported.error());
    }
    const bool desired = enabled != 0U;
    if (target.write_primary_spot != desired) {
        target.write_primary_spot = desired;
        target.modified = true;
    }
    return LU_OK;
} catch (const std::bad_alloc&) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Offset table allocation failed");
} catch (const std::length_error&) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds");
} catch (...) {
    return set_bounded_error(error, LU_ERROR_INTERNAL,
                             "Unexpected offset table mutation failure");
}
