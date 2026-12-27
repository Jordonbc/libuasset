// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/native_object.h>
#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/export_prefix.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/cdo_properties.h>
#include <libuasset/advanced/property/property_delta.h>
#include <libuasset/advanced/schema/class_resolution.h>
#include <libuasset/advanced/schema/class_schema.h>
#include <libuasset/advanced/schema/schema.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "support/allocation/allocation_core_support.h"
#include "support/schema/class_resolution_fixture.h"
#include "support/world/world_asset_fixture.h"

using namespace allocation_test;

namespace {

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using NativeOwner = std::unique_ptr<uasset_native_object, decltype(&uasset_native_object_release)>;
using DeltaOwner =
    std::unique_ptr<uasset_property_delta_result, decltype(&uasset_property_delta_result_release)>;
using ClassSchemaOwner =
    std::unique_ptr<uasset_resolved_class_schema, decltype(&uasset_resolved_class_schema_release)>;
using RegistryOwner =
    std::unique_ptr<uasset_class_schema_registry, decltype(&uasset_class_schema_registry_release)>;

constexpr std::int32_t GUe4Version = 522;
constexpr std::uint32_t GModernUe5 = 1018U;
constexpr std::uint32_t GClassDefaultObjectFlag = 0x10U;
constexpr std::uint32_t GPreFPropertiesVersion = 3;
constexpr std::uint32_t GCoreFPropertiesVersion = 4;
constexpr std::uint32_t GIntValue = 42U;
constexpr std::uint32_t GReplacementValue = 77U;
constexpr std::uint32_t GNativeValueSize = 4U;
constexpr std::uint32_t GScriptBytecodeSize = 5U;
constexpr std::uint32_t GClassFieldCount = 2U;
constexpr std::uint32_t GClassScriptEnd = 0U;

void put_u32(Bytes& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void put_u16(Bytes& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void put_u64(Bytes& out, std::uint64_t value) {
    put_u32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
    put_u32(out, static_cast<std::uint32_t>(value >> 32U));
}

void put_name(Bytes& out, std::uint32_t index) {
    put_u32(out, index);
    put_u32(out, 0U);
}

void sweep_class_layout() {
    Bytes payload;
    put_u32(payload, GIntValue);
    put_u32(payload, GReplacementValue);
    world_asset_fixture::PackageOwner package =
        world_asset_fixture::make_class_package("/Script/MyGame", "MyClass", payload, 0);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = static_cast<std::int32_t>(GModernUe5);
    libuasset::ExportEntry& entry = package->package.exports.entries()[0];
    entry.object_flags = GClassDefaultObjectFlag;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = 0;
    RegistryOwner registry(uasset_class_schema_registry_create(nullptr),
                           uasset_class_schema_registry_release);
    CHECK(registry != nullptr);
    if (!registry) {
        return;
    }
    const uasset_class_layout_field fields[2] = {{"A", UASSET_CLASS_FIELD_UINT32, 1U, nullptr},
                                                 {"B", UASSET_CLASS_FIELD_UINT32, 1U, nullptr}};
    CHECK(uasset_class_schema_registry_register_layout(registry.get(), "two-fields", fields, 2U,
                                                       nullptr) == UASSET_OK);
    uasset_class_layout_registration registration{};
    registration.struct_size = static_cast<std::uint32_t>(sizeof(registration));
    registration.class_path = "/Script/MyGame.MyClass";
    registration.layout_name = "two-fields";
    CHECK(uasset_class_schema_registry_register_class(registry.get(), &registration, nullptr) ==
          UASSET_OK);
    struct DecodeOutput {
        uasset_class_object_decode* decode = nullptr;
    };
    struct DecodeContext {
        uasset_package* package;
        const uasset_class_schema_registry* registry;
    };
    DecodeContext context{package.get(), registry.get()};
    sweep_package_case<DecodeOutput>(
        "uasset_package_decode_class_layout", &context,
        [](DecodeContext* value, DecodeOutput& output, uasset_error* error) {
            return uasset_package_decode_class_layout(value->package, value->registry, 0U,
                                                      &output.decode, error);
        },
        [](const DecodeOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.decode != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.decode == nullptr);
            }
        },
        [](DecodeOutput& output) { uasset_class_object_decode_release(output.decode); });
    (void)GClassFieldCount;
    (void)GClassScriptEnd;
    (void)GPreFPropertiesVersion;
}

struct NativeFixture {
    PackageOwner package{nullptr, uasset_package_release};
};

NativeFixture make_native_fixture() {
    const char* const names[] = {"None",
                                 "/Script/CoreUObject",
                                 "Package",
                                 "Class",
                                 "Object",
                                 "Asset",
                                 "ScriptStruct",
                                 "Function",
                                 "IntProperty",
                                 "FieldA",
                                 "RepNotify",
                                 "FuncName",
                                 "ConfigName",
                                 "/Script/Engine",
                                 "BlueprintGeneratedClass",
                                 "Field"};
    NativeFixture fixture;
    fixture.package.reset(uasset_package_create(nullptr));
    if (!fixture.package) {
        return fixture;
    }
    fixture.package->package.summary.versions.ue4 = GUe4Version;
    fixture.package->package.summary.versions.ue5 = static_cast<std::int32_t>(GModernUe5);
    fixture.package->package.summary.byte_swapped = false;
    fixture.package->package.byte_swapped = false;
    const uasset_custom_version_key core_key{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
    CHECK(uasset_package_declare_custom_version(fixture.package.get(), core_key,
                                                static_cast<std::int32_t>(GCoreFPropertiesVersion),
                                                nullptr) == UASSET_OK);
    for (std::size_t index = 0U; index < sizeof(names) / sizeof(names[0]); ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(fixture.package.get(), names[index], &added, nullptr) ==
                  UASSET_OK &&
              added == index);
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    std::uint32_t added = 0U;
    CHECK(uasset_package_add_import(fixture.package.get(), &import, &added, nullptr) == UASSET_OK);
    import.class_name.index = 3;
    import.object_name.index = 6;
    import.outer_index = -1;
    CHECK(uasset_package_add_import(fixture.package.get(), &import, &added, nullptr) == UASSET_OK);
    Bytes payload;
    payload.push_back(0U);
    put_name(payload, 0U);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    put_u32(payload, 0U);
    put_u32(payload, 0U);
    put_u32(payload, 1U);
    put_u32(payload, 1U);
    put_u32(payload, 1U);
    put_name(payload, 8U);
    put_name(payload, 9U);
    put_u32(payload, 0U);
    put_u32(payload, 0U);
    put_u32(payload, 1U);
    put_u32(payload, GNativeValueSize);
    put_u64(payload, 0U);
    put_u16(payload, 0U);
    put_name(payload, 10U);
    payload.push_back(0U);
    put_u32(payload, GScriptBytecodeSize);
    put_u32(payload, 3U);
    payload.push_back('A');
    payload.push_back('B');
    payload.push_back('C');
    put_u32(payload, 0x12345678U);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    CHECK(uasset_package_add_export(fixture.package.get(), &entry, payload.data(), payload.size(),
                                    &added, nullptr) == UASSET_OK);
    return fixture;
}

void sweep_native_object_decoders() {
    NativeFixture fixture = make_native_fixture();
    CHECK(fixture.package != nullptr);
    if (!fixture.package) {
        return;
    }
    struct NativeOutput {
        uasset_native_object* object = nullptr;
    };
    sweep_package_case<NativeOutput>(
        "uasset_package_decode_native_object", fixture.package.get(),
        [](uasset_package* package, NativeOutput& output, uasset_error* error) {
            return uasset_package_decode_native_object(package, 0U, &output.object, error);
        },
        [](const NativeOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.object != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.object == nullptr);
            }
        },
        [](NativeOutput& output) { uasset_native_object_release(output.object); });

