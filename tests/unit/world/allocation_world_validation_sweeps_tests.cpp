// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/data_layers.h>
#include <libuasset/advanced/world/world_ownership_validation.h>
#include <libuasset/advanced/world/world_partition_validation.h>
#include <libuasset/advanced/world/world_validation.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"
#include "support/world/world_allocation_fixtures.h"
#include "support/world/world_allocation_partition_fixtures.h"

using allocation_test::sweep_package_case;
using allocation_test::SweepResult;

using world_allocation::check_zero_alloc;
using world_allocation::make_actor_member_arrays_package;
using world_allocation::make_consistency_report_package;
using world_allocation::make_level_instance_report_package;
using world_allocation::make_ofpa_external_package;
using world_allocation::make_ownership_report_package;
using world_allocation::make_world_composition_consistency_package;
using world_allocation::missing_package_probe;
using world_allocation::PackageOwner;
using world_allocation::set_fstring;

namespace {

/**
 * Builds an ownership report fixture with a long non-SSO package path so
 * package-name allocation failures are observable during validation sweeps.
 */
PackageOwner make_long_name_ownership_report_package() {
    PackageOwner package = make_ownership_report_package();
    if (!package) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    if (!set_fstring(package->package.summary.package_name,
                     "/Game/Maps/WorldOwnershipValidationPackage")) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

void test_level_instance_report_exact_probes() {
    PackageOwner package = make_level_instance_report_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_level_instance_validation_report* report = nullptr;
    const uasset_status validate_status =
        uasset_package_validate_level_instance_guids(package.get(), &report, nullptr);
    CHECK(validate_status == UASSET_OK);
    if (report == nullptr) {
        return;
    }
    CHECK(uasset_level_instance_validation_report_finding_count(report) > 0U);
    check_zero_alloc(
        "uasset_level_instance_validation_report_get_summary", [report](uasset_error* error) {
            uasset_level_instance_validation_summary summary{};
            const uasset_status status =
                uasset_level_instance_validation_report_get_summary(report, &summary, error);
            CHECK(status == UASSET_OK);
            return status;
        });
    check_zero_alloc(
        "uasset_level_instance_validation_report_get_finding", [report](uasset_error* error) {
            uasset_level_instance_guid_finding_info finding{};
            const uasset_status status =
                uasset_level_instance_validation_report_get_finding(report, 0U, &finding, error);
            CHECK(status == UASSET_OK);
            return status;
        });
    uasset_level_instance_validation_report_release(report);
}

void test_ownership_report_exact_probes() {
    PackageOwner package = make_ownership_report_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_world_ownership_report* report = nullptr;
    const uasset_status validate_status =
        uasset_package_validate_world_ownership(package.get(), &report, nullptr);
    CHECK(validate_status == UASSET_OK);
    if (report == nullptr) {
        return;
    }
    CHECK(uasset_world_ownership_report_finding_count(report) > 0U);
    check_zero_alloc("uasset_world_ownership_report_get_summary", [report](uasset_error* error) {
        uasset_world_ownership_summary summary{};
        const uasset_status status =
            uasset_world_ownership_report_get_summary(report, &summary, error);
        CHECK(status == UASSET_OK);
        return status;
    });
    check_zero_alloc("uasset_world_ownership_report_get_finding", [report](uasset_error* error) {
        uasset_world_ownership_finding_info finding{};
        uasset_string detail{};
        const uasset_status status =
            uasset_world_ownership_report_get_finding(report, 0U, &finding, &detail, error);
        CHECK(status == UASSET_OK && detail.data != nullptr);
        uasset_string_release(&detail);
        return status;
    });
    uasset_world_ownership_report_release(report);
}

void test_consistency_report_exact_probes() {
    PackageOwner package = make_consistency_report_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_world_data_layers_consistency_report* report = nullptr;
    const uasset_status validate_status = uasset_package_validate_data_layer_membership_consistency(
        package.get(), nullptr, &report, nullptr);
    CHECK(validate_status == UASSET_OK);
    if (report == nullptr) {
        return;
    }
    CHECK(uasset_world_data_layers_consistency_report_entry_count(report) > 0U);
    check_zero_alloc(
        "uasset_world_data_layers_consistency_report_get_info", [report](uasset_error* error) {
            uasset_world_data_layers_consistency_info info{};
            const uasset_status status =
                uasset_world_data_layers_consistency_report_get_info(report, &info, error);
            CHECK(status == UASSET_OK);
            return status;
        });
    check_zero_alloc(
        "uasset_world_data_layers_consistency_report_get_entry", [report](uasset_error* error) {
            uasset_data_layer_membership_entry_info info{};
            uasset_string text{};
            const uasset_status status = uasset_world_data_layers_consistency_report_get_entry(
                report, 0U, &info, &text, error);
            CHECK(status == UASSET_OK && text.data != nullptr);
            uasset_string_release(&text);
            return status;
        });
    uasset_world_data_layers_consistency_report_release(report);
}

void test_ofpa_external_report_exact_probes() {
    PackageOwner package = make_ofpa_external_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_ofpa_external_package_report* report = nullptr;
    const uasset_status validate_status = uasset_package_validate_ofpa_external_packages(
        package.get(), nullptr, missing_package_probe, nullptr, &report, nullptr);
    CHECK(validate_status == UASSET_OK);
    if (report == nullptr) {
        return;
    }
    CHECK(uasset_ofpa_external_package_report_missing_count(report) > 0U);
    check_zero_alloc("uasset_ofpa_external_package_report_get_info", [report](uasset_error* error) {
        uasset_ofpa_external_package_validation_info info{};
        const uasset_status status =
            uasset_ofpa_external_package_report_get_info(report, &info, error);
        CHECK(status == UASSET_OK);
        return status;
    });
    check_zero_alloc(
        "uasset_ofpa_external_package_report_get_missing", [report](uasset_error* error) {
            uasset_ofpa_external_package_missing_info info{};
            uasset_string path{};
            const uasset_status status =
                uasset_ofpa_external_package_report_get_missing(report, 0U, &info, &path, error);
            CHECK(status == UASSET_OK && path.data != nullptr);
            uasset_string_release(&path);
            return status;
        });
    uasset_ofpa_external_package_report_release(report);
}

void test_ownership_report_allocation_sweep() {
    PackageOwner package = make_long_name_ownership_report_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    struct OwnershipOutputs {
        uasset_world_ownership_report* report = nullptr;
    };
    sweep_package_case<OwnershipOutputs>(
        "uasset_package_validate_world_ownership", package.get(),
        [](const uasset_package* p, OwnershipOutputs& o, uasset_error* e) {
            return uasset_package_validate_world_ownership(p, &o.report, e);
        },
        [](const OwnershipOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](OwnershipOutputs& o) {
            if (o.report != nullptr) {
                uasset_world_ownership_report_release(o.report);
            }
        });
}

void test_data_layer_membership_consistency_allocation_sweep() {
    PackageOwner package = make_actor_member_arrays_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    struct ConsistencyOutputs {
        uasset_world_data_layers_consistency_report* report = nullptr;
    };
    sweep_package_case<ConsistencyOutputs>(
        "uasset_package_validate_data_layer_membership_consistency", package.get(),
        [](const uasset_package* p, ConsistencyOutputs& o, uasset_error* e) {
            return uasset_package_validate_data_layer_membership_consistency(p, nullptr, &o.report,
                                                                             e);
        },
        [](const ConsistencyOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
                CHECK(uasset_world_data_layers_consistency_report_entry_count(o.report) > 0U);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](ConsistencyOutputs& o) {
            if (o.report != nullptr) {
                uasset_world_data_layers_consistency_report_release(o.report);
            }
        });
}

void test_world_composition_consistency_allocation_sweep() {
    PackageOwner package = make_world_composition_consistency_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    struct CompositionOutputs {
        uasset_world_composition_validation info{};
    };
    sweep_package_case<CompositionOutputs>(
        "uasset_package_validate_world_composition_consistency", package.get(),
        [](const uasset_package* p, CompositionOutputs& o, uasset_error* e) {
            return uasset_package_validate_world_composition_consistency(p, &o.info, e);
        },
        [](const CompositionOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.info.struct_size == sizeof(o.info));
                CHECK(o.info.issue_flags == 0U);
                CHECK(o.info.has_world_tile_section == 1U);
                CHECK(o.info.tile_count == 1U);
            }
        },
        [](CompositionOutputs&) {});
}

