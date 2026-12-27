// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/schema/schema_registry.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "schema/schema_list.h"
#include "schema/schema_registry.h"

#include "api/advanced/schema/c_api_schema_internal.h"
#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using NamesOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

enum TestName : uint32_t {
    N_NONE = 0,
    N_INT_PROPERTY,
    N_BOOL_PROPERTY,
    N_STRUCT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_MAP_PROPERTY,
    N_ENUM_PROPERTY,
    N_FIELDPATH_PROPERTY,
    N_VERSE_CLASS_PROPERTY,
    N_SOFT_CLASS_PROPERTY,
    N_FIELD_A,
    N_FIELD_B,
    N_KEY_ONE,
    N_KEY_TWO,
    N_REP_NOTIFY,
    N_FIELD_CLASS,
    N_INNER_FIELD,
    N_MAP_KEY_FIELD,
    N_MAP_VALUE_FIELD,
    N_UNDERLYING_FIELD,
    N_EXTERNAL_PROPERTY,
    N_EXTERNAL_NAME,
    N_NAME_COUNT
};

static_assert(N_NONE == 0, "GNames enum must start at zero");
static_assert(N_INT_PROPERTY == N_NONE + 1, "GNames enum must be contiguous");
static_assert(N_BOOL_PROPERTY == N_INT_PROPERTY + 1, "GNames enum must be contiguous");
static_assert(N_STRUCT_PROPERTY == N_BOOL_PROPERTY + 1, "GNames enum must be contiguous");
static_assert(N_ARRAY_PROPERTY == N_STRUCT_PROPERTY + 1, "GNames enum must be contiguous");
static_assert(N_MAP_PROPERTY == N_ARRAY_PROPERTY + 1, "GNames enum must be contiguous");
static_assert(N_ENUM_PROPERTY == N_MAP_PROPERTY + 1, "GNames enum must be contiguous");
static_assert(N_FIELDPATH_PROPERTY == N_ENUM_PROPERTY + 1, "GNames enum must be contiguous");
static_assert(N_VERSE_CLASS_PROPERTY == N_FIELDPATH_PROPERTY + 1, "GNames enum must be contiguous");
static_assert(N_SOFT_CLASS_PROPERTY == N_VERSE_CLASS_PROPERTY + 1,
              "GNames enum must be contiguous");
static_assert(N_FIELD_A == N_SOFT_CLASS_PROPERTY + 1, "GNames enum must be contiguous");
static_assert(N_FIELD_B == N_FIELD_A + 1, "GNames enum must be contiguous");
static_assert(N_KEY_ONE == N_FIELD_B + 1, "GNames enum must be contiguous");
static_assert(N_KEY_TWO == N_KEY_ONE + 1, "GNames enum must be contiguous");
static_assert(N_REP_NOTIFY == N_KEY_TWO + 1, "GNames enum must be contiguous");
static_assert(N_FIELD_CLASS == N_REP_NOTIFY + 1, "GNames enum must be contiguous");
static_assert(N_INNER_FIELD == N_FIELD_CLASS + 1, "GNames enum must be contiguous");
static_assert(N_MAP_KEY_FIELD == N_INNER_FIELD + 1, "GNames enum must be contiguous");
static_assert(N_MAP_VALUE_FIELD == N_MAP_KEY_FIELD + 1, "GNames enum must be contiguous");
static_assert(N_UNDERLYING_FIELD == N_MAP_VALUE_FIELD + 1, "GNames enum must be contiguous");
static_assert(N_EXTERNAL_PROPERTY == N_UNDERLYING_FIELD + 1, "GNames enum must be contiguous");
static_assert(N_EXTERNAL_NAME == N_EXTERNAL_PROPERTY + 1, "GNames enum must be contiguous");
static_assert(N_NAME_COUNT == N_EXTERNAL_NAME + 1, "GNames enum must be contiguous");

const char* const GNames[N_NAME_COUNT] = {
    "None",
    "IntProperty",
    "BoolProperty",
    "StructProperty",
    "ArrayProperty",
    "MapProperty",
    "EnumProperty",
    "FieldPathProperty",
    "VerseClassProperty",
    "SoftClassProperty",
    "FieldA",
    "FieldB",
    "KeyOne",
    "KeyTwo",
    "RepNotify",
    "FieldClass",
    "InnerField",
    "MapKeyField",
    "MapValueField",
    "UnderlyingField",
    "PluginProperty",
    "ExternalName",
};

static_assert(sizeof(GNames) / sizeof(GNames[0]) == N_NAME_COUNT, "GNames count must match enum");

