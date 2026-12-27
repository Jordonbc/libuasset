// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_partition.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/world/world_asset_fixture.h"

namespace {

using namespace world_asset_fixture;

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::uint8_t GFlagHasArrayIndex = 0x01U;
constexpr std::uint8_t GFlagHasPropertyGuid = 0x02U;
constexpr std::uint8_t GFlagHasExtensions = 0x04U;
constexpr std::uint8_t GFlagBoolTrue = 0x10U;
constexpr std::uint8_t GFlagSkippedSerialize = 0x20U;
constexpr std::uint32_t GNoneIndex = 0U;
constexpr std::uint32_t GBaseExtraIndex = 5U;

/** Extra package name indices in the exact order appended to the fixture name table. */
enum ExtraNameIndex : std::uint32_t {
    E_RUNTIME_HASH = 5U,
    E_ENABLE_STREAMING,
    E_LOGIC_OPERATOR,
    E_HAS_STANDALONE_HLOD,
    E_EXTERNALIZE_HLOD_ASSETS,
    E_IS_STANDALONE_HLOD_WORLD,
    E_DISABLE_CONTENT_BUNDLES,
    E_RUNTIME_CELLS_TRANSFORMER_STACK,
    E_DEFAULT_HLOD_LAYER,
    E_EDITOR_HASH,
    E_UNKNOWN_OPTION,
    E_OBJECT_PROPERTY,
    E_BOOL_PROPERTY,
    E_INT_PROPERTY,
    E_NAME_PROPERTY,
    E_WEAK_OBJECT_PROPERTY,
    E_LAZY_OBJECT_PROPERTY,
    E_FIELD_PATH_PROPERTY,
    E_DELEGATE_PROPERTY,
    E_STR_PROPERTY,
    E_BYTE_PROPERTY,
    E_ENUM_PROPERTY,
    E_ENUM_PATH_NAME,
    E_ENUM_VALUE,
    E_ENUM_VALUE_B,
    E_COUNT
};

const char* const GExtraNames[] = {"RuntimeHash",
                                   "bEnableStreaming",
                                   "DataLayersLogicOperator",
                                   "bHasStandaloneHLOD",
                                   "bExternalizeHLODAssets",
                                   "bIsStandaloneHLODWorld",
                                   "bDisableContentBundles",
                                   "RuntimeCellsTransformerStack",
                                   "DefaultHLODLayer",
                                   "EditorHash",
                                   "UnknownOption",
                                   "ObjectProperty",
                                   "BoolProperty",
                                   "IntProperty",
                                   "NameProperty",
                                   "WeakObjectProperty",
                                   "LazyObjectProperty",
                                   "FieldPathProperty",
                                   "DelegateProperty",
                                   "StrProperty",
                                   "ByteProperty",
                                   "EnumProperty",
                                   "LogicOperatorEnumPath",
                                   "LogicOperatorValue",
                                   "LogicOperatorValueB"};

constexpr std::size_t GExtraNameCount = sizeof(GExtraNames) / sizeof(GExtraNames[0]);
static_assert(GBaseExtraIndex + GExtraNameCount == static_cast<std::size_t>(E_COUNT),
              "Extra name table must match ExtraNameIndex");

/** Appends an endian-adjusted 32-bit word. */
void put_word32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

/** Appends an endian-adjusted FName reference. */
void put_name_ref(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped,
                  std::uint32_t number = 0U) {
    put_word32(out, index, swapped);
    put_word32(out, number, swapped);
}

/** Appends one modern leaf type-tree node. */
void put_type_leaf(std::vector<std::uint8_t>& out, std::uint32_t type_name, bool swapped) {
    put_name_ref(out, type_name, swapped);
    put_word32(out, 0U, swapped);
}

/** Appends a modern leaf tag header without value bytes. */
void put_leaf_header(std::vector<std::uint8_t>& out, std::uint32_t field, std::uint32_t type,
                     std::uint32_t size, std::uint8_t flags, bool swapped,
                     std::int32_t array_index) {
    put_name_ref(out, field, swapped);
    put_type_leaf(out, type, swapped);
    put_word32(out, size, swapped);
    out.push_back(flags);
    if ((flags & GFlagHasArrayIndex) != 0U) {
        put_word32(out, static_cast<std::uint32_t>(array_index), swapped);
    }
    CHECK((flags & (GFlagHasPropertyGuid | GFlagHasExtensions)) == 0U);
}

/** Appends one modern leaf tag carrying exact value bytes. */
void append_leaf_tag(std::vector<std::uint8_t>& out, std::uint32_t field, std::uint32_t type,
                     std::uint8_t flags, const std::vector<std::uint8_t>& value, bool swapped,
                     std::int32_t array_index = 0) {
    put_leaf_header(out, field, type, static_cast<std::uint32_t>(value.size()), flags, swapped,
                    array_index);
    out.insert(out.end(), value.begin(), value.end());
}

/** Appends a modern inline boolean tag. */
void append_bool_tag(std::vector<std::uint8_t>& out, std::uint32_t field, std::uint32_t type,
                     bool value, bool swapped, std::uint8_t extra_flags = 0U,
                     std::int32_t array_index = 0) {
    const std::uint8_t flags =
        static_cast<std::uint8_t>(extra_flags | (value ? GFlagBoolTrue : 0U));
    put_leaf_header(out, field, type, 0U, flags, swapped, array_index);
}

/** Appends a skipped-serialization tag declaring size without value bytes. */
void append_skipped_tag(std::vector<std::uint8_t>& out, std::uint32_t field, std::uint32_t type,
                        std::uint32_t declared_size, bool swapped) {
    put_leaf_header(out, field, type, declared_size, GFlagSkippedSerialize, swapped, 0);
}

/** Appends an integer leaf tag and returns its encoded bytes. */
void append_int_tag(std::vector<std::uint8_t>& out, std::uint32_t field, std::uint32_t type,
                    std::int32_t value, bool swapped) {
    std::vector<std::uint8_t> bytes;
    put_word32(bytes, static_cast<std::uint32_t>(value), swapped);
    append_leaf_tag(out, field, type, 0U, bytes, swapped);
}

/** Appends a four-byte object-reference leaf tag. */
void append_object_tag(std::vector<std::uint8_t>& out, std::uint32_t field, std::uint32_t type,
                       std::int32_t reference, bool swapped) {
    std::vector<std::uint8_t> bytes;
    put_word32(bytes, static_cast<std::uint32_t>(reference), swapped);
    append_leaf_tag(out, field, type, 0U, bytes, swapped);
}

/** Appends a NameProperty leaf tag. */
void append_name_tag(std::vector<std::uint8_t>& out, std::uint32_t field, std::uint32_t name_value,
                     bool swapped) {
    std::vector<std::uint8_t> bytes;
    put_name_ref(bytes, name_value, swapped);
    append_leaf_tag(out, field, E_NAME_PROPERTY, 0U, bytes, swapped);
}

/** Appends a modern EnumProperty tag with enum path and byte underlying type children. */
void append_enum_tag(std::vector<std::uint8_t>& out, std::uint32_t field, std::uint32_t name_value,
                     bool swapped) {
    put_name_ref(out, field, swapped);
    put_name_ref(out, E_ENUM_PROPERTY, swapped);
    put_word32(out, 2U, swapped);
    put_name_ref(out, E_ENUM_PATH_NAME, swapped);
    put_word32(out, 0U, swapped);
    put_name_ref(out, E_BYTE_PROPERTY, swapped);
    put_word32(out, 0U, swapped);
    put_word32(out, 8U, swapped);
    out.push_back(0U);
    put_name_ref(out, name_value, swapped);
}

/** Appends a FieldPathProperty tag with an empty path. */
void append_field_path_tag(std::vector<std::uint8_t>& out, std::uint32_t field, bool swapped) {
    std::vector<std::uint8_t> bytes;
    put_word32(bytes, 0U, swapped);
    append_leaf_tag(out, field, E_FIELD_PATH_PROPERTY, 0U, bytes, swapped);
}

/** Appends a DelegateProperty tag bound to the null object and None function name. */
void append_delegate_tag(std::vector<std::uint8_t>& out, std::uint32_t field, bool swapped) {
    std::vector<std::uint8_t> bytes;
    put_word32(bytes, 0U, swapped);
    put_name_ref(bytes, GNoneIndex, swapped);
    append_leaf_tag(out, field, E_DELEGATE_PROPERTY, 0U, bytes, swapped);
}

/** Appends a null-terminated FString wrapped in StrProperty. */
void append_string_tag(std::vector<std::uint8_t>& out, std::uint32_t field, bool swapped) {
    std::vector<std::uint8_t> bytes;
    put_word32(bytes, 2U, swapped);
    bytes.push_back(static_cast<std::uint8_t>('A'));
    bytes.push_back(0U);
    append_leaf_tag(out, field, E_STR_PROPERTY, 0U, bytes, swapped);
}

/** Kind of wrong-root-property value used in rejection cases. */
enum class WrongKind : std::uint8_t {
    boolean,
    integer,
    name,
    object,
    weak_object,
    lazy_object,
    field_path,
    delegate,
    string
};

/** Appends one wrong-kind value tag for the requested decoder. */
void append_wrong_kind(std::vector<std::uint8_t>& tags, std::uint32_t field, WrongKind kind,
                       bool swapped) {
    switch (kind) {
    case WrongKind::boolean:
        append_bool_tag(tags, field, E_BOOL_PROPERTY, true, swapped);
        break;
    case WrongKind::integer:
        append_int_tag(tags, field, E_INT_PROPERTY, 7, swapped);
        break;
    case WrongKind::name:
        append_name_tag(tags, field, E_ENUM_VALUE, swapped);
        break;
    case WrongKind::object:
        append_object_tag(tags, field, E_OBJECT_PROPERTY, 0, swapped);
        break;
    case WrongKind::weak_object:
        append_object_tag(tags, field, E_WEAK_OBJECT_PROPERTY, 0, swapped);
        break;
    case WrongKind::lazy_object:
        append_object_tag(tags, field, E_LAZY_OBJECT_PROPERTY, 0, swapped);
        break;
    case WrongKind::field_path:
        append_field_path_tag(tags, field, swapped);
        break;
    case WrongKind::delegate:
        append_delegate_tag(tags, field, swapped);
        break;
    case WrongKind::string:
        append_string_tag(tags, field, swapped);
        break;
    }
}

/** Builds extra name list expected by ExtraNameIndex. */
std::vector<std::string> extra_names() {
    std::vector<std::string> names;
    names.reserve(GExtraNameCount);
    for (std::size_t index = 0U; index < GExtraNameCount; ++index) {
        names.emplace_back(GExtraNames[index]);
    }
    return names;
}

/** Builds one synthetic WorldPartition export from a tagged property stream. */
PackageOwner make_world_partition_package(const std::vector<std::uint8_t>& tags, bool swapped) {
    std::vector<std::uint8_t> empty_tail;
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = build_payload(tags, empty_tail, &script_end);
    PackageOwner package = make_class_package("/Script/Engine", "WorldPartition", payload,
                                              static_cast<std::int64_t>(script_end), extra_names());
    if (package != nullptr && swapped) {
        package->package.byte_swapped = true;
    }
    return package;
}

/** Verifies the structured error fields emitted by the reflected decoder. */
void check_structured_error(const uasset_error& error, uasset_status expected) {
    CHECK(error.struct_size == sizeof(error));
    CHECK(error.code == expected);
    CHECK(error.severity == UASSET_SEVERITY_ERROR);
    CHECK(error.category[0] != '\0');
    CHECK(error.message[0] != '\0');
    CHECK(error.no_output == 1U);
    CHECK(error.section[0] != '\0');
}

/** Runs one malformed decode case and verifies output preservation and error shape. */
void expect_malformed(const std::vector<std::uint8_t>& tags, bool swapped,
                      std::uint32_t export_index, uasset_status expected) {
    PackageOwner package = make_world_partition_package(tags, swapped);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_world_partition_reflected_info info;
    std::memset(&info, 0x5A, sizeof(info));
    const uasset_world_partition_reflected_info sentinel = info;
    uasset_error error;
    std::memset(&error, 0x5A, sizeof(error));
    const uasset_status status =
        uasset_package_decode_world_partition_reflected(package.get(), export_index, &info, &error);
    CHECK(status == expected);
    CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
    if (status != UASSET_OK) {
        check_structured_error(error, status);
    }
}

/** Exercises skipped fields across documented field kinds. */
void test_skipped_fields(bool swapped) {
    std::vector<std::uint8_t> tags;
    append_bool_tag(tags, E_ENABLE_STREAMING, E_BOOL_PROPERTY, false, swapped,
                    GFlagSkippedSerialize);
    append_skipped_tag(tags, E_RUNTIME_HASH, E_OBJECT_PROPERTY, 4U, swapped);
    append_skipped_tag(tags, E_LOGIC_OPERATOR, E_NAME_PROPERTY, 8U, swapped);
    append_skipped_tag(tags, E_HAS_STANDALONE_HLOD, E_INT_PROPERTY, 4U, swapped);
    append_skipped_tag(tags, E_RUNTIME_CELLS_TRANSFORMER_STACK, E_INT_PROPERTY, 4U, swapped);
    append_skipped_tag(tags, E_DEFAULT_HLOD_LAYER, E_BOOL_PROPERTY, 0U, swapped);
    append_int_tag(tags, E_EDITOR_HASH, E_INT_PROPERTY, 7, swapped);
    append_bool_tag(tags, E_DISABLE_CONTENT_BUNDLES, E_BOOL_PROPERTY, true, swapped);
    append_int_tag(tags, E_UNKNOWN_OPTION, E_INT_PROPERTY, 5, swapped);
    append_int_tag(tags, E_UNKNOWN_OPTION, E_INT_PROPERTY, 6, swapped);

    PackageOwner package = make_world_partition_package(tags, swapped);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_world_partition_reflected_info info;
    std::memset(&info, 0, sizeof(info));
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_decode_world_partition_reflected(package.get(), 0U, &info, &error) ==
          UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.has_enable_streaming == 0U && info.enable_streaming == 0U);
    CHECK(info.has_runtime_hash == 0U && info.runtime_hash_ref == 0);
    CHECK(info.has_data_layers_logic_operator == 0U &&
          info.has_data_layers_logic_operator_name == 0U &&
          info.has_data_layers_logic_operator_numeric == 0U);
    CHECK(info.has_has_standalone_hlod == 0U && info.has_standalone_hlod == 0U);
    CHECK(info.has_runtime_cells_transformer_stack == 0U);
    CHECK(info.has_default_hlod_layer == 0U);
    CHECK(info.has_editor_hash == 1U);
    CHECK(info.has_disable_content_bundles == 1U && info.disable_content_bundles == 1U);
    CHECK(info.opaque_property_count == 1U && info.opaque_value_size == 4U);
    CHECK(info.unknown_property_count == 2U && info.unknown_value_size == 8U);
}