void test_ofpa_package_metadata_allocation_sweep() {
    PackageOwner package = make_long_name_ownership_report_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    struct OfpaMetadataOutputs {
        uasset_ofpa_package_validation info{};
    };
    sweep_package_case<OfpaMetadataOutputs>(
        "uasset_package_validate_ofpa_package_metadata", package.get(),
        [](const uasset_package* p, OfpaMetadataOutputs& o, uasset_error* e) {
            return uasset_package_validate_ofpa_package_metadata(p, nullptr, &o.info, e);
        },
        [](const OfpaMetadataOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.info.struct_size == sizeof(o.info));
            }
        },
        [](OfpaMetadataOutputs&) {});
}

/** Sweeps OFPA external package validation with one missing reference. */
void test_ofpa_external_packages_allocation_sweep() {
    PackageOwner package = make_ofpa_external_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    struct ExternalPackageOutputs {
        uasset_ofpa_external_package_report* report = nullptr;
    };
    sweep_package_case<ExternalPackageOutputs>(
        "uasset_package_validate_ofpa_external_packages", package.get(),
        [](const uasset_package* p, ExternalPackageOutputs& o, uasset_error* e) {
            return uasset_package_validate_ofpa_external_packages(p, nullptr, missing_package_probe,
                                                                  nullptr, &o.report, e);
        },
        [](const ExternalPackageOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
                if (o.report != nullptr) {
                    CHECK(uasset_ofpa_external_package_report_missing_count(o.report) > 0U);
                }
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](ExternalPackageOutputs& o) {
            if (o.report != nullptr) {
                uasset_ofpa_external_package_report_release(o.report);
            }
        });
}

