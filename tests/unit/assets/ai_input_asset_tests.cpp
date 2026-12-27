// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/ai_input_assets.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_AI,
    N_INPUT,
    N_BEHAVIOR_TREE,
    N_BLACKBOARD_DATA,
    N_INPUT_ACTION,
    N_INPUT_MAPPING_CONTEXT,
    N_EXPORT,
    N_TARGET,
    N_ROOT_NODE,
    N_BLACKBOARD_ASSET,
    N_PARENT,
    N_KEYS,
    N_SYNCHRONIZED_KEYS,
    N_TRIGGERS,
    N_MODIFIERS,
    N_MAPPINGS,
    N_DEFAULT_KEY_MAPPINGS,
    N_OBJECT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_BOOL_PROPERTY,
    N_STRUCT_PROPERTY,
    N_INT_PROPERTY,
    N_FUTURE,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None",
                                     "/Script/CoreUObject",
                                     "Package",
                                     "Class",
                                     "Object",
                                     "/Script/AIModule",
                                     "/Script/EnhancedInput",
                                     "BehaviorTree",
                                     "BlackboardData",
                                     "InputAction",
                                     "InputMappingContext",
                                     "AIInputAsset",
                                     "Target",
                                     "RootNode",
                                     "BlackboardAsset",
                                     "Parent",
                                     "Keys",
                                     "bHasSynchronizedKeys",
                                     "Triggers",
                                     "Modifiers",
                                     "Mappings",
                                     "DefaultKeyMappings",
                                     "ObjectProperty",
                                     "ArrayProperty",
                                     "BoolProperty",
                                     "StructProperty",
                                     "IntProperty",
                                     "Future"};

constexpr std::uint8_t GSkippedFlag = 0x20U;
constexpr std::uint8_t GBoolTrueFlag = 0x10U;

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

struct Fixture {
    PackageOwner package{nullptr, uasset_package_release};
};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t word, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(word >> (8U * byte)));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

void put_type_node(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t children,
                   bool swapped) {
    put_name(out, name, swapped);
    put_word(out, children, swapped);
}

void put_modern_object_property(std::vector<std::uint8_t>& out, std::uint32_t field,
                                std::int32_t ref, bool swapped, bool skipped = false) {
    put_name(out, field, swapped);
    put_type_node(out, N_OBJECT_PROPERTY, 0U, swapped);
    put_word(out, skipped ? 0U : 4U, swapped);
    out.push_back(skipped ? GSkippedFlag : 0U);
    if (!skipped) {
        put_word(out, static_cast<std::uint32_t>(ref), swapped);
    }
}

void put_modern_object_array_property(std::vector<std::uint8_t>& out, std::uint32_t field,
                                      const std::int32_t* refs, std::size_t count, bool swapped) {
    put_name(out, field, swapped);
    put_type_node(out, N_ARRAY_PROPERTY, 1U, swapped);
    put_type_node(out, N_OBJECT_PROPERTY, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(4U + count * 4U), swapped);
    out.push_back(0U);
    put_word(out, static_cast<std::uint32_t>(count), swapped);
    for (std::size_t index = 0U; index < count; ++index) {
        put_word(out, static_cast<std::uint32_t>(refs[index]), swapped);
    }
}

void put_modern_bool_property(std::vector<std::uint8_t>& out, std::uint32_t field, bool value,
                              bool swapped) {
    put_name(out, field, swapped);
    put_type_node(out, N_BOOL_PROPERTY, 0U, swapped);
    put_word(out, 0U, swapped);
    out.push_back(value ? GBoolTrueFlag : 0U);
}

void put_modern_opaque_array_property(std::vector<std::uint8_t>& out, std::uint32_t field,
                                      std::uint32_t count,
                                      const std::vector<std::uint8_t>& element_bytes, bool swapped,
                                      std::uint64_t* out_value_offset = nullptr) {
    put_name(out, field, swapped);
    put_type_node(out, N_ARRAY_PROPERTY, 1U, swapped);
    put_type_node(out, N_STRUCT_PROPERTY, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(4U + element_bytes.size()), swapped);
    out.push_back(0U);
    if (out_value_offset != nullptr) {
        *out_value_offset = out.size();
    }
    put_word(out, count, swapped);
    out.insert(out.end(), element_bytes.begin(), element_bytes.end());
}

