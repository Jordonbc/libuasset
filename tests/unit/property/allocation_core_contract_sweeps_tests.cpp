// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/kismet.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/property/enum_property.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/schema/class_resolution.h>
#include <libuasset/advanced/schema/schema_registry.h>
#include <libuasset/advanced/validation/dependency_validation.h>
#include <libuasset/advanced/validation/semantic_validation.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "support/allocation/allocation_core_support.h"
#include "support/blueprint/blueprint_fixture.h"
#include "support/package/metadata_fixture.h"
#include "support/schema/class_resolution_fixture.h"

using namespace allocation_test;

namespace {

constexpr const char* kLongEnumEntryName = "AllocationFailureEnumEntryNameLong";
constexpr const char* kLongFieldTypeName = "AllocationFailureExternalFieldTypeName";
constexpr const char* kLongSoftPackagePath = "/Game/AllocationFailureSoftDependencyPackagePathLong";

using class_res_fixture::FieldSpec;
using class_res_fixture::NameMap;
using class_res_fixture::PackageOwner;

struct SchemaOwner {
    uasset_resolved_class_schema* schema = nullptr;

    ~SchemaOwner() {
        uasset_resolved_class_schema_release(schema);
    }
};

template <typename Getter>
void sweep_resolved_schema_string(const char* label, const uasset_resolved_class_schema* schema,
                                  Getter getter) {
    char sentinel = 0;
    struct StringOutputs {
        uasset_string text{};
    };
    StringOutputs initial{};
    initial.text.data = &sentinel;
    initial.text.length = 77U;
    sweep_core_operation<StringOutputs>(
        label, initial,
        [schema, getter](StringOutputs& o, uasset_error* e) -> uasset_status {
            return getter(schema, &o.text, e);
        },
        [&sentinel](StringOutputs& o) {
            if (o.text.data != &sentinel) {
                uasset_string_release(&o.text);
            }
        });
}

void sweep_enum_resolution() {
    const uasset_enum_member members[2] = {
        {"AllocationFailureEnumMemberAlpha", 1},
        {"AllocationFailureEnumMemberBeta", 2},
    };
    uasset_enum_schema schema{};
    schema.struct_size = static_cast<std::uint32_t>(sizeof(schema));
    schema.members = members;
    schema.member_count = 2U;
    schema.underlying_width = 4U;
    struct ResolutionOutputs {
        uasset_enum_resolved_value value{};
    };
    ResolutionOutputs initial{};
    std::memset(&initial.value, 0x5A, sizeof(initial.value));
    sweep_core_operation<ResolutionOutputs>(
        "uasset_enum_resolve_name", initial,
        [&schema](ResolutionOutputs& o, uasset_error* e) -> uasset_status {
            return uasset_enum_resolve_name(kLongEnumEntryName, &schema, &o.value, e);
        },
        [](ResolutionOutputs&) {});
}

void sweep_schema_registry_fields() {
    sweep_core_pointer(
        "uasset_schema_registry_create",
        [](uasset_error* error) { return uasset_schema_registry_create(error); },
        [](uasset_schema_registry* registry) { uasset_schema_registry_release(registry); });
    uasset_schema_field_registration registration{};
    registration.struct_size = static_cast<std::uint32_t>(sizeof(registration));
    registration.extra_count = 0U;
    registration.field_type_name = kLongFieldTypeName;
    registration.extras = nullptr;
    sweep_core_resource_status<uasset_schema_registry*>(
        "uasset_schema_registry_register_field",
        []() { return uasset_schema_registry_create(nullptr); },
        [](uasset_schema_registry* registry) { uasset_schema_registry_release(registry); },
        [&registration](uasset_schema_registry* registry, uasset_error* error) {
            return uasset_schema_registry_register_field(registry, &registration, error);
        });
}

void build_function_payload(blueprint_fixture_buf* payload, uint32_t script_size, const char* code,
                            size_t code_size, std::int64_t* script_end) {
    blueprint_fixture_put_u8(payload, 0U);
    blueprint_fixture_put_terminator(payload);
    *script_end = static_cast<std::int64_t>(payload->size);
    blueprint_fixture_put_bool32(payload, 0);
    blueprint_fixture_put_i32(payload, 0);
    blueprint_fixture_put_i32(payload, 0);
    blueprint_fixture_put_i32(payload, 0);
    blueprint_fixture_put_u32(payload, script_size);
    blueprint_fixture_put_u32(payload, static_cast<std::uint32_t>(code_size));
    blueprint_fixture_put_bytes(payload, code, code_size);
    blueprint_fixture_put_u32(payload, 0U);
    blueprint_fixture_put_i32(payload, 0);
    blueprint_fixture_put_i32(payload, 0);
}

void sweep_kismet_bytecode() {
    blueprint_fixture_pkg fixture;
    CHECK(blueprint_fixture_setup_package(&fixture));
    if (fixture.package == nullptr) {
        return;
    }
    const std::uint32_t function_name = blueprint_fixture_tag_name(&fixture, "Function");
    const std::int32_t function_ref = blueprint_fixture_add_import(
        fixture.package, fixture.n_core, fixture.n_class, function_name, fixture.core_top_ref);
    CHECK(function_ref != 0);
    blueprint_fixture_buf payload{};
    std::int64_t script_end = 0;
    build_function_payload(&payload, 5U, "ABC", 3U, &script_end);
    CHECK(blueprint_fixture_add_export(&fixture, function_ref,
                                       blueprint_fixture_tag_name(&fixture, "FuncA"), payload.data,
                                       payload.size, script_end, 0U) == 0);
    struct KismetOutputs {
        uasset_kismet_bytecode* bytecode = nullptr;
    };
    sweep_core_operation<KismetOutputs>(
        "uasset_kismet_decode_bytecode", KismetOutputs{},
        [&fixture](KismetOutputs& o, uasset_error* e) -> uasset_status {
            return uasset_kismet_decode_bytecode(fixture.package, 0U, &o.bytecode, e);
        },
        [](KismetOutputs& o) { uasset_kismet_bytecode_release(o.bytecode); });
    blueprint_fixture_release_package(&fixture);
}

void sweep_resolved_class_schema_getters() {
    NameMap names;
    PackageOwner package = class_res_fixture::create_package(false, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::uint32_t struct_index = 0U;
    CHECK(class_res_fixture::add_class_export(
        package.get(), names, "AllocationFailureChildStruct", 0,
        {FieldSpec{"AllocationFailureNestedFieldName", "IntProperty"}}, struct_index, false));
    FieldSpec struct_field;
    struct_field.name = "AllocationFailureStructFieldName";
    struct_field.type_name = "StructProperty";
    struct_field.struct_reference = static_cast<std::int32_t>(struct_index + 1U);
    struct_field.has_struct_reference = true;
    struct_field.element_size = class_res_fixture::GStructElementSize;
    FieldSpec long_field;
    long_field.name = "AllocationFailureRootFieldNameLong";
    long_field.type_name = "MulticastSparseDelegateProperty";
    long_field.struct_reference = static_cast<std::int32_t>(struct_index + 1U);
    long_field.has_struct_reference = true;
    std::uint32_t class_index = 0U;
    CHECK(class_res_fixture::add_class_export(package.get(), names, "AllocationFailureOwnerClass",
                                              0, {long_field, struct_field}, class_index));
    SchemaOwner owner;
    uasset_error error{};
    const uasset_status resolve_status = uasset_package_resolve_class_schema(
        package.get(), static_cast<std::int32_t>(class_index + 1U), nullptr, &owner.schema, &error);
    if (resolve_status != UASSET_OK) {
        std::fprintf(stderr, "resolve failed: %d %s %s\n", static_cast<int>(resolve_status),
                     error.section, error.message);
    }
    CHECK(resolve_status == UASSET_OK);
    if (owner.schema == nullptr) {
        return;
    }
    sweep_resolved_schema_string(
        "uasset_resolved_class_schema_get_field_name", owner.schema,
        [](const uasset_resolved_class_schema* schema, uasset_string* out, uasset_error* e) {
            return uasset_resolved_class_schema_get_field_name(schema, 0U, out, e);
        });
    sweep_resolved_schema_string(
        "uasset_resolved_class_schema_get_field_root_type", owner.schema,
        [](const uasset_resolved_class_schema* schema, uasset_string* out, uasset_error* e) {
            return uasset_resolved_class_schema_get_field_root_type(schema, 0U, out, e);
        });
    sweep_resolved_schema_string(
        "uasset_resolved_class_schema_get_nested_struct_field_name", owner.schema,
        [](const uasset_resolved_class_schema* schema, uasset_string* out, uasset_error* e) {
            return uasset_resolved_class_schema_get_nested_struct_field_name(schema, 0U, 0U, out,
                                                                             e);
        });
    std::uint32_t long_node = 0U;
    const std::uint32_t node_count = uasset_resolved_class_schema_schema_node_count(owner.schema);
    for (std::uint32_t index = 0U; index < node_count; ++index) {
        uasset_string name{};
        if (uasset_resolved_class_schema_get_schema_node_name(owner.schema, index, &name,
                                                              nullptr) == UASSET_OK &&
            name.length > 15U) {
            long_node = index;
            uasset_string_release(&name);
            break;
        }
        uasset_string_release(&name);
    }
    sweep_resolved_schema_string("uasset_resolved_class_schema_get_schema_node_name", owner.schema,
                                 [long_node](const uasset_resolved_class_schema* schema,
                                             uasset_string* out, uasset_error* e) {
                                     return uasset_resolved_class_schema_get_schema_node_name(
                                         schema, long_node, out, e);
                                 });
    sweep_resolved_schema_string("uasset_resolved_class_schema_get_schema_node_type", owner.schema,
                                 [long_node](const uasset_resolved_class_schema* schema,
                                             uasset_string* out, uasset_error* e) {
                                     return uasset_resolved_class_schema_get_schema_node_type(
                                         schema, long_node, out, e);
                                 });
}

void sweep_semantic_report_get() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.metadata.object_entries.clear();
    package->package.metadata.root_entries.clear();
    uasset_semantic_validation_report* report = nullptr;
    CHECK(uasset_package_validate_semantic_consistency(package, &report, &error) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        CHECK(uasset_semantic_validation_report_count(report) >= 1U);
        struct SemanticOutputs {
            uasset_severity severity = UASSET_SEVERITY_INFO;
            uasset_string section{};
            uasset_string message{};
        };
        sweep_core_operation<SemanticOutputs>(
            "uasset_semantic_validation_report_get", SemanticOutputs{},
            [report](SemanticOutputs& o, uasset_error* e) -> uasset_status {
                return uasset_semantic_validation_report_get(report, 0U, &o.severity, &o.section,
                                                             &o.message, e);
            },
            [](SemanticOutputs& o) {
                uasset_string_release(&o.section);
                uasset_string_release(&o.message);
            });
        uasset_semantic_validation_report_release(report);
    }
    uasset_package_release(package);
}

void sweep_soft_dependency_report_get() {
    CorePackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::uint32_t name_index = 0U;
    CHECK(uasset_package_add_name(package.get(), kLongSoftPackagePath, &name_index, nullptr) ==
          UASSET_OK);
    libuasset::NameRef reference;
    reference.index = static_cast<std::int32_t>(name_index);
    reference.number = 0;
    package->package.soft_package_references.present = true;
    package->package.soft_package_references.references.push_back(reference);
    uasset_soft_dependency_report* report = nullptr;
    uasset_error error{};
    CHECK(uasset_package_validate_soft_dependencies(package.get(), &report, &error) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        CHECK(uasset_soft_dependency_report_count(report) >= 1U);
        struct SoftOutputs {
            uasset_soft_dependency_finding_info info{};
            uasset_string package_name{};
            uasset_string detail{};
        };
        sweep_core_operation<SoftOutputs>(
            "uasset_soft_dependency_report_get", SoftOutputs{},
            [report](SoftOutputs& o, uasset_error* e) -> uasset_status {
                return uasset_soft_dependency_report_get(report, 0U, &o.info, &o.package_name,
                                                         &o.detail, e);
            },
            [](SoftOutputs& o) {
                uasset_string_release(&o.package_name);
                uasset_string_release(&o.detail);
            });
        uasset_soft_dependency_report_release(report);
    }
}

} // namespace

int main() {
    sweep_enum_resolution();
    sweep_schema_registry_fields();
    sweep_kismet_bytecode();
    sweep_resolved_class_schema_getters();
    sweep_semantic_report_get();
    sweep_soft_dependency_report_get();
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_core_contract_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation core contract check(s) failed\n", GFailures);
    return 1;
}
