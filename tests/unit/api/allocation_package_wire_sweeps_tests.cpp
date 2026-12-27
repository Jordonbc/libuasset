// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/array.h>
#include <libuasset/advanced/property/enum_property.h>
#include <libuasset/advanced/property/numeric.h>
#include <libuasset/advanced/property/object_reference_property.h>
#include <libuasset/advanced/property/reference_values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"

using namespace allocation_test;

namespace {

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::uint32_t GModernUe5 = 1012U;
constexpr std::uint32_t GUe4 = 522U;
constexpr std::uint8_t GRootControlByte = 0xDD;

struct NoOutputs {
    std::uint8_t reserved = 0U;
};

PackageOwner make_basic_package(const char* const* names, std::size_t name_count, std::uint32_t ue5,
                                std::uint32_t* out_class_import, std::uint32_t* out_class_object,
                                std::uint32_t* out_asset) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = static_cast<std::int32_t>(GUe4);
    package->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5);
    std::uint32_t index = 0U;
    for (std::size_t i = 0U; i < name_count; ++i) {
        CHECK(uasset_package_add_name(package.get(), names[i], &index, nullptr) == UASSET_OK);
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK);
    import.class_name.index = 3;
    import.object_name.index = 4;
    import.outer_index = -1;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK);
    if (out_class_import != nullptr) {
        *out_class_import = import_index;
    }
    if (out_class_object != nullptr) {
        *out_class_object = 4U;
    }
    if (out_asset != nullptr) {
        *out_asset = 5U;
    }
    return package;
}

PackageOwner make_enum_package(uasset_tagged_stream_range& range) {
    const char* const names[] = {"None",           "/Script/CoreUObject",
                                 "Package",        "Class",
                                 "Object",         "Asset",
                                 "Mode",           "ByteProperty",
                                 "EnumProperty",   "EStatus",
                                 "IntProperty",    "EStatus::First",
                                 "EStatus::Second"};
    PackageOwner package = make_basic_package(names, sizeof(names) / sizeof(names[0]), GModernUe5,
                                              nullptr, nullptr, nullptr);
    if (!package) {
        return package;
    }
    std::vector<std::uint8_t> payload{0xBBU};
    auto word = [&payload](std::uint32_t value) {
        for (std::uint32_t i = 0U; i < 4U; ++i) {
            payload.push_back(static_cast<std::uint8_t>(value >> (8U * i)));
        }
    };
    auto put_name = [&word](std::uint32_t name_index, std::uint32_t number) {
        word(name_index);
        word(number);
    };
    put_name(6U, 0U); /* Mode. */
    put_name(8U, 0U); /* EnumProperty. */
    word(2U);         /* Two type children. */
    put_name(9U, 0U); /* EStatus. */
    word(0U);
    put_name(10U, 0U); /* IntProperty. */
    word(0U);
    word(8U);
    payload.push_back(0U);
    put_name(11U, 0U);
    put_name(0U, 0U);
    range = uasset_tagged_stream_range{1U, payload.size() - 1U, 0U, 0U};
    payload.push_back(0xCCU);
    std::uint32_t export_index = 0U;
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK);
    return package;
}

PackageOwner make_enum_conversion_package(uasset_tagged_stream_range& range) {
    const char* const names[] = {
        "None",  "/Script/CoreUObject", "Package", "Class", "Object", "Asset",
        "Value", "IntProperty"};
    PackageOwner package = make_basic_package(names, sizeof(names) / sizeof(names[0]), GModernUe5,
                                              nullptr, nullptr, nullptr);
    if (!package) {
        return package;
    }
    std::vector<std::uint8_t> payload{0xBBU};
    auto word = [&payload](std::uint32_t value) {
        for (std::uint32_t i = 0U; i < 4U; ++i) {
            payload.push_back(static_cast<std::uint8_t>(value >> (8U * i)));
        }
    };
    word(6U);
    word(0U);
    word(7U);
    word(0U);
    word(0U);
    word(4U);
    payload.push_back(0U);
    word(5U);
    word(0U);
    word(0U);
    range = uasset_tagged_stream_range{1U, payload.size() - 1U, 0U, 0U};
    payload.push_back(0xCCU);
    std::uint32_t export_index = 0U;
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK);
    return package;
}

