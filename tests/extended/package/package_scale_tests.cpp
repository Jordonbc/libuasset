// SPDX-License-Identifier: MPL-2.0

#include <rapidcheck.h>

#include "support/package/package_scale_probe.h"

namespace {

constexpr std::uint32_t GExtraNames = 8192U;
constexpr std::uint32_t GExtraImports = 256U;
constexpr std::uint32_t GExports = 2048U;
constexpr std::size_t GPayloadBytes = 12U * 1024U;
constexpr std::uint64_t GMinimumPackageBytes = 20ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t GMaximumPackageBytes = 40ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t GMaximumElapsedMilliseconds = 300000U;
constexpr std::uint64_t GMaximumResidentKiB = 512ULL * 1024ULL;

bool GScaleProbeExecuted = false;
bool GScaleProbePassed = false;

bool run_once() {
    if (!GScaleProbeExecuted) {
        test_fixtures::PackageScaleConfig config;
        config.extra_name_count = GExtraNames;
        config.extra_import_count = GExtraImports;
        config.export_count = GExports;
        config.export_payload_bytes = GPayloadBytes;
        config.minimum_package_bytes = GMinimumPackageBytes;
        config.maximum_package_bytes = GMaximumPackageBytes;
        config.maximum_elapsed_milliseconds = GMaximumElapsedMilliseconds;
        config.maximum_resident_kib = GMaximumResidentKiB;
        config.verify_byte_identical_roundtrip = false;
        const test_fixtures::PackageScaleResult result =
            test_fixtures::run_package_scale_probe(config, "extended.package_scale");
        GScaleProbePassed = result.passed;
        GScaleProbeExecuted = true;
    }
    return GScaleProbePassed;
}

} // namespace

int main() {
    const bool passed =
        rc::check("extended.package_scale: large synthetic package opens, validates and reopens",
                  [] { RC_ASSERT(run_once()); });
    return passed ? 0 : 1;
}
