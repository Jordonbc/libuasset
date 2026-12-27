// SPDX-License-Identifier: MPL-2.0

#include "support/package/package_scale_probe.h"

namespace {

constexpr std::uint32_t GExtraNames = 256U;
constexpr std::uint32_t GExtraImports = 8U;
constexpr std::uint32_t GExports = 256U;
constexpr std::size_t GPayloadBytes = 4096U;
constexpr std::uint64_t GMinimumPackageBytes = 512U * 1024U;
constexpr std::uint64_t GMaximumPackageBytes = 4U * 1024U * 1024U;
constexpr std::uint64_t GMaximumElapsedMilliseconds = 30000U;
constexpr std::uint64_t GMaximumResidentKiB = 128ULL * 1024ULL;

} // namespace

int main() {
    test_fixtures::PackageScaleConfig config;
    config.extra_name_count = GExtraNames;
    config.extra_import_count = GExtraImports;
    config.export_count = GExports;
    config.export_payload_bytes = GPayloadBytes;
    config.minimum_package_bytes = GMinimumPackageBytes;
    config.maximum_package_bytes = GMaximumPackageBytes;
    config.maximum_elapsed_milliseconds = GMaximumElapsedMilliseconds;
    config.maximum_resident_kib = GMaximumResidentKiB;
    config.verify_byte_identical_roundtrip = true;
    const test_fixtures::PackageScaleResult result =
        test_fixtures::run_package_scale_probe(config, "unit.package_scale");
    if (!result.passed) {
        std::fprintf(stderr, "unit.package_scale: %d check(s) failed\n", result.failures);
        return 1;
    }
    return 0;
}