PackageOwner make_object_ref_package(uasset_tagged_stream_range& range) {
    const char* const names[] = {"None",
                                 "/Script/CoreUObject",
                                 "Package",
                                 "Class",
                                 "Object",
                                 "Holder",
                                 "Target",
                                 "Ref",
                                 "ObjectProperty",
                                 "WeakObjectProperty",
                                 "LazyObjectProperty"};
    PackageOwner package = make_basic_package(names, sizeof(names) / sizeof(names[0]), 1018U,
                                              nullptr, nullptr, nullptr);
    if (!package) {
        return package;
    }
    std::vector<std::uint8_t> wire{0x2DU};
    auto word = [&wire](std::uint32_t value) {
        for (std::uint32_t i = 0U; i < 4U; ++i) {
            wire.push_back(static_cast<std::uint8_t>(value >> (8U * i)));
        }
    };
    auto put_name = [&word](std::uint32_t index) {
        word(index);
        word(0U);
    };
    put_name(7U);
    put_name(8U);
    word(0U);
    word(4U);
    wire.push_back(0U);
    const std::size_t value_start = wire.size();
    word(0U);
    put_name(0U);
    range = uasset_tagged_stream_range{1U, wire.size() - 1U, 0U, 0U};
    wire.push_back(0xBEU);
    (void)value_start;
    std::uint32_t export_index = 0U;
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package.get(), &entry, wire.data(), wire.size(), &export_index,
                                    nullptr) == UASSET_OK);
    const std::uint8_t target[] = {0x37U, 0x97U, 0x30U};
    entry.object_name.index = 6;
    CHECK(uasset_package_add_export(package.get(), &entry, target, sizeof(target), &export_index,
                                    nullptr) == UASSET_OK);
    return package;
}

PackageOwner make_numeric_array_package(uasset_tagged_stream_range& range) {
    const char* const names[] = {
        "None",   "/Script/CoreUObject", "Package",    "Class", "Object", "Asset",
        "Values", "ArrayProperty",       "IntProperty"};
    PackageOwner package = make_basic_package(names, sizeof(names) / sizeof(names[0]), GModernUe5,
                                              nullptr, nullptr, nullptr);
    if (!package) {
        return package;
    }
    std::vector<std::uint8_t> wire{GRootControlByte};
    auto word = [&wire](std::uint32_t value) {
        for (std::uint32_t i = 0U; i < 4U; ++i) {
            wire.push_back(static_cast<std::uint8_t>(value >> (8U * i)));
        }
    };
    auto put_name = [&word](std::uint32_t index) {
        word(index);
        word(0U);
    };
    put_name(6U);
    put_name(7U);
    word(1U);
    put_name(8U);
    word(0U);
    word(12U);
    wire.push_back(0U);
    word(2U);
    word(13U);
    word(0x01020304U);
    put_name(0U);
    range = uasset_tagged_stream_range{1U, wire.size() - 1U, 0U, 0U};
    wire.push_back(0xEEU);
    std::uint32_t export_index = 0U;
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package.get(), &entry, wire.data(), wire.size(), &export_index,
                                    nullptr) == UASSET_OK);
    return package;
}

