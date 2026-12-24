#include <libuasset/libuasset.h>
#include <libuasset/libuasset_data_layers.h>
#include <libuasset/libuasset_world_ownership_validation.h>
#include <libuasset/libuasset_world_partition_validation.h>
#include <libuasset/libuasset_world_validation.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "support/allocation_failure_support.h"
#include "support/allocation_sweep_case.h"
#include "support/world_allocation_fixtures.h"
#include "support/world_allocation_partition_fixtures.h"

using allocation_test::SweepResult;
using allocation_test::sweep_package_case;

using world_allocation::PackageOwner;
using world_allocation::check_zero_alloc;
using world_allocation::make_actor_member_arrays_package;
using world_allocation::make_consistency_report_package;
using world_allocation::make_level_instance_report_package;
using world_allocation::make_ofpa_external_package;
using world_allocation::make_ownership_report_package;
using world_allocation::make_world_composition_consistency_package;
using world_allocation::missing_package_probe;
using world_allocation::set_fstring;

namespace {

/**
 * Builds an ownership report fixture with a long non-SSO package path so
 * package-name allocation failures are observable during validation sweeps.
 */
PackageOwner make_long_name_ownership_report_package() {
    PackageOwner package = make_ownership_report_package();
    if (!package) {
        return PackageOwner(nullptr, lu_package_release);
    }
    if (!set_fstring(package->package.summary.package_name,
                     "/Game/Maps/WorldOwnershipValidationPackage")) {
        return PackageOwner(nullptr, lu_package_release);
    }
    return package;
}

void test_level_instance_report_exact_probes() {
    PackageOwner package = make_level_instance_report_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_level_instance_validation_report* report = nullptr;
    const lu_status validate_status =
        lu_package_validate_level_instance_guids(package.get(), &report, nullptr);
    CHECK(validate_status == LU_OK);
    if (report == nullptr) {
        return;
    }
    CHECK(lu_level_instance_validation_report_finding_count(report) > 0U);
    check_zero_alloc("lu_level_instance_validation_report_get_summary",
                     [report](lu_error* error) {
                         lu_level_instance_validation_summary summary{};
                         const lu_status status =
                             lu_level_instance_validation_report_get_summary(report, &summary,
                                                                              error);
                         CHECK(status == LU_OK);
                         return status;
                     });
    check_zero_alloc("lu_level_instance_validation_report_get_finding",
                     [report](lu_error* error) {
                         lu_level_instance_guid_finding_info finding{};
                         const lu_status status =
                             lu_level_instance_validation_report_get_finding(report, 0U, &finding,
                                                                             error);
                         CHECK(status == LU_OK);
                         return status;
                     });
    lu_level_instance_validation_report_release(report);
}

void test_ownership_report_exact_probes() {
    PackageOwner package = make_ownership_report_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_world_ownership_report* report = nullptr;
    const lu_status validate_status =
        lu_package_validate_world_ownership(package.get(), &report, nullptr);
    CHECK(validate_status == LU_OK);
    if (report == nullptr) {
        return;
    }
    CHECK(lu_world_ownership_report_finding_count(report) > 0U);
    check_zero_alloc("lu_world_ownership_report_get_summary", [report](lu_error* error) {
        lu_world_ownership_summary summary{};
        const lu_status status = lu_world_ownership_report_get_summary(report, &summary, error);
        CHECK(status == LU_OK);
        return status;
    });
    check_zero_alloc("lu_world_ownership_report_get_finding", [report](lu_error* error) {
        lu_world_ownership_finding_info finding{};
        lu_string detail{};
        const lu_status status =
            lu_world_ownership_report_get_finding(report, 0U, &finding, &detail, error);
        CHECK(status == LU_OK && detail.data != nullptr);
        lu_string_release(&detail);
        return status;
    });
    lu_world_ownership_report_release(report);
}

void test_consistency_report_exact_probes() {
    PackageOwner package = make_consistency_report_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_world_data_layers_consistency_report* report = nullptr;
    const lu_status validate_status = lu_package_validate_data_layer_membership_consistency(
        package.get(), nullptr, &report, nullptr);
    CHECK(validate_status == LU_OK);
    if (report == nullptr) {
        return;
    }
    CHECK(lu_world_data_layers_consistency_report_entry_count(report) > 0U);
    check_zero_alloc("lu_world_data_layers_consistency_report_get_info",
                     [report](lu_error* error) {
                         lu_world_data_layers_consistency_info info{};
                         const lu_status status =
                             lu_world_data_layers_consistency_report_get_info(report, &info,
                                                                              error);
                         CHECK(status == LU_OK);
                         return status;
                     });
    check_zero_alloc("lu_world_data_layers_consistency_report_get_entry",
                     [report](lu_error* error) {
                         lu_data_layer_membership_entry_info info{};
                         lu_string text{};
                         const lu_status status =
                             lu_world_data_layers_consistency_report_get_entry(report, 0U, &info,
                                                                               &text, error);
                         CHECK(status == LU_OK && text.data != nullptr);
                         lu_string_release(&text);
                         return status;
                     });
    lu_world_data_layers_consistency_report_release(report);
}

void test_ofpa_external_report_exact_probes() {
    PackageOwner package = make_ofpa_external_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_ofpa_external_package_report* report = nullptr;
    const lu_status validate_status = lu_package_validate_ofpa_external_packages(
        package.get(), nullptr, missing_package_probe, nullptr, &report, nullptr);
    CHECK(validate_status == LU_OK);
    if (report == nullptr) {
        return;
    }
    CHECK(lu_ofpa_external_package_report_missing_count(report) > 0U);
    check_zero_alloc("lu_ofpa_external_package_report_get_info", [report](lu_error* error) {
        lu_ofpa_external_package_validation_info info{};
        const lu_status status = lu_ofpa_external_package_report_get_info(report, &info, error);
        CHECK(status == LU_OK);
        return status;
    });
    check_zero_alloc("lu_ofpa_external_package_report_get_missing", [report](lu_error* error) {
        lu_ofpa_external_package_missing_info info{};
        lu_string path{};
        const lu_status status =
            lu_ofpa_external_package_report_get_missing(report, 0U, &info, &path, error);
        CHECK(status == LU_OK && path.data != nullptr);
        lu_string_release(&path);
        return status;
    });
    lu_ofpa_external_package_report_release(report);
}

void test_ownership_report_allocation_sweep() {
    PackageOwner package = make_long_name_ownership_report_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    struct OwnershipOutputs {
        lu_world_ownership_report* report = nullptr;
    };
    sweep_package_case<OwnershipOutputs>(
        "lu_package_validate_world_ownership", package.get(),
        [](const lu_package* p, OwnershipOutputs& o, lu_error* e) {
            return lu_package_validate_world_ownership(p, &o.report, e);
        },
        [](const OwnershipOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](OwnershipOutputs& o) {
            if (o.report != nullptr) {
                lu_world_ownership_report_release(o.report);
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
        lu_world_data_layers_consistency_report* report = nullptr;
    };
    sweep_package_case<ConsistencyOutputs>(
        "lu_package_validate_data_layer_membership_consistency", package.get(),
        [](const lu_package* p, ConsistencyOutputs& o, lu_error* e) {
            return lu_package_validate_data_layer_membership_consistency(p, nullptr, &o.report,
                                                                         e);
        },
        [](const ConsistencyOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.report != nullptr);
                CHECK(lu_world_data_layers_consistency_report_entry_count(o.report) > 0U);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](ConsistencyOutputs& o) {
            if (o.report != nullptr) {
                lu_world_data_layers_consistency_report_release(o.report);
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
        lu_world_composition_validation info{};
    };
    sweep_package_case<CompositionOutputs>(
        "lu_package_validate_world_composition_consistency", package.get(),
        [](const lu_package* p, CompositionOutputs& o, lu_error* e) {
            return lu_package_validate_world_composition_consistency(p, &o.info, e);
        },
        [](const CompositionOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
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
        lu_ofpa_package_validation info{};
    };
    sweep_package_case<OfpaMetadataOutputs>(
        "lu_package_validate_ofpa_package_metadata", package.get(),
        [](const lu_package* p, OfpaMetadataOutputs& o, lu_error* e) {
            return lu_package_validate_ofpa_package_metadata(p, nullptr, &o.info, e);
        },
        [](const OfpaMetadataOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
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
        lu_ofpa_external_package_report* report = nullptr;
    };
    sweep_package_case<ExternalPackageOutputs>(
        "lu_package_validate_ofpa_external_packages", package.get(),
        [](const lu_package* p, ExternalPackageOutputs& o, lu_error* e) {
            return lu_package_validate_ofpa_external_packages(
                p, nullptr, missing_package_probe, nullptr, &o.report, e);
        },
        [](const ExternalPackageOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.report != nullptr);
                if (o.report != nullptr) {
                    CHECK(lu_ofpa_external_package_report_missing_count(o.report) > 0U);
                }
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](ExternalPackageOutputs& o) {
            if (o.report != nullptr) {
                lu_ofpa_external_package_report_release(o.report);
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
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_world_validation_sweeps_tests\n");
        return 0;
    }
    return 1;
}
