#include <libuasset/libuasset_container_values.h>
#include <libuasset/libuasset_containers.h>
#include <libuasset/libuasset_fixed_containers.h>
#include <libuasset/libuasset_fstring.h>
#include <libuasset/libuasset_numeric.h>
#include <libuasset/libuasset_offset_table.h>
#include <libuasset/libuasset_scalar_property.h>
#include <libuasset/libuasset_string_containers.h>
#include <libuasset/libuasset_tagged.h>
#include <libuasset/libuasset_values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "support/allocation_core_support.h"
#include "unit/world_asset_fixture.h"

using namespace allocation_test;

namespace {

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using FStringOwner = std::unique_ptr<lu_fstring_value, decltype(&lu_fstring_release)>;
using ScalarOwner = std::unique_ptr<lu_scalar_property_snapshot,
                                    decltype(&lu_scalar_property_snapshot_release)>;

constexpr std::int32_t GUe4Version = 522;
constexpr std::uint32_t GLegacyUe5 = 1011U;
constexpr std::uint32_t GModernUe5 = 1018U;
constexpr std::uint32_t GIntValue = 42;
constexpr std::uint32_t GReplacementInt = 77;
constexpr std::uint32_t GPlainByteCount = 1U;
constexpr std::uint8_t GPlainByteValue = 0x7FU;
constexpr std::uint32_t GBoolValue = 1U;
constexpr std::uint8_t GTrueByte = 1U;
constexpr std::uint8_t GFalseByte = 0U;
constexpr std::uint32_t GOneItemCount = 1U;
constexpr std::uint32_t GStringLength = 4U;
constexpr std::uint32_t GStringUnits = 3U;
constexpr std::uint32_t GPrimaryOffsetIndex = 1U;
constexpr std::uint8_t GPrimaryOffsetEnabled = 1U;
constexpr std::uint8_t GPrefixByte = 0xB1U;
constexpr std::uint8_t GTrailingByte = 0xE5U;
constexpr std::uint32_t GDataFieldNameIndex = 6U;
constexpr std::uint32_t GArrayTypeNameIndex = 7U;
constexpr std::uint32_t GSetTypeNameIndex = 8U;
constexpr std::uint32_t GMapTypeNameIndex = 9U;
constexpr std::uint32_t GOptionalTypeNameIndex = 10U;
constexpr std::uint32_t GIntTypeNameIndex = 11U;
constexpr std::uint32_t GFloatTypeNameIndex = 12U;
constexpr std::uint32_t GUnknownTypeNameIndex = 13U;
constexpr std::uint32_t GBoolTypeNameIndex = 14U;
constexpr std::uint32_t GNameTypeNameIndex = 15U;
constexpr std::uint32_t GStrTypeNameIndex = 16U;
constexpr std::uint32_t GByteTypeNameIndex = 8U;
constexpr std::uint32_t GLegacyIntTypeNameIndex = 7U;
constexpr std::uint32_t GLegacyByteTypeNameIndex = 8U;
constexpr std::uint32_t GLegacyArrayTypeNameIndex = 9U;
constexpr std::uint32_t GLegacyCountNameIndex = 6U;

void put_u32(Bytes& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void put_name(Bytes& out, std::uint32_t index) {
    put_u32(out, index);
    put_u32(out, 0U);
}

PackageOwner make_standard_package(const char* const* names, std::size_t name_count,
                                   const Bytes& payload, std::int64_t script_end,
                                   std::uint32_t ue5) {
    PackageOwner package(lu_package_create(nullptr), lu_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = GUe4Version;
    package->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5);
    package->package.summary.byte_swapped = false;
    package->package.byte_swapped = false;
    for (std::size_t index = 0U; index < name_count; ++index) {
        std::uint32_t added = 0U;
        if (lu_package_add_name(package.get(), names[index], &added, nullptr) != LU_OK ||
            added != index) {
            return PackageOwner(nullptr, lu_package_release);
        }
    }
    lu_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    std::uint32_t added = 0U;
    if (lu_package_add_import(package.get(), &import, &added, nullptr) != LU_OK) {
        return PackageOwner(nullptr, lu_package_release);
    }
    import.class_name.index = 3;
    import.object_name.index = 4;
    import.outer_index = -1;
    if (lu_package_add_import(package.get(), &import, &added, nullptr) != LU_OK) {
        return PackageOwner(nullptr, lu_package_release);
    }
    lu_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    if (script_end > 0) {
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = script_end;
    }
    if (lu_package_add_export(package.get(), &entry, payload.data(), payload.size(), &added,
                              nullptr) != LU_OK) {
        return PackageOwner(nullptr, lu_package_release);
    }
    return package;
}

struct ContainerFixture {
    PackageOwner package{nullptr, lu_package_release};
    Bytes payload;
    lu_tagged_stream_range range{};
};

const char* const GContainerNames[] = {"None",           "/Script/CoreUObject",
                                       "Package",        "Class",
                                       "Object",         "Asset",
                                       "Data",           "ArrayProperty",
                                       "SetProperty",    "MapProperty",
                                       "OptionalProperty", "IntProperty",
                                       "FloatProperty",  "UnknownProperty",
                                       "BoolProperty",   "NameProperty",
                                       "StrProperty"};

ContainerFixture make_modern_container_fixture(std::uint32_t root_type,
                                              std::uint32_t child_type, const Bytes& value,
                                              std::uint8_t flags = 0U) {
    ContainerFixture fixture;
    fixture.payload.push_back(GPrefixByte);
    put_name(fixture.payload, GDataFieldNameIndex);
    put_name(fixture.payload, root_type);
    put_u32(fixture.payload, 1U);
    put_name(fixture.payload, child_type);
    put_u32(fixture.payload, 0U);
    put_u32(fixture.payload, static_cast<std::uint32_t>(value.size()));
    fixture.payload.push_back(flags);
    fixture.payload.insert(fixture.payload.end(), value.begin(), value.end());
    put_name(fixture.payload, 0U);
    fixture.range.offset = 1U;
    fixture.range.length = static_cast<std::uint64_t>(fixture.payload.size() - 1U);
    fixture.range.export_index = 0U;
    fixture.range.class_stream = 0U;
    fixture.payload.push_back(GTrailingByte);
    fixture.package = make_standard_package(
        GContainerNames, sizeof(GContainerNames) / sizeof(GContainerNames[0]), fixture.payload, 0,
        GModernUe5);
    return fixture;
}

Bytes make_numeric_array_value() {
    Bytes value;
    put_u32(value, GOneItemCount);
    put_u32(value, GIntValue);
    return value;
}

Bytes make_fixed_bool_value() {
    Bytes value;
    put_u32(value, GOneItemCount);
    value.push_back(GTrueByte);
    return value;
}

Bytes make_string_value() {
    Bytes value;
    put_u32(value, GOneItemCount);
    put_u32(value, GStringLength);
    value.push_back('a');
    value.push_back('b');
    value.push_back('c');
    value.push_back(0U);
    return value;
}

struct LegacyContainerFixture {
    PackageOwner package{nullptr, lu_package_release};
    Bytes stream;
    lu_tagged_stream_range range{};
};

LegacyContainerFixture make_legacy_container_fixture() {
    const char* const names[] = {"None",           "/Script/CoreUObject",
                                 "Package",        "Class",
                                 "Object",         "Asset",
                                 "Count",          "IntProperty",
                                 "ByteProperty",   "ArrayProperty",
                                 "SetProperty",    "MapProperty",
                                 "OptionalProperty", "EValue",
                                 "EnumType"};
    LegacyContainerFixture fixture;
    put_name(fixture.stream, GLegacyCountNameIndex);
    put_name(fixture.stream, GLegacyArrayTypeNameIndex);
    put_u32(fixture.stream, 5U);
    put_u32(fixture.stream, 0U);
    put_name(fixture.stream, GLegacyByteTypeNameIndex);
    fixture.stream.push_back(0U);
    fixture.stream.push_back(0U);
    put_u32(fixture.stream, GPlainByteCount);
    fixture.stream.push_back(GPlainByteValue);
    put_name(fixture.stream, 0U);
    fixture.range.offset = 0U;
    fixture.range.length = static_cast<std::uint64_t>(fixture.stream.size());
    fixture.range.export_index = 0U;
    fixture.range.class_stream = 0U;
    fixture.package = make_standard_package(
        names, sizeof(names) / sizeof(names[0]), fixture.stream,
        static_cast<std::int64_t>(fixture.stream.size()), GLegacyUe5);
    return fixture;
}

lu_value_type_desc leaf_desc(const char* type_name) {
    lu_value_type_desc descriptor{};
    descriptor.struct_size = static_cast<std::uint32_t>(sizeof(descriptor));
    descriptor.type_name = type_name;
    return descriptor;
}

FStringOwner make_ansi_fstring(const char* text) {
    const lu_fstring_view view{LU_FSTRING_ANSI, GStringUnits,
                               reinterpret_cast<const std::uint8_t*>(text), nullptr};
    lu_fstring_value* value = nullptr;
    CHECK(lu_fstring_create(&view, &value, nullptr) == LU_OK);
    return FStringOwner(value, lu_fstring_release);
}

void sweep_container_schema_decode() {
    LegacyContainerFixture fixture = make_legacy_container_fixture();
    CHECK(fixture.package != nullptr);
    if (!fixture.package) {
        return;
    }
    lu_value_type_desc byte_schema = leaf_desc("ByteProperty");
    lu_value_type_desc array_schema = leaf_desc("ArrayProperty");
    array_schema.child_count = 1U;
    array_schema.children = &byte_schema;
    struct ValueOutput {
        lu_property_value* value = nullptr;
    };
    struct SchemaContext {
        lu_package* package;
        lu_tagged_stream_range range;
        const lu_value_type_desc* schema;
    };
    SchemaContext context{fixture.package.get(), fixture.range, &array_schema};
    sweep_package_case<ValueOutput>(
        "lu_package_decode_container_value_with_schema", &context,
        [](SchemaContext* value, ValueOutput& output, lu_error* error) {
            return lu_package_decode_container_value_with_schema(
                value->package, &value->range, 0U, value->schema, &output.value, error);
        },
        [](const ValueOutput& output, const SweepResult& result) {
            if (result.status == LU_OK) {
                CHECK(output.value != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.value == nullptr);
            }
        },
        [](ValueOutput& output) { lu_property_value_release(output.value); });
}

void sweep_numeric_container() {
    ContainerFixture read_fixture =
        make_modern_container_fixture(GArrayTypeNameIndex, GIntTypeNameIndex,
                                      make_numeric_array_value());
    CHECK(read_fixture.package != nullptr);
    if (!read_fixture.package) {
        return;
    }
    struct NumericOutput {
        lu_numeric_container* container = nullptr;
    };
    struct NumericContext {
        lu_package* package;
        lu_tagged_stream_range range;
    };
    NumericContext read_context{read_fixture.package.get(), read_fixture.range};
    sweep_package_case<NumericOutput>(
        "lu_package_read_numeric_container", &read_context,
        [](NumericContext* value, NumericOutput& output, lu_error* error) {
            return lu_package_read_numeric_container(value->package, &value->range, 0U,
                                                     &output.container, error);
        },
        [](const NumericOutput& output, const SweepResult& result) {
            if (result.status == LU_OK) {
                CHECK(output.container != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.container == nullptr);
            }
        },
        [](NumericOutput& output) { lu_numeric_container_release(output.container); });

    lu_numeric_container* tree = nullptr;
    lu_error error{};
    CHECK(lu_package_read_numeric_container(read_fixture.package.get(), &read_fixture.range, 0U,
                                            &tree, &error) == LU_OK);
    CHECK(tree != nullptr);
    if (tree) {
        lu_container_node_info node{};
        CHECK(lu_numeric_container_get(tree, 1U, &node, &error) == LU_OK);
        lu_numeric_container_release(tree);
        lu_numeric_value replacement{};
        replacement.kind = LU_NUMERIC_INT32;
        replacement.value.i32 = static_cast<std::int32_t>(GReplacementInt);
        struct ReplacementContext {
            lu_package* package;
            lu_tagged_stream_range range;
            const lu_numeric_value* replacement;
        };
        ReplacementContext replace_context{read_fixture.package.get(), read_fixture.range,
                                          &replacement};
        struct NoOutput {
            std::uint8_t reserved = 0U;
        };
        sweep_package_case<NoOutput>(
            "lu_package_set_numeric_container_leaf", &replace_context,
            [](ReplacementContext* value, NoOutput&, lu_error* error_out) {
                return lu_package_set_numeric_container_leaf(value->package, &value->range, 0U, 1U,
                                                            value->replacement, error_out);
            },
            [](const NoOutput&, const SweepResult&) {}, [](NoOutput&) {});
    }
}

void sweep_fixed_container() {
    ContainerFixture read_fixture =
        make_modern_container_fixture(GArrayTypeNameIndex, GBoolTypeNameIndex,
                                      make_fixed_bool_value());
    CHECK(read_fixture.package != nullptr);
    if (!read_fixture.package) {
        return;
    }
    struct FixedOutput {
        lu_fixed_container* container = nullptr;
    };
    struct FixedContext {
        lu_package* package;
        lu_tagged_stream_range range;
    };
    FixedContext context{read_fixture.package.get(), read_fixture.range};
    sweep_package_case<FixedOutput>(
        "lu_package_read_fixed_container", &context,
        [](FixedContext* value, FixedOutput& output, lu_error* error) {
            return lu_package_read_fixed_container(value->package, &value->range, 0U,
                                                   &output.container, error);
        },
        [](const FixedOutput& output, const SweepResult& result) {
            if (result.status == LU_OK) {
                CHECK(output.container != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.container == nullptr);
            }
        },
        [](FixedOutput& output) { lu_fixed_container_release(output.container); });

    lu_fixed_container* tree = nullptr;
    lu_error error{};
    CHECK(lu_package_read_fixed_container(read_fixture.package.get(), &read_fixture.range, 0U,
                                          &tree, &error) == LU_OK);
    CHECK(tree != nullptr);
    if (tree) {
        lu_fixed_container_release(tree);
        lu_fixed_container_leaf replacement{};
        replacement.kind = LU_FIXED_CONTAINER_BOOL;
        replacement.value.boolean = GFalseByte;
        struct ReplacementContext {
            lu_package* package;
            lu_tagged_stream_range range;
            const lu_fixed_container_leaf* replacement;
        };
        ReplacementContext replace_context{read_fixture.package.get(), read_fixture.range,
                                           &replacement};
        struct NoOutput {
            std::uint8_t reserved = 0U;
        };
        sweep_package_case<NoOutput>(
            "lu_package_set_fixed_container_leaf", &replace_context,
            [](ReplacementContext* value, NoOutput&, lu_error* error_out) {
                return lu_package_set_fixed_container_leaf(value->package, &value->range, 0U, 1U,
                                                          value->replacement, error_out);
            },
            [](const NoOutput&, const SweepResult&) {}, [](NoOutput&) {});
    }
}

void sweep_string_container() {
    ContainerFixture read_fixture =
        make_modern_container_fixture(GArrayTypeNameIndex, GStrTypeNameIndex, make_string_value());
    CHECK(read_fixture.package != nullptr);
    if (!read_fixture.package) {
        return;
    }
    struct StringOutput {
        lu_string_container* container = nullptr;
    };
    struct StringContext {
        lu_package* package;
        lu_tagged_stream_range range;
    };
    StringContext context{read_fixture.package.get(), read_fixture.range};
    sweep_package_case<StringOutput>(
        "lu_package_read_string_container", &context,
        [](StringContext* value, StringOutput& output, lu_error* error) {
            return lu_package_read_string_container(value->package, &value->range, 0U,
                                                    &output.container, error);
        },
        [](const StringOutput& output, const SweepResult& result) {
            if (result.status == LU_OK) {
                CHECK(output.container != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.container == nullptr);
            }
        },
        [](StringOutput& output) { lu_string_container_release(output.container); });

    lu_string_container* tree = nullptr;
    lu_error error{};
    CHECK(lu_package_read_string_container(read_fixture.package.get(), &read_fixture.range, 0U,
                                           &tree, &error) == LU_OK);
    CHECK(tree != nullptr);
    if (tree) {
        lu_string_container_release(tree);
        FStringOwner replacement = make_ansi_fstring("xyz");
        CHECK(replacement != nullptr);
        if (replacement) {
            struct StringReplaceContext {
                lu_package* package;
                lu_tagged_stream_range range;
                const lu_fstring_value* replacement;
            };
            StringReplaceContext replace_context{read_fixture.package.get(), read_fixture.range,
                                                 replacement.get()};
            struct NoOutput {
                std::uint8_t reserved = 0U;
            };
            sweep_package_case<NoOutput>(
                "lu_package_set_string_container_fstring", &replace_context,
                [](StringReplaceContext* value, NoOutput&, lu_error* error_out) {
                    return lu_package_set_string_container_fstring(
                        value->package, &value->range, 0U, 1U, value->replacement, error_out);
                },
                [](const NoOutput&, const SweepResult&) {}, [](NoOutput&) {});
        }
    }

    ContainerFixture bool_fixture =
        make_modern_container_fixture(GArrayTypeNameIndex, GBoolTypeNameIndex,
                                      make_fixed_bool_value());
    CHECK(bool_fixture.package != nullptr);
    if (!bool_fixture.package) {
        return;
    }
    lu_string_container* bool_tree = nullptr;
    CHECK(lu_package_read_string_container(bool_fixture.package.get(), &bool_fixture.range, 0U,
                                           &bool_tree, &error) == LU_OK);
    CHECK(bool_tree != nullptr);
    if (bool_tree) {
        lu_string_container_release(bool_tree);
        lu_fixed_container_leaf replacement{};
        replacement.kind = LU_FIXED_CONTAINER_BOOL;
        replacement.value.boolean = GFalseByte;
        struct FixedStringContext {
            lu_package* package;
            lu_tagged_stream_range range;
            const lu_fixed_container_leaf* replacement;
        };
        FixedStringContext replace_context{bool_fixture.package.get(), bool_fixture.range,
                                           &replacement};
        struct NoOutput {
            std::uint8_t reserved = 0U;
        };
        sweep_package_case<NoOutput>(
            "lu_package_set_string_container_fixed_leaf", &replace_context,
            [](FixedStringContext* value, NoOutput&, lu_error* error_out) {
                return lu_package_set_string_container_fixed_leaf(
                    value->package, &value->range, 0U, 1U, value->replacement, error_out);
            },
            [](const NoOutput&, const SweepResult&) {}, [](NoOutput&) {});
    }
}

ContainerFixture make_scalar_fixture() {
    ContainerFixture fixture;
    Bytes tags;
    put_name(tags, 5U);
    put_name(tags, 6U);
    put_u32(tags, 0U);
    put_u32(tags, 4U);
    tags.push_back(0U);
    put_u32(tags, GIntValue);
    std::size_t script_end = 0U;
    fixture.payload = world_asset_fixture::build_payload(tags, {}, &script_end);
    fixture.range = lu_tagged_stream_range{0U, static_cast<std::uint64_t>(script_end), 0U, 1U};
    fixture.package = world_asset_fixture::make_class_package(
        "/Script/Engine", "Asset", fixture.payload, static_cast<std::int64_t>(script_end),
        {"Health", "IntProperty"});
    if (fixture.package) {
        fixture.package->package.summary.versions.ue4 = GUe4Version;
        fixture.package->package.summary.versions.ue5 = static_cast<std::int32_t>(GModernUe5);
    }
    return fixture;
}

void sweep_scalars() {
    ContainerFixture fixture = make_scalar_fixture();
    CHECK(fixture.package != nullptr);
    if (!fixture.package) {
        return;
    }
    struct ScalarOutput {
        lu_scalar_property_snapshot* snapshot = nullptr;
    };
    // First successful read lazily binds the package edit identity; establish it
    // before measuring the sweep baseline so cleanup restores a stable baseline.
    lu_scalar_property_snapshot* warmup = nullptr;
    lu_error warmup_error{};
    if (lu_package_read_export_scalar(fixture.package.get(), 0U, 0U, &warmup, &warmup_error) ==
        LU_OK) {
        lu_scalar_property_snapshot_release(warmup);
    }
    sweep_package_case<ScalarOutput>(
        "lu_package_read_export_scalar", fixture.package.get(),
        [](lu_package* value, ScalarOutput& output, lu_error* error) {
            return lu_package_read_export_scalar(value, 0U, 0U, &output.snapshot, error);
        },
        [](const ScalarOutput& output, const SweepResult& result) {
            if (result.status == LU_OK) {
                CHECK(output.snapshot != nullptr);
            } else if (!result.escaped_exception) {
                CHECK(output.snapshot == nullptr);
            }
        },
        [](ScalarOutput& output) { lu_scalar_property_snapshot_release(output.snapshot); });

    lu_scalar_property_snapshot* snapshot = nullptr;
    lu_error error{};
    CHECK(lu_package_read_export_scalar(fixture.package.get(), 0U, 0U, &snapshot, &error) == LU_OK);
    CHECK(snapshot != nullptr);
    if (snapshot) {
        lu_scalar_property_info info{};
        CHECK(lu_scalar_property_snapshot_get_info(snapshot, &info, &error) == LU_OK);
        lu_scalar_property_value replacement = info.value;
        replacement.value.numeric.value.i32 = static_cast<std::int32_t>(GReplacementInt);
        struct ScalarContext {
            lu_package* package;
            const lu_scalar_property_snapshot* snapshot;
            const lu_scalar_property_value* replacement;
        };
        ScalarContext context{fixture.package.get(), snapshot, &replacement};
        struct NoOutput {
            std::uint8_t reserved = 0U;
        };
        sweep_package_case<NoOutput>(
            "lu_package_set_export_scalar", &context,
            [](ScalarContext* value, NoOutput&, lu_error* error_out) {
                return lu_package_set_export_scalar(value->package, value->snapshot,
                                                    value->replacement, error_out);
            },
            [](const NoOutput&, const SweepResult&) {}, [](NoOutput&) {});
        lu_scalar_property_snapshot_release(snapshot);
    }
}

PackageOwner make_primary_offset_package() {
    const char* const names[] = {"/Script/CoreUObject", "Package", "Class", "Object", "Asset"};
    constexpr std::uint32_t GCore = 1U;
    constexpr std::uint32_t GPackage = 2U;
    constexpr std::uint32_t GClass = 3U;
    constexpr std::uint32_t GObject = 4U;
    constexpr std::uint32_t GAsset = 5U;
    PackageOwner package(lu_package_create(nullptr), lu_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.byte_swapped = false;
    package->package.byte_swapped = false;
    for (const char* name : names) {
        std::uint32_t added = 0U;
        CHECK(lu_package_add_name(package.get(), name, &added, nullptr) == LU_OK);
    }
    lu_import_info entry{};
    entry.class_package.index = static_cast<std::int32_t>(GCore);
    entry.class_name.index = static_cast<std::int32_t>(GPackage);
    entry.object_name.index = static_cast<std::int32_t>(GCore);
    std::uint32_t index = 0U;
    CHECK(lu_package_add_import(package.get(), &entry, &index, nullptr) == LU_OK);
    entry.class_name.index = static_cast<std::int32_t>(GClass);
    entry.outer_index = -1;
    entry.object_name.index = static_cast<std::int32_t>(GObject);
    CHECK(lu_package_add_import(package.get(), &entry, &index, nullptr) == LU_OK);
    const std::uint8_t payload[] = {0x81U, 0x02U, 0x03U};
    lu_export_info object{};
    object.class_index = -2;
    object.object_name.index = static_cast<std::int32_t>(GAsset);
    object.first_export_dependency = -1;
    CHECK(lu_package_add_export(package.get(), &object, payload, sizeof(payload), &index,
                                nullptr) == LU_OK);
    return package;
}

void check_primary_offset_table_allocation_free() {
    PackageOwner package = make_primary_offset_package();
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    check_zero_allocations("lu_package_set_primary_offset_table", [&]() -> lu_status {
        return lu_package_set_primary_offset_table(package.get(), GPrimaryOffsetEnabled, nullptr);
    });
}

} // namespace

int main() {
    sweep_container_schema_decode();
    sweep_numeric_container();
    sweep_fixed_container();
    sweep_string_container();
    sweep_scalars();
    check_primary_offset_table_allocation_free();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_package_container_scalar_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d package container/scalar allocation sweep check(s) failed\n",
                 allocation_test::GFailures);
    return 1;
}