void sweep_enum_and_reference_properties() {
    uasset_tagged_stream_range enum_range{};
    PackageOwner enum_package = make_enum_package(enum_range);
    CHECK(enum_package != nullptr);
    if (enum_package) {
        struct StoredOutput {
            uasset_stored_enum_value value{};
        };
        sweep_package_case<StoredOutput>(
            "uasset_package_get_enum_property", enum_package.get(),
            [enum_range](uasset_package* p, StoredOutput& o, uasset_error* e) {
                return uasset_package_get_enum_property(p, &enum_range, 0U, &o.value, e);
            },
            [](const StoredOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value.kind == UASSET_ENUM_STRONG);
                }
            },
            [](StoredOutput&) {});
        const uasset_enum_member members[] = {{"EStatus::First", 3}, {"EStatus::Second", 5}};
        uasset_enum_schema schema{};
        schema.struct_size = sizeof(schema);
        schema.members = members;
        schema.member_count = 2U;
        struct ResolvedOutput {
            uasset_stored_enum_value raw{};
            uasset_enum_resolved_value resolved{};
        };
        sweep_package_case<ResolvedOutput>(
            "uasset_package_get_enum_property_resolved", enum_package.get(),
            [enum_range, &schema](uasset_package* p, ResolvedOutput& o, uasset_error* e) {
                return uasset_package_get_enum_property_resolved(p, &enum_range, 0U, &schema,
                                                                 &o.raw, &o.resolved, e);
            },
            [](const ResolvedOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.resolved.resolution == UASSET_ENUM_RESOLUTION_MEMBER &&
                          o.resolved.value == 3);
                }
            },
            [](ResolvedOutput&) {});
        uasset_stored_enum_value replacement{};
        replacement.kind = UASSET_ENUM_STRONG;
        replacement.entry = {12, 0x12345678};
        sweep_package_case<NoOutputs>(
            "uasset_package_set_enum_property", enum_package.get(),
            [enum_range, replacement](uasset_package* p, NoOutputs&, uasset_error* e) {
                return uasset_package_set_enum_property(p, &enum_range, 0U, replacement, e);
            },
            [](const NoOutputs&, const SweepResult&) {}, [](NoOutputs&) {});
    }
    uasset_tagged_stream_range conversion_range{};
    PackageOwner conversion_package = make_enum_conversion_package(conversion_range);
    CHECK(conversion_package != nullptr);
    if (conversion_package) {
        const uasset_enum_member members[] = {{"EStatus::First", 3}, {"EStatus::Second", 5}};
        uasset_enum_schema schema{};
        schema.struct_size = sizeof(schema);
        schema.members = members;
        schema.member_count = 2U;
        schema.underlying_width = 2U;
        schema.underlying_unsigned = 0U;
        struct ConvertedOutput {
            uasset_numeric_enum_raw_value raw{};
            uasset_enum_numeric_conversion_result result{};
        };
        sweep_package_case<ConvertedOutput>(
            "uasset_package_get_numeric_enum_property_converted", conversion_package.get(),
            [conversion_range, &schema](uasset_package* p, ConvertedOutput& o, uasset_error* e) {
                return uasset_package_get_numeric_enum_property_converted(
                    p, &conversion_range, 0U, &schema, &o.raw, &o.result, e);
            },
            [](const ConvertedOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.result.value == 5 && o.raw.raw_bits == 5U);
                }
            },
            [](ConvertedOutput&) {});
    }

    uasset_tagged_stream_range ref_range{};
    PackageOwner ref_package = make_object_ref_package(ref_range);
    CHECK(ref_package != nullptr);
    if (ref_package) {
        struct ObjectRefOutput {
            uasset_object_ref_property_value value{};
        };
        sweep_package_case<ObjectRefOutput>(
            "uasset_package_get_object_ref_property", ref_package.get(),
            [ref_range](uasset_package* p, ObjectRefOutput& o, uasset_error* e) {
                return uasset_package_get_object_ref_property(p, &ref_range, 0U, &o.value, e);
            },
            [](const ObjectRefOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value.property_kind == UASSET_OBJECT_REF_PROPERTY_HARD);
                }
            },
            [](ObjectRefOutput&) {});
        sweep_package_case<NoOutputs>(
            "uasset_package_set_object_ref_property", ref_package.get(),
            [ref_range](uasset_package* p, NoOutputs&, uasset_error* e) {
                return uasset_package_set_object_ref_property(
                    p, &ref_range, 0U, UASSET_OBJECT_REF_PROPERTY_HARD, -2, e);
            },
            [](const NoOutputs&, const SweepResult&) {}, [](NoOutputs&) {});
        struct ReferenceOutput {
            uasset_reference_property_value value{};
        };
        sweep_package_case<ReferenceOutput>(
            "uasset_package_get_reference_property_value", ref_package.get(),
            [ref_range](uasset_package* p, ReferenceOutput& o, uasset_error* e) {
                return uasset_package_get_reference_property_value(p, &ref_range, 0U, &o.value, e);
            },
            [](const ReferenceOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value.property_kind == UASSET_REFERENCE_PROPERTY_OBJECT);
                }
            },
            [](ReferenceOutput&) {});
    }
}

void sweep_numeric_arrays() {
    uasset_tagged_stream_range range{};
    PackageOwner package = make_numeric_array_package(range);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    struct ArrayOutput {
        uasset_numeric_value values[2]{};
        std::uint32_t count = 77U;
        std::uint32_t kind = 77U;
    };
    sweep_package_case<ArrayOutput>(
        "uasset_package_get_numeric_array", package.get(),
        [range](uasset_package* p, ArrayOutput& o, uasset_error* e) {
            return uasset_package_get_numeric_array(p, &range, 0U, o.values, 2U, &o.count, &o.kind,
                                                    e);
        },
        [](const ArrayOutput& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.kind == UASSET_NUMERIC_INT32 && o.count == 2U);
            }
        },
        [](ArrayOutput&) {});
    uasset_numeric_value values[2]{};
    values[0].kind = UASSET_NUMERIC_INT32;
    values[0].value.i32 = 13;
    values[1].kind = UASSET_NUMERIC_INT32;
    values[1].value.i32 = 0x11223344;
    sweep_package_case<NoOutputs>(
        "uasset_package_set_numeric_array", package.get(),
        [range, &values](uasset_package* p, NoOutputs&, uasset_error* e) {
            return uasset_package_set_numeric_array(p, &range, 0U, UASSET_NUMERIC_INT32, values, 2U,
                                                    e);
        },
        [](const NoOutputs&, const SweepResult&) {}, [](NoOutputs&) {});
}

} // namespace

int main() {
    sweep_enum_and_reference_properties();
    sweep_numeric_arrays();
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_package_wire_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d package wire allocation sweep check(s) failed\n", GFailures);
    return 1;
}
