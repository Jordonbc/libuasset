#include <libuasset/advanced/world/verse_cells.h>

#include <cstdint>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_summary.h"

namespace {

/** Public API section name for Verse cell summary diagnostics. */
constexpr const char* GSection = "verse-cells";

} // namespace

lu_status lu_package_get_verse_cell_summary(const lu_package* package,
                                            lu_verse_cell_summary_info* out_summary,
                                            lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected Verse cell summary failure", [&]() -> lu_status {
            if (package == nullptr || out_summary == nullptr) {
                return libuasset::c_api_detail::make_error_status(
                    error, LU_ERROR_INVALID_ARGUMENT, libuasset::ErrorCategory::invalid_argument,
                    "Package and Verse cell summary output must be non-NULL");
            }
            const libuasset::PackageSummary& summary = package->package.summary;
            lu_verse_cell_summary_info result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.present =
                summary.versions.ue5_at_least(libuasset::ue5_version::kVerseCells) ? 1U : 0U;
            result.cell_export_count = summary.cell_export_count;
            result.cell_export_offset = summary.cell_export_offset;
            result.cell_import_count = summary.cell_import_count;
            result.cell_import_offset = summary.cell_import_offset;
            *out_summary = result;
            return LU_OK;
        });
}