    struct RegistryContext {
        uasset_package* package;
        const uasset_schema_registry* registry;
    };
    RegistryContext registry_context{fixture.package.get(), nullptr};
    sweep_package_case<NativeOutput>(
        "uasset_package_decode_native_object_with_registry", &registry_context,
        [](RegistryContext* context, NativeOutput& output, uasset_error* error) {
            return uasset_package_decode_native_object_with_registry(
                context->package, 0U, context->registry, &output.object, error);
        },
        [](const NativeOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.object != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.object == nullptr);
            }
        },
        [](NativeOutput& output) { uasset_native_object_release(output.object); });

    uasset_native_object_decode_options options{};
    options.struct_size = static_cast<std::uint32_t>(sizeof(options));
    options.duplicate_archive = 0U;
    struct OptionsContext {
        uasset_package* package;
        const uasset_schema_registry* registry;
        const uasset_native_object_decode_options* options;
    };
    OptionsContext options_context{fixture.package.get(), nullptr, &options};
    sweep_package_case<NativeOutput>(
        "uasset_package_decode_native_object_with_options", &options_context,
        [](OptionsContext* context, NativeOutput& output, uasset_error* error) {
            return uasset_package_decode_native_object_with_options(
                context->package, 0U, context->registry, context->options, &output.object, error);
        },
        [](const NativeOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.object != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.object == nullptr);
            }
        },
        [](NativeOutput& output) { uasset_native_object_release(output.object); });
}

