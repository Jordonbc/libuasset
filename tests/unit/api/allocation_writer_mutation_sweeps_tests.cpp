// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/compressed_buffer.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/bool.h>
#include <libuasset/advanced/property/container_semantics.h>
#include <libuasset/advanced/property/delegates.h>
#include <libuasset/advanced/property/enum_property.h>
#include <libuasset/advanced/property/field_path.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/advanced/property/name_property.h>
#include <libuasset/advanced/property/native_shapes.h>
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/advanced/property/reference_values.h>
#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/advanced/property/struct_decode.h>
#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "support/allocation/allocation_core_support.h"
#include "support/allocation/allocation_failure_support.h"
#include "support/package/metadata_fixture.h"
#include "support/property/ftext_encode_fixture.h"
#include "support/property/tagged_reconstruction_fixture.h"

using namespace allocation_test;

namespace {

constexpr uint32_t kSentinelSize = 777U;
constexpr uint32_t kFixedSize8 = 8U;
constexpr uint32_t kFixedSize25 = 25U;
constexpr uint32_t kFormattingSize = 21U;
constexpr uint32_t kFixed4 = 4U;
constexpr uint32_t kFixed16 = 16U;

struct BufferOutput {
    uint8_t* data = nullptr;
    size_t size = 0U;
};

struct RecordOutput {
    uint8_t* data = nullptr;
    size_t size = 0U;
    size_t consumed = 0U;
};

struct Fixed4Output {
    uint8_t bytes[kFixed4];
};

struct Fixed8Output {
    uint8_t bytes[kFixedSize8];
};

struct Fixed25Output {
    uint8_t bytes[kFixedSize25];
};

struct BulkOutput {
    uint8_t bytes[96];
    size_t consumed;
};

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

template <typename Operation> void sweep_allocated_bytes(const char* label, Operation operation) {
    sweep_core_operation<BufferOutput>(
        label, BufferOutput{nullptr, kSentinelSize},
        [&](BufferOutput& output, uasset_error* error) -> uasset_status {
            return operation(&output.data, &output.size, error);
        },
        [](BufferOutput& output) {
            if (output.data != nullptr) {
                uasset_buffer_release(output.data);
            }
        });
}

template <typename Outputs, typename Operation>
void sweep_fixed_bytes(const char* label, Operation operation) {
    Outputs initial{};
    std::memset(&initial, 0xA5, sizeof(initial));
    sweep_core_operation<Outputs>(
        label, initial,
        [&](Outputs& output, uasset_error* error) -> uasset_status {
            return operation(output, error);
        },
        [](Outputs&) {});
}

template <typename Operation>
void sweep_ftext_setter(const char* label, long baseline, Operation operation) {
    sweep_allocation_failures(label, [&](long failure_index) {
        ftext_encode_test::Desc desc =
            ftext_encode_test::make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NONE);
        CHECK(desc != nullptr);
        if (desc == nullptr) {
            return SweepResult{};
        }
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result =
            injected_call(failure_index, [&]() { return operation(desc.get(), &error); });
        if (result.status == UASSET_OK) {
            CHECK(error.code == UASSET_OK);
        } else if (!result.escaped_exception) {
            check_structured_internal(error);
        }
        desc.reset();
        CHECK(live_allocations() == baseline);
        return result;
    });
}

