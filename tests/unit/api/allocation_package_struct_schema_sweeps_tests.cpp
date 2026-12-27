// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/native_object.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/enum_object.h>
#include <libuasset/advanced/property/struct_decode.h>
#include <libuasset/advanced/property/struct_property_diagnostics.h>
#include <libuasset/advanced/property/struct_serialization.h>
#include <libuasset/advanced/property/tagged_stock_struct.h>
#include <libuasset/advanced/property/tagged_struct_writer.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/schema/schema_match.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "support/allocation/allocation_core_support.h"
#include "support/schema/class_import_fixture.h"
#include "support/world/world_asset_fixture.h"

using namespace allocation_test;

namespace {

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using NativeOwner = std::unique_ptr<uasset_native_object, decltype(&uasset_native_object_release)>;

constexpr std::int32_t GUe4Version = 522;
constexpr std::uint32_t GModernUe5 = 1018U;
constexpr std::uint32_t GTagUe5 = 1012U;
constexpr std::uint8_t GBinaryOrNativeFlag = 0x08U;
constexpr std::uint32_t GIntValueA = 11U;
constexpr std::uint32_t GIntValueB = 22U;
constexpr std::uint32_t GSchemaArrayDim = 1U;
constexpr std::uint32_t GIntElementSize = 4U;
constexpr std::uint32_t GNoneNameIndex = 0U;
constexpr std::uint32_t GCoreImportNameIndex = 1U;
constexpr std::uint32_t GPackageNameIndex = 2U;
constexpr std::uint32_t GClassNameIndex = 3U;
constexpr std::uint32_t GObjectNameIndex = 4U;
constexpr std::uint32_t GAssetNameIndex = 5U;
constexpr std::uint32_t GStructPropertyNameIndex = 6U;
constexpr std::uint32_t GStructFieldTagNameIndex = 9U;
constexpr std::uint32_t GStructChildNameIndex = 11U;
constexpr std::uint32_t GStructPackageNameIndex = 14U;
constexpr std::uint32_t GImmutableFieldTagNameIndex = 6U;
constexpr std::uint32_t GImmutableTypeNameIndex = 7U;
constexpr std::uint32_t GImmutableStructNameIndex = 8U;
constexpr std::uint32_t GImmutableIntNameIndex = 9U;
constexpr std::uint32_t GImmutableFieldNameIndex = 10U;
constexpr std::uint32_t GImmutableSecondFieldNameIndex = 11U;
constexpr std::uint32_t GStockTargetNameIndex = 7U;
constexpr std::uint32_t GStockBoxNameIndex = 8U;
constexpr std::uint32_t GNativeStructClassNameIndex = 6U;
constexpr std::uint32_t GNativeFieldAIndex = 7U;
constexpr std::uint32_t GNativeIntIndex = 8U;
constexpr std::uint32_t GNativeTagNameIndex = 9U;
constexpr std::uint32_t GNativeStructPropertyIndex = 10U;
constexpr std::uint32_t GNativeStructNameIndex = 11U;

void put_u32(Bytes& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void put_name(Bytes& out, std::uint32_t index, std::uint32_t number = 0U) {
    put_u32(out, index);
    put_u32(out, number);
}

void put_u16(Bytes& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void put_u64(Bytes& out, std::uint64_t value) {
    put_u32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
    put_u32(out, static_cast<std::uint32_t>(value >> 32U));
}

PackageOwner make_package(const char* const* names, std::size_t name_count, std::uint32_t ue5,
                          const Bytes& payload, std::int64_t script_end) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5);
    for (std::size_t index = 0U; index < name_count; ++index) {
        std::uint32_t added = 0U;
        if (uasset_package_add_name(package.get(), names[index], &added, nullptr) != UASSET_OK ||
            added != index) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info import{};
    import.class_package.index = static_cast<std::int32_t>(GCoreImportNameIndex);
    import.class_name.index = static_cast<std::int32_t>(GPackageNameIndex);
    import.object_name.index = static_cast<std::int32_t>(GCoreImportNameIndex);
    std::uint32_t added = 0U;
    if (uasset_package_add_import(package.get(), &import, &added, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    import.class_name.index = static_cast<std::int32_t>(GClassNameIndex);
    import.object_name.index = static_cast<std::int32_t>(GObjectNameIndex);
    import.outer_index = -1;
    if (uasset_package_add_import(package.get(), &import, &added, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(GAssetNameIndex);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(), &added,
                                  nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

void append_modern_struct_tag(Bytes& out, std::uint32_t property_name, std::uint32_t struct_name,
                              std::uint32_t package_name, const Bytes& value) {
    put_name(out, property_name);
    put_name(out, GStructPropertyNameIndex);
    put_u32(out, 1U);
    put_name(out, struct_name);
    put_u32(out, 1U);
    put_name(out, package_name);
    put_u32(out, 0U);
    put_u32(out, static_cast<std::uint32_t>(value.size()));
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

struct StructStreamFixture {
    PackageOwner package{nullptr, uasset_package_release};
    Bytes payload;
    uasset_tagged_stream_range range{};
};

StructStreamFixture make_struct_stream_fixture() {
    const char* const names[] = {
        "None",      "/Script/CoreUObject", "Package",       "Class",       "Object",
        "Asset",     "StructProperty",      "ClassProperty", "IntProperty", "Field",
        "OldStruct", "NewStruct",           "Vector3f",      "Vector",      "MyGame"};
    Bytes value;
    put_u32(value, GIntValueA);
    put_u32(value, GIntValueB);
    Bytes stream;
    append_modern_struct_tag(stream, GStructFieldTagNameIndex, GStructChildNameIndex,
                             GStructPackageNameIndex, value);
    put_name(stream, GNoneNameIndex);
    StructStreamFixture fixture;
    fixture.payload = stream;
    fixture.range =
        uasset_tagged_stream_range{0U, static_cast<std::uint64_t>(stream.size()), 0U, 0U};
    fixture.package = make_package(names, sizeof(names) / sizeof(names[0]), GTagUe5,
                                   fixture.payload, static_cast<std::int64_t>(stream.size()));
    return fixture;
}

void sweep_struct_analysis_and_classification() {
    StructStreamFixture fixture = make_struct_stream_fixture();
    CHECK(fixture.package != nullptr);
    if (!fixture.package) {
        return;
    }
    struct ReportOutput {
        uasset_struct_property_report* report = nullptr;
    };
    sweep_package_case<ReportOutput>(
        "uasset_package_analyze_struct_property", &fixture,
        [](StructStreamFixture* context, ReportOutput& output, uasset_error* error) {
            return uasset_package_analyze_struct_property(context->package.get(), &context->range,
                                                          0U, "/Script/MyGame.NewStruct", nullptr,
                                                          0U, 0U, &output.report, error);
        },
        [](const ReportOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.report != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.report == nullptr);
            }
        },
        [](ReportOutput& output) { uasset_struct_property_report_release(output.report); });

    struct SerializationOutput {
        uasset_struct_serialization_info info{};
    };
    sweep_package_case<SerializationOutput>(
        "uasset_package_classify_struct_property", &fixture,
        [](StructStreamFixture* context, SerializationOutput& output, uasset_error* error) {
            return uasset_package_classify_struct_property(context->package.get(), &context->range,
                                                           0U, 0U, &output.info, error);
        },
        [](const SerializationOutput&, const SweepResult&) {}, [](SerializationOutput&) {});

    const char* const stock_names[] = {"None",  "/Script/CoreUObject", "Package", "Class", "Object",
                                       "Asset", "StructProperty",      "Target",  "Box2D"};
    Bytes nested;
    put_name(nested, GNoneNameIndex);
    Bytes stock_stream;
    put_name(stock_stream, GStockTargetNameIndex);
    put_name(stock_stream, GStructPropertyNameIndex);
    put_u32(stock_stream, 1U);
    put_name(stock_stream, GStockBoxNameIndex);
    put_u32(stock_stream, 1U);
    put_name(stock_stream, GCoreImportNameIndex);
    put_u32(stock_stream, 0U);
    put_u32(stock_stream, static_cast<std::uint32_t>(nested.size()));
    stock_stream.push_back(0U);
    stock_stream.insert(stock_stream.end(), nested.begin(), nested.end());
    put_name(stock_stream, GNoneNameIndex);
    PackageOwner stock_package =
        make_package(stock_names, sizeof(stock_names) / sizeof(stock_names[0]), GTagUe5,
                     stock_stream, static_cast<std::int64_t>(stock_stream.size()));
    CHECK(stock_package != nullptr);
    if (stock_package) {
        const uasset_tagged_stream_range stock_range{
            0U, static_cast<std::uint64_t>(stock_stream.size()), 0U, 0U};
        struct StockOutput {
            uasset_tagged_stock_struct_info info{};
        };
        struct StockContext {
            uasset_package* package;
            uasset_tagged_stream_range range;
        };
        StockContext context{stock_package.get(), stock_range};
        sweep_package_case<StockOutput>(
            "uasset_package_classify_tagged_stock_struct", &context,
            [](StockContext* value, StockOutput& output, uasset_error* error) {
                return uasset_package_classify_tagged_stock_struct(value->package, &value->range,
                                                                   0U, &output.info, error);
            },
            [](const StockOutput& output, const SweepResult& result) {
                if (result.status == UASSET_OK) {
                    CHECK(output.info.kind == UASSET_TAGGED_STOCK_STRUCT_BOX2D);
                }
            },
            [](StockOutput&) {});
    }
}

StructStreamFixture make_immutable_fixture() {
    const char* const names[] = {
        "None",  "/Script/CoreUObject", "Package",  "Class",       "Object", "Asset",
        "Field", "StructProperty",      "MyStruct", "IntProperty", "A",      "B"};
    Bytes tags;
    put_name(tags, GImmutableFieldTagNameIndex);
    put_name(tags, GImmutableTypeNameIndex);
    put_u32(tags, 1U);
    put_name(tags, GImmutableStructNameIndex);
    put_u32(tags, 0U);
    put_u32(tags, 8U);
    tags.push_back(GBinaryOrNativeFlag);
    put_u32(tags, GIntValueA);
    put_u32(tags, GIntValueB);
    std::size_t script_end = 0U;
    Bytes payload = world_asset_fixture::build_payload(tags, {}, &script_end);
    StructStreamFixture fixture;
    fixture.payload = payload;
    fixture.range = uasset_tagged_stream_range{0U, static_cast<std::uint64_t>(script_end), 0U, 1U};
    fixture.package = make_package(names, sizeof(names) / sizeof(names[0]), GModernUe5, payload,
                                   static_cast<std::int64_t>(script_end));
    return fixture;
}

Bytes make_schema_wire(std::uint32_t field_count, std::uint32_t type_index,
                       const std::uint32_t* field_indices) {
    Bytes wire;
    put_u32(wire, field_count);
    for (std::uint32_t field = 0U; field < field_count; ++field) {
        put_name(wire, type_index);
        put_name(wire, field_indices[field]);
        put_u32(wire, 0U);
        put_u32(wire, 0U);
        put_u32(wire, GSchemaArrayDim);
        put_u32(wire, GIntElementSize);
        put_u64(wire, 0U);
        put_u16(wire, 0U);
        put_name(wire, GNoneNameIndex);
        wire.push_back(0U);
    }
    return wire;
}

void sweep_immutable_decoders() {
    StructStreamFixture fixture = make_immutable_fixture();
    CHECK(fixture.package != nullptr);
    if (!fixture.package) {
        return;
    }
    const uasset_value_type_desc int_type{
        static_cast<std::uint32_t>(sizeof(uasset_value_type_desc)),
        "IntProperty",
        0U,
        nullptr,
        0U,
        {0U, 0U, 0U}};
    const uasset_struct_field_desc fields[2] = {
        {static_cast<std::uint32_t>(sizeof(uasset_struct_field_desc)), 1U, "A", &int_type, nullptr,
         0U, 0U},
        {static_cast<std::uint32_t>(sizeof(uasset_struct_field_desc)), 1U, "B", &int_type, nullptr,
         0U, 0U}};
    struct ValueOutput {
        uasset_property_value* value = nullptr;
    };
    struct DirectContext {
        uasset_package* package;
        uasset_tagged_stream_range range;
        const uasset_struct_field_desc* fields;
    };
    DirectContext direct{fixture.package.get(), fixture.range, fields};
    sweep_package_case<ValueOutput>(
        "uasset_package_decode_immutable_struct_value", &direct,
        [](DirectContext* context, ValueOutput& output, uasset_error* error) {
            return uasset_package_decode_immutable_struct_value(
                context->package, &context->range, 0U, context->fields, 2U, &output.value, error);
        },
        [](const ValueOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.value != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.value == nullptr);
            }
        },
        [](ValueOutput& output) { uasset_property_value_release(output.value); });

    const std::uint32_t schema_fields[2] = {GImmutableFieldNameIndex,
                                            GImmutableSecondFieldNameIndex};
    Bytes schema_wire = make_schema_wire(2U, GImmutableIntNameIndex, schema_fields);
    uasset_schema_list* schema = nullptr;
    std::size_t consumed = 0U;
    uasset_error error{};
    CHECK(uasset_package_decode_schema_list(fixture.package.get(), schema_wire.data(),
                                            schema_wire.size(), 1U, &schema, &consumed,
                                            &error) == UASSET_OK);
    CHECK(schema != nullptr);
    if (schema != nullptr) {
        struct SchemaContext {
            uasset_package* package;
            const uasset_schema_list* schema;
            uasset_tagged_stream_range range;
        };
        SchemaContext schema_context{fixture.package.get(), schema, fixture.range};
        sweep_package_case<ValueOutput>(
            "uasset_package_decode_immutable_struct_value_from_schema", &schema_context,
            [](SchemaContext* context, ValueOutput& output, uasset_error* error_out) {
                return uasset_package_decode_immutable_struct_value_from_schema(
                    context->package, context->schema, 0U, &context->range, 0U, &output.value,
                    error_out);
            },
            [](const ValueOutput& output, const SweepResult& result) {
                if (result.status == UASSET_OK) {
                    CHECK(output.value != nullptr);
                } else if (!result.escaped_exception) {
                    CHECK(output.value == nullptr);
                }
            },
            [](ValueOutput& output) { uasset_property_value_release(output.value); });
        uasset_schema_list_release(schema);
    }

    const char* const native_names[] = {"None",           "/Script/CoreUObject",
                                        "Package",        "Class",
                                        "Object",         "Asset",
                                        "ScriptStruct",   "FieldA",
                                        "IntProperty",    "FieldTag",
                                        "StructProperty", "MyStruct",
                                        "InnerClass"};
    const std::uint32_t native_schema_fields[1] = {GNativeFieldAIndex};
    Bytes native_schema_wire = make_schema_wire(1U, GNativeIntIndex, native_schema_fields);

    Bytes native_payload;
    native_payload.push_back(0U);
    put_name(native_payload, GNoneNameIndex);
    const std::int64_t native_script_end = static_cast<std::int64_t>(native_payload.size());
    put_u32(native_payload, 0U); /* lazy marker */
    put_u32(native_payload, 0U); /* SuperStruct */
    put_u32(native_payload, 0U); /* Children count */
    native_payload.insert(native_payload.end(), native_schema_wire.begin(),
                          native_schema_wire.end());
    put_u32(native_payload, 0U);
    put_u32(native_payload, 0U);
    put_u32(native_payload, 0U);

    PackageOwner native_package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(native_package != nullptr);
    if (!native_package) {
        return;
    }
    native_package->package.summary.versions.ue4 = GUe4Version;
    native_package->package.summary.versions.ue5 = static_cast<std::int32_t>(GModernUe5);
    for (std::size_t index = 0U; index < sizeof(native_names) / sizeof(native_names[0]); ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(native_package.get(), native_names[index], &added, nullptr) ==
                  UASSET_OK &&
              added == index);
    }
    uasset_import_info import{};
    import.class_package.index = static_cast<std::int32_t>(GCoreImportNameIndex);
    import.class_name.index = static_cast<std::int32_t>(GPackageNameIndex);
    import.object_name.index = static_cast<std::int32_t>(GCoreImportNameIndex);
    std::uint32_t added = 0U;
    CHECK(uasset_package_add_import(native_package.get(), &import, &added, nullptr) == UASSET_OK);
    import.class_name.index = static_cast<std::int32_t>(GClassNameIndex);
    import.object_name.index = static_cast<std::int32_t>(GNativeStructClassNameIndex);
    import.outer_index = -1;
    CHECK(uasset_package_add_import(native_package.get(), &import, &added, nullptr) == UASSET_OK);
    import.object_name.index = static_cast<std::int32_t>(GObjectNameIndex);
    CHECK(uasset_package_add_import(native_package.get(), &import, &added, nullptr) == UASSET_OK);
    uasset_export_info struct_entry{};
    struct_entry.class_index = -2;
    struct_entry.object_name.index = static_cast<std::int32_t>(GAssetNameIndex);
    struct_entry.first_export_dependency = -1;
    struct_entry.script_serialization_start_offset = 0;
    struct_entry.script_serialization_end_offset = native_script_end;
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(native_package.get(), &struct_entry, native_payload.data(),
                                    native_payload.size(), &export_index, nullptr) == UASSET_OK);
    Bytes tags;
    put_name(tags, GNativeTagNameIndex);
    put_name(tags, GNativeStructPropertyIndex);
    put_u32(tags, 1U);
    put_name(tags, GNativeStructNameIndex);
    put_u32(tags, 0U);
    put_u32(tags, 4U);
    tags.push_back(GBinaryOrNativeFlag);
    put_u32(tags, GIntValueA);
    std::size_t value_script_end = 0U;
    Bytes instance_payload = world_asset_fixture::build_payload(tags, {}, &value_script_end);
    uasset_export_info instance_entry{};
    instance_entry.class_index = -3;
    instance_entry.object_name.index = static_cast<std::int32_t>(GAssetNameIndex);
    instance_entry.first_export_dependency = -1;
    instance_entry.script_serialization_start_offset = 0;
    instance_entry.script_serialization_end_offset = static_cast<std::int64_t>(value_script_end);
    CHECK(uasset_package_add_export(native_package.get(), &instance_entry, instance_payload.data(),
                                    instance_payload.size(), &export_index, nullptr) == UASSET_OK);
    CHECK(export_index == 1U);

    NativeOwner native(nullptr, uasset_native_object_release);
    uasset_native_object* decoded_native = nullptr;
    CHECK(uasset_package_decode_native_object(native_package.get(), 0U, &decoded_native, &error) ==
          UASSET_OK);
    native.reset(decoded_native);
    CHECK(native != nullptr);
    if (native != nullptr) {
        const uasset_tagged_stream_range instance_range{
            0U, static_cast<std::uint64_t>(value_script_end), 1U, 1U};
        struct NativeSchemaContext {
            uasset_package* package;
            const uasset_native_object* native;
            uasset_tagged_stream_range range;
        };
        NativeSchemaContext native_context{native_package.get(), native.get(), instance_range};
        sweep_package_case<ValueOutput>(
            "uasset_package_decode_immutable_struct_value_from_native_schema", &native_context,
            [](NativeSchemaContext* context, ValueOutput& output, uasset_error* error_out) {
                return uasset_package_decode_immutable_struct_value_from_native_schema(
                    context->package, context->native, &context->range, 0U, &output.value,
                    error_out);
            },
            [](const ValueOutput& output, const SweepResult& result) {
                if (result.status == UASSET_OK) {
                    CHECK(output.value != nullptr);
                } else if (!result.escaped_exception) {
                    CHECK(output.value == nullptr);
                }
            },
            [](ValueOutput& output) { uasset_property_value_release(output.value); });
    }
}

void sweep_schema_matching_and_writer() {
    const char* const names[] = {
        "None",  "/Script/CoreUObject", "Package", "Class", "Object", "Asset",
        "Field", "IntProperty"};
    Bytes stream;
    put_name(stream, 6U);
    put_name(stream, 7U);
    put_u32(stream, 0U);
    put_u32(stream, 4U);
    stream.push_back(0U);
    put_u32(stream, GIntValueA);
    put_name(stream, GNoneNameIndex);
    PackageOwner package = make_package(names, sizeof(names) / sizeof(names[0]), GModernUe5, stream,
                                        static_cast<std::int64_t>(stream.size()));
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const std::uint32_t schema_fields[1] = {6U};
    Bytes schema_wire = make_schema_wire(1U, 7U, schema_fields);
    uasset_schema_list* schema = nullptr;
    std::size_t consumed = 0U;
    uasset_error error{};
    CHECK(uasset_package_decode_schema_list(package.get(), schema_wire.data(), schema_wire.size(),
                                            1U, &schema, &consumed, &error) == UASSET_OK);
    CHECK(schema != nullptr);
    if (!schema) {
        return;
    }
    const uasset_tagged_stream_range range{0U, static_cast<std::uint64_t>(stream.size()), 0U, 0U};
    struct MatchContext {
        uasset_package* package;
        const uasset_schema_list* schema;
        uasset_tagged_stream_range range;
    };
    MatchContext context{package.get(), schema, range};
    struct MatchOutput {
        uasset_schema_match_report* report = nullptr;
    };
    sweep_package_case<MatchOutput>(
        "uasset_package_match_schema_properties", &context,
        [](MatchContext* value, MatchOutput& output, uasset_error* error_out) {
            return uasset_package_match_schema_properties(value->package, value->schema,
                                                          &value->range, &output.report, error_out);
        },
        [](const MatchOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.report != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.report == nullptr);
            }
        },
        [](MatchOutput& output) { uasset_schema_match_report_release(output.report); });
    sweep_package_case<MatchOutput>(
        "uasset_package_match_schema_properties_with_struct_map", &context,
        [](MatchContext* value, MatchOutput& output, uasset_error* error_out) {
            return uasset_package_match_schema_properties_with_struct_map(
                value->package, value->schema, &value->range, nullptr, 0U, &output.report,
                error_out);
        },
        [](const MatchOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.report != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.report == nullptr);
            }
        },
        [](MatchOutput& output) { uasset_schema_match_report_release(output.report); });

    // Out-of-range modern ArrayIndex must reach the invalid-argument path without
    // allocating in the diagnostic helper; allocation failures above must not abort.
    Bytes invalid_stream;
    invalid_stream.push_back(0U);
    put_name(invalid_stream, 6U);
    put_name(invalid_stream, 7U);
    put_u32(invalid_stream, 0U);
    put_u32(invalid_stream, 4U);
    invalid_stream.push_back(1U); // HasArrayIndex
    put_u32(invalid_stream, 2U);  // Outside ArrayDim 1.
    put_u32(invalid_stream, GIntValueA);
    put_name(invalid_stream, GNoneNameIndex);
    int32_t class_index = 0;
    uasset_error import_error{};
    const bool import_ok = uasset_test_add_object_class_import(package.get(), &class_index,
                                                               &import_error) == UASSET_OK;
    CHECK(import_ok);
    uasset_export_info invalid_entry{};
    invalid_entry.class_index = class_index;
    invalid_entry.object_name.index = 5U;
    invalid_entry.first_export_dependency = -1;
    invalid_entry.script_serialization_start_offset = 0;
    invalid_entry.script_serialization_end_offset =
        static_cast<std::int64_t>(invalid_stream.size());
    std::uint32_t invalid_export = 0U;
    uasset_error export_error{};
    const bool export_ok = uasset_package_add_export(package.get(), &invalid_entry,
                                                     invalid_stream.data(), invalid_stream.size(),
                                                     &invalid_export, &export_error) == UASSET_OK;
    CHECK(export_ok);
    if (import_ok && export_ok) {
        uasset_tagged_stream_range invalid_range{};
        invalid_range.offset = 0U;
        invalid_range.length = static_cast<std::uint64_t>(invalid_stream.size());
        invalid_range.export_index = invalid_export;
        invalid_range.class_stream = 1U;
        sweep_allocation_failures(
            "uasset_package_match_schema_properties out-of-range ArrayIndex",
            [&](long failure_index) {
                return injected_call(failure_index, [&]() {
                    uasset_error error{};
                    std::memset(&error, 0x5A, sizeof(error));
                    uasset_schema_match_report* report = nullptr;
                    const uasset_status status = uasset_package_match_schema_properties(
                        package.get(), schema, &invalid_range, &report, &error);
                    if (status == UASSET_ERROR_MALFORMED_PROPERTY) {
                        CHECK(report == nullptr);
                        CHECK(error.has_offset == 1U);
                        CHECK(std::strstr(error.limit, "schema.array_dim[1]") != nullptr);
                        CHECK(std::strcmp(error.category, "malformed-property") == 0);
                        CHECK(std::strcmp(error.path, "property.array_index") == 0);
                        CHECK(std::strcmp(error.section, "schema-match") == 0);
                        CHECK(error.no_output == 1U);
                    } else if (status != UASSET_OK) {
                        check_structured_internal(error);
                    }
                    uasset_schema_match_report_release(report);
                    return UASSET_OK;
                });
            });
    }
    uasset_schema_list_release(schema);

    const char* const writer_names[] = {"None", "A", "B", "IntProperty"};
    PackageOwner writer_package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(writer_package != nullptr);
    if (writer_package) {
        writer_package->package.summary.versions.ue5 = static_cast<std::int32_t>(GModernUe5);
        std::uint32_t added = 0U;
        for (std::size_t index = 0U; index < sizeof(writer_names) / sizeof(writer_names[0]);
             ++index) {
            CHECK(uasset_package_add_name(writer_package.get(), writer_names[index], &added,
                                          nullptr) == UASSET_OK &&
                  added == index);
        }
        uasset_tagged_struct_field fields[2]{};
        fields[0].name = {1, 0};
        fields[0].type_name = {3, 0};
        fields[0].kind = UASSET_TAGGED_STRUCT_FIELD_NUMERIC;
        fields[0].value.numeric.kind = UASSET_NUMERIC_INT32;
        fields[0].value.numeric.value.i32 = static_cast<std::int32_t>(GIntValueA);
        fields[1].name = {2, 0};
        fields[1].type_name = {3, 0};
        fields[1].kind = UASSET_TAGGED_STRUCT_FIELD_NUMERIC;
        fields[1].value.numeric.kind = UASSET_NUMERIC_INT32;
        fields[1].value.numeric.value.i32 = static_cast<std::int32_t>(GIntValueB);
        struct EncodeOutput {
            std::uint8_t* data = nullptr;
            std::size_t size = 0U;
        };
        struct EncodeContext {
            uasset_package* package;
            const uasset_tagged_struct_field* fields;
        };
        EncodeContext encode_context{writer_package.get(), fields};
        sweep_package_case<EncodeOutput>(
            "uasset_package_encode_tagged_struct_value", &encode_context,
            [](EncodeContext* value, EncodeOutput& output, uasset_error* error_out) {
                return uasset_package_encode_tagged_struct_value(value->package, {0, 0},
                                                                 value->fields, 2U, &output.data,
                                                                 &output.size, error_out);
            },
            [](const EncodeOutput& output, const SweepResult& result) {
                if (result.status == UASSET_OK) {
                    CHECK(output.data != nullptr && output.size > 0U);
                } else if (!result.escaped_exception) {
                    CHECK(output.data == nullptr && output.size == 0U);
                }
            },
            [](EncodeOutput& output) { uasset_buffer_release(output.data); });
    }
}

void sweep_enum_object() {
    PackageOwner package = make_core_enum_package();
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    struct EnumOutput {
        uasset_enum_object* object = nullptr;
    };
    sweep_package_case<EnumOutput>(
        "uasset_package_decode_enum_object", package.get(),
        [](uasset_package* value, EnumOutput& output, uasset_error* error) {
            return uasset_package_decode_enum_object(value, 0U, &output.object, error);
        },
        [](const EnumOutput& output, const SweepResult& result) {
            if (result.status == UASSET_OK) {
                CHECK(output.object != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.object == nullptr);
            }
        },
        [](EnumOutput& output) { uasset_enum_object_release(output.object); });
}

} // namespace

int main() {
    sweep_struct_analysis_and_classification();
    sweep_immutable_decoders();
    sweep_schema_matching_and_writer();
    sweep_enum_object();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_package_struct_schema_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d package struct/schema allocation sweep check(s) failed\n",
                 allocation_test::GFailures);
    return 1;
}