void sweep_export_prefix() {
    const char* const names[] = {"None",   "/Script/CoreUObject", "Class",
                                 "Object", "/Script/Engine",      "UnknownDerived",
                                 "Health", "IntProperty",         "Asset"};
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = static_cast<std::int32_t>(GModernUe5);
    for (std::size_t index = 0U; index < sizeof(names) / sizeof(names[0]); ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(package.get(), names[index], &added, nullptr) == UASSET_OK &&
              added == index);
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 5;
    import.package_name.index = 4;
    import.has_package_name = 1U;
    import.outer_index = 0;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK);
    Bytes script;
    script.push_back(0U);
    put_name(script, 6U);
    put_name(script, 7U);
    put_u32(script, 0U);
    put_u32(script, 4U);
    script.push_back(0U);
    put_u32(script, GIntValue);
    put_name(script, 0U);
    Bytes payload = {0xA1U, 0xB2U, 0xC3U};
    const std::size_t script_start = payload.size();
    payload.insert(payload.end(), script.begin(), script.end());
    const std::size_t script_end = payload.size();
    put_u32(payload, 0U);
    payload.push_back(0xAAU);
    payload.push_back(0xBBU);
    uasset_export_info entry{};
    entry.class_index = -static_cast<std::int32_t>(import_index) - 1;
    entry.object_name.index = 8;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = static_cast<std::int64_t>(script_start);
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK);
    struct PrefixOutput {
        uasset_export_prefix_info info{};
    };
    sweep_package_case<PrefixOutput>(
        "uasset_package_detect_export_property_prefix", package.get(),
        [](uasset_package* value, PrefixOutput& output, uasset_error* error) {
            return uasset_package_detect_export_property_prefix(value, 0U, &output.info, error);
        },
        [](const PrefixOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.info.framing == UASSET_EXPORT_PREFIX_FRAMING_MODERN_OFFSETS);
            }
        },
        [](PrefixOutput&) {});
}

struct CdoFixture {
    PackageOwner package{nullptr, uasset_package_release};
    uasset_property_delta_field fields[4]{};
};