/** Append one little-endian word to test schema wire bytes. */
void append_word(std::vector<uint8_t>& bytes, uint32_t value) {
    for (uint32_t index = 0U; index < 4U; ++index) {
        bytes.push_back(static_cast<uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void append_u16(std::vector<uint8_t>& bytes, uint16_t value) {
    bytes.push_back(static_cast<uint8_t>(value & 0xFFU));
    bytes.push_back(static_cast<uint8_t>((value >> 8U) & 0xFFU));
}

void append_name(std::vector<uint8_t>& bytes, uint32_t index, uint32_t number = 0U) {
    append_word(bytes, index);
    append_word(bytes, number);
}

PackageOwner make_property_package(bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (package == nullptr) {
        return package;
    }
    const char* const names[] = {"Count", "IntProperty", "bEnabled", "BoolProperty"};
    for (const char* text : names) {
        uint32_t index = 0U;
        if (uasset_package_add_name(package.get(), text, &index, nullptr) != UASSET_OK) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    package->package.summary.versions.ue5 = 1018;
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    return package;
}

void sweep_scalar_and_schema_exports() {
    sweep_fixed_bytes<Fixed4Output>(
        "uasset_archive_bool_encode", [](Fixed4Output& output, uasset_error* error) {
            return uasset_archive_bool_encode(1U, 0U, output.bytes, sizeof(output.bytes), error);
        });

    const uint8_t ansi[] = {'A'};
    const uasset_fstring_view view{static_cast<uint32_t>(UASSET_FSTRING_ANSI), sizeof(ansi), ansi,
                                   nullptr};
    sweep_allocated_bytes("uasset_fstring_encode_view",
                          [&view](uint8_t** data, size_t* size, uasset_error* error) {
                              return uasset_fstring_encode_view(&view, 0U, data, size, error);
                          });

    PackageOwner schema_package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(schema_package != nullptr);
    if (schema_package != nullptr) {
        uint32_t name_index = 0U;
        CHECK(uasset_package_add_name(schema_package.get(), "IntProperty", &name_index, nullptr) ==
                  UASSET_OK &&
              name_index == 1U);
        CHECK(uasset_package_add_name(schema_package.get(), "FieldA", &name_index, nullptr) ==
                  UASSET_OK &&
              name_index == 2U);
        std::vector<uint8_t> wire;
        append_word(wire, 1U);
        append_name(wire, 1U);
        append_name(wire, 2U);
        append_word(wire, 0U);
        append_word(wire, 0U);
        append_word(wire, 1U);
        append_word(wire, 4U);
        append_word(wire, 0U);
        append_word(wire, 0U);
        append_u16(wire, 0U);
        append_name(wire, 0U);
        wire.push_back(0U);
        uasset_schema_list* schema = nullptr;
        size_t consumed = 0U;
        uasset_error error{};
        const uasset_status decoded = uasset_package_decode_schema_list(
            schema_package.get(), wire.data(), wire.size(), 1U, &schema, &consumed, &error);
        CHECK(decoded == UASSET_OK && schema != nullptr);
        if (schema != nullptr) {
            sweep_allocated_bytes("uasset_package_encode_schema_list",
                                  [&](uint8_t** data, size_t* size, uasset_error* encode_error) {
                                      return uasset_package_encode_schema_list(schema_package.get(),
                                                                               schema, 1U, data,
                                                                               size, encode_error);
                                  });
            uasset_schema_list_release(schema);
        }
    }

    PackageOwner package = make_property_package(false);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const uasset_property_type_node int_nodes[] = {{{2, 0}, 0}};
    const uasset_property_type_node bool_nodes[] = {{{4, 0}, 0}};
    uasset_property_tag_desc count_desc{};
    count_desc.struct_size = sizeof(count_desc);
    count_desc.name = {1, 0};
    count_desc.type_nodes = int_nodes;
    count_desc.type_node_count = 1U;
    uasset_property_tag_desc bool_desc{};
    bool_desc.struct_size = sizeof(bool_desc);
    bool_desc.name = {3, 0};
    bool_desc.type_nodes = bool_nodes;
    bool_desc.type_node_count = 1U;
    bool_desc.bool_true = 1U;
    const uint8_t int_value[kFixed4] = {0x2AU, 0U, 0U, 0U};
    const uasset_property_stream_entry entries[] = {{&count_desc, int_value, sizeof(int_value)}};
    uasset_property_stream_desc stream_desc{};
    stream_desc.struct_size = sizeof(stream_desc);
    stream_desc.class_stream = 1U;
    stream_desc.entries = entries;
    stream_desc.entry_count = 1U;

    sweep_allocated_bytes("uasset_package_encode_property_type_tree",
                          [&](uint8_t** data, size_t* size, uasset_error* error_out) {
                              return uasset_package_encode_property_type_tree(
                                  package.get(), int_nodes, 1U, data, size, error_out);
                          });
    sweep_allocated_bytes("uasset_package_encode_property_tag",
                          [&](uint8_t** data, size_t* size, uasset_error* error_out) {
                              return uasset_package_encode_property_tag(package.get(), &count_desc,
                                                                        4U, data, size, error_out);
                          });
    sweep_allocated_bytes("uasset_package_encode_property_stream",
                          [&](uint8_t** data, size_t* size, uasset_error* error_out) {
                              return uasset_package_encode_property_stream(
                                  package.get(), &stream_desc, data, size, error_out);
                          });

    sweep_fixed_bytes<Fixed8Output>(
        "uasset_package_encode_name_value", [&](Fixed8Output& output, uasset_error* error_out) {
            return uasset_package_encode_name_value(package.get(), {0, 0}, output.bytes,
                                                    sizeof(output.bytes), error_out);
        });
    sweep_fixed_bytes<Fixed8Output>(
        "uasset_enum_value_encode", [&](Fixed8Output& output, uasset_error* error_out) {
            return uasset_enum_value_encode(package.get(), {0, 0}, output.bytes,
                                            sizeof(output.bytes), error_out);
        });
}

void sweep_ftext_exports() {
    ftext_encode_test::Owner package = ftext_encode_test::make_package(false);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = 1018;
    ftext_encode_test::set_editor(package, 32);

    uasset_number_formatting_options options{};
    options.struct_size = sizeof(options);
    options.use_grouping = 1U;
    options.rounding_mode = 3U;
    options.minimum_integral_digits = 1;
    options.maximum_integral_digits = 2;
    options.minimum_fractional_digits = 3;
    options.maximum_fractional_digits = 4;
    sweep_fixed_bytes<Fixed25Output>("uasset_ftext_encode_number_formatting_options",
                                     [&](Fixed25Output& output, uasset_error* error) {
                                         return uasset_ftext_encode_number_formatting_options(
                                             package.get(), &options, output.bytes, kFormattingSize,
                                             error);
                                     });

    std::vector<uint8_t> none_wire;
    ftext_encode_test::word(none_wire, 0U, false);
    none_wire.push_back(0xFFU);
    ftext_encode_test::word(none_wire, 0U, false);
    sweep_core_operation<RecordOutput>(
        "uasset_ftext_encode_record", RecordOutput{nullptr, kSentinelSize, 555U},
        [&](RecordOutput& output, uasset_error* error) {
            return uasset_ftext_encode_record(package.get(), none_wire.data(), none_wire.size(),
                                              nullptr, &output.data, &output.size, &output.consumed,
                                              error);
        },
        [](RecordOutput& output) {
            if (output.data != nullptr) {
                uasset_buffer_release(output.data);
            }
        });

    uasset_ftext_encode_desc* none_desc = nullptr;
    CHECK(uasset_ftext_encode_desc_create(0U, &none_desc, nullptr) == UASSET_OK);
    if (none_desc != nullptr) {
        sweep_allocated_bytes("uasset_package_encode_ftext_none",
                              [&](uint8_t** data, size_t* size, uasset_error* error) {
                                  return uasset_package_encode_ftext(package.get(), none_desc,
                                                                     nullptr, data, size, error);
                              });
        uasset_ftext_encode_desc_release(none_desc);
    }

    sweep_allocated_bytes("uasset_ftext_encode_desc_create",
                          [](uint8_t** data, size_t* size, uasset_error* error) -> uasset_status {
                              (void)data;
                              (void)size;
                              uasset_ftext_encode_desc* desc = nullptr;
                              const uasset_status status =
                                  uasset_ftext_encode_desc_create(0U, &desc, error);
                              if (status == UASSET_OK && desc != nullptr) {
                                  uasset_ftext_encode_desc_release(desc);
                              }
                              return status;
                          });

    const ftext_encode_test::Str ns = ftext_encode_test::make_ansi("NS");
    const ftext_encode_test::Str key = ftext_encode_test::make_ansi("KEY");
    const ftext_encode_test::Str source = ftext_encode_test::make_ansi("Source");
    const ftext_encode_test::Str culture = ftext_encode_test::make_ansi("en-US");
    const uint8_t format_bytes[] = {1U, 2U, 3U};
    const uint8_t* arg_values[] = {format_bytes};
    const size_t arg_sizes[] = {sizeof(format_bytes)};
    const uint8_t* key_values[] = {format_bytes};
    const size_t key_sizes[] = {sizeof(format_bytes)};
    const uint8_t* value_values[] = {format_bytes};
    const size_t value_sizes[] = {sizeof(format_bytes)};

    struct DescArgument {
        const uasset_fstring_value* ns;
        const uasset_fstring_value* key;
        const uasset_fstring_value* source;
        const uasset_fstring_value* culture;
        const uint8_t* const* key_values;
        const uint8_t* const* value_values;
        const size_t* key_sizes;
        const size_t* value_sizes;
        const uint8_t* const* arg_values;
        const size_t* arg_sizes;
        const uasset_number_formatting_options* options;
    };
    DescArgument args{};
    args.ns = ns.get();
    args.key = key.get();
    args.source = source.get();
    args.culture = culture.get();
    args.key_values = key_values;
    args.value_values = value_values;
    args.key_sizes = key_sizes;
    args.value_sizes = value_sizes;
    args.arg_values = arg_values;
    args.arg_sizes = arg_sizes;
    args.options = &options;

    const long baseline = live_allocations();
    sweep_ftext_setter("uasset_ftext_encode_desc_set_history", baseline,
                       [](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_history(
                               desc, UASSET_FTEXT_ENCODE_HISTORY_NONE, error);
                       });
    sweep_ftext_setter("uasset_ftext_encode_desc_set_none_invariant", baseline,
                       [&](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_none_invariant(desc, 1U, ns.get(),
                                                                              error);
                       });
    sweep_ftext_setter("uasset_ftext_encode_desc_set_base", baseline,
                       [&](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_base(desc, args.ns, args.key,
                                                                    args.source, nullptr, error);
                       });
    sweep_ftext_setter("uasset_ftext_encode_desc_set_format_text", baseline,
                       [&](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_format_text(
                               desc, format_bytes, sizeof(format_bytes), error);
                       });
    sweep_ftext_setter("uasset_ftext_encode_desc_set_ordered_arguments", baseline,
                       [&](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_ordered_arguments(
                               desc, args.arg_values, args.arg_sizes, 1U, error);
                       });
    sweep_ftext_setter("uasset_ftext_encode_desc_set_argument_data", baseline,
                       [&](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_argument_data(
                               desc, args.arg_values, args.arg_sizes, 1U, error);
                       });
    sweep_ftext_setter("uasset_ftext_encode_desc_set_named_format", baseline,
                       [&](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_named_format(
                               desc, args.key_values, args.key_sizes, args.value_values,
                               args.value_sizes, 1U, error);
                       });
    sweep_ftext_setter("uasset_ftext_encode_desc_set_currency_code", baseline,
                       [&](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_currency_code(desc, args.culture,
                                                                             error);
                       });
    sweep_ftext_setter("uasset_ftext_encode_desc_set_date_time", baseline,
                       [&](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_date_time(
                               desc, 42, 0U, 0U, nullptr, args.culture, args.culture, error);
                       });
    sweep_ftext_setter("uasset_ftext_encode_desc_set_number_common", baseline,
                       [&](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_number_common(
                               desc, format_bytes, sizeof(format_bytes), 1U, args.options,
                               args.culture, error);
                       });
    sweep_ftext_setter("uasset_ftext_encode_desc_set_transform", baseline,
                       [&](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_transform(
                               desc, format_bytes, sizeof(format_bytes), 0U, error);
                       });
    sweep_ftext_setter("uasset_ftext_encode_desc_set_string_table", baseline,
                       [&](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_string_table(desc, {1, 0}, key.get(),
                                                                            error);
                       });
    sweep_ftext_setter("uasset_ftext_encode_desc_set_text_generator", baseline,
                       [&](uasset_ftext_encode_desc* desc, uasset_error* error) {
                           return uasset_ftext_encode_desc_set_text_generator(
                               desc, {2, 0}, format_bytes, sizeof(format_bytes), error);
                       });
}

void sweep_container_exports() {
    const uasset_typed_container_schema_step schema[] = {
        {UASSET_TYPED_CONTAINER_ARRAY, 0U, 0U, "ArrayProperty", nullptr, nullptr},
        {UASSET_TYPED_CONTAINER_NUMERIC, UASSET_NUMERIC_INT32, 0U, "IntProperty", nullptr,
         nullptr}};
    uasset_typed_container_node nodes[3]{};
    nodes[0].kind = UASSET_TYPED_CONTAINER_ARRAY;
    nodes[0].child_count = 2U;
    nodes[1].kind = UASSET_TYPED_CONTAINER_NUMERIC;
    nodes[1].value.numeric.kind = UASSET_NUMERIC_INT32;
    nodes[1].value.numeric.value.i32 = 1;
    nodes[2].kind = UASSET_TYPED_CONTAINER_NUMERIC;
    nodes[2].value.numeric.kind = UASSET_NUMERIC_INT32;
    nodes[2].value.numeric.value.i32 = 2;
    sweep_allocated_bytes("uasset_encode_typed_container_value",
                          [&](uint8_t** data, size_t* size, uasset_error* error) {
                              return uasset_encode_typed_container_value(nullptr, schema, 2U, nodes,
                                                                         3U, 0U, data, size, error);
                          });

    const uint8_t original[] = {2U, 0U, 0U, 0U, 1U, 0U, 0U, 0U, 2U, 0U, 0U, 0U};
    sweep_allocated_bytes("uasset_transform_typed_container_value",
                          [&](uint8_t** data, size_t* size, uasset_error* error) {
                              return uasset_transform_typed_container_value(
                                  nullptr, schema, 2U, original, sizeof(original), 0U,
                                  UASSET_TYPED_CONTAINER_EDIT_CLEAR, 0U, 0U, 0U, nullptr, 0U, data,
                                  size, error);
                          });

    const recon_bytes old_value = re_nested_value("old", 0);
    const recon_bytes body = re_export(&old_value, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const uasset_tagged_stream_range range{0U, body.script_end, 0U, 1U};
    const uasset_typed_container_node insert_node[] = {
        {UASSET_TYPED_CONTAINER_OPTIONAL, 0U, 0U, 0U, {}}};
    const long baseline = live_allocations();
    sweep_allocation_failures("uasset_package_edit_container_value", [&](long failure_index) {
        uasset_package* source = uasset_package_create(nullptr);
        if (source == nullptr) {
            return SweepResult{};
        }
        const uasset_status added = re_add_exports(source, &body, nullptr, 0U);
        uint8_t* bytes = nullptr;
        size_t extent = 0U;
        uasset_package* package = nullptr;
        if (added == UASSET_OK &&
            uasset_package_write_memory(source, nullptr, &bytes, &extent, nullptr) == UASSET_OK) {
            uasset_open_options options;
            uasset_open_options_init(&options);
            options.verify_saved_hash = 1U;
            package = uasset_package_open_memory(bytes, extent, &options, nullptr);
        }
        uasset_package_release(source);
        uasset_buffer_release(bytes);
        CHECK(package != nullptr);
        if (package == nullptr) {
            return SweepResult{};
        }
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() {
            return uasset_package_edit_container_value(package, &range, 0U, nullptr,
                                                       UASSET_TYPED_CONTAINER_EDIT_INSERT, 0U, 0U,
                                                       0U, insert_node, 1U, &error);
        });
        if (result.status == UASSET_OK) {
            CHECK(error.code == UASSET_OK);
        } else if (!result.escaped_exception) {
            check_structured_internal(error);
        }
        uasset_package_release(package);
        CHECK(live_allocations() == baseline);
        return result;
    });
}

void sweep_writer_helpers() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const char* const helper_names[] = {"IntProperty", "FieldA"};
    for (const char* text : helper_names) {
        uint32_t name_index = 0U;
        CHECK(uasset_package_add_name(package.get(), text, &name_index, nullptr) == UASSET_OK);
    }
    sweep_fixed_bytes<Fixed4Output>(
        "uasset_package_encode_reference_value", [&](Fixed4Output& output, uasset_error* error) {
            return uasset_package_encode_reference_value(package.get(), 0, output.bytes,
                                                         sizeof(output.bytes), error);
        });
    sweep_fixed_bytes<Fixed4Output>("uasset_package_encode_lazy_guid_annotation",
                                    [&](Fixed4Output& output, uasset_error* error) {
                                        return uasset_package_encode_lazy_guid_annotation(
                                            package.get(), 0U, nullptr, output.bytes,
                                            sizeof(output.bytes), error);
                                    });

    uasset_value_type_desc int_type{};
    int_type.struct_size = sizeof(int_type);
    int_type.type_name = "IntProperty";
    uasset_struct_field_desc field{};
    field.struct_size = sizeof(field);
    field.field_name = "FieldA";
    field.type = &int_type;
    field.array_dim = 1U;
    const uint8_t int_bytes[kFixed4] = {5U, 0U, 0U, 0U};
    uasset_struct_field_value value{};
    value.struct_size = sizeof(value);
    value.data = int_bytes;
    value.size = sizeof(int_bytes);
    sweep_allocated_bytes("uasset_package_encode_immutable_struct_value",
                          [&](uint8_t** data, size_t* size, uasset_error* error) {
                              return uasset_package_encode_immutable_struct_value(
                                  package.get(), &field, 1U, &value, 1U, data, size, error);
                          });

    const uasset_field_path_spec path_spec{sizeof(path_spec), 0, 0U, nullptr};
    sweep_allocated_bytes("uasset_package_encode_field_path_value",
                          [&](uint8_t** data, size_t* size, uasset_error* error) {
                              return uasset_package_encode_field_path_value(
                                  package.get(), &path_spec, data, size, error);
                          });

    uasset_script_delegate_spec delegate{};
    delegate.struct_size = sizeof(delegate);
    delegate.package_index = 0;
    delegate.function_name = {0, 0};
    sweep_allocated_bytes("uasset_package_encode_script_delegate", [&](uint8_t** data, size_t* size,
                                                                       uasset_error* error) {
        return uasset_package_encode_script_delegate(package.get(), &delegate, data, size, error);
    });
    uasset_multicast_delegate_spec multicast{};
    multicast.struct_size = sizeof(multicast);
    sweep_allocated_bytes("uasset_package_encode_multicast_delegate",
                          [&](uint8_t** data, size_t* size, uasset_error* error) {
                              return uasset_package_encode_multicast_delegate(
                                  package.get(), &multicast, data, size, error);
                          });

    uasset_bulk_record_info bulk_record{};
    bulk_record.struct_size = sizeof(bulk_record);
    const uint8_t uncooked_payload[2] = {0x51U, 0x52U};
    sweep_fixed_bytes<BulkOutput>(
        "uasset_bulk_record_encode_uncooked", [&](BulkOutput& output, uasset_error* error) {
            return uasset_bulk_record_encode_uncooked(
                &bulk_record, 0U, UASSET_BULK_PLACEMENT_END_OF_PACKAGE, nullptr, 0U, output.bytes,
                sizeof(output.bytes), &output.consumed, error);
        });
    sweep_fixed_bytes<BulkOutput>("uasset_compressed_buffer_encode_none", [&](BulkOutput& output,
                                                                              uasset_error* error) {
        return uasset_compressed_buffer_encode_none(uncooked_payload, sizeof(uncooked_payload), 0U,
                                                    0U, 0U, output.bytes, sizeof(output.bytes),
                                                    &output.consumed, error);
    });
    uint32_t normalized_flags = 0U;
    check_zero_allocations("uasset_bulk_record_normalize_uncooked_flags", [&]() -> uasset_status {
        return uasset_bulk_record_normalize_uncooked_flags(0U, UASSET_BULK_PLACEMENT_END_OF_PACKAGE,
                                                           &normalized_flags, nullptr);
    });
    uint8_t content_id[20]{};
    check_zero_allocations("uasset_editor_bulk_payload_content_id", [&]() -> uasset_status {
        return uasset_editor_bulk_payload_content_id(uncooked_payload, sizeof(uncooked_payload),
                                                     content_id, nullptr);
    });
    sweep_fixed_bytes<BulkOutput>(
        "uasset_bulk_record_encode", [&](BulkOutput& output, uasset_error* error) {
            return uasset_bulk_record_encode(&bulk_record, 0U, output.bytes, sizeof(output.bytes),
                                             &output.consumed, error);
        });
    uasset_editor_bulk_data_info editor_info{};
    editor_info.struct_size = sizeof(editor_info);
    editor_info.has_offset_in_file = 1U;
    sweep_fixed_bytes<BulkOutput>(
        "uasset_editor_bulk_data_encode", [&](BulkOutput& output, uasset_error* error) {
            return uasset_editor_bulk_data_encode(&editor_info, 0U, output.bytes,
                                                  sizeof(output.bytes), &output.consumed, error);
        });

    const uint8_t bulk_bytes[3] = {0x11U, 0x22U, 0x33U};
    const long bulk_baseline = live_allocations();
    sweep_allocation_failures("uasset_package_replace_bulk_region", [&](long failure_index) {
        PackageOwner bulk_package(uasset_package_create(nullptr), uasset_package_release);
        CHECK(bulk_package != nullptr);
        if (bulk_package == nullptr) {
            return SweepResult{};
        }
        uasset_error bulk_error{};
        std::memset(&bulk_error, 0x5A, sizeof(bulk_error));
        SweepResult result = injected_call(failure_index, [&]() {
            return uasset_package_replace_bulk_region(bulk_package.get(), bulk_bytes,
                                                      sizeof(bulk_bytes), &bulk_error);
        });
        if (result.status == UASSET_OK) {
            CHECK(bulk_error.code == UASSET_OK);
        } else if (!result.escaped_exception) {
            check_structured_internal(bulk_error);
        }
        bulk_package.reset();
        CHECK(live_allocations() == bulk_baseline);
        return result;
    });

    const std::vector<uint8_t> metadata = test_fixtures::build_metadata_rich_package();
    uasset_error open_error{};
    PackageOwner metadata_package(
        uasset_package_open_memory(metadata.data(), metadata.size(), nullptr, &open_error),
        uasset_package_release);
    CHECK(metadata_package != nullptr);
    if (metadata_package != nullptr &&
        uasset_package_soft_object_path_count(metadata_package.get()) > 0U) {
        metadata_package->package.summary.custom_versions.set(
            libuasset::kFortniteMainBranchObjectVersionKey, 193);
        uasset_soft_path_value soft_path{};
        soft_path.table_index = 0;
        sweep_allocated_bytes("uasset_package_encode_soft_path_value",
                              [&](uint8_t** data, size_t* size, uasset_error* error) {
                                  return uasset_package_encode_soft_path_value(
                                      metadata_package.get(), &soft_path, data, size, error);
                              });
    }
}

void sweep_native_shape_and_scalar_free_exports() {
    const uasset_native_shape_format format{UASSET_NATIVE_SHAPE_PLANE4F, 522, 1018, 0U};
    size_t wire_size = 0U;
    check_zero_allocations("uasset_native_shape_wire_size", [&]() -> uasset_status {
        return uasset_native_shape_wire_size(&format, &wire_size, nullptr);
    });
    CHECK(wire_size == kFixed16);
    const uint8_t shape_bytes[kFixed16] = {0U, 0U, 0x80U, 0x3FU, 0U, 0U, 0x80U, 0x3FU,
                                           0U, 0U, 0x80U, 0x3FU, 0U, 0U, 0x80U, 0x3FU};
    uasset_native_shape_value decoded{};
    check_zero_allocations("uasset_native_shape_decode", [&]() -> uasset_status {
        return uasset_native_shape_decode(&format, shape_bytes, sizeof(shape_bytes), &decoded,
                                          nullptr);
    });
    std::array<uint8_t, kFixed16> encoded{};
    check_zero_allocations("uasset_native_shape_encode", [&]() -> uasset_status {
        return uasset_native_shape_encode(&format, &decoded, encoded.data(), encoded.size(),
                                          nullptr);
    });
    CHECK(std::memcmp(encoded.data(), shape_bytes, kFixed16) == 0);
    const uasset_native_shape_format source_format{UASSET_NATIVE_SHAPE_PLANE, 522, 1003, 0U};
    uasset_native_shape_value source_value{};
    source_value.kind = UASSET_NATIVE_SHAPE_PLANE;
    source_value.component_width = 4U;
    source_value.component_bits[0] = 0x3F800000U;
    uasset_native_shape_value promoted{};
    check_zero_allocations("uasset_lwc_promote_native_shape", [&]() -> uasset_status {
        return uasset_lwc_promote_native_shape(&source_format, &source_value, &promoted, nullptr);
    });
    CHECK(promoted.component_width == 8U);

    const uint8_t byte_input = 7U;
    uint8_t byte_output = 0U;
    check_zero_allocations("uasset_byte_value_decode", [&]() -> uasset_status {
        return uasset_byte_value_decode(&byte_input, 1U, &byte_output, nullptr);
    });
    CHECK(byte_output == byte_input);
    check_zero_allocations("uasset_byte_value_encode", [&]() -> uasset_status {
        return uasset_byte_value_encode(7U, &byte_output, 1U, nullptr);
    });
    uasset_name_ref decoded_name{};
    const uint8_t name_bytes[kFixedSize8] = {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
    PackageOwner name_package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(name_package != nullptr);
    if (name_package != nullptr) {
        check_zero_allocations("uasset_enum_value_decode", [&]() -> uasset_status {
            return uasset_enum_value_decode(name_package.get(), name_bytes, sizeof(name_bytes),
                                            &decoded_name, nullptr);
        });
    }
}

} // namespace

int main() {
    sweep_scalar_and_schema_exports();
    sweep_ftext_exports();
    sweep_container_exports();
    sweep_writer_helpers();
    sweep_native_shape_and_scalar_free_exports();
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_writer_mutation_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation writer/mutation sweep check(s) failed\n", GFailures);
    return 1;
}
