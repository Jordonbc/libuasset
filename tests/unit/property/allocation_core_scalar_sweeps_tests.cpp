#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/binary_primitives.h>
#include <libuasset/advanced/package/compressed_buffer.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/string_validation.h>
#include <libuasset/advanced/package/strip_data_flags.h>
#include <libuasset/advanced/property/array.h>
#include <libuasset/advanced/property/bool.h>
#include <libuasset/advanced/property/container_write.h>
#include <libuasset/advanced/property/core_struct.h>
#include <libuasset/advanced/property/float_struct.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/lwc.h>
#include <libuasset/advanced/property/native_geometry.h>
#include <libuasset/advanced/property/numeric.h>
#include <libuasset/advanced/property/property_types.h>
#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "support/allocation/allocation_core_support.h"
#include "support/allocation/allocation_failure_support.h"

using namespace allocation_test;

namespace {

constexpr std::int32_t kUe4Current = 522;
constexpr std::int32_t kUe5None = 0;
constexpr std::int32_t kUe5PreLwc = 1003;
constexpr const char* kLongText = "AllocationFailureLongCoreScalarText";
constexpr const char* kBranchName = "++UE5+AllocationFailure";
constexpr lu_custom_version_key kCustomVersionKey{0x11223344U, 0x55667788U, 0x99AABBCCU,
                                                  0xDDEEFF00U};

void append_u16(CoreBytes& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

CoreBytes make_engine_version_wire() {
    CoreBytes out;
    append_u16(out, 5U);
    append_u16(out, 4U);
    append_u16(out, 0U);
    core_put_u32(out, 123456U);
    core_put_fstring(out, kBranchName);
    return out;
}

CoreBytes make_fstring_wire(const char* text) {
    CoreBytes out;
    const std::size_t length = std::strlen(text);
    core_put_u32(out, static_cast<std::uint32_t>(length + 1U));
    for (std::size_t index = 0U; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
    out.push_back(0U);
    return out;
}

CoreBytes make_utf8_wire(const char* text) {
    CoreBytes out;
    const std::size_t length = std::strlen(text);
    core_put_u32(out, static_cast<std::uint32_t>(length));
    for (std::size_t index = 0U; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
    return out;
}

void sweep_fstring_exports() {
    CoreBytes ansi(kLongText, kLongText + std::strlen(kLongText));
    const lu_fstring_view create_view{static_cast<std::uint32_t>(LU_FSTRING_ANSI), ansi.size(),
                                      ansi.data(), nullptr};
    struct FStringOutputs {
        lu_fstring_value* value = nullptr;
    };
    sweep_core_operation<FStringOutputs>(
        "lu_fstring_create", FStringOutputs{},
        [create_view](FStringOutputs& o, lu_error* e) {
            return lu_fstring_create(&create_view, &o.value, e);
        },
        [](FStringOutputs& o) { lu_fstring_release(o.value); });

    lu_fstring_value* created = nullptr;
    lu_error create_error{};
    CHECK(lu_fstring_create(&create_view, &created, &create_error) == LU_OK);
    CHECK(created != nullptr);
    if (created == nullptr) {
        return;
    }

    const CoreBytes wire = make_fstring_wire(kLongText);
    sweep_core_operation<FStringOutputs>(
        "lu_fstring_decode", FStringOutputs{},
        [&wire](FStringOutputs& o, lu_error* e) {
            return lu_fstring_decode(0U, wire.data(), wire.size(), &o.value, e);
        },
        [](FStringOutputs& o) { lu_fstring_release(o.value); });

    struct EncodeOutputs {
        std::uint8_t* data = nullptr;
        std::size_t size = 0U;
    };
    sweep_core_operation<EncodeOutputs>(
        "lu_fstring_encode", EncodeOutputs{},
        [created](EncodeOutputs& o, lu_error* e) {
            return lu_fstring_encode(created, 0U, &o.data, &o.size, e);
        },
        [](EncodeOutputs& o) { lu_buffer_release(o.data); });

    struct ValidationOutputs {
        lu_string_wire_validation_info info{};
        std::size_t consumed = 0U;
    };
    sweep_core_operation<ValidationOutputs>(
        "lu_fstring_validate_wire", ValidationOutputs{},
        [&wire](ValidationOutputs& o, lu_error* e) {
            return lu_fstring_validate_wire(0U, wire.data(), wire.size(), 0U, &o.info, &o.consumed,
                                            e);
        },
        [](ValidationOutputs&) {});

    const CoreBytes utf8 = make_utf8_wire(kLongText);
    sweep_core_operation<ValidationOutputs>(
        "lu_utf8_string_validate_wire", ValidationOutputs{},
        [&utf8](ValidationOutputs& o, lu_error* e) {
            return lu_utf8_string_validate_wire(0U, utf8.data(), utf8.size(), 0U, &o.info,
                                                &o.consumed, e);
        },
        [](ValidationOutputs&) {});

    lu_fstring_view view{};
    check_zero_allocations("lu_fstring_get_view", [&]() -> lu_status {
        return lu_fstring_get_view(created, &view, nullptr);
    });
    lu_fstring_release(created);
}

void sweep_engine_version_and_custom_versions() {
    const CoreBytes wire = make_engine_version_wire();
    struct EngineOutputs {
        lu_engine_version_info info{};
        lu_string branch{};
        std::size_t consumed = 0U;
    };
    sweep_core_operation<EngineOutputs>(
        "lu_engine_version_decode", EngineOutputs{},
        [&wire](EngineOutputs& o, lu_error* e) {
            return lu_engine_version_decode(0U, wire.data(), wire.size(), &o.info, &o.branch,
                                            &o.consumed, e);
        },
        [](EngineOutputs& o) { lu_string_release(&o.branch); });

    CorePackageOwner warmup(lu_package_create(nullptr), lu_package_release);
    CHECK(warmup != nullptr);
    if (warmup == nullptr) {
        return;
    }
    CHECK(lu_package_declare_custom_version(warmup.get(), kCustomVersionKey, 7, nullptr) == LU_OK);
    warmup.reset();
    sweep_core_status_retaining("lu_custom_version_register", [](lu_error* e) {
        return lu_custom_version_register(kCustomVersionKey, kLongText, 7, 1U, e);
    });
}

void sweep_container_encoding() {
    const std::array<lu_container_write_schema_step, 2U> schema{
        {{LU_FIXED_CONTAINER_ARRAY, 0U}, {LU_FIXED_CONTAINER_BOOL, 0U}}};
    std::array<lu_container_write_node, 3U> nodes{};
    nodes[0].kind = LU_FIXED_CONTAINER_ARRAY;
    nodes[0].child_count = 2U;
    nodes[1].kind = LU_FIXED_CONTAINER_BOOL;
    nodes[1].value.boolean = 1U;
    nodes[2].kind = LU_FIXED_CONTAINER_BOOL;
    nodes[2].value.boolean = 0U;
    struct EncodeOutputs {
        std::uint8_t* data = nullptr;
        std::size_t size = 0U;
    };
    sweep_core_operation<EncodeOutputs>(
        "lu_encode_container_value", EncodeOutputs{},
        [&schema, &nodes](EncodeOutputs& o, lu_error* e) {
            return lu_encode_container_value(schema.data(), schema.size(), nodes.data(),
                                             nodes.size(), 0U, nullptr, &o.data, &o.size, e);
        },
        [](EncodeOutputs& o) { lu_buffer_release(o.data); });
}

void check_scalar_exports_allocation_free() {
    const std::uint8_t zero_byte = 0U;
    const std::uint8_t one_byte = 1U;
    std::uint8_t bool_out = 0U;
    check_zero_allocations("lu_bool_value_decode", [&]() -> lu_status {
        return lu_bool_value_decode(&one_byte, 1U, &bool_out, nullptr);
    });
    check_zero_allocations("lu_bool_value_encode", [&]() -> lu_status {
        return lu_bool_value_encode(1U, &bool_out, 1U, nullptr);
    });
    const std::uint8_t archive_true[4] = {1U, 0U, 0U, 0U};
    check_zero_allocations("lu_archive_bool_decode", [&]() -> lu_status {
        return lu_archive_bool_decode(0U, archive_true, sizeof(archive_true), &bool_out, nullptr);
    });

    std::array<std::uint8_t, 12U> core_wire{};
    lu_core_struct_value core_value{};
    check_zero_allocations("lu_core_struct_wire_size", [&]() -> lu_status {
        return lu_core_struct_wire_size(LU_CORE_INT_VECTOR) == 12U ? LU_OK : LU_ERROR_INTERNAL;
    });
    check_zero_allocations("lu_core_struct_decode", [&]() -> lu_status {
        return lu_core_struct_decode(LU_CORE_INT_VECTOR, 0U, core_wire.data(), core_wire.size(),
                                     &core_value, nullptr);
    });
    check_zero_allocations("lu_core_struct_encode", [&]() -> lu_status {
        return lu_core_struct_encode(&core_value, 0U, core_wire.data(), core_wire.size(), nullptr);
    });

    std::uint32_t crc = 0U;
    check_zero_allocations("lu_crc32_mpeg", [&]() -> lu_status {
        return lu_crc32_mpeg(archive_true, sizeof(archive_true), 0xFFFFFFFFU, &crc, nullptr);
    });

    const lu_float_struct_format float_format{LU_FLOAT_STRUCT_VECTOR3F, kUe4Current, kUe5None, 0U};
    std::array<std::uint8_t, 12U> float_wire{};
    lu_float_struct_value float_value{};
    std::size_t float_size = 0U;
    check_zero_allocations("lu_float_struct_wire_size", [&]() -> lu_status {
        return lu_float_struct_wire_size(&float_format, &float_size, nullptr);
    });
    check_zero_allocations("lu_float_struct_decode", [&]() -> lu_status {
        return lu_float_struct_decode(&float_format, float_wire.data(), float_wire.size(),
                                      &float_value, nullptr);
    });
    check_zero_allocations("lu_float_struct_encode", [&]() -> lu_status {
        return lu_float_struct_encode(&float_format, &float_value, float_wire.data(),
                                      float_wire.size(), nullptr);
    });

    const lu_float_struct_format lwc_format{LU_FLOAT_STRUCT_VECTOR, kUe4Current, kUe5PreLwc, 0U};
    lu_float_struct_value lwc_input{};
    lwc_input.kind = LU_FLOAT_STRUCT_VECTOR;
    lwc_input.component_width = LU_FLOAT_STRUCT_BINARY32;
    lu_float_struct_value lwc_output{};
    check_zero_allocations("lu_lwc_promote_float_struct", [&]() -> lu_status {
        return lu_lwc_promote_float_struct(&lwc_format, &lwc_input, &lwc_output, nullptr);
    });

    const lu_native_geometry_format geometry_format{LU_NATIVE_MATRIX44F, kUe4Current, kUe5None, 0U};
    std::array<std::uint8_t, 64U> geometry_wire{};
    lu_native_geometry_value geometry_value{};
    std::size_t geometry_size = 0U;
    check_zero_allocations("lu_native_geometry_wire_size", [&]() -> lu_status {
        return lu_native_geometry_wire_size(&geometry_format, &geometry_size, nullptr);
    });
    check_zero_allocations("lu_native_geometry_decode", [&]() -> lu_status {
        return lu_native_geometry_decode(&geometry_format, geometry_wire.data(),
                                         geometry_wire.size(), &geometry_value, nullptr);
    });
    check_zero_allocations("lu_native_geometry_encode", [&]() -> lu_status {
        return lu_native_geometry_encode(&geometry_format, &geometry_value, geometry_wire.data(),
                                         geometry_wire.size(), nullptr);
    });
    const lu_native_geometry_format geometry_lwc{LU_NATIVE_MATRIX, kUe4Current, kUe5PreLwc, 0U};
    lu_native_geometry_value geometry_input{};
    geometry_input.kind = LU_NATIVE_MATRIX;
    geometry_input.component_width = LU_FLOAT_STRUCT_BINARY32;
    lu_native_geometry_value geometry_output{};
    check_zero_allocations("lu_lwc_promote_native_geometry", [&]() -> lu_status {
        return lu_lwc_promote_native_geometry(&geometry_lwc, &geometry_input, &geometry_output,
                                              nullptr);
    });

    lu_numeric_value numeric_out{};
    check_zero_allocations("lu_numeric_decode", [&]() -> lu_status {
        return lu_numeric_decode(LU_NUMERIC_INT32, 0U, archive_true, 4U, &numeric_out, nullptr);
    });
    std::array<std::uint8_t, 4U> numeric_wire{};
    check_zero_allocations("lu_numeric_encode", [&]() -> lu_status {
        return lu_numeric_encode(&numeric_out, 0U, numeric_wire.data(), numeric_wire.size(),
                                 nullptr);
    });
    std::size_t array_size = 0U;
    check_zero_allocations("lu_numeric_array_wire_size", [&]() -> lu_status {
        return lu_numeric_array_wire_size(LU_NUMERIC_INT32, 1U, &array_size, nullptr);
    });
    std::array<std::uint8_t, 8U> array_wire{};
    array_wire[0] = 1U;
    std::uint32_t array_count = 0U;
    check_zero_allocations("lu_numeric_array_decode", [&]() -> lu_status {
        return lu_numeric_array_decode(LU_NUMERIC_INT32, 0U, array_wire.data(), array_wire.size(),
                                       &numeric_out, 1U, &array_count, nullptr);
    });
    check_zero_allocations("lu_numeric_array_encode", [&]() -> lu_status {
        return lu_numeric_array_encode(LU_NUMERIC_INT32, 0U, &numeric_out, 1U, array_wire.data(),
                                       array_wire.size(), nullptr);
    });

    const std::uint8_t strip_wire[2] = {0x03U, 0x07U};
    lu_strip_data_flags strip_out{};
    std::size_t strip_consumed = 0U;
    check_zero_allocations("lu_strip_data_flags_decode", [&]() -> lu_status {
        return lu_strip_data_flags_decode(strip_wire, sizeof(strip_wire), &strip_out,
                                          &strip_consumed, nullptr);
    });

    const CoreBytes expression_wire(28U, 0U);
    lu_expression_input_info expression_info{};
    std::size_t expression_consumed = 0U;
    check_zero_allocations("lu_expression_input_decode", [&]() -> lu_status {
        return lu_expression_input_decode(0U, expression_wire.data(), expression_wire.size(), 0U,
                                          0U, &expression_info, &expression_consumed, nullptr);
    });

    check_zero_allocations("lu_object_paths_equal", [&]() -> lu_status {
        std::uint8_t equal = 0U;
        return lu_object_paths_equal("/Game/AllocationFailure", "/game/allocationfailure", &equal,
                                     nullptr);
    });

    lu_property_type_name_info type_name_info{};
    check_zero_allocations("lu_property_type_classify_name", [&]() -> lu_status {
        return lu_property_type_classify_name("IntProperty", &type_name_info, nullptr);
    });
    const lu_value_type_desc descriptor{static_cast<std::uint32_t>(sizeof(lu_value_type_desc)),
                                        "IntProperty",
                                        0U,
                                        nullptr,
                                        0U,
                                        {0U, 0U, 0U}};
    lu_property_type_descriptor_info descriptor_info{};
    check_zero_allocations("lu_property_type_validate_descriptor", [&]() -> lu_status {
        return lu_property_type_validate_descriptor(&descriptor, &descriptor_info, nullptr);
    });

    (void)zero_byte;
}

} // namespace

int main() {
    sweep_fstring_exports();
    sweep_engine_version_and_custom_versions();
    sweep_container_encoding();
    check_scalar_exports_allocation_free();
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_core_scalar_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d core scalar allocation check(s) failed\n", GFailures);
    return 1;
}
