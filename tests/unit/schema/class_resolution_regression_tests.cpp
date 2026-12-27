// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/schema/class_resolution.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "schema/struct_schema_resolution.h"
#include "support/schema/class_resolution_fixture.h"

namespace {

using class_res_fixture::add_class_export;
using class_res_fixture::add_export_with_flags;
using class_res_fixture::append_tag_flags;
using class_res_fixture::Bytes;
using class_res_fixture::create_package;
using class_res_fixture::ensure_name;
using class_res_fixture::FieldSpec;
using class_res_fixture::GClassDefaultObjectFlag;
using class_res_fixture::make_tagged_stream;
using class_res_fixture::NameMap;
using class_res_fixture::PackageOwner;
using class_res_fixture::TaggedStream;

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

struct SchemaOwner {
    uasset_resolved_class_schema* schema = nullptr;

    ~SchemaOwner() {
        uasset_resolved_class_schema_release(schema);
    }
};

struct DeltaOwner {
    uasset_property_delta_result* result = nullptr;

    ~DeltaOwner() {
        uasset_property_delta_result_release(result);
    }
};

bool add_tagged_export(uasset_package* package, NameMap& names, bool swapped,
                       std::int32_t class_reference, const std::string& object_name,
                       const Bytes& tags, bool cdo, std::uint32_t& out_index) {
    const TaggedStream stream = make_tagged_stream(swapped, package, names, tags, cdo);
    return add_export_with_flags(package, names, class_reference, object_name, stream.payload,
                                 stream.script_end, cdo ? GClassDefaultObjectFlag : 0U, &out_index);
}

void append_tag(Bytes& tags, bool swapped, uasset_package* package, NameMap& names,
                const std::string& field_name, std::int32_t value) {
    append_tag_flags(tags, swapped, ensure_name(package, names, field_name),
                     ensure_name(package, names, "IntProperty"), value, 0U);
}

uasset_status resolve_default_source(uasset_package* target, std::uint32_t target_export,
                                     uasset_package* source, std::uint32_t source_export,
                                     uasset_property_delta_result** out_result,
                                     uasset_error* error) {
    uasset_class_property_default_source default_source{};
    default_source.struct_size = sizeof(default_source);
    default_source.package = source;
    default_source.export_index = source_export;
    uasset_class_property_resolution_request request{};
    request.struct_size = sizeof(request);
    request.export_index = target_export;
    request.flags = UASSET_CLASS_PROPERTY_USE_DEFAULT_SOURCE;
    request.default_source = &default_source;
    return uasset_package_resolve_class_properties(target, &request, out_result, error);
}

std::int32_t first_property_int(const uasset_property_delta_result* result, uasset_error* error) {
    const uasset_property_value* value = nullptr;
    if (uasset_property_delta_result_get_value(result, 0U, &value, error) != UASSET_OK ||
        value == nullptr) {
        return 0;
    }
    uasset_value_node_info node{};
    if (uasset_property_value_get_node(value, 0U, &node, error) != UASSET_OK ||
        node.kind != UASSET_VALUE_INT32) {
        return 0;
    }
    return node.numeric.value.i32;
}

void test_default_source_schema_mismatch(bool swapped) {
    NameMap target_names;
    PackageOwner target = create_package(swapped, target_names);
    NameMap source_names;
    PackageOwner source = create_package(swapped, source_names);
    CHECK(target != nullptr && source != nullptr);
    if (!target || !source) {
        return;
    }
    std::uint32_t target_class = 0U;
    CHECK(add_class_export(target.get(), target_names, "SharedClass", 0, {FieldSpec{"TargetField"}},
                           target_class));
    std::uint32_t source_class = 0U;
    CHECK(add_class_export(source.get(), source_names, "SharedClass", 0, {FieldSpec{"SourceField"}},
                           source_class));
    std::uint32_t target_object = 0U;
    CHECK(add_tagged_export(target.get(), target_names, swapped,
                            static_cast<std::int32_t>(target_class + 1U), "Object", Bytes{}, false,
                            target_object));
    Bytes source_tags;
    append_tag(source_tags, swapped, source.get(), source_names, "SourceField", 123);
    std::uint32_t source_cdo = 0U;
    CHECK(add_tagged_export(source.get(), source_names, swapped,
                            static_cast<std::int32_t>(source_class + 1U), "DefaultCDO", source_tags,
                            true, source_cdo));

    uasset_property_delta_result* sentinel = reinterpret_cast<uasset_property_delta_result*>(1);
    uasset_error error{};
    CHECK(resolve_default_source(target.get(), target_object, source.get(), source_cdo, &sentinel,
                                 &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel == reinterpret_cast<uasset_property_delta_result*>(1));
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT && error.no_output == 1U);
    CHECK(std::strstr(error.message, "does not match") != nullptr);
}

void test_default_source_hierarchy_mismatch(bool swapped) {
    NameMap target_names;
    PackageOwner target = create_package(swapped, target_names);
    NameMap source_names;
    PackageOwner source = create_package(swapped, source_names);
    CHECK(target != nullptr && source != nullptr);
    if (!target || !source) {
        return;
    }
    std::uint32_t target_parent = 0U;
    CHECK(add_class_export(target.get(), target_names, "TargetParent", 0,
                           {FieldSpec{"TargetBaseField"}}, target_parent));
    std::uint32_t target_class = 0U;
    CHECK(add_class_export(target.get(), target_names, "SharedClass",
                           static_cast<std::int32_t>(target_parent + 1U), {FieldSpec{"ChildField"}},
                           target_class));
    std::uint32_t source_parent = 0U;
    CHECK(add_class_export(source.get(), source_names, "SourceParent", 0,
                           {FieldSpec{"SourceBaseField"}}, source_parent));
    std::uint32_t source_class = 0U;
    CHECK(add_class_export(source.get(), source_names, "SharedClass",
                           static_cast<std::int32_t>(source_parent + 1U), {FieldSpec{"ChildField"}},
                           source_class));
    std::uint32_t target_object = 0U;
    CHECK(add_tagged_export(target.get(), target_names, swapped,
                            static_cast<std::int32_t>(target_class + 1U), "Object", Bytes{}, false,
                            target_object));
    Bytes source_tags;
    append_tag(source_tags, swapped, source.get(), source_names, "SourceBaseField", 11);
    append_tag(source_tags, swapped, source.get(), source_names, "ChildField", 22);
    std::uint32_t source_cdo = 0U;
    CHECK(add_tagged_export(source.get(), source_names, swapped,
                            static_cast<std::int32_t>(source_class + 1U), "DefaultCDO", source_tags,
                            true, source_cdo));

    uasset_property_delta_result* sentinel = reinterpret_cast<uasset_property_delta_result*>(1);
    uasset_error error{};
    CHECK(resolve_default_source(target.get(), target_object, source.get(), source_cdo, &sentinel,
                                 &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel == reinterpret_cast<uasset_property_delta_result*>(1));
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT && error.no_output == 1U);
}

void test_default_source_case_variant_identity(bool swapped) {
    NameMap target_names;
    PackageOwner target = create_package(swapped, target_names);
    NameMap source_names;
    PackageOwner source = create_package(swapped, source_names);
    CHECK(target != nullptr && source != nullptr);
    if (!target || !source) {
        return;
    }
    std::uint32_t target_class = 0U;
    CHECK(add_class_export(target.get(), target_names, "SharedClass", 0, {FieldSpec{"SourceField"}},
                           target_class));
    std::uint32_t source_class = 0U;
    CHECK(add_class_export(source.get(), source_names, "sharedclass", 0, {FieldSpec{"sourcefield"}},
                           source_class));
    std::uint32_t target_object = 0U;
    CHECK(add_tagged_export(target.get(), target_names, swapped,
                            static_cast<std::int32_t>(target_class + 1U), "Object", Bytes{}, false,
                            target_object));
    Bytes source_tags;
    append_tag(source_tags, swapped, source.get(), source_names, "sourcefield", 123);
    std::uint32_t source_cdo = 0U;
    CHECK(add_tagged_export(source.get(), source_names, swapped,
                            static_cast<std::int32_t>(source_class + 1U), "DefaultCDO", source_tags,
                            true, source_cdo));

    DeltaOwner result;
    uasset_error error{};
    CHECK(resolve_default_source(target.get(), target_object, source.get(), source_cdo,
                                 &result.result, &error) == UASSET_OK);
    CHECK(result.result != nullptr);
    if (result.result != nullptr) {
        uasset_property_delta_summary summary{};
        CHECK(uasset_property_delta_result_get_summary(result.result, &summary, &error) ==
              UASSET_OK);
        CHECK(summary.present_count == 0U && summary.reconstructed_default_count == 1U &&
              summary.unresolved_count == 0U);
        CHECK(first_property_int(result.result, &error) == 123);
    }
}

void test_empty_root_object_path_rejected(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const Bytes payload = class_res_fixture::make_class_or_struct_payload(
        swapped, package.get(), names, 0, {FieldSpec{"PathField"}}, true);
    CHECK(!payload.empty());
    std::uint32_t class_index = 0U;
    CHECK(add_export_with_flags(package.get(), names, class_res_fixture::GClassImportReference, "",
                                payload, 0, 0U, &class_index));
    CHECK(class_index == 0U);
    SchemaOwner schema;
    uasset_error error{};
    CHECK(uasset_package_resolve_class_schema(
              package.get(), static_cast<std::int32_t>(class_index + 1U), nullptr, &schema.schema,
              &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(schema.schema == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE && error.no_output == 1U);
    CHECK(std::strstr(error.message, "object path") != nullptr);
}

void test_struct_resolver_rejects_class_root(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::uint32_t class_index = 0U;
    CHECK(
        add_class_export(package.get(), names, "ClassRoot", 0, {FieldSpec{"Field"}}, class_index));
    const libuasset::StructSchemaResolution resolution =
        libuasset::resolve_local_script_struct_schema(package->package,
                                                      static_cast<std::int32_t>(class_index + 1U));
    CHECK(resolution.status == libuasset::StructSchemaResolutionStatus::not_script_struct);
    CHECK(resolution.error.category == libuasset::ErrorCategory::schema_unresolved);
    CHECK(resolution.schema.nodes.empty());
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_default_source_schema_mismatch(swapped);
        test_default_source_hierarchy_mismatch(swapped);
        test_default_source_case_variant_identity(swapped);
        test_empty_root_object_path_rejected(swapped);
        test_struct_resolver_rejects_class_root(swapped);
    }
    if (GFailures == 0) {
        std::printf("[PASS] unit.class_resolution_regression\n");
        return 0;
    }
    std::fprintf(stderr, "%d class resolution regression check(s) failed\n", GFailures);
    return 1;
}
