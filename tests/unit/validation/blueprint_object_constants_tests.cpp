// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include <cstdint>
#include <cstdio>

#include "blueprint/blueprint_object_constants.h"
#include "blueprint/blueprint_reflected.h"

namespace {

static_assert(libuasset::blueprint_reflected::object_kind::GBlueprintGeneratedClass ==
              static_cast<std::uint32_t>(UASSET_BLUEPRINT_OBJECT_BLUEPRINT_GENERATED_CLASS));
static_assert(libuasset::blueprint_reflected::object_kind::GAnimBlueprintGeneratedClass ==
              static_cast<std::uint32_t>(UASSET_BLUEPRINT_OBJECT_ANIM_BP_GENERATED_CLASS));
static_assert(libuasset::blueprint_reflected::object_kind::GWidgetBlueprintGeneratedClass ==
              static_cast<std::uint32_t>(UASSET_BLUEPRINT_OBJECT_WIDGET_BP_GENERATED_CLASS));

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

void test_generated_class_kind_parity() {
    namespace private_kind = libuasset::blueprint_reflected::object_kind;
    CHECK(private_kind::GBlueprintGeneratedClass ==
          static_cast<std::uint32_t>(UASSET_BLUEPRINT_OBJECT_BLUEPRINT_GENERATED_CLASS));
    CHECK(private_kind::GAnimBlueprintGeneratedClass ==
          static_cast<std::uint32_t>(UASSET_BLUEPRINT_OBJECT_ANIM_BP_GENERATED_CLASS));
    CHECK(private_kind::GWidgetBlueprintGeneratedClass ==
          static_cast<std::uint32_t>(UASSET_BLUEPRINT_OBJECT_WIDGET_BP_GENERATED_CLASS));
    CHECK(private_kind::blueprint_generated_class == private_kind::GBlueprintGeneratedClass);
    CHECK(private_kind::anim_bp_generated_class == private_kind::GAnimBlueprintGeneratedClass);
    CHECK(private_kind::widget_bp_generated_class == private_kind::GWidgetBlueprintGeneratedClass);
}

void test_generated_class_predicate() {
    namespace private_kind = libuasset::blueprint_reflected::object_kind;
    CHECK(private_kind::is_generated_class_kind(private_kind::GBlueprintGeneratedClass));
    CHECK(private_kind::is_generated_class_kind(private_kind::GAnimBlueprintGeneratedClass));
    CHECK(private_kind::is_generated_class_kind(private_kind::GWidgetBlueprintGeneratedClass));
    CHECK(!private_kind::is_generated_class_kind(private_kind::blueprint));
    CHECK(!private_kind::is_generated_class_kind(private_kind::user_defined_struct));
    CHECK(!private_kind::is_generated_class_kind(private_kind::ed_graph_node));
    CHECK(!private_kind::is_generated_class_kind(99U));
}

} // namespace

int main() {
    test_generated_class_kind_parity();
    test_generated_class_predicate();
    if (GFailures != 0) {
        std::fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}