/** Independent little-endian wire builder mirroring the schema list format. */
struct Wire {
    std::vector<uint8_t> bytes;
    bool swapped = false;

    void u8(uint8_t value) {
        bytes.push_back(value);
    }
    void u16(uint16_t value) {
        put(value, 2U);
    }
    void u32(uint32_t value) {
        put(value, 4U);
    }
    void u64(uint64_t value) {
        put(value, 8U);
    }
    void f32(float value) {
        uint32_t bits = 0U;
        std::memcpy(&bits, &value, sizeof(bits));
        u32(bits);
    }
    void f64(double value) {
        uint64_t bits = 0U;
        std::memcpy(&bits, &value, sizeof(bits));
        u64(bits);
    }
    void put(uint64_t value, size_t width) {
        for (size_t i = 0; i < width; ++i) {
            const size_t shift = swapped ? (width - 1U - i) * 8U : i * 8U;
            bytes.push_back(static_cast<uint8_t>((value >> shift) & 0xFFU));
        }
    }
    void name(uint32_t index, int32_t number = 0) {
        u32(index);
        u32(static_cast<uint32_t>(number));
    }
    void fstring(const char* text) {
        const size_t length = std::strlen(text);
        u32(static_cast<uint32_t>(length + 1U));
        for (size_t i = 0; i <= length; ++i) {
            u8(static_cast<uint8_t>(text[i]));
        }
    }
    void ffield(uint32_t name_index, uint32_t flags, uint32_t metadata_present) {
        name(name_index);
        u32(flags);
        u32(metadata_present);
    }
    void fproperty(int32_t array_dim, int32_t element_size, uint64_t flags, uint16_t rep_index,
                   uint32_t notify, uint8_t condition) {
        u32(static_cast<uint32_t>(array_dim));
        u32(static_cast<uint32_t>(element_size));
        u64(flags);
        u16(rep_index);
        name(notify);
        u8(condition);
    }
};

NamesOwner make_package(bool swapped) {
    NamesOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    for (uint32_t i = 1U; i < N_NAME_COUNT; ++i) {
        uint32_t index = UINT32_MAX;
        CHECK(uasset_package_add_name(package.get(), GNames[i], &index, nullptr) == UASSET_OK &&
              index == i);
    }
    for (uint32_t i = 0U; i < 2U; ++i) {
        uasset_import_info import{};
        import.class_package.index = N_FIELD_A;
        import.class_name.index = N_FIELD_A;
        import.object_name.index = N_FIELD_A;
        import.outer_index = 0;
        uint32_t index = 0U;
        CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    }
    uasset_export_info info{};
    info.class_index = -1;
    info.object_name.index = N_FIELD_A;
    info.first_export_dependency = -1;
    uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &info, nullptr, 0U, &export_index, nullptr) ==
          UASSET_OK);
    package->package.byte_swapped = swapped;
    return package;
}

