// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/schema/class_resolution.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/schema/class_resolution_fixture.h"

namespace {

using class_res_fixture::add_class_export;
using class_res_fixture::add_export_with_flags;
using class_res_fixture::add_object_import;
using class_res_fixture::Bytes;
using class_res_fixture::ContextOwner;
using class_res_fixture::create_package;
using class_res_fixture::ensure_name;
using class_res_fixture::FieldSpec;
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

struct DeltaOwner {
    uasset_property_delta_result* result = nullptr;
    ~DeltaOwner() {
        uasset_property_delta_result_release(result);
    }
};

Bytes int_bytes(std::int32_t value, bool swapped) {
    Bytes bytes;
    external_schema_fixture::put_i32(bytes, value, swapped);
    return bytes;
}

Bytes build_tags(bool swapped, uasset_package* package, NameMap& names,
                 const std::vector<std::pair<std::string, std::int32_t>>& values,
                 std::int32_t skipped_field = -1) {
    const std::uint32_t int_type = ensure_name(package, names, "IntProperty");
    Bytes tags;
    for (std::size_t index = 0U; index < values.size(); ++index) {
        const std::uint32_t name = ensure_name(package, names, values[index].first);
        if (static_cast<std::int32_t>(index) == skipped_field) {
            class_res_fixture::append_tag_flags(tags, swapped, name, int_type, 0, 0x20U);
        } else {
            class_res_fixture::append_tag_flags(tags, swapped, name, int_type, values[index].second,
                                                0U);
        }
    }
    return tags;
}

bool add_object_export(uasset_package* package, NameMap& names, std::int32_t class_reference,
                       const std::string& object_name, const TaggedStream& stream, bool cdo,
                       std::uint32_t& out_index) {
    return add_export_with_flags(package, names, class_reference, object_name, stream.payload,
                                 stream.script_end,
                                 cdo ? class_res_fixture::GClassDefaultObjectFlag : 0U, &out_index);
}

std::int32_t property_int(const uasset_property_delta_result* result, std::uint32_t field,
                          uasset_error* error) {
    const uasset_property_value* value = nullptr;
    if (uasset_property_delta_result_get_value(result, field, &value, error) != UASSET_OK ||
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

void test_automatic_and_cdo(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::uint32_t base_index = 0U;
    std::uint32_t derived_index = 0U;
    CHECK(add_class_export(package.get(), names, "BaseClass", 0,
                           {FieldSpec{"BaseInt", "IntProperty"}}, base_index));
    CHECK(add_class_export(package.get(), names, "DerivedClass",
                           static_cast<std::int32_t>(base_index + 1U),
                           {FieldSpec{"ChildInt", "IntProperty"}}, derived_index));
    const Bytes tags =
        build_tags(swapped, package.get(), names, {{"BaseInt", 11}, {"ChildInt", 22}});
    const TaggedStream stream =
        class_res_fixture::make_tagged_stream(swapped, package.get(), names, tags, false);
    std::uint32_t object_index = 0U;
    CHECK(add_object_export(package.get(), names, static_cast<std::int32_t>(derived_index + 1U),
                            "Object", stream, false, object_index));

    uasset_class_property_resolution_request request{};
    request.struct_size = sizeof(request);
    request.export_index = object_index;
    DeltaOwner result;
    uasset_error error{};
    CHECK(uasset_package_resolve_class_properties(package.get(), &request, &result.result,
                                                  &error) == UASSET_OK);
    CHECK(result.result != nullptr);
    if (result.result) {
        uasset_property_delta_summary summary{};
        CHECK(uasset_property_delta_result_get_summary(result.result, &summary, &error) ==
              UASSET_OK);
        CHECK(summary.field_count == 2U && summary.present_count == 2U &&
              summary.unresolved_count == 0U && summary.export_index == object_index &&
              summary.has_script_block == 1U);
        CHECK(property_int(result.result, 0U, &error) == 11);
        CHECK(property_int(result.result, 1U, &error) == 22);
        uasset_property_delta_field_result field{};
        CHECK(uasset_property_delta_result_get_field(result.result, 1U, &field, &error) ==
              UASSET_OK);
        CHECK((field.flags & UASSET_PROPERTY_DELTA_PRESENT) != 0U &&
              field.has_schema_identity == 1U);
    }

    /* Explicit class reference override selects a different class. */
    const TaggedStream override_stream =
        class_res_fixture::make_tagged_stream(swapped, package.get(), names, tags, false);
    std::uint32_t override_index = 0U;
    CHECK(add_object_export(package.get(), names, static_cast<std::int32_t>(base_index + 1U),
                            "OverrideObject", override_stream, false, override_index));
    uasset_class_property_resolution_request override_request{};
    override_request.struct_size = sizeof(override_request);
    override_request.export_index = override_index;
    override_request.flags = UASSET_CLASS_PROPERTY_USE_CLASS_REFERENCE;
    override_request.class_reference = static_cast<std::int32_t>(derived_index + 1U);
    DeltaOwner override_result;
    CHECK(uasset_package_resolve_class_properties(package.get(), &override_request,
                                                  &override_result.result, &error) == UASSET_OK);
    if (override_result.result) {
        uasset_property_delta_summary summary{};
        CHECK(uasset_property_delta_result_get_summary(override_result.result, &summary, &error) ==
              UASSET_OK);
        CHECK(summary.field_count == 2U && summary.present_count == 2U);
    }

    /* CDO export framing uses the documented CDO object payload semantics. */
    const TaggedStream cdo_stream =
        class_res_fixture::make_tagged_stream(swapped, package.get(), names, tags, true);
    std::uint32_t cdo_index = 0U;
    CHECK(add_object_export(package.get(), names, static_cast<std::int32_t>(derived_index + 1U),
                            "DerivedCDO", cdo_stream, true, cdo_index));
    uasset_class_property_resolution_request cdo_request{};
    cdo_request.struct_size = sizeof(cdo_request);
    cdo_request.export_index = cdo_index;
    cdo_request.flags = UASSET_CLASS_PROPERTY_CDO_EXPORT;
    DeltaOwner cdo_result;
    CHECK(uasset_package_resolve_class_properties(package.get(), &cdo_request, &cdo_result.result,
                                                  &error) == UASSET_OK);
    if (cdo_result.result) {
        uasset_property_delta_summary summary{};
        CHECK(uasset_property_delta_result_get_summary(cdo_result.result, &summary, &error) ==
              UASSET_OK);
        CHECK(summary.present_count == 2U);
    }
    uasset_class_property_resolution_request wrong_cdo = cdo_request;
    wrong_cdo.export_index = object_index;
    DeltaOwner wrong_cdo_result;
    CHECK(uasset_package_resolve_class_properties(package.get(), &wrong_cdo,
                                                  &wrong_cdo_result.result,
                                                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
}

void test_external_field_name_matching(bool swapped) {
    NameMap external_names;
    PackageOwner external = create_package(swapped, external_names);
    CHECK(external != nullptr);
    if (!external) {
        return;
    }
    ensure_name(external.get(), external_names, "ExternalDummyNameA");
    ensure_name(external.get(), external_names, "ExternalDummyNameB");
    std::uint32_t external_base_index = 0U;
    CHECK(add_class_export(external.get(), external_names, "ExtClass", 0,
                           {FieldSpec{"ExtField", "IntProperty"}}, external_base_index));
    ContextOwner context_owner;
    uasset_error error{};
    CHECK(uasset_external_schema_context_create(nullptr, &context_owner.context, &error) ==
          UASSET_OK);
    CHECK(uasset_external_schema_context_add_package(context_owner.context, "/Game/Ext",
                                                     external.get(), &error) == UASSET_OK);

    NameMap local_names;
    PackageOwner local = create_package(swapped, local_names);
    CHECK(local != nullptr);
    if (!local) {
        return;
    }
    ensure_name(local.get(), local_names, "LocalDummyNameA");
    std::int32_t imported_base = 0;
    CHECK(
        add_object_import(local.get(), local_names, "/Game/Ext", "ExtClass", false, imported_base));
    std::uint32_t derived_index = 0U;
    CHECK(add_class_export(local.get(), local_names, "LocalClass", imported_base,
                           {FieldSpec{"LocalField", "IntProperty"}}, derived_index));
    const Bytes tags =
        build_tags(swapped, local.get(), local_names, {{"ExtField", 55}, {"LocalField", 66}});
    const TaggedStream stream =
        class_res_fixture::make_tagged_stream(swapped, local.get(), local_names, tags, false);
    std::uint32_t object_index = 0U;
    CHECK(add_object_export(local.get(), local_names, static_cast<std::int32_t>(derived_index + 1U),
                            "Object", stream, false, object_index));
    uasset_class_property_resolution_request request{};
    request.struct_size = sizeof(request);
    request.export_index = object_index;
    request.context = context_owner.context;
    DeltaOwner result;
    CHECK(uasset_package_resolve_class_properties(local.get(), &request, &result.result, &error) ==
          UASSET_OK);
    if (result.result) {
        uasset_property_delta_summary summary{};
        CHECK(uasset_property_delta_result_get_summary(result.result, &summary, &error) ==
              UASSET_OK);
        CHECK(summary.field_count == 2U && summary.present_count == 2U);
        CHECK(property_int(result.result, 0U, &error) == 55);
        CHECK(property_int(result.result, 1U, &error) == 66);
    }

    request.context = nullptr;
    uasset_property_delta_result* unchanged = reinterpret_cast<uasset_property_delta_result*>(1);
    CHECK(uasset_package_resolve_class_properties(local.get(), &request, &unchanged, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(unchanged == reinterpret_cast<uasset_property_delta_result*>(1) && error.no_output == 1U);
}

void test_defaults_and_skipped(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::uint32_t class_index = 0U;
    CHECK(add_class_export(package.get(), names, "DefaultClass", 0,
                           {FieldSpec{"Present", "IntProperty"},
                            FieldSpec{"OmittedWithDefault", "IntProperty"},
                            FieldSpec{"OmittedNoDefault", "IntProperty"},
                            FieldSpec{"SkippedWithDefault", "IntProperty"}},
                           class_index));
    const Bytes tags =
        build_tags(swapped, package.get(), names, {{"Present", 1}, {"SkippedWithDefault", 0}}, 1);
    const TaggedStream stream =
        class_res_fixture::make_tagged_stream(swapped, package.get(), names, tags, false);
    std::uint32_t object_index = 0U;
    CHECK(add_object_export(package.get(), names, static_cast<std::int32_t>(class_index + 1U),
                            "Object", stream, false, object_index));
    const Bytes default_one = int_bytes(77, swapped);
    const Bytes default_skipped = int_bytes(88, swapped);
    uasset_class_property_field_override overrides[2]{};
    overrides[0].struct_size = sizeof(overrides[0]);
    overrides[0].flags = UASSET_CLASS_PROPERTY_FIELD_HAS_DEFAULT_VALUE;
    overrides[0].field_index = 1U;
    overrides[0].default_value = default_one.data();
    overrides[0].default_value_size = default_one.size();
    overrides[1].struct_size = sizeof(overrides[1]);
    overrides[1].flags = UASSET_CLASS_PROPERTY_FIELD_HAS_DEFAULT_VALUE;
    overrides[1].field_index = 3U;
    overrides[1].default_value = default_skipped.data();
    overrides[1].default_value_size = default_skipped.size();

    uasset_class_property_resolution_request request{};
    request.struct_size = sizeof(request);
    request.export_index = object_index;
    request.field_override_count = 2U;
    request.field_overrides = overrides;
    DeltaOwner result;
    uasset_error error{};
    CHECK(uasset_package_resolve_class_properties(package.get(), &request, &result.result,
                                                  &error) == UASSET_OK);
    if (result.result) {
        uasset_property_delta_summary summary{};
        CHECK(uasset_property_delta_result_get_summary(result.result, &summary, &error) ==
              UASSET_OK);
        CHECK(summary.field_count == 4U && summary.present_count == 1U &&
              summary.reconstructed_default_count == 2U && summary.unresolved_count == 1U &&
              summary.skipped_tag_count == 1U);
        uasset_property_delta_field_result field{};
        CHECK(uasset_property_delta_result_get_field(result.result, 0U, &field, &error) ==
                  UASSET_OK &&
              (field.flags & UASSET_PROPERTY_DELTA_PRESENT) != 0U);
        CHECK(uasset_property_delta_result_get_field(result.result, 1U, &field, &error) ==
                  UASSET_OK &&
              (field.flags & UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED) != 0U);
        CHECK(uasset_property_delta_result_get_field(result.result, 2U, &field, &error) ==
                  UASSET_OK &&
              (field.flags & UASSET_PROPERTY_DELTA_UNRESOLVED) != 0U);
        CHECK(uasset_property_delta_result_get_field(result.result, 3U, &field, &error) ==
                  UASSET_OK &&
              (field.flags & UASSET_PROPERTY_DELTA_SKIPPED_SERIALIZE) != 0U &&
              (field.flags & UASSET_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED) != 0U);
        CHECK(property_int(result.result, 0U, &error) == 1);
        CHECK(property_int(result.result, 1U, &error) == 77);
        CHECK(property_int(result.result, 3U, &error) == 88);
        const uasset_property_value* missing = nullptr;
        CHECK(uasset_property_delta_result_get_value(result.result, 2U, &missing, &error) ==
                  UASSET_OK &&
              missing == nullptr);
    }

    /* A skipped tag without supplied defaults is rejected. */
    const Bytes skipped_only =
        build_tags(swapped, package.get(), names, {{"SkippedWithDefault", 0}}, 0);
    const TaggedStream skipped_stream =
        class_res_fixture::make_tagged_stream(swapped, package.get(), names, skipped_only, false);
    std::uint32_t skipped_index = 0U;
    CHECK(add_object_export(package.get(), names, static_cast<std::int32_t>(class_index + 1U),
                            "SkippedObject", skipped_stream, false, skipped_index));
    request.export_index = skipped_index;
    request.field_override_count = 0U;
    request.field_overrides = nullptr;
    uasset_property_delta_result* unchanged = reinterpret_cast<uasset_property_delta_result*>(1);
    CHECK(uasset_package_resolve_class_properties(package.get(), &request, &unchanged, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(unchanged == reinterpret_cast<uasset_property_delta_result*>(1) && error.no_output == 1U);
}

void test_default_source(bool swapped) {
    NameMap target_names;
    PackageOwner target = create_package(swapped, target_names);
    NameMap source_names;
    PackageOwner source = create_package(swapped, source_names);
    CHECK(target != nullptr && source != nullptr);
    if (!target || !source) {
        return;
    }
    ensure_name(source.get(), source_names, "SourceDummyName");
    std::uint32_t class_index = 0U;
    CHECK(add_class_export(target.get(), target_names, "SourceClass", 0,
                           {FieldSpec{"SourceField", "IntProperty"}}, class_index));
    std::uint32_t source_class_index = 0U;
    CHECK(add_class_export(source.get(), source_names, "SourceClass", 0,
                           {FieldSpec{"SourceField", "IntProperty"}}, source_class_index));
    const Bytes empty_tags;
    const TaggedStream target_stream = class_res_fixture::make_tagged_stream(
        swapped, target.get(), target_names, empty_tags, false);
    std::uint32_t object_index = 0U;
    CHECK(add_object_export(target.get(), target_names, static_cast<std::int32_t>(class_index + 1U),
                            "Object", target_stream, false, object_index));
    const Bytes source_tags =
        build_tags(swapped, source.get(), source_names, {{"SourceField", 123}});
    const TaggedStream source_stream = class_res_fixture::make_tagged_stream(
        swapped, source.get(), source_names, source_tags, true);
    std::uint32_t source_export = 0U;
    CHECK(add_object_export(source.get(), source_names,
                            static_cast<std::int32_t>(source_class_index + 1U), "DefaultCDO",
                            source_stream, true, source_export));

    uasset_class_property_default_source default_source{};
    default_source.struct_size = sizeof(default_source);
    default_source.package = source.get();
    default_source.export_index = source_export;
    uasset_class_property_resolution_request request{};
    request.struct_size = sizeof(request);
    request.export_index = object_index;
    request.flags = UASSET_CLASS_PROPERTY_USE_DEFAULT_SOURCE;
    request.default_source = &default_source;
    DeltaOwner result;
    uasset_error error{};
    CHECK(uasset_package_resolve_class_properties(target.get(), &request, &result.result, &error) ==
          UASSET_OK);
    if (result.result) {
        uasset_property_delta_summary summary{};
        CHECK(uasset_property_delta_result_get_summary(result.result, &summary, &error) ==
              UASSET_OK);
        CHECK(summary.present_count == 0U && summary.reconstructed_default_count == 1U &&
              summary.unresolved_count == 0U);
        CHECK(property_int(result.result, 0U, &error) == 123);
    }
}

void test_default_source_endian_mismatch(bool target_swapped, bool source_swapped) {
    NameMap target_names;
    PackageOwner target = create_package(target_swapped, target_names);
    NameMap source_names;
    PackageOwner source = create_package(source_swapped, source_names);
    CHECK(target != nullptr && source != nullptr);
    if (!target || !source) {
        return;
    }
    ensure_name(source.get(), source_names, "SourceDummyName");
    std::uint32_t class_index = 0U;
    CHECK(add_class_export(target.get(), target_names, "MismatchClass", 0,
                           {FieldSpec{"MismatchField", "IntProperty"}}, class_index));
    std::uint32_t source_class_index = 0U;
    CHECK(add_class_export(source.get(), source_names, "MismatchClass", 0,
                           {FieldSpec{"MismatchField", "IntProperty"}}, source_class_index));
    const Bytes empty_tags;
    const TaggedStream target_stream = class_res_fixture::make_tagged_stream(
        target_swapped, target.get(), target_names, empty_tags, false);
    std::uint32_t object_index = 0U;
    CHECK(add_object_export(target.get(), target_names, static_cast<std::int32_t>(class_index + 1U),
                            "Object", target_stream, false, object_index));
    const Bytes source_tags =
        build_tags(source_swapped, source.get(), source_names, {{"MismatchField", 123}});
    const TaggedStream source_stream = class_res_fixture::make_tagged_stream(
        source_swapped, source.get(), source_names, source_tags, true);
    std::uint32_t source_export = 0U;
    CHECK(add_object_export(source.get(), source_names,
                            static_cast<std::int32_t>(source_class_index + 1U), "DefaultCDO",
                            source_stream, true, source_export));

    uasset_class_property_default_source default_source{};
    default_source.struct_size = sizeof(default_source);
    default_source.package = source.get();
    default_source.export_index = source_export;
    uasset_class_property_resolution_request request{};
    request.struct_size = sizeof(request);
    request.export_index = object_index;
    request.flags = UASSET_CLASS_PROPERTY_USE_DEFAULT_SOURCE;
    request.default_source = &default_source;
    uasset_property_delta_result* sentinel = reinterpret_cast<uasset_property_delta_result*>(1);
    uasset_error error{};
    CHECK(uasset_package_resolve_class_properties(target.get(), &request, &sentinel, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(sentinel == reinterpret_cast<uasset_property_delta_result*>(1));
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_OPERATION && error.no_output != 0U &&
          std::strcmp(error.category, "unsupported-operation") == 0);
}

enum class DefaultSourceRejection {
    file_version_mismatch,
    custom_version_mismatch,
    class_mismatch
};

void test_default_source_rejection(bool swapped, DefaultSourceRejection scenario) {
    NameMap target_names;
    PackageOwner target = create_package(swapped, target_names);
    NameMap source_names;
    PackageOwner source = create_package(swapped, source_names);
    CHECK(target != nullptr && source != nullptr);
    if (!target || !source) {
        return;
    }
    if (scenario == DefaultSourceRejection::file_version_mismatch) {
        source->package.summary.versions.licensee += 1;
    } else if (scenario == DefaultSourceRejection::custom_version_mismatch) {
        CHECK(!source->package.summary.custom_versions.entries().empty());
        if (!source->package.summary.custom_versions.entries().empty()) {
            source->package.summary.custom_versions.entries()[0].version -= 1;
        }
    }
    ensure_name(source.get(), source_names, "SourceDummyName");
    const std::string target_class =
        scenario == DefaultSourceRejection::class_mismatch ? "TargetClass" : "VersionClass";
    const std::string source_class =
        scenario == DefaultSourceRejection::class_mismatch ? "OtherClass" : target_class;
    std::uint32_t class_index = 0U;
    CHECK(add_class_export(target.get(), target_names, target_class, 0,
                           {FieldSpec{"SourceField", "IntProperty"}}, class_index));
    std::uint32_t source_class_index = 0U;
    CHECK(add_class_export(source.get(), source_names, source_class, 0,
                           {FieldSpec{"SourceField", "IntProperty"}}, source_class_index));
    const Bytes empty_tags;
    const TaggedStream target_stream = class_res_fixture::make_tagged_stream(
        swapped, target.get(), target_names, empty_tags, false);
    std::uint32_t object_index = 0U;
    CHECK(add_object_export(target.get(), target_names, static_cast<std::int32_t>(class_index + 1U),
                            "Object", target_stream, false, object_index));
    const Bytes source_tags =
        build_tags(swapped, source.get(), source_names, {{"SourceField", 123}});
    const TaggedStream source_stream = class_res_fixture::make_tagged_stream(
        swapped, source.get(), source_names, source_tags, true);
    std::uint32_t source_export = 0U;
    CHECK(add_object_export(source.get(), source_names,
                            static_cast<std::int32_t>(source_class_index + 1U), "DefaultCDO",
                            source_stream, true, source_export));

    uasset_class_property_default_source default_source{};
    default_source.struct_size = sizeof(default_source);
    default_source.package = source.get();
    default_source.export_index = source_export;
    uasset_class_property_resolution_request request{};
    request.struct_size = sizeof(request);
    request.export_index = object_index;
    request.flags = UASSET_CLASS_PROPERTY_USE_DEFAULT_SOURCE;
    request.default_source = &default_source;
    uasset_property_delta_result* sentinel = reinterpret_cast<uasset_property_delta_result*>(1);
    uasset_error error{};
    const uasset_status expected = scenario == DefaultSourceRejection::class_mismatch
                                       ? UASSET_ERROR_INVALID_ARGUMENT
                                       : UASSET_ERROR_UNSUPPORTED_OPERATION;
    CHECK(uasset_package_resolve_class_properties(target.get(), &request, &sentinel, &error) ==
          expected);
    CHECK(sentinel == reinterpret_cast<uasset_property_delta_result*>(1));
    CHECK(error.code == expected && error.no_output != 0U);
    if (scenario == DefaultSourceRejection::class_mismatch) {
        CHECK(std::strstr(error.message, "does not match") != nullptr);
    } else {
        CHECK(std::strstr(error.message, "versions") != nullptr);
    }
}

void test_filter_policy_and_classification(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    FieldSpec transient{"TransientField", "IntProperty"};
    transient.property_flags = 0x1U;
    FieldSpec editor{"EditorField", "IntProperty"};
    editor.property_flags = 0x2U;
    FieldSpec deprecated{"DeprecatedField", "IntProperty"};
    deprecated.property_flags = 0x4U;
    std::uint32_t class_index = 0U;
    CHECK(add_class_export(package.get(), names, "FlagClass", 0, {transient, editor, deprecated},
                           class_index));
    const Bytes tags =
        build_tags(swapped, package.get(), names,
                   {{"TransientField", 1}, {"EditorField", 2}, {"DeprecatedField", 3}});
    const TaggedStream stream =
        class_res_fixture::make_tagged_stream(swapped, package.get(), names, tags, false);
    std::uint32_t object_index = 0U;
    CHECK(add_object_export(package.get(), names, static_cast<std::int32_t>(class_index + 1U),
                            "Object", stream, false, object_index));
    uasset_property_delta_flag_policy policy{};
    policy.struct_size = sizeof(policy);
    policy.transient_mask = 0x1U;
    policy.editor_only_mask = 0x2U;
    policy.deprecated_mask = 0x4U;
    uasset_class_property_resolution_request request{};
    request.struct_size = sizeof(request);
    request.export_index = object_index;
    request.flag_policy = &policy;
    request.save_context_flags = UASSET_PROPERTY_DELTA_SAVE_CONTEXT_FILTER |
                                 UASSET_PROPERTY_DELTA_SAVE_CONTEXT_EDITOR_ONLY_FILTERING;
    DeltaOwner result;
    uasset_error error{};
    CHECK(uasset_package_resolve_class_properties(package.get(), &request, &result.result,
                                                  &error) == UASSET_OK);
    if (result.result) {
        uasset_property_delta_filter_summary summary{};
        CHECK(uasset_property_delta_result_get_filter_summary(result.result, &summary, &error) ==
              UASSET_OK);
        CHECK(summary.classified_count == 3U && summary.filtered_count == 2U &&
              summary.filtered_tag_present_count == 2U && summary.transient_count == 1U &&
              summary.editor_only_count == 1U && summary.deprecated_count == 1U);
        uasset_property_delta_field_result field{};
        CHECK(uasset_property_delta_result_get_field(result.result, 0U, &field, &error) ==
                  UASSET_OK &&
              (field.flags & UASSET_PROPERTY_DELTA_FILTERED) != 0U &&
              (field.flags & UASSET_PROPERTY_DELTA_CLASSIFIED_TRANSIENT) != 0U &&
              (field.flags & UASSET_PROPERTY_DELTA_FILTERED_TAG_PRESENT) != 0U &&
              (field.flags & UASSET_PROPERTY_DELTA_PRESENT) == 0U);
        CHECK(uasset_property_delta_result_get_field(result.result, 1U, &field, &error) ==
                  UASSET_OK &&
              (field.flags & UASSET_PROPERTY_DELTA_FILTERED) != 0U &&
              (field.flags & UASSET_PROPERTY_DELTA_CLASSIFIED_EDITOR_ONLY) != 0U &&
              (field.flags & UASSET_PROPERTY_DELTA_FILTERED_TAG_PRESENT) != 0U);
        CHECK(uasset_property_delta_result_get_field(result.result, 2U, &field, &error) ==
                  UASSET_OK &&
              (field.flags & UASSET_PROPERTY_DELTA_FILTERED) == 0U &&
              (field.flags & UASSET_PROPERTY_DELTA_CLASSIFIED_DEPRECATED) != 0U &&
              (field.flags & UASSET_PROPERTY_DELTA_PRESENT) != 0U);
        CHECK(property_int(result.result, 2U, &error) == 3);
    }

    request.save_context_flags |= UASSET_PROPERTY_DELTA_SAVE_CONTEXT_SERIALIZING_DEFAULTS;
    DeltaOwner default_result;
    CHECK(uasset_package_resolve_class_properties(package.get(), &request, &default_result.result,
                                                  &error) == UASSET_OK);
    if (default_result.result) {
        uasset_property_delta_filter_summary summary{};
        CHECK(uasset_property_delta_result_get_filter_summary(default_result.result, &summary,
                                                              &error) == UASSET_OK);
        CHECK(summary.filtered_count == 1U);
        uasset_property_delta_field_result field{};
        CHECK(uasset_property_delta_result_get_field(default_result.result, 0U, &field, &error) ==
                  UASSET_OK &&
              (field.flags & UASSET_PROPERTY_DELTA_PRESENT) != 0U);
    }
}

void test_array_index_bounds(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    FieldSpec array_field{"ArrayField", "IntProperty"};
    array_field.array_dim = 2U;
    std::uint32_t class_index = 0U;
    CHECK(add_class_export(package.get(), names, "ArrayClass", 0, {array_field}, class_index));
    const std::uint32_t int_type = ensure_name(package.get(), names, "IntProperty");
    const std::uint32_t field_name = ensure_name(package.get(), names, "ArrayField");

    Bytes bad_tags;
    class_res_fixture::append_tag_flags(bad_tags, swapped, field_name, int_type, 5, 0x01U, 2U);
    const TaggedStream bad_stream =
        class_res_fixture::make_tagged_stream(swapped, package.get(), names, bad_tags, false);
    std::uint32_t bad_index = 0U;
    CHECK(add_object_export(package.get(), names, static_cast<std::int32_t>(class_index + 1U),
                            "BadArray", bad_stream, false, bad_index));
    uasset_class_property_resolution_request request{};
    request.struct_size = sizeof(request);
    request.export_index = bad_index;
    DeltaOwner bad_result;
    uasset_error error{};
    CHECK(uasset_package_resolve_class_properties(package.get(), &request, &bad_result.result,
                                                  &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(bad_result.result == nullptr && error.no_output == 1U);

    Bytes good_tags;
    class_res_fixture::append_tag_flags(good_tags, swapped, field_name, int_type, 5, 0x01U, 1U);
    const TaggedStream good_stream =
        class_res_fixture::make_tagged_stream(swapped, package.get(), names, good_tags, false);
    std::uint32_t good_index = 0U;
    CHECK(add_object_export(package.get(), names, static_cast<std::int32_t>(class_index + 1U),
                            "GoodArray", good_stream, false, good_index));
    request.export_index = good_index;
    DeltaOwner good_result;
    CHECK(uasset_package_resolve_class_properties(package.get(), &request, &good_result.result,
                                                  &error) == UASSET_OK);
    if (good_result.result) {
        uasset_property_delta_field_result field{};
        CHECK(uasset_property_delta_result_get_field(good_result.result, 0U, &field, &error) ==
              UASSET_OK);
        CHECK(field.array_index == 1 && (field.flags & UASSET_PROPERTY_DELTA_PRESENT) != 0U);
    }

    uasset_class_property_field_override override{};
    override.struct_size = sizeof(override);
    override.flags = UASSET_CLASS_PROPERTY_FIELD_HAS_ARRAY_INDEX;
    override.field_index = 0U;
    override.array_index = 2;
    uasset_class_property_resolution_request bad_override = request;
    bad_override.field_override_count = 1U;
    bad_override.field_overrides = &override;
    DeltaOwner bad_override_result;
    CHECK(uasset_package_resolve_class_properties(package.get(), &bad_override,
                                                  &bad_override_result.result,
                                                  &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(bad_override_result.result == nullptr);
}

void test_request_validation(bool swapped) {
    NameMap names;
    PackageOwner package = create_package(swapped, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::uint32_t class_index = 0U;
    CHECK(add_class_export(package.get(), names, "ValidationClass", 0,
                           {FieldSpec{"Field", "IntProperty"}}, class_index));
    const Bytes tags = build_tags(swapped, package.get(), names, {{"Field", 1}});
    const TaggedStream stream =
        class_res_fixture::make_tagged_stream(swapped, package.get(), names, tags, false);
    std::uint32_t object_index = 0U;
    CHECK(add_object_export(package.get(), names, static_cast<std::int32_t>(class_index + 1U),
                            "Object", stream, false, object_index));
    uasset_class_property_resolution_request request{};
    request.struct_size = sizeof(request);
    request.export_index = object_index;
    uasset_error error{};
    uasset_property_delta_result* sentinel = reinterpret_cast<uasset_property_delta_result*>(1);
    CHECK(uasset_package_resolve_class_properties(nullptr, &request, &sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel == reinterpret_cast<uasset_property_delta_result*>(1));
    uasset_class_property_resolution_request bad = request;
    bad.struct_size = sizeof(bad) - 1U;
    CHECK(uasset_package_resolve_class_properties(package.get(), &bad, &sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    bad = request;
    bad.flags = 0x80000000U;
    CHECK(uasset_package_resolve_class_properties(package.get(), &bad, &sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    bad = request;
    bad.export_index = 99U;
    CHECK(uasset_package_resolve_class_properties(package.get(), &bad, &sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    bad = request;
    bad.field_override_count = 1U;
    CHECK(uasset_package_resolve_class_properties(package.get(), &bad, &sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_class_property_field_override override{};
    override.struct_size = sizeof(override);
    override.field_index = 5U;
    bad.field_overrides = &override;
    CHECK(uasset_package_resolve_class_properties(package.get(), &bad, &sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    bad = request;
    bad.flags = UASSET_CLASS_PROPERTY_USE_DEFAULT_SOURCE;
    CHECK(uasset_package_resolve_class_properties(package.get(), &bad, &sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel == reinterpret_cast<uasset_property_delta_result*>(1));
    uasset_property_delta_result_release(nullptr);
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_automatic_and_cdo(swapped);
        test_external_field_name_matching(swapped);
        test_defaults_and_skipped(swapped);
        test_default_source(swapped);
        test_default_source_rejection(swapped, DefaultSourceRejection::file_version_mismatch);
        test_default_source_rejection(swapped, DefaultSourceRejection::custom_version_mismatch);
        test_default_source_rejection(swapped, DefaultSourceRejection::class_mismatch);
        test_filter_policy_and_classification(swapped);
        test_array_index_bounds(swapped);
        test_request_validation(swapped);
    }
    test_default_source_endian_mismatch(false, true);
    test_default_source_endian_mismatch(true, false);
    if (GFailures == 0) {
        std::printf("[PASS] unit.class_property_resolution\n");
        return 0;
    }
    std::fprintf(stderr, "%d class property resolution check(s) failed\n", GFailures);
    return 1;
}