/** Exercises wrong root property kinds against both decoded reference/enum fields. */
void test_wrong_root_kinds(bool swapped) {
    const WrongKind kinds[] = {
        WrongKind::boolean,    WrongKind::integer,     WrongKind::name,
        WrongKind::object,     WrongKind::weak_object, WrongKind::lazy_object,
        WrongKind::field_path, WrongKind::delegate,    WrongKind::string};
    for (const WrongKind kind : kinds) {
        if (kind != WrongKind::object) {
            std::vector<std::uint8_t> runtime_tags;
            append_wrong_kind(runtime_tags, E_RUNTIME_HASH, kind, swapped);
            expect_malformed(runtime_tags, swapped, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
        }
        if (kind != WrongKind::integer && kind != WrongKind::name) {
            std::vector<std::uint8_t> operator_tags;
            append_wrong_kind(operator_tags, E_LOGIC_OPERATOR, kind, swapped);
            expect_malformed(operator_tags, swapped, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
        }
    }
}

/** Exercises documented Name, Enum and numeric logic-operator encodings. */
void test_operator_encodings(bool swapped) {
    {
        std::vector<std::uint8_t> tags;
        append_name_tag(tags, E_LOGIC_OPERATOR, E_ENUM_VALUE, swapped);
        PackageOwner package = make_world_partition_package(tags, swapped);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_world_partition_reflected(package.get(), 0U, &info,
                                                                  nullptr) == UASSET_OK);
            CHECK(info.has_data_layers_logic_operator == 1U &&
                  info.has_data_layers_logic_operator_name == 1U &&
                  info.has_data_layers_logic_operator_numeric == 0U &&
                  info.data_layers_logic_operator_name.index ==
                      static_cast<std::int32_t>(E_ENUM_VALUE));
        }
    }
    {
        std::vector<std::uint8_t> tags;
        append_enum_tag(tags, E_LOGIC_OPERATOR, E_ENUM_VALUE_B, swapped);
        PackageOwner package = make_world_partition_package(tags, swapped);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_world_partition_reflected(package.get(), 0U, &info,
                                                                  nullptr) == UASSET_OK);
            CHECK(info.has_data_layers_logic_operator == 1U &&
                  info.has_data_layers_logic_operator_name == 1U &&
                  info.has_data_layers_logic_operator_numeric == 0U &&
                  info.data_layers_logic_operator_name.index ==
                      static_cast<std::int32_t>(E_ENUM_VALUE_B));
        }
    }
    {
        std::vector<std::uint8_t> tags;
        std::vector<std::uint8_t> byte_value(1U, 2U);
        append_leaf_tag(tags, E_LOGIC_OPERATOR, E_BYTE_PROPERTY, 0U, byte_value, swapped);
        PackageOwner package = make_world_partition_package(tags, swapped);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_world_partition_reflected(package.get(), 0U, &info,
                                                                  nullptr) == UASSET_OK);
            CHECK(info.has_data_layers_logic_operator == 1U &&
                  info.has_data_layers_logic_operator_name == 0U &&
                  info.has_data_layers_logic_operator_numeric == 1U &&
                  info.data_layers_logic_operator_numeric == 2);
        }
    }
    {
        std::vector<std::uint8_t> tags;
        append_int_tag(tags, E_LOGIC_OPERATOR, E_INT_PROPERTY, -5, swapped);
        PackageOwner package = make_world_partition_package(tags, swapped);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_world_partition_reflected(package.get(), 0U, &info,
                                                                  nullptr) == UASSET_OK);
            CHECK(info.has_data_layers_logic_operator == 1U &&
                  info.has_data_layers_logic_operator_name == 0U &&
                  info.has_data_layers_logic_operator_numeric == 1U &&
                  info.data_layers_logic_operator_numeric == -5);
        }
    }
}

