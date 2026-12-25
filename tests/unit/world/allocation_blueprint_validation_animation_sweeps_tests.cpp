#include <libuasset/advanced/blueprint/animation_blueprint.h>
#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/blueprint/blueprint_validation.h>

#include <cstdint>
#include <cstring>

#include "support/allocation/allocation_blueprint_support.h"

using namespace allocation_test;
using namespace blueprint_allocation_fixture;
using namespace blueprint_allocation_test;

namespace {

struct AnimationInfoOutputs {
    lu_animation_blueprint_info info{};
};

struct TargetSkeletonOutputs {
    std::uint8_t present = 0U;
    std::int32_t ref = 0;
    lu_string path{};
};

struct ValidationOutputs {
    lu_blueprint_graph_validation* report = nullptr;
};

struct SummaryOutputs {
    lu_blueprint_validation_summary summary{};
};

struct DiagnosticOutputs {
    lu_blueprint_validation_diagnostic diagnostic{};
};

void release_validation(lu_blueprint_graph_validation* report) {
    if (report != nullptr) {
        lu_blueprint_graph_validation_release(report);
    }
}

void test_validation_sweeps(lu_package* package, const lu_blueprint_format& format) {
    sweep_case<ValidationOutputs>(
        "lu_blueprint_validate_package_graphs",
        [package, &format](ValidationOutputs& o, lu_error* e) {
            return lu_blueprint_validate_package_graphs(package, &format, nullptr, &o.report, e);
        },
        [](const ValidationOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.report != nullptr);
            }
        },
        [](ValidationOutputs& o) { release_validation(o.report); });

    lu_error error{};
    lu_blueprint_graph_validation* report = nullptr;
    CHECK(lu_blueprint_validate_package_graphs(package, &format, nullptr, &report, &error) ==
          LU_OK);
    CHECK(report != nullptr);
    if (report == nullptr) {
        return;
    }
    free_case<SummaryOutputs>(
        "lu_blueprint_graph_validation_get_summary",
        [report](SummaryOutputs& o, lu_error* e) {
            return lu_blueprint_graph_validation_get_summary(report, &o.summary, e);
        },
        [](const SummaryOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.summary.struct_size == sizeof(o.summary));
                CHECK(o.summary.blueprint_count == 4U);
                CHECK(o.summary.graph_count == 1U);
                CHECK(o.summary.node_count == 1U);
                CHECK(o.summary.diagnostic_count > 0U);
            }
        },
        [](SummaryOutputs&) {});

    free_case<DiagnosticOutputs>(
        "lu_blueprint_graph_validation_get_diagnostic",
        [report](DiagnosticOutputs& o, lu_error* e) {
            return lu_blueprint_graph_validation_get_diagnostic(report, 0U, &o.diagnostic, e);
        },
        [](const DiagnosticOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.diagnostic.struct_size == sizeof(o.diagnostic));
                CHECK(o.diagnostic.kind != 0U);
            }
        },
        [](DiagnosticOutputs&) {});
    release_validation(report);
}

void test_animation_sweeps(lu_package* package, const lu_blueprint_format& format,
                           const lu_blueprint_object* anim_object, std::uint32_t anim_export) {
    free_case<AnimationInfoOutputs>(
        "lu_animation_blueprint_get_info",
        [anim_object](AnimationInfoOutputs& o, lu_error* e) {
            return lu_animation_blueprint_get_info(anim_object, &o.info, e);
        },
        [](const AnimationInfoOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.info.struct_size == sizeof(o.info));
                CHECK(o.info.variant == LU_ANIMATION_BLUEPRINT_VARIANT_BLUEPRINT);
                CHECK(o.info.group_count == 1U);
            }
        },
        [](AnimationInfoOutputs&) {});

    sweep_case<TargetSkeletonOutputs>(
        "lu_animation_blueprint_get_target_skeleton",
        [package, anim_object](TargetSkeletonOutputs& o, lu_error* e) {
            return lu_animation_blueprint_get_target_skeleton(package, anim_object, &o.present,
                                                              &o.ref, &o.path, e);
        },
        [](const TargetSkeletonOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.present == 1U);
                CHECK(o.path.data != nullptr);
            }
        },
        [](TargetSkeletonOutputs& o) { lu_string_release(&o.path); });

    sweep_case<AnimationInfoOutputs>(
        "lu_animation_blueprint_read",
        [package, anim_export, &format](AnimationInfoOutputs& o, lu_error* e) {
            return lu_animation_blueprint_read(package, anim_export, &format, nullptr, &o.info, e);
        },
        [](const AnimationInfoOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.info.struct_size == sizeof(o.info));
                CHECK(o.info.variant == LU_ANIMATION_BLUEPRINT_VARIANT_BLUEPRINT);
            }
        },
        [](AnimationInfoOutputs&) {});
}

} // namespace

int main() {
    BlueprintSweepFixture fixture{};
    CHECK(build_fixture(fixture));
    if (fixture.package.package == nullptr) {
        std::fprintf(stderr, "%d allocation validation/animation check(s) failed\n", GFailures);
        return 1;
    }
    lu_package* package = fixture.package.package;
    test_validation_sweeps(package, fixture.format);

    lu_error error{};
    lu_blueprint_object* anim_object = nullptr;
    CHECK(lu_blueprint_decode_object(package, fixture.anim_export, &fixture.format, nullptr,
                                     &anim_object, &error) == LU_OK);
    CHECK(anim_object != nullptr);
    if (anim_object != nullptr) {
        test_animation_sweeps(package, fixture.format, anim_object, fixture.anim_export);
        lu_blueprint_object_release(anim_object);
    }
    blueprint_fixture_release_package(&fixture.package);
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_blueprint_validation_animation_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation validation/animation check(s) failed\n", GFailures);
    return 1;
}