std::vector<uint8_t> encode_ok(const uasset_package* package, const uasset_schema_list* list,
                               size_t* consumed_out = nullptr) {
    uint8_t* data = nullptr;
    size_t size = 0U;
    uasset_error error{};
    const uasset_status status =
        uasset_package_encode_schema_list(package, list, 1U, &data, &size, &error);
    CHECK(status == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(data != nullptr);
    std::vector<uint8_t> result;
    if (data != nullptr) {
        result.assign(data, data + size);
    }
    uasset_buffer_release(data);
    if (consumed_out != nullptr) {
        *consumed_out = size;
    }
    return result;
}

/** Decodes bytes then re-encodes them and checks the exact independent wire. */
void round_trip(const uasset_package* package, const Wire& wire) {
    uasset_schema_list* list = nullptr;
    size_t consumed = 0U;
    uasset_error error{};
    const uasset_status status = uasset_package_decode_schema_list(
        package, wire.bytes.data(), wire.bytes.size(), 1U, &list, &consumed, &error);
    CHECK(status == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(list != nullptr && consumed == wire.bytes.size());
    if (list == nullptr) {
        return;
    }
    const std::vector<uint8_t> encoded = encode_ok(package, list);
    CHECK(encoded == wire.bytes);
    uasset_schema_list_release(list);
}

void basic_and_metadata(bool swapped) {
    NamesOwner package = make_package(swapped);
    Wire wire;
    wire.swapped = swapped;
    wire.u32(1U);
    wire.name(N_INT_PROPERTY);
    wire.ffield(N_FIELD_A, 1U, 1U);
    wire.u32(2U);
    wire.name(N_KEY_ONE);
    wire.fstring("first");
    wire.name(N_KEY_TWO);
    wire.fstring("second");
    wire.fproperty(2, 4, 0x1122334455667788ULL, 0x1234U, N_REP_NOTIFY, 9U);
    round_trip(package.get(), wire);
    round_trip(package.get(), wire);
    // Trailing bytes are not consumed and not emitted by a second pass.
    Wire trailing = wire;
    trailing.u8(0xAAU);
    uasset_schema_list* list = nullptr;
    size_t consumed = 0U;
    CHECK(uasset_package_decode_schema_list(package.get(), trailing.bytes.data(),
                                            trailing.bytes.size(), 1U, &list, &consumed,
                                            nullptr) == UASSET_OK);
    CHECK(list != nullptr && consumed == wire.bytes.size());
    if (list != nullptr) {
        const std::vector<uint8_t> encoded = encode_ok(package.get(), list);
        CHECK(encoded == wire.bytes);
        uasset_schema_list_release(list);
    }
}

void containers_and_extras(bool swapped) {
    NamesOwner package = make_package(swapped);
    Wire wire;
    wire.swapped = swapped;
    wire.u32(3U);
    // ArrayProperty with nested IntProperty.
    wire.name(N_ARRAY_PROPERTY);
    wire.ffield(N_FIELD_A, 0U, 0U);
    wire.fproperty(1, 8, 0U, 0U, N_NONE, 0U);
    wire.name(N_INT_PROPERTY);
    wire.ffield(N_INNER_FIELD, 0U, 0U);
    wire.fproperty(1, 4, 0U, 0U, N_NONE, 0U);
    // MapProperty with key Int and value Bool layout.
    wire.name(N_MAP_PROPERTY);
    wire.ffield(N_FIELD_A, 0U, 0U);
    wire.fproperty(1, 8, 0U, 0U, N_NONE, 0U);
    wire.name(N_INT_PROPERTY);
    wire.ffield(N_MAP_KEY_FIELD, 0U, 0U);
    wire.fproperty(1, 4, 0U, 0U, N_NONE, 0U);
    wire.name(N_BOOL_PROPERTY);
    wire.ffield(N_MAP_VALUE_FIELD, 0U, 0U);
    wire.fproperty(1, 1, 0U, 0U, N_NONE, 0U);
    wire.u8(1U);
    wire.u8(2U);
    wire.u8(3U);
    wire.u8(4U);
    wire.u8(1U);
    wire.u8(1U);
    // FieldPathProperty with PropertyClass FName.
    wire.name(N_FIELDPATH_PROPERTY);
    wire.ffield(N_FIELD_A, 0U, 0U);
    wire.fproperty(1, 8, 0U, 0U, N_NONE, 0U);
    wire.name(N_FIELD_CLASS);
    round_trip(package.get(), wire);
}

void verse_and_enum(bool swapped) {
    NamesOwner package = make_package(swapped);
    Wire wire;
    wire.swapped = swapped;
    wire.u32(2U);
    wire.name(N_ENUM_PROPERTY);
    wire.ffield(N_FIELD_A, 0U, 0U);
    wire.fproperty(1, 4, 0U, 0U, N_NONE, 0U);
    wire.u32(0U);
    wire.name(N_INT_PROPERTY);
    wire.ffield(N_UNDERLYING_FIELD, 0U, 0U);
    wire.fproperty(1, 4, 0U, 0U, N_NONE, 0U);
    wire.name(N_VERSE_CLASS_PROPERTY);
    wire.ffield(N_FIELD_B, 0U, 0U);
    wire.fproperty(1, 8, 0U, 0U, N_NONE, 0U);
    wire.u32(1U);
    wire.u32(static_cast<uint32_t>(-2));
    wire.u32(1U);
    wire.u32(0U);
    round_trip(package.get(), wire);
}

void private_extra_storage_and_projection() {
    libuasset::SchemaExtraRecord semantic{};
    semantic.kind = libuasset::SchemaExtraKind::nested_field;
    semantic.role = libuasset::GSchemaRoleInner;
    semantic.child_node_index = 17U;
    semantic.name = {3, 2};
    semantic.package_ref = -4;
    semantic.unsigned_value = 0x1234U;
    semantic.signed_value = -7;
    semantic.floating_value = 2.5;
    semantic.bool_value = true;
    semantic.has_name = true;
    semantic.has_package_ref = true;
    const uasset_schema_extra_info projected = libuasset::project_schema_extra(semantic);
    CHECK(projected.struct_size == sizeof(projected));
    CHECK(projected.kind == static_cast<std::uint32_t>(UASSET_SCHEMA_EXTRA_NESTED_FIELD));
    CHECK(projected.role == libuasset::GSchemaRoleInner && projected.child_node_index == 17U);
    CHECK(projected.name.index == 3 && projected.name.number == 2);
    CHECK(projected.package_ref == -4 && projected.unsigned_value == 0x1234U);
    CHECK(projected.signed_value == -7 && projected.floating_value == 2.5);
    CHECK(projected.bool_value == 1U && projected.has_name == 1U &&
          projected.has_package_ref == 1U);
}

void external_field_round_trip() {
    NamesOwner package = make_package(false);
    uasset_schema_registry* registry = uasset_schema_registry_create(nullptr);
    CHECK(registry != nullptr);
    const uasset_schema_extra_descriptor extras[] = {
        {UASSET_SCHEMA_EXTRA_UINT8, 0U, 0U},
        {UASSET_SCHEMA_EXTRA_INT16, 0U, 0U},
        {UASSET_SCHEMA_EXTRA_UINT16, 0U, 0U},
        {UASSET_SCHEMA_EXTRA_INT32, 0U, 0U},
        {UASSET_SCHEMA_EXTRA_UINT32, 0U, 0U},
        {UASSET_SCHEMA_EXTRA_INT64, 0U, 0U},
        {UASSET_SCHEMA_EXTRA_UINT64, 0U, 0U},
        {UASSET_SCHEMA_EXTRA_FLOAT32, 0U, 0U},
        {UASSET_SCHEMA_EXTRA_FLOAT64, 0U, 0U},
        {UASSET_SCHEMA_EXTRA_BOOL32, 0U, 0U},
        {UASSET_SCHEMA_EXTRA_FNAME, 0U, 0U},
        {UASSET_SCHEMA_EXTRA_PACKAGE_REF, 0U, 1U},
        {UASSET_SCHEMA_EXTRA_NESTED_FIELD, libuasset::GSchemaRoleInner, 0U},
    };
    uasset_schema_field_registration registration{};
    registration.struct_size = sizeof(registration);
    registration.extra_count = static_cast<uint32_t>(std::size(extras));
    registration.field_type_name = "PluginProperty";
    registration.extras = extras;
    CHECK(uasset_schema_registry_register_field(registry, &registration, nullptr) == UASSET_OK);

    Wire wire;
    wire.u32(1U);
    wire.name(N_EXTERNAL_PROPERTY);
    wire.ffield(N_FIELD_A, 0U, 0U);
    wire.fproperty(1, 8, 0U, 0U, N_NONE, 0U);
    wire.u8(7U);
    wire.u16(0xFFFEU);
    wire.u16(0xF123U);
    wire.u32(static_cast<uint32_t>(-5));
    wire.u32(0xFFFFFFF0U);
    wire.u64(0x0102030405060708ULL);
    wire.u64(0xFEDCBA9876543210ULL);
    wire.f32(1.5F);
    wire.f64(-2.25);
    wire.u32(1U);
    wire.name(N_EXTERNAL_NAME);
    wire.u32(1U);
    wire.name(N_INT_PROPERTY);
    wire.ffield(N_INNER_FIELD, 0U, 0U);
    wire.fproperty(1, 4, 0U, 0U, N_NONE, 0U);

    uasset_schema_list* list = nullptr;
    size_t consumed = 0U;
    uasset_error error{};
    CHECK(uasset_package_decode_schema_list_with_registry(package.get(), registry,
                                                          wire.bytes.data(), wire.bytes.size(), 1U,
                                                          &list, &consumed, &error) == UASSET_OK);
    CHECK(list != nullptr && consumed == wire.bytes.size());
    if (list != nullptr) {
        const std::vector<uint8_t> encoded = encode_ok(package.get(), list);
        CHECK(encoded == wire.bytes);
        uasset_schema_list_release(list);
    }
    uasset_schema_registry_release(registry);
}

void rejections() {
    NamesOwner package = make_package(false);
    uasset_schema_list* list = nullptr;
    size_t consumed = 0U;
    Wire empty;
    empty.u32(0U);
    CHECK(uasset_package_decode_schema_list(package.get(), empty.bytes.data(), empty.bytes.size(),
                                            1U, &list, &consumed, nullptr) == UASSET_OK);
    CHECK(list != nullptr);
    uint8_t* data = nullptr;
    size_t size = 99U;
    uasset_error error{};
    CHECK(uasset_package_encode_schema_list(package.get(), list, 0U, &data, &size, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(data == nullptr && size == 99U);
    CHECK(uasset_package_encode_schema_list(package.get(), list, 2U, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr && size == 99U);
    CHECK(uasset_package_encode_schema_list(package.get(), nullptr, 1U, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_encode_schema_list(nullptr, list, 1U, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_encode_schema_list(package.get(), list, 1U, nullptr, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_encode_schema_list(package.get(), list, 1U, &data, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_schema_list_release(list);

    // Unknown property kind in a captured snapshot must be rejected atomically.
    Wire wire;
    wire.u32(1U);
    wire.name(N_INT_PROPERTY);
    wire.ffield(N_FIELD_A, 0U, 0U);
    wire.fproperty(1, 4, 0U, 0U, N_NONE, 0U);
    CHECK(uasset_package_decode_schema_list(package.get(), wire.bytes.data(), wire.bytes.size(), 1U,
                                            &list, &consumed, nullptr) == UASSET_OK);
    CHECK(list != nullptr);
    if (list != nullptr) {
        list->nodes[1].info.property_kind = 999U;
        data = nullptr;
        size = 77U;
        CHECK(uasset_package_encode_schema_list(package.get(), list, 1U, &data, &size, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(data == nullptr && size == 77U);
    }
    uasset_schema_list_release(list);

    // Invalid public enum fields in a captured snapshot are rejected atomically
    // without loading an out-of-range integer as the C ABI enum.
    const auto expect_malformed = [&](void (*mutate)(uasset_schema_list*)) {
        list = nullptr;
        consumed = 0U;
        CHECK(uasset_package_decode_schema_list(package.get(), wire.bytes.data(), wire.bytes.size(),
                                                1U, &list, &consumed, nullptr) == UASSET_OK);
        CHECK(list != nullptr);
        if (list == nullptr) {
            return;
        }
        mutate(list);
        data = nullptr;
        size = 66U;
        error = {};
        CHECK(uasset_package_encode_schema_list(package.get(), list, 1U, &data, &size, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(data == nullptr && size == 66U);
        CHECK(error.code == UASSET_ERROR_MALFORMED_PROPERTY);
        uasset_schema_list_release(list);
    };
    expect_malformed([](uasset_schema_list* target) { target->nodes[1].info.kind = 77U; });
    expect_malformed([](uasset_schema_list* target) { target->nodes[0].info.kind = 5U; });
    expect_malformed([](uasset_schema_list* target) { target->nodes[1].info.role = 99U; });
    expect_malformed(
        [](uasset_schema_list* target) { target->nodes[1].info.property_kind = 999U; });

    // Out-of-range package index in a captured snapshot is rejected.
    Wire struct_wire;
    struct_wire.u32(1U);
    struct_wire.name(N_STRUCT_PROPERTY);
    struct_wire.ffield(N_FIELD_A, 0U, 0U);
    struct_wire.fproperty(1, 4, 0U, 0U, N_NONE, 0U);
    struct_wire.u32(1U);
    CHECK(uasset_package_decode_schema_list(package.get(), struct_wire.bytes.data(),
                                            struct_wire.bytes.size(), 1U, &list, &consumed,
                                            nullptr) == UASSET_OK);
    if (list != nullptr) {
        list->nodes[1].info.object_ref = 5;
        data = nullptr;
        size = 77U;
        CHECK(uasset_package_encode_schema_list(package.get(), list, 1U, &data, &size, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(data == nullptr && size == 77U);
        uasset_schema_list_release(list);
    }

    // Filtered packages reject schema list encoding.
    list = nullptr;
    CHECK(uasset_package_decode_schema_list(package.get(), empty.bytes.data(), empty.bytes.size(),
                                            1U, &list, &consumed, nullptr) == UASSET_OK);
    if (list != nullptr) {
        package->package.summary.package_flags |= libuasset::package_flags::kFilterEditorOnly;
        data = nullptr;
        size = 77U;
        CHECK(uasset_package_encode_schema_list(package.get(), list, 1U, &data, &size, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(data == nullptr && size == 77U);
        uasset_schema_list_release(list);
    }
}

} // namespace

int main() {
    private_extra_storage_and_projection();
    basic_and_metadata(false);
    basic_and_metadata(true);
    containers_and_extras(false);
    containers_and_extras(true);
    verse_and_enum(false);
    verse_and_enum(true);
    external_field_round_trip();
    rejections();
    return GFailures != 0 ? 1 : 0;
}