void put_modern_opaque_struct_property(std::vector<std::uint8_t>& out, std::uint32_t field,
                                       const std::vector<std::uint8_t>& bytes, bool swapped,
                                       std::uint64_t* out_value_offset = nullptr) {
    put_name(out, field, swapped);
    put_type_node(out, N_STRUCT_PROPERTY, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(bytes.size()), swapped);
    out.push_back(0U);
    if (out_value_offset != nullptr) {
        *out_value_offset = out.size();
    }
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void put_none(std::vector<std::uint8_t>& out, bool swapped) {
    put_name(out, N_NONE, swapped);
}

Fixture make_fixture(std::uint32_t primary_class, std::uint32_t package_name,
                     std::vector<std::uint8_t> stream, bool swapped) {
    Fixture fixture;
    fixture.package.reset(uasset_package_create(nullptr));
    if (fixture.package == nullptr) {
        return fixture;
    }
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_COUNT; ++name) {
        if (uasset_package_add_name(fixture.package.get(), GNames[name], &index, nullptr) !=
            UASSET_OK) {
            return Fixture{};
        }
    }
    uasset_import_info imported;
    std::memset(&imported, 0, sizeof(imported));
    imported.class_package.index = static_cast<std::int32_t>(N_CORE);
    imported.class_name.index = static_cast<std::int32_t>(N_CLASS);
    imported.object_name.index = static_cast<std::int32_t>(primary_class);
    imported.package_name.index = static_cast<std::int32_t>(package_name);
    imported.has_package_name = 1U;
    imported.outer_index = 0;
    if (uasset_package_add_import(fixture.package.get(), &imported, &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }

    fixture.package->package.summary.versions.ue4 = 522;
    fixture.package->package.summary.versions.ue5 = 1018;
    fixture.package->package.byte_swapped = swapped;

    const std::size_t stream_length = stream.size();
    stream.insert(stream.end(), 4U, 0U);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -1;
    entry.object_name.index = static_cast<std::int32_t>(N_EXPORT);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    if (uasset_package_add_export(fixture.package.get(), &entry, stream.data(), stream.size(),
                                  &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }
    std::vector<std::uint8_t> target_payload(1U, 0U);
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -1;
    entry.object_name.index = static_cast<std::int32_t>(N_TARGET);
    entry.first_export_dependency = -1;
    if (uasset_package_add_export(fixture.package.get(), &entry, target_payload.data(),
                                  target_payload.size(), &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }
    return fixture;
}

void test_behavior_tree_fields(bool swapped) {
    std::vector<std::uint8_t> stream;
    stream.push_back(0U);
    put_modern_object_property(stream, N_ROOT_NODE, 1, swapped);
    put_modern_object_property(stream, N_BLACKBOARD_ASSET, 0, swapped);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(N_BEHAVIOR_TREE, N_AI, std::move(stream), swapped);
    CHECK(fixture.package != nullptr);
    if (fixture.package != nullptr) {
        uasset_behavior_tree_fields_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_decode_behavior_tree_fields(fixture.package.get(), 0U, &info,
                                                         nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.has_root_node == 1U &&
              info.root_node_ref == 1 && info.has_blackboard_asset == 1U &&
              info.blackboard_asset_ref == 0);
    }

    std::vector<std::uint8_t> missing;
    missing.push_back(0U);
    put_modern_object_property(missing, N_ROOT_NODE, 1, swapped, true);
    put_none(missing, swapped);
    Fixture absent = make_fixture(N_BEHAVIOR_TREE, N_AI, std::move(missing), swapped);
    CHECK(absent.package != nullptr);
    if (absent.package != nullptr) {
        uasset_behavior_tree_fields_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_decode_behavior_tree_fields(absent.package.get(), 0U, &info,
                                                         nullptr) == UASSET_OK);
        CHECK(info.has_root_node == 0U && info.has_blackboard_asset == 0U);
    }

    std::vector<std::uint8_t> bad_class;
    bad_class.push_back(0U);
    put_none(bad_class, swapped);
    Fixture wrong_class = make_fixture(N_BLACKBOARD_DATA, N_AI, std::move(bad_class), swapped);
    if (wrong_class.package != nullptr) {
        uasset_behavior_tree_fields_info info;
        CHECK(uasset_package_decode_behavior_tree_fields(wrong_class.package.get(), 0U, &info,
                                                         nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(uasset_package_decode_behavior_tree_fields(nullptr, 0U, &info, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_behavior_tree_fields(wrong_class.package.get(), 9U, &info,
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_behavior_tree_fields(wrong_class.package.get(), 0U, nullptr,
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }

    std::vector<std::uint8_t> bad_ref;
    bad_ref.push_back(0U);
    put_modern_object_property(bad_ref, N_ROOT_NODE, 99, swapped);
    put_none(bad_ref, swapped);
    Fixture ref_fixture = make_fixture(N_BEHAVIOR_TREE, N_AI, std::move(bad_ref), swapped);
    if (ref_fixture.package != nullptr) {
        uasset_behavior_tree_fields_info info;
        CHECK(uasset_package_decode_behavior_tree_fields(ref_fixture.package.get(), 0U, &info,
                                                         nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
    }
}

void test_blackboard_data_fields(bool swapped) {
    const std::vector<std::uint8_t> key_bytes = {1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U};
    std::uint64_t keys_offset = 0U;
    std::vector<std::uint8_t> stream;
    stream.push_back(0U);
    put_modern_object_property(stream, N_PARENT, 1, swapped);
    put_modern_opaque_array_property(stream, N_KEYS, 2U, key_bytes, swapped, &keys_offset);
    put_modern_bool_property(stream, N_SYNCHRONIZED_KEYS, true, swapped);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(N_BLACKBOARD_DATA, N_AI, std::move(stream), swapped);
    CHECK(fixture.package != nullptr);
    if (fixture.package != nullptr) {
        uasset_blackboard_data_fields_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_decode_blackboard_data_fields(fixture.package.get(), 0U, &info,
                                                           nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.has_parent == 1U && info.parent_ref == 1 &&
              info.has_keys == 1U && info.keys_count == 2U && info.keys_offset == keys_offset &&
              info.keys_size == 4U + key_bytes.size() && info.has_synchronized_keys_field == 1U &&
              info.synchronized_keys == 1U);
        const std::uint8_t* payload = nullptr;
        size_t payload_size = 0U;
        CHECK(uasset_package_get_export_payload(fixture.package.get(), 0U, &payload, &payload_size,
                                                nullptr) == UASSET_OK);
        if (payload != nullptr && info.keys_offset + info.keys_size <= payload_size) {
            CHECK(payload[info.keys_offset + 4U] == 1U && payload[info.keys_offset + 11U] == 8U);
        }
    }

    std::vector<std::uint8_t> missing;
    missing.push_back(0U);
    put_modern_opaque_array_property(missing, N_KEYS, 0U, {}, swapped);
    put_none(missing, swapped);
    Fixture absent = make_fixture(N_BLACKBOARD_DATA, N_AI, std::move(missing), swapped);
    if (absent.package != nullptr) {
        uasset_blackboard_data_fields_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_decode_blackboard_data_fields(absent.package.get(), 0U, &info,
                                                           nullptr) == UASSET_OK);
        CHECK(info.has_parent == 0U && info.has_keys == 1U && info.keys_count == 0U &&
              info.has_synchronized_keys_field == 0U);
    }

    std::vector<std::uint8_t> bad_count;
    bad_count.push_back(0U);
    put_modern_opaque_array_property(bad_count, N_KEYS, 0xFFFFFFFFU, {1U, 2U, 3U, 4U}, swapped);
    put_none(bad_count, swapped);
    Fixture bad_count_fixture =
        make_fixture(N_BLACKBOARD_DATA, N_AI, std::move(bad_count), swapped);
    if (bad_count_fixture.package != nullptr) {
        uasset_blackboard_data_fields_info info;
        CHECK(uasset_package_decode_blackboard_data_fields(bad_count_fixture.package.get(), 0U,
                                                           &info, nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
    }

    std::vector<std::uint8_t> wrong_type;
    wrong_type.push_back(0U);
    put_modern_object_property(wrong_type, N_KEYS, 1, swapped);
    put_none(wrong_type, swapped);
    Fixture wrong_type_fixture =
        make_fixture(N_BLACKBOARD_DATA, N_AI, std::move(wrong_type), swapped);
    if (wrong_type_fixture.package != nullptr) {
        uasset_blackboard_data_fields_info info;
        CHECK(uasset_package_decode_blackboard_data_fields(wrong_type_fixture.package.get(), 0U,
                                                           &info, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }

    std::vector<std::uint8_t> wrong_bool;
    wrong_bool.push_back(0U);
    put_modern_object_property(wrong_bool, N_SYNCHRONIZED_KEYS, 1, swapped);
    put_none(wrong_bool, swapped);
    Fixture wrong_bool_fixture =
        make_fixture(N_BLACKBOARD_DATA, N_AI, std::move(wrong_bool), swapped);
    if (wrong_bool_fixture.package != nullptr) {
        uasset_blackboard_data_fields_info info;
        CHECK(uasset_package_decode_blackboard_data_fields(wrong_bool_fixture.package.get(), 0U,
                                                           &info, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
}

void test_input_action_fields(bool swapped) {
    const std::int32_t triggers[] = {1, 0};
    const std::int32_t modifiers[] = {0};
    std::vector<std::uint8_t> stream;
    stream.push_back(0U);
    put_modern_object_array_property(stream, N_TRIGGERS, triggers, 2U, swapped);
    put_modern_object_array_property(stream, N_MODIFIERS, modifiers, 1U, swapped);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(N_INPUT_ACTION, N_INPUT, std::move(stream), swapped);
    CHECK(fixture.package != nullptr);
    if (fixture.package != nullptr) {
        uasset_input_action* action = nullptr;
        CHECK(uasset_package_decode_input_action(fixture.package.get(), 0U, &action, nullptr) ==
              UASSET_OK);
        CHECK(action != nullptr);
        if (action != nullptr) {
            uasset_input_action_info info;
            std::memset(&info, 0x5A, sizeof(info));
            CHECK(uasset_input_action_get_info(action, &info, nullptr) == UASSET_OK);
            CHECK(info.struct_size == sizeof(info) && info.has_triggers == 1U &&
                  info.trigger_count == 2U && info.has_modifiers == 1U &&
                  info.modifier_count == 1U);
            std::int32_t ref = -99;
            CHECK(uasset_input_action_get_trigger(action, 0U, &ref, nullptr) == UASSET_OK &&
                  ref == 1);
            CHECK(uasset_input_action_get_trigger(action, 1U, &ref, nullptr) == UASSET_OK &&
                  ref == 0);
            CHECK(uasset_input_action_get_trigger(action, 2U, &ref, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_input_action_get_modifier(action, 0U, &ref, nullptr) == UASSET_OK &&
                  ref == 0);
            CHECK(uasset_input_action_get_modifier(action, 1U, &ref, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_input_action_get_info(action, nullptr, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            uasset_input_action_release(action);
        }
        uasset_input_action_release(nullptr);
    }

    std::vector<std::uint8_t> missing;
    missing.push_back(0U);
    put_none(missing, swapped);
    Fixture absent = make_fixture(N_INPUT_ACTION, N_INPUT, std::move(missing), swapped);
    if (absent.package != nullptr) {
        uasset_input_action* action = nullptr;
        CHECK(uasset_package_decode_input_action(absent.package.get(), 0U, &action, nullptr) ==
              UASSET_OK);
        CHECK(action != nullptr);
        if (action != nullptr) {
            uasset_input_action_info info;
            CHECK(uasset_input_action_get_info(action, &info, nullptr) == UASSET_OK);
            CHECK(info.has_triggers == 0U && info.has_modifiers == 0U && info.trigger_count == 0U &&
                  info.modifier_count == 0U);
            uasset_input_action_release(action);
        }
    }

    const std::int32_t invalid_refs[] = {1, 99};
    std::vector<std::uint8_t> bad_ref;
    bad_ref.push_back(0U);
    put_modern_object_array_property(bad_ref, N_TRIGGERS, invalid_refs, 2U, swapped);
    put_none(bad_ref, swapped);
    Fixture bad_ref_fixture = make_fixture(N_INPUT_ACTION, N_INPUT, std::move(bad_ref), swapped);
    if (bad_ref_fixture.package != nullptr) {
        uasset_input_action* action = nullptr;
        CHECK(uasset_package_decode_input_action(bad_ref_fixture.package.get(), 0U, &action,
                                                 nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
              action == nullptr);
    }

    std::vector<std::uint8_t> wrong_type;
    wrong_type.push_back(0U);
    put_modern_object_property(wrong_type, N_TRIGGERS, 1, swapped);
    put_none(wrong_type, swapped);
    Fixture wrong_type_fixture =
        make_fixture(N_INPUT_ACTION, N_INPUT, std::move(wrong_type), swapped);
    if (wrong_type_fixture.package != nullptr) {
        uasset_input_action* action = nullptr;
        CHECK(uasset_package_decode_input_action(wrong_type_fixture.package.get(), 0U, &action,
                                                 nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION &&
              action == nullptr);
    }
}

void test_input_mapping_context_fields(bool swapped) {
    const std::vector<std::uint8_t> mapping_bytes = {0x10U, 0x11U, 0x12U, 0x13U, 0x14U};
    const std::vector<std::uint8_t> default_bytes = {0x20U, 0x21U, 0x22U, 0x23U,
                                                     0x24U, 0x25U, 0x26U};
    std::uint64_t mappings_offset = 0U;
    std::uint64_t default_offset = 0U;
    std::vector<std::uint8_t> stream;
    stream.push_back(0U);
    put_modern_opaque_array_property(stream, N_MAPPINGS, 2U, mapping_bytes, swapped,
                                     &mappings_offset);
    put_modern_opaque_struct_property(stream, N_DEFAULT_KEY_MAPPINGS, default_bytes, swapped,
                                      &default_offset);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(N_INPUT_MAPPING_CONTEXT, N_INPUT, std::move(stream), swapped);
    CHECK(fixture.package != nullptr);
    if (fixture.package != nullptr) {
        uasset_input_mapping_context_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_decode_input_mapping_context(fixture.package.get(), 0U, &info,
                                                          nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.has_mappings == 1U &&
              info.mappings_count == 2U && info.mappings_offset == mappings_offset &&
              info.mappings_size == 4U + mapping_bytes.size() &&
              info.has_default_key_mappings == 1U &&
              info.default_key_mappings_offset == default_offset &&
              info.default_key_mappings_size == default_bytes.size());
        const std::uint8_t* payload = nullptr;
        size_t payload_size = 0U;
        CHECK(uasset_package_get_export_payload(fixture.package.get(), 0U, &payload, &payload_size,
                                                nullptr) == UASSET_OK);
        if (payload != nullptr && info.mappings_offset + info.mappings_size <= payload_size &&
            info.default_key_mappings_offset + info.default_key_mappings_size <= payload_size) {
            CHECK(payload[info.mappings_offset + 4U] == 0x10U &&
                  payload[info.mappings_offset + 8U] == 0x14U);
            CHECK(payload[info.default_key_mappings_offset] == 0x20U &&
                  payload[info.default_key_mappings_offset + 6U] == 0x26U);
        }
    }

    std::vector<std::uint8_t> missing;
    missing.push_back(0U);
    put_none(missing, swapped);
    Fixture absent = make_fixture(N_INPUT_MAPPING_CONTEXT, N_INPUT, std::move(missing), swapped);
    if (absent.package != nullptr) {
        uasset_input_mapping_context_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_decode_input_mapping_context(absent.package.get(), 0U, &info,
                                                          nullptr) == UASSET_OK);
        CHECK(info.has_mappings == 0U && info.has_default_key_mappings == 0U &&
              info.mappings_count == 0U);
    }

    std::vector<std::uint8_t> wrong_mappings;
    wrong_mappings.push_back(0U);
    put_modern_object_property(wrong_mappings, N_MAPPINGS, 1, swapped);
    put_none(wrong_mappings, swapped);
    Fixture wrong_mappings_fixture =
        make_fixture(N_INPUT_MAPPING_CONTEXT, N_INPUT, std::move(wrong_mappings), swapped);
    if (wrong_mappings_fixture.package != nullptr) {
        uasset_input_mapping_context_info info;
        CHECK(uasset_package_decode_input_mapping_context(wrong_mappings_fixture.package.get(), 0U,
                                                          &info, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }

    std::vector<std::uint8_t> wrong_default;
    wrong_default.push_back(0U);
    put_modern_object_property(wrong_default, N_DEFAULT_KEY_MAPPINGS, 1, swapped);
    put_none(wrong_default, swapped);
    Fixture wrong_default_fixture =
        make_fixture(N_INPUT_MAPPING_CONTEXT, N_INPUT, std::move(wrong_default), swapped);
    if (wrong_default_fixture.package != nullptr) {
        uasset_input_mapping_context_info info;
        CHECK(uasset_package_decode_input_mapping_context(wrong_default_fixture.package.get(), 0U,
                                                          &info, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }

    std::vector<std::uint8_t> bad_count;
    bad_count.push_back(0U);
    put_modern_opaque_array_property(bad_count, N_MAPPINGS, 0xFFFFFFFFU, {1U, 2U, 3U, 4U}, swapped);
    put_none(bad_count, swapped);
    Fixture bad_count_fixture =
        make_fixture(N_INPUT_MAPPING_CONTEXT, N_INPUT, std::move(bad_count), swapped);
    if (bad_count_fixture.package != nullptr) {
        uasset_input_mapping_context_info info;
        CHECK(uasset_package_decode_input_mapping_context(bad_count_fixture.package.get(), 0U,
                                                          &info, nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
    }
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_behavior_tree_fields(is_swapped);
        test_blackboard_data_fields(is_swapped);
        test_input_action_fields(is_swapped);
        test_input_mapping_context_fields(is_swapped);
    }
    if (GFailures != 0) {
        return 1;
    }
    return 0;
}
