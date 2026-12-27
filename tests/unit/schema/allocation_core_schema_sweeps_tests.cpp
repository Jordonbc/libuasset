// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/enum_object.h>
#include <libuasset/advanced/property/enum_property.h>
#include <libuasset/advanced/property/property_lookup.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/schema/class_resolution.h>
#include <libuasset/advanced/schema/class_schema.h>
#include <libuasset/advanced/schema/external_schema.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/schema/schema_registry.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "support/allocation/allocation_core_support.h"
#include "support/schema/class_resolution_fixture.h"

using namespace allocation_test;

namespace {

constexpr const char* kLongFieldName = "AllocationFailureInheritedField";
constexpr const char* kLongLayoutName = "AllocationFailureLayout";
constexpr const char* kLongClassPath = "/Script/AllocationFailureModule.LongClassName";

/** Releases a class schema registry when leaving scope. */
struct RegistryOwner {
    uasset_class_schema_registry* registry = nullptr;

    ~RegistryOwner() {
        uasset_class_schema_registry_release(registry);
    }
};

/** Releases a decoded class schema snapshot when leaving scope. */
struct ClassDecodeOwner {
    uasset_class_object_decode* decode = nullptr;

    ~ClassDecodeOwner() {
        uasset_class_object_decode_release(decode);
    }
};

/** Releases a resolved schema when leaving scope. */
struct ResolvedOwner {
    uasset_resolved_class_schema* schema = nullptr;

    ~ResolvedOwner() {
        uasset_resolved_class_schema_release(schema);
    }
};

/** Releases an enum snapshot when leaving scope. */
struct EnumOwner {
    uasset_enum_object* object = nullptr;

    ~EnumOwner() {
        uasset_enum_object_release(object);
    }
};

/** Releases a lookup result when leaving scope. */
struct LookupOwner {
    uasset_property_lookup_result* result = nullptr;