/** Exercises ArrayIndex zero acceptance and nonzero rejection. */
void test_array_index_validation(bool swapped) {
    {
        std::vector<std::uint8_t> tags;
        append_bool_tag(tags, E_ENABLE_STREAMING, E_BOOL_PROPERTY, false, swapped,
                        GFlagHasArrayIndex, 0);
        PackageOwner package = make_world_partition_package(tags, swapped);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_world_partition_reflected(package.get(), 0U, &info,
                                                                  nullptr) == UASSET_OK);
            CHECK(info.has_enable_streaming == 1U && info.enable_streaming == 0U);
        }
    }
    {
        std::vector<std::uint8_t> tags;
        append_bool_tag(tags, E_ENABLE_STREAMING, E_BOOL_PROPERTY, true, swapped,
                        GFlagHasArrayIndex, 1);
        expect_malformed(tags, swapped, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
    }
    {
        std::vector<std::uint8_t> tags;
        append_bool_tag(tags, E_ENABLE_STREAMING, E_BOOL_PROPERTY, true, swapped,
                        GFlagHasArrayIndex, -1);
        expect_malformed(tags, swapped, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
    }
    {
        std::vector<std::uint8_t> tags;
        std::vector<std::uint8_t> value;
        put_word32(value, 1U, swapped);
        append_leaf_tag(tags, E_EDITOR_HASH, E_INT_PROPERTY, GFlagHasArrayIndex, value, swapped, 1);
        expect_malformed(tags, swapped, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
    }
}

/** Exercises argument validation, class rejection and duplicate/invalid references. */
void test_arguments_and_references(bool swapped) {
    {
        std::vector<std::uint8_t> tags;
        PackageOwner package = make_world_partition_package(tags, swapped);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_world_partition_reflected(package.get(), 0U, &info,
                                                                  nullptr) == UASSET_OK);
            CHECK(info.struct_size == sizeof(info) && info.unknown_property_count == 0U &&
                  info.opaque_property_count == 0U && info.unknown_value_size == 0U &&
                  info.opaque_value_size == 0U);
            std::memset(&info, 0x5A, sizeof(info));
            const uasset_world_partition_reflected_info sentinel = info;
            uasset_error error;
            CHECK(uasset_package_decode_world_partition_reflected(
                      package.get(), 1U, &info, &error) == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
            check_structured_error(error, UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_package_decode_world_partition_reflected(
                      package.get(), 0U, nullptr, &error) == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_package_decode_world_partition_reflected(nullptr, 0U, &info, &error) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
            CHECK(uasset_package_decode_world_partition_reflected(nullptr, 0U, nullptr, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
    {
        std::vector<std::uint8_t> empty_tail;
        std::size_t script_end = 0U;
        std::vector<std::uint8_t> tags;
        std::vector<std::uint8_t> payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "Actor", payload,
                               static_cast<std::int64_t>(script_end), extra_names());
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0x5A, sizeof(info));
            const uasset_world_partition_reflected_info sentinel = info;
            uasset_error error;
            CHECK(uasset_package_decode_world_partition_reflected(
                      package.get(), 0U, &info, &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
            check_structured_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION);
        }
    }
    {
        std::vector<std::uint8_t> tags;
        append_object_tag(tags, E_RUNTIME_HASH, E_OBJECT_PROPERTY, 99, swapped);
        expect_malformed(tags, swapped, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
    }
    {
        std::vector<std::uint8_t> tags;
        append_bool_tag(tags, E_ENABLE_STREAMING, E_BOOL_PROPERTY, true, swapped);
        append_bool_tag(tags, E_ENABLE_STREAMING, E_BOOL_PROPERTY, false, swapped);
        expect_malformed(tags, swapped, 0U, UASSET_ERROR_MALFORMED_PROPERTY);
    }
    {
        std::vector<std::uint8_t> tags;
        append_object_tag(tags, E_RUNTIME_HASH, E_OBJECT_PROPERTY, 0, swapped);
        PackageOwner package = make_world_partition_package(tags, swapped);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_world_partition_reflected(package.get(), 0U, &info,
                                                                  nullptr) == UASSET_OK);
            CHECK(info.has_runtime_hash == 1U && info.runtime_hash_ref == 0);
        }
    }
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_skipped_fields(is_swapped);
        test_wrong_root_kinds(is_swapped);
        test_operator_encodings(is_swapped);
        test_array_index_validation(is_swapped);
        test_arguments_and_references(is_swapped);
    }
    return GFailures == 0 ? 0 : 1;
}