/** Sweeps registered-context OFPA external package validation with a NULL context. */
void test_ofpa_external_packages_with_context_allocation_sweep() {
    PackageOwner package = make_ofpa_external_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    struct ExternalPackageContextOutputs {
        uasset_ofpa_external_package_report* report = nullptr;
    };
    sweep_package_case<ExternalPackageContextOutputs>(
        "uasset_package_validate_ofpa_external_packages_with_context", package.get(),
        [](const uasset_package* p, ExternalPackageContextOutputs& o, uasset_error* e) {
            return uasset_package_validate_ofpa_external_packages_with_context(p, nullptr, nullptr,
                                                                               &o.report, e);
        },
        [](const ExternalPackageContextOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
                if (o.report != nullptr) {
                    CHECK(uasset_ofpa_external_package_report_missing_count(o.report) > 0U);
                }
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](ExternalPackageContextOutputs& o) {
            if (o.report != nullptr) {
                uasset_ofpa_external_package_report_release(o.report);
            }
        });
}

} // namespace

int main() {
    test_level_instance_report_exact_probes();
    test_ownership_report_exact_probes();
    test_consistency_report_exact_probes();
    test_ofpa_external_report_exact_probes();
    test_ownership_report_allocation_sweep();
    test_data_layer_membership_consistency_allocation_sweep();
    test_world_composition_consistency_allocation_sweep();
    test_ofpa_package_metadata_allocation_sweep();
    test_ofpa_external_packages_allocation_sweep();
    test_ofpa_external_packages_with_context_allocation_sweep();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_world_validation_sweeps_tests\n");
        return 0;
    }
    return 1;
}