    ~LookupOwner() {
        uasset_property_lookup_result_release(result);
    }
};

void append_u16(CoreBytes& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_u64(CoreBytes& out, std::uint64_t value) {
    core_put_u32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
    core_put_u32(out, static_cast<std::uint32_t>(value >> 32U));
}

void append_double(CoreBytes& out, double value) {
    std::uint64_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    append_u64(out, bits);
}

CorePackageOwner make_class_schema_package() {
    const char* const names[] = {"None",  "/Script/CoreUObject", "Package",   "Class",  "Object",
                                 "Asset", "/Script/TestModule",  "TestAsset", "TagName"};
    constexpr std::size_t kNameCount = sizeof(names) / sizeof(names[0]);
    CorePackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    for (std::size_t index = 0U; index < kNameCount; ++index) {
        std::uint32_t added = 0U;
        if (uasset_package_add_name(package.get(), names[index], &added, nullptr) != UASSET_OK ||
            added != index) {
            return CorePackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 6;
    std::uint32_t added = 0U;
    if (uasset_package_add_import(package.get(), &import, &added, nullptr) != UASSET_OK ||
        added != 0U) {
        return CorePackageOwner(nullptr, uasset_package_release);
    }
    import.class_name.index = 3;
    import.object_name.index = 7;
    import.outer_index = -1;
    if (uasset_package_add_import(package.get(), &import, &added, nullptr) != UASSET_OK ||
        added != 1U) {
        return CorePackageOwner(nullptr, uasset_package_release);
    }
    CoreBytes payload;
    core_put_u32(payload, 0x11223344U);
    core_put_name(payload, 8U);
    core_put_fstring(payload, "Hello");
    append_u16(payload, 1U);
    append_u16(payload, 2U);
    core_put_i32(payload, -1);
    core_put_i32(payload, -7);
    payload.push_back(9U);
    const std::int64_t script_start = static_cast<std::int64_t>(payload.size());
    payload.push_back(0U);
    core_put_name(payload, 0U);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    core_put_u32(payload, 0U);
    append_double(payload, 2.5);
    payload.push_back(0xAAU);
    payload.push_back(0xBBU);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = script_start;
    entry.script_serialization_end_offset = script_end;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(), &added,
                                  nullptr) != UASSET_OK ||
        added != 0U) {
        return CorePackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

uasset_status register_class_layout_fields(uasset_class_schema_registry* registry,
                                           uasset_error* error) {
    uasset_class_layout_field inner[2]{};
    inner[0].name = "signed";
    inner[0].kind = UASSET_CLASS_FIELD_INT32;
    inner[0].repeat_count = 1U;
    inner[1].name = "byte";
    inner[1].kind = UASSET_CLASS_FIELD_UINT8;
    inner[1].repeat_count = 1U;
    uasset_status status = uasset_class_schema_registry_register_layout(
        registry, "AllocationFailureInner", inner, 2U, error);
    if (status != UASSET_OK) {
        return status;
    }
    uasset_class_layout_field fields[8]{};
    fields[0].name = "magic";
    fields[0].kind = UASSET_CLASS_FIELD_UINT32;
    fields[0].repeat_count = 1U;
    fields[1].name = "tag";
    fields[1].kind = UASSET_CLASS_FIELD_FNAME;
    fields[1].repeat_count = 1U;
    fields[2].name = "label";
    fields[2].kind = UASSET_CLASS_FIELD_FSTRING;
    fields[2].repeat_count = 1U;
    fields[3].name = "value";
    fields[3].kind = UASSET_CLASS_FIELD_UINT16;
    fields[3].repeat_count = 2U;
    fields[4].name = "import_ref";
    fields[4].kind = UASSET_CLASS_FIELD_PACKAGE_REF;
    fields[4].repeat_count = 1U;
    fields[5].name = "inner";
    fields[5].kind = UASSET_CLASS_FIELD_NESTED_LAYOUT;
    fields[5].repeat_count = 1U;
    fields[5].nested_layout_name = "AllocationFailureInner";
    fields[6].kind = UASSET_CLASS_FIELD_TAGGED_STREAM_BOUNDARY;
    fields[6].repeat_count = 1U;
    fields[7].name = "after";
    fields[7].kind = UASSET_CLASS_FIELD_FLOAT64;
    fields[7].repeat_count = 1U;
    return uasset_class_schema_registry_register_layout(registry, kLongLayoutName, fields, 8U,
                                                        error);
}

uasset_class_schema_registry* make_long_layout_registry() {
    uasset_class_schema_registry* registry = uasset_class_schema_registry_create(nullptr);
    if (registry == nullptr) {
        return nullptr;
    }
    uasset_class_layout_field fields[1]{};
    fields[0].name = kLongFieldName;
    fields[0].kind = UASSET_CLASS_FIELD_UINT32;
    fields[0].repeat_count = 1U;
    if (uasset_class_schema_registry_register_layout(registry, kLongLayoutName, fields, 1U,
                                                     nullptr) != UASSET_OK) {
        uasset_class_schema_registry_release(registry);
        return nullptr;
    }
    return registry;
}

void sweep_class_schema_registry() {
    sweep_core_pointer(
        "uasset_class_schema_registry_create",
        [](uasset_error* error) { return uasset_class_schema_registry_create(error); },
        [](uasset_class_schema_registry* registry) {
            uasset_class_schema_registry_release(registry);
        });
    uasset_class_layout_field fields[1]{};
    fields[0].name = kLongFieldName;
    fields[0].kind = UASSET_CLASS_FIELD_UINT32;
    fields[0].repeat_count = 1U;
    sweep_core_resource_status<uasset_class_schema_registry*>(
        "uasset_class_schema_registry_register_layout",
        []() { return uasset_class_schema_registry_create(nullptr); },
        [](uasset_class_schema_registry* registry) {
            uasset_class_schema_registry_release(registry);
        },
        [&fields](uasset_class_schema_registry* registry, uasset_error* error) {
            return uasset_class_schema_registry_register_layout(registry, kLongLayoutName, fields,
                                                                1U, error);
        });
    uasset_class_layout_registration registration{};
    registration.struct_size = static_cast<std::uint32_t>(sizeof(registration));
    registration.class_path = kLongClassPath;
    registration.layout_name = kLongLayoutName;
    registration.min_ue5 = 0;
    registration.max_ue5 = 0;
    sweep_core_resource_status<uasset_class_schema_registry*>(
        "uasset_class_schema_registry_register_class", make_long_layout_registry,
        [](uasset_class_schema_registry* registry) {
            uasset_class_schema_registry_release(registry);
        },
        [&registration](uasset_class_schema_registry* registry, uasset_error* error) {
            return uasset_class_schema_registry_register_class(registry, &registration, error);
        });
}

void check_class_schema_getters() {
    CorePackageOwner package = make_class_schema_package();
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    RegistryOwner owner;
    owner.registry = uasset_class_schema_registry_create(nullptr);
    CHECK(owner.registry != nullptr);
    if (owner.registry == nullptr) {
        return;
    }
    uasset_error error{};
    CHECK(register_class_layout_fields(owner.registry, &error) == UASSET_OK);
    uasset_class_layout_registration registration{};
    registration.struct_size = static_cast<std::uint32_t>(sizeof(registration));
    registration.class_path = "/Script/TestModule.TestAsset";
    registration.layout_name = kLongLayoutName;
    registration.min_ue5 = 0;
    registration.max_ue5 = 0;
    registration.allow_opaque_tail = 1U;
    CHECK(uasset_class_schema_registry_register_class(owner.registry, &registration, &error) ==
          UASSET_OK);
    ClassDecodeOwner decoded;
    CHECK(uasset_package_decode_class_layout(package.get(), owner.registry, 0U, &decoded.decode,
                                             &error) == UASSET_OK);
    CHECK(decoded.decode != nullptr);
    if (decoded.decode == nullptr) {
        return;
    }
    uasset_class_object_decode_info info{};
    check_zero_allocations("uasset_class_object_decode_get_info", [&]() -> uasset_status {
        return uasset_class_object_decode_get_info(decoded.decode, &info, nullptr);
    });
    uasset_string text{};
    check_zero_allocations_with_cleanup(
        "uasset_class_object_decode_get_class_path",
        [&]() -> uasset_status {
            return uasset_class_object_decode_get_class_path(decoded.decode, &text, nullptr);
        },
        [&]() { uasset_string_release(&text); });
    uasset_string layout{};
    check_zero_allocations_with_cleanup(
        "uasset_class_object_decode_get_layout_name",
        [&]() -> uasset_status {
            return uasset_class_object_decode_get_layout_name(decoded.decode, &layout, nullptr);
        },
        [&]() { uasset_string_release(&layout); });
    uasset_class_decoded_field_info field{};
    check_zero_allocations("uasset_class_object_decode_get_field", [&]() -> uasset_status {
        return uasset_class_object_decode_get_field(decoded.decode, 0U, &field, nullptr);
    });
    uasset_string field_name{};
    check_zero_allocations_with_cleanup(
        "uasset_class_object_decode_get_field_name",
        [&]() -> uasset_status {
            return uasset_class_object_decode_get_field_name(decoded.decode, 0U, &field_name,
                                                             nullptr);
        },
        [&]() { uasset_string_release(&field_name); });
    uasset_string field_string{};
    check_zero_allocations_with_cleanup(
        "uasset_class_object_decode_get_field_string",
        [&]() -> uasset_status {
            return uasset_class_object_decode_get_field_string(decoded.decode, 2U, &field_string,
                                                               nullptr);
        },
        [&]() { uasset_string_release(&field_string); });
}

void sweep_external_schema_context() {
    sweep_core_pointer(
        "uasset_external_schema_context_create",
        [](uasset_error* error) -> uasset_external_schema_context* {
            uasset_external_schema_context* context = nullptr;
            if (uasset_external_schema_context_create(nullptr, &context, error) != UASSET_OK) {
                return nullptr;
            }
            return context;
        },
        [](uasset_external_schema_context* context) {
            uasset_external_schema_context_release(context);
        });
}

void test_external_context() {
    sweep_core_pointer(
        "uasset_external_schema_context_create",
        [](uasset_error* error) -> uasset_external_schema_context* {
            uasset_external_schema_context* context = nullptr;
            if (uasset_external_schema_context_create(nullptr, &context, error) != UASSET_OK) {
                return nullptr;
            }
            return context;
        },
        [](uasset_external_schema_context* context) {
            uasset_external_schema_context_release(context);
        });
    CorePackageOwner package = make_class_schema_package();
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const char* long_path = "/Game/AllocationFailureExternalPackagePath";
    sweep_core_resource_status<uasset_external_schema_context*>(
        "uasset_external_schema_context_add_package",
        []() {
            uasset_external_schema_context* context = nullptr;
            if (uasset_external_schema_context_create(nullptr, &context, nullptr) != UASSET_OK) {
                return static_cast<uasset_external_schema_context*>(nullptr);
            }
            return context;
        },
        [](uasset_external_schema_context* context) {
            uasset_external_schema_context_release(context);
        },
        [&package, long_path](uasset_external_schema_context* context, uasset_error* e) {
            return uasset_external_schema_context_add_package(context, long_path, package.get(), e);
        });
    uasset_external_schema_context* context = nullptr;
    uasset_error error{};
    CHECK(uasset_external_schema_context_create(nullptr, &context, &error) == UASSET_OK);
    CHECK(context != nullptr);
    if (context == nullptr) {
        return;
    }
    CHECK(uasset_external_schema_context_add_package(context, long_path, package.get(), &error) ==
          UASSET_OK);
    check_zero_allocations_releasing(
        "uasset_external_schema_context_remove_package", [&]() -> uasset_status {
            return uasset_external_schema_context_remove_package(context, long_path, nullptr);
        });
    CHECK(uasset_external_schema_context_add_package(context, long_path, package.get(), &error) ==
          UASSET_OK);
    check_zero_allocations_releasing(
        "uasset_external_schema_context_clear",
        [&]() -> uasset_status { return uasset_external_schema_context_clear(context, nullptr); });
    uasset_external_schema_context_release(context);
}

void sweep_enum_exports() {
    CorePackageOwner package = make_core_enum_package();
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    EnumOwner owner;
    uasset_error error{};
    CHECK(uasset_package_decode_enum_object(package.get(), 0U, &owner.object, &error) == UASSET_OK);
    CHECK(owner.object != nullptr);
    if (owner.object == nullptr) {
        return;
    }
    uasset_enum_object_info info{};
    check_zero_allocations("uasset_enum_object_get_info", [&]() -> uasset_status {
        return uasset_enum_object_get_info(owner.object, &info, nullptr);
    });
    uasset_string path{};
    check_zero_allocations_with_cleanup(
        "uasset_enum_object_get_class_path",
        [&]() -> uasset_status {
            return uasset_enum_object_get_class_path(owner.object, &path, nullptr);
        },
        [&]() { uasset_string_release(&path); });
    uasset_enum_object_property_info property{};
    check_zero_allocations("uasset_enum_object_get_property", [&]() -> uasset_status {
        return uasset_enum_object_get_property(owner.object, 0U, &property, nullptr);
    });
    struct ValueOutputs {
        uasset_property_value* value = nullptr;
    };
    sweep_core_operation<ValueOutputs>(
        "uasset_enum_object_decode_property_value", ValueOutputs{},
        [&](ValueOutputs& o, uasset_error* e) {
            return uasset_enum_object_decode_property_value(package.get(), owner.object, 0U,
                                                            &o.value, e);
        },
        [](ValueOutputs& o) { uasset_property_value_release(o.value); });
    uasset_property_lookup_key key{};
    key.struct_size = static_cast<std::uint32_t>(sizeof(key));
    key.flags = UASSET_PROPERTY_KEY_HAS_NAME;
    key.name.index = 8;
    struct LookupOutput {
        uasset_property_lookup_result* result = nullptr;
    };
    sweep_core_operation<LookupOutput>(
        "uasset_enum_object_lookup_properties", LookupOutput{},
        [&](LookupOutput& o, uasset_error* e) {
            return uasset_enum_object_lookup_properties(package.get(), owner.object, &key,
                                                        &o.result, e);
        },
        [](LookupOutput& o) { uasset_property_lookup_result_release(o.result); });
    LookupOwner owner_lookup;
    CHECK(uasset_enum_object_lookup_properties(package.get(), owner.object, &key,
                                               &owner_lookup.result, &error) == UASSET_OK);
    if (owner_lookup.result != nullptr) {
        sweep_core_operation<ValueOutputs>(
            "uasset_property_lookup_result_decode_value", ValueOutputs{},
            [&](ValueOutputs& o, uasset_error* e) {
                return uasset_property_lookup_result_decode_value(
                    package.get(), owner_lookup.result, 0U, &o.value, e);
            },
            [](ValueOutputs& o) { uasset_property_value_release(o.value); });
    }
}

} // namespace

int main() {
    sweep_class_schema_registry();
    check_class_schema_getters();
    sweep_external_schema_context();
    test_external_context();
    sweep_enum_exports();
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_core_schema_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation core schema check(s) failed\n", GFailures);
    return 1;
}