CdoFixture make_cdo_fixture(bool cdo) {
    CdoFixture fixture;
    fixture.package.reset(uasset_package_create(nullptr));
    if (!fixture.package) {
        return fixture;
    }
    const char* const names[] = {"None",    "/Script/CoreUObject",
                                 "Package", "Class",
                                 "Object",  "IntProperty",
                                 "Asset",   "Present",
                                 "Default", "Skipped",
                                 "Missing"};
    fixture.package->package.summary.versions.ue4 = GUe4Version;
    fixture.package->package.summary.versions.ue5 = static_cast<std::int32_t>(GModernUe5);
    fixture.package->package.summary.byte_swapped = false;
    fixture.package->package.byte_swapped = false;
    for (std::size_t index = 0U; index < 11U; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(fixture.package.get(), names[index], &added, nullptr) ==
                  UASSET_OK &&
              added == index);
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    std::uint32_t added = 0U;
    CHECK(uasset_package_add_import(fixture.package.get(), &import, &added, nullptr) == UASSET_OK);
    import.class_name.index = 3;
    import.object_name.index = 4;
    import.outer_index = -1;
    CHECK(uasset_package_add_import(fixture.package.get(), &import, &added, nullptr) == UASSET_OK);
    Bytes payload;
    payload.push_back(0U);
    put_name(payload, 7U);
    put_name(payload, 5U);
    put_u32(payload, 0U);
    put_u32(payload, 4U);
    payload.push_back(0U);
    put_u32(payload, GIntValue);
    put_name(payload, 0U);
    const std::size_t script_end = payload.size();
    if (!cdo) {
        put_u32(payload, 0U);
    } else {
        payload.push_back(0xAAU);
        payload.push_back(0xBBU);
    }
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 6;
    entry.object_flags = cdo ? GClassDefaultObjectFlag : 0U;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(fixture.package.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK);
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        fixture.fields[index].struct_size =
            static_cast<std::uint32_t>(sizeof(uasset_property_delta_field));
    }
    fixture.fields[0].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fixture.fields[0].name.index = 7;
    fixture.fields[0].root_type.index = 5;
    fixture.fields[1].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fixture.fields[1].name.index = 8;
    fixture.fields[1].root_type.index = 5;
    fixture.fields[2].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fixture.fields[2].name.index = 9;
    fixture.fields[2].root_type.index = 5;
    fixture.fields[3].flags = UASSET_PROPERTY_DELTA_HAS_NAME | UASSET_PROPERTY_DELTA_HAS_ROOT_TYPE;
    fixture.fields[3].name.index = 10;
    fixture.fields[3].root_type.index = 5;
    return fixture;
}

void sweep_cdo_and_delta() {
    CdoFixture cdo = make_cdo_fixture(true);
    CHECK(cdo.package != nullptr);
    if (!cdo.package) {
        return;
    }
    struct FrameOutput {
        uasset_object_payload_info info{};
    };
    sweep_package_case<FrameOutput>(
        "uasset_package_get_cdo_properties_frame", cdo.package.get(),
        [](uasset_package* value, FrameOutput& output, uasset_error* error) {
            return uasset_package_get_cdo_properties_frame(value, 0U, &output.info, error);
        },
        [](const FrameOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.info.is_class_default_object == 1U);
            }
        },
        [](FrameOutput&) {});

    uasset_property_delta_context context{};
    context.struct_size = static_cast<std::uint32_t>(sizeof(context));
    context.field_count = 4U;
    context.fields = cdo.fields;
    struct DeltaOutput {
        uasset_property_delta_result* result = nullptr;
    };
    struct CdoContext {
        uasset_package* package;
        const uasset_property_delta_context* context;
    };
    CdoContext cdo_context{cdo.package.get(), &context};
    sweep_package_case<DeltaOutput>(
        "uasset_package_resolve_cdo_properties", &cdo_context,
        [](CdoContext* value, DeltaOutput& output, uasset_error* error) {
            return uasset_package_resolve_cdo_properties(value->package, 0U, nullptr,
                                                         value->context, &output.result, error);
        },
        [](const DeltaOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.result != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.result == nullptr);
            }
        },
        [](DeltaOutput& output) { uasset_property_delta_result_release(output.result); });

    CdoFixture delta_fixture = make_cdo_fixture(false);
    CHECK(delta_fixture.package != nullptr);
    if (delta_fixture.package) {
        CdoContext delta_context{delta_fixture.package.get(), &context};
        sweep_package_case<DeltaOutput>(
            "uasset_package_resolve_property_delta", &delta_context,
            [](CdoContext* value, DeltaOutput& output, uasset_error* error) {
                return uasset_package_resolve_property_delta(value->package, 0U, nullptr,
                                                             value->context, &output.result, error);
            },
            [](const DeltaOutput& output, const SweepResult& result) {
                if (result.status == UASSET_OK) {
                    CHECK(output.result != nullptr);
                } else if (!result.escaped_exception) {
                    CHECK(output.result == nullptr);
                }
            },
            [](DeltaOutput& output) { uasset_property_delta_result_release(output.result); });
    }
}

void sweep_class_resolution() {
    class_res_fixture::NameMap names;
    class_res_fixture::PackageOwner package = class_res_fixture::create_package(false, names);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::uint32_t class_index = 0U;
    class_res_fixture::FieldSpec spec;
    spec.name = "ChildInt";
    spec.type_name = "IntProperty";
    CHECK(class_res_fixture::add_class_export(package.get(), names, "DerivedClass", 0, {spec},
                                              class_index));
    struct SchemaOutput {
        uasset_resolved_class_schema* schema = nullptr;
    };
    struct SchemaContext {
        uasset_package* package;
        std::int32_t reference;
    };
    SchemaContext schema_context{package.get(), static_cast<std::int32_t>(class_index + 1U)};
    sweep_package_case<SchemaOutput>(
        "uasset_package_resolve_class_schema", &schema_context,
        [](SchemaContext* value, SchemaOutput& output, uasset_error* error) {
            return uasset_package_resolve_class_schema(value->package, value->reference, nullptr,
                                                       &output.schema, error);
        },
        [](const SchemaOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.schema != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.schema == nullptr);
            }
        },
        [](SchemaOutput& output) { uasset_resolved_class_schema_release(output.schema); });

    const std::uint32_t field_name =
        class_res_fixture::ensure_name(package.get(), names, "ChildInt");
    const std::uint32_t int_name =
        class_res_fixture::ensure_name(package.get(), names, "IntProperty");
    const std::uint32_t none_name = class_res_fixture::ensure_name(package.get(), names, "None");
    Bytes tags;
    class_res_fixture::append_tag_flags(tags, false, field_name, int_name, 55, 0U);
    class_res_fixture::TaggedStream stream =
        class_res_fixture::make_tagged_stream(false, package.get(), names, tags, false);
    std::uint32_t object_index = 0U;
    CHECK(class_res_fixture::add_export_with_flags(
        package.get(), names, static_cast<std::int32_t>(class_index + 1U), "Object", stream.payload,
        stream.script_end, 0U, &object_index));
    uasset_class_property_resolution_request request{};
    request.struct_size = static_cast<std::uint32_t>(sizeof(request));
    request.export_index = object_index;
    struct ResolveContext {
        uasset_package* package;
        const uasset_class_property_resolution_request* request;
    };
    ResolveContext resolve_context{package.get(), &request};
    struct DeltaOutput {
        uasset_property_delta_result* result = nullptr;
    };
    sweep_package_case<DeltaOutput>(
        "uasset_package_resolve_class_properties", &resolve_context,
        [](ResolveContext* value, DeltaOutput& output, uasset_error* error) {
            return uasset_package_resolve_class_properties(value->package, value->request,
                                                           &output.result, error);
        },
        [](const DeltaOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.result != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.result == nullptr);
            }
        },
        [](DeltaOutput& output) { uasset_property_delta_result_release(output.result); });
    (void)none_name;
}

} // namespace

int main() {
    sweep_class_layout();
    sweep_native_object_decoders();
    sweep_export_prefix();
    sweep_cdo_and_delta();
    sweep_class_resolution();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_package_native_class_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d package native/class allocation sweep check(s) failed\n",
                 allocation_test::GFailures);
    return 1;
}
