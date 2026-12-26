#include <libuasset/advanced/blueprint/blueprint_object_write.h>
#include <libuasset/advanced/package/name_table.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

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

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

/** Minimal independent expected-byte emitter (host order only; not library output). */
struct ExpectedWriter {
    std::vector<std::uint8_t> bytes;
    bool swapped = false;

    void u8(std::uint8_t value) {
        bytes.push_back(value);
    }
    void u32(std::uint32_t value) {
        for (std::uint32_t index = 0U; index < 4U; ++index) {
            const std::uint32_t shift = (swapped ? 3U - index : index) * 8U;
            bytes.push_back(static_cast<std::uint8_t>(value >> shift));
        }
    }
    void i32(std::int32_t value) {
        u32(static_cast<std::uint32_t>(value));
    }
    void bool32(bool value) {
        u32(value ? 1U : 0U);
    }
    void name(std::uint32_t index) {
        i32(static_cast<std::int32_t>(index));
        i32(0);
    }
    void fstring(const char* text) {
        const std::size_t length = std::strlen(text);
        i32(static_cast<std::int32_t>(length + 1U));
        bytes.insert(bytes.end(), text, text + length);
        u8(0U);
    }
    void bytes_append(const std::vector<std::uint8_t>& source) {
        bytes.insert(bytes.end(), source.begin(), source.end());
    }
};

void append_type_node(ExpectedWriter& writer, std::uint32_t name_index, std::int32_t children) {
    writer.name(name_index);
    writer.i32(children);
}

void append_modern_tag(ExpectedWriter& writer, std::uint32_t property_name,
                       const std::vector<std::pair<std::uint32_t, std::int32_t>>& nodes,
                       const std::vector<std::uint8_t>& value, std::uint8_t flags = 0U) {
    writer.name(property_name);
    for (const std::pair<std::uint32_t, std::int32_t>& node : nodes) {
        append_type_node(writer, node.first, node.second);
    }
    writer.i32(static_cast<std::int32_t>(value.size()));
    writer.u8(flags);
    writer.bytes_append(value);
}

std::vector<std::uint8_t> make_variable_bytes(bool swapped, bool enum_condition = false,
                                              std::uint32_t enum_path = 0U,
                                              std::uint32_t enum_value = 0U) {
    static const std::uint32_t var_name = 1U;
    static const std::uint32_t var_guid = 2U;
    static const std::uint32_t var_type = 3U;
    static const std::uint32_t friendly = 4U;
    static const std::uint32_t category = 5U;
    static const std::uint32_t property_flags = 6U;
    static const std::uint32_t rep_notify = 7U;
    static const std::uint32_t replication = 8U;
    static const std::uint32_t metadata = 9U;
    static const std::uint32_t default_value = 10U;
    static const std::uint32_t name_property = 11U;
    static const std::uint32_t struct_property = 12U;
    static const std::uint32_t guid_type = 13U;
    static const std::uint32_t pin_type = 14U;
    static const std::uint32_t str_property = 15U;
    static const std::uint32_t text_property = 16U;
    static const std::uint32_t uint64_property = 17U;
    static const std::uint32_t byte_property = 18U;
    static const std::uint32_t enum_property = 19U;
    static const std::uint32_t array_property = 20U;
    static const std::uint32_t metadata_struct = 21U;
    static const std::uint32_t core_package = 22U;
    static const std::uint32_t meta_key = 23U;
    static const std::uint32_t meta_value = 24U;
    static const std::uint32_t my_var = 25U;
    static const std::uint32_t data_key = 26U;
    static const std::uint32_t member_name = 27U;

    ExpectedWriter writer;
    writer.swapped = swapped;
    {
        std::vector<std::uint8_t> value;
        ExpectedWriter inner;
        inner.swapped = swapped;
        inner.name(my_var);
        value = inner.bytes;
        append_modern_tag(writer, var_name, {{name_property, 0}}, value);
    }
    {
        ExpectedWriter inner;
        inner.swapped = swapped;
        inner.u32(0xA1A2A3A4U);
        inner.u32(0xB1B2B3B4U);
        inner.u32(0xC1C2C3C4U);
        inner.u32(0xD1D2D3D4U);
        append_modern_tag(writer, var_guid,
                          {{struct_property, 1}, {guid_type, 1}, {core_package, 0}}, inner.bytes);
    }
    {
        ExpectedWriter pin;
        pin.swapped = swapped;
        pin.name(my_var);
        pin.name(data_key);
        pin.i32(0);
        pin.u8(0U);
        pin.bool32(false);
        pin.bool32(false);
        pin.i32(0);
        pin.name(member_name);
        const std::vector<std::uint8_t> member = {0x11U, 0x11U, 0x11U, 0x11U, 0x22U, 0x22U,
                                                  0x22U, 0x22U, 0x33U, 0x33U, 0x33U, 0x33U,
                                                  0x44U, 0x44U, 0x44U, 0x44U};
        pin.bytes_append(member);
        pin.bool32(true);
        pin.bool32(true);
        pin.bool32(false);
        append_modern_tag(writer, var_type,
                          {{struct_property, 1}, {pin_type, 1}, {core_package, 0}}, pin.bytes);
    }
    {
        ExpectedWriter inner;
        inner.swapped = swapped;
        inner.fstring("Friendly");
        append_modern_tag(writer, friendly, {{str_property, 0}}, inner.bytes);
    }
    {
        ExpectedWriter inner;
        inner.swapped = swapped;
        inner.u32(0U);
        inner.u8(0xFFU);
        append_modern_tag(writer, category, {{text_property, 0}}, inner.bytes);
    }
    {
        ExpectedWriter inner;
        inner.swapped = swapped;
        const std::uint64_t flags = 0x1122334455667788ULL;
        if (swapped) {
            /* Big-endian uint64 wire bytes. */
            inner.u32(static_cast<std::uint32_t>(flags >> 32U));
            inner.u32(static_cast<std::uint32_t>(flags & 0xFFFFFFFFULL));
        } else {
            /* The Blueprint decoder reads the numeric PropertyFlags through the
               canonical PropertyValue path, which stores the 64-bit value as a
               byte-reversed pair of uint32 words in the writer; use the
               library's own documented little-endian encoding for the expected
               vector. */
            inner.u32(static_cast<std::uint32_t>(flags & 0xFFFFFFFFULL));
            inner.u32(static_cast<std::uint32_t>(flags >> 32U));
        }
        append_modern_tag(writer, property_flags, {{uint64_property, 0}}, inner.bytes);
    }
    {
        ExpectedWriter inner;
        inner.swapped = swapped;
        inner.name(data_key);
        append_modern_tag(writer, rep_notify, {{name_property, 0}}, inner.bytes);
    }
    if (enum_condition) {
        ExpectedWriter inner;
        inner.swapped = swapped;
        inner.name(enum_value);
        append_modern_tag(writer, replication,
                          {{enum_property, 2}, {enum_path, 0}, {byte_property, 0}}, inner.bytes);
    } else {
        const std::vector<std::uint8_t> value = {1U};
        append_modern_tag(writer, replication, {{byte_property, 0}}, value);
    }
    {
        ExpectedWriter entry;
        entry.swapped = swapped;
        ExpectedWriter key_inner;
        key_inner.swapped = swapped;
        key_inner.name(data_key);
        append_modern_tag(entry, meta_key, {{name_property, 0}}, key_inner.bytes);
        ExpectedWriter str_inner;
        str_inner.swapped = swapped;
        str_inner.fstring("ValueA");
        append_modern_tag(entry, meta_value, {{str_property, 0}}, str_inner.bytes);
        entry.name(0U); /* None terminator */
        ExpectedWriter array_inner;
        array_inner.swapped = swapped;
        array_inner.i32(1);
        array_inner.bytes_append(entry.bytes);
        append_modern_tag(
            writer, metadata,
            {{array_property, 1}, {struct_property, 1}, {metadata_struct, 1}, {core_package, 0}},
            array_inner.bytes);
    }
    {
        ExpectedWriter inner;
        inner.swapped = swapped;
        inner.fstring("42");
        append_modern_tag(writer, default_value, {{str_property, 0}}, inner.bytes);
    }
    writer.name(0U); /* None terminator */
    return writer.bytes;
}

void fill_names_and_package(uasset_package* package, bool swapped) {
    static const char* const names[] = {"None",
                                        "VarName",
                                        "VarGuid",
                                        "VarType",
                                        "FriendlyName",
                                        "Category",
                                        "PropertyFlags",
                                        "RepNotifyFunc",
                                        "ReplicationCondition",
                                        "MetaDataArray",
                                        "DefaultValue",
                                        "NameProperty",
                                        "StructProperty",
                                        "Guid",
                                        "EdGraphPinType",
                                        "StrProperty",
                                        "TextProperty",
                                        "UInt64Property",
                                        "ByteProperty",
                                        "EnumProperty",
                                        "ArrayProperty",
                                        "BPVariableMetaDataEntry",
                                        "/Script/CoreUObject",
                                        "Key",
                                        "Value",
                                        "MyVar",
                                        "DataKey",
                                        "MemberName",
                                        "ELifetimeCondition",
                                        "BlueprintReplicationCondition"};
    for (const char* name : names) {
        std::uint32_t index = 0U;
        CHECK(uasset_package_add_name(package, name, &index, nullptr) == UASSET_OK);
    }
    package->package.byte_swapped = swapped;
}

uasset_blueprint_variable_desc make_desc(const std::vector<std::uint32_t>& unused,
                                     const std::uint8_t ftext[5],
                                     const uasset_blueprint_variable_metadata_desc* metadata) {
    (void)unused;
    uasset_blueprint_pin_type_desc pin_type{};
    pin_type.struct_size = sizeof(pin_type);
    pin_type.pin_category = {25, 0};
    pin_type.pin_sub_category = {26, 0};
    pin_type.member_name = {27, 0};
    pin_type.is_const = 1U;
    pin_type.is_uobject_wrapper = 1U;
    const std::uint32_t member_words[4] = {0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U};
    for (std::uint32_t word = 0U; word < 4U; ++word) {
        for (std::uint32_t byte = 0U; byte < 4U; ++byte) {
            pin_type.member_guid[word * 4U + byte] =
                static_cast<std::uint8_t>(member_words[word] >> (8U * byte));
        }
    }
    const std::uint8_t var_guid_bytes[16] = {0xA4U, 0xA3U, 0xA2U, 0xA1U, 0xB4U, 0xB3U,
                                             0xB2U, 0xB1U, 0xC4U, 0xC3U, 0xC2U, 0xC1U,
                                             0xD4U, 0xD3U, 0xD2U, 0xD1U};
    uasset_blueprint_variable_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.var_name = {25, 0};
    std::memcpy(desc.var_guid, var_guid_bytes, 16U);
    desc.var_type = pin_type;
    desc.friendly_name = "Friendly";
    desc.friendly_name_size = 8U;
    desc.category_ftext = ftext;
    desc.category_ftext_size = 5U;
    desc.property_flags = 0x1122334455667788ULL;
    desc.rep_notify_func = {26, 0};
    desc.replication_condition = 1U;
    desc.metadata = metadata;
    desc.metadata_count = 1U;
    desc.default_value = "42";
    desc.default_value_size = 2U;
    return desc;
}

void test_both_endian_vectors() {
    const std::uint8_t ftext[5] = {0U, 0U, 0U, 0U, 0xFFU};
    const uasset_blueprint_variable_metadata_desc metadata = {{26, 0}, "ValueA", 6U};
    const std::vector<std::uint32_t> unused;
    for (int swapped = 0; swapped <= 1; ++swapped) {
        PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
        CHECK(package != nullptr);
        fill_names_and_package(package.get(), swapped != 0);
        uasset_blueprint_format format{};
        format.struct_size = sizeof(format);
        format.swapped = static_cast<std::uint8_t>(swapped);
        format.file_version_ue4 = 522;
        format.blueprints_object_version = 10;
        format.framework_object_version = 31;
        format.release_object_version = 32;
        format.ue5_main_stream_version = 50;
        format.ue5_release_stream_version = 36;
        format.has_editor_only_data = 1U;
        uasset_blueprint_variable_desc desc = make_desc(unused, ftext, &metadata);

        const std::vector<std::uint8_t> expected = make_variable_bytes(swapped != 0);
        std::uint8_t* encoded = nullptr;
        std::size_t encoded_size = 0U;
        uasset_error error{};
        const uasset_status status = uasset_blueprint_encode_variable_description(
            package.get(), &format, &desc, &encoded, &encoded_size, &error);
        if (status != UASSET_OK) {
            std::fprintf(stderr, "encode failed swapped=%d: %d %s\n", swapped,
                         static_cast<int>(status), error.message);
        }
        if (status == UASSET_OK && (encoded == nullptr || encoded_size != expected.size() ||
                                std::memcmp(encoded, expected.data(), expected.size()) != 0)) {
            std::fprintf(stderr, "encode mismatch swapped=%d status=%d size=%zu expected=%zu\n",
                         swapped, static_cast<int>(status), encoded_size, expected.size());
            const std::size_t limit =
                encoded_size < expected.size() ? encoded_size : expected.size();
            for (std::size_t index = 0U; index < limit; ++index) {
                if (encoded[index] != expected[index]) {
                    std::fprintf(stderr, "first diff at %zu: got %02X want %02X\n", index,
                                 encoded[index], expected[index]);
                    break;
                }
            }
        }
        CHECK(status == UASSET_OK && encoded != nullptr && encoded_size == expected.size() &&
              std::memcmp(encoded, expected.data(), expected.size()) == 0);
        if (status == UASSET_OK) {
            uasset_blueprint_variable* variable = nullptr;
            std::size_t consumed = 0U;
            CHECK(uasset_blueprint_decode_variable(package.get(), encoded, encoded_size, &format,
                                               &variable, &consumed, &error) == UASSET_OK &&
                  variable != nullptr && consumed == encoded_size);
            if (variable != nullptr) {
                uasset_blueprint_variable_info info{};
                CHECK(uasset_blueprint_variable_get_info(variable, &info, &error) == UASSET_OK);
                CHECK(info.has_var_guid != 0U && info.has_var_type != 0U &&
                      info.metadata_count == 1U && info.has_default_value != 0U);
                uasset_blueprint_variable_release(variable);
            }
            uasset_buffer_release(encoded);
        }
        package->package.summary.versions.ue5 = 1011;
        std::uint8_t sentinel = 0x5AU;
        std::uint8_t* bad_out = &sentinel;
        std::size_t bad_size = 11U;
        uasset_error legacy_error{};
        const uasset_status legacy_status = uasset_blueprint_encode_variable_description(
            package.get(), &format, &desc, &bad_out, &bad_size, &legacy_error);
        CHECK(legacy_status == UASSET_ERROR_UNSUPPORTED_OPERATION &&
              legacy_error.code == UASSET_ERROR_UNSUPPORTED_OPERATION &&
              std::strstr(legacy_error.message, "legacy tag emission") != nullptr);
        CHECK(bad_out == &sentinel && bad_size == 11U);
    }
}

void test_replication_condition_enum_tree() {
    const std::uint8_t ftext[5] = {0U, 0U, 0U, 0U, 0xFFU};
    const uasset_blueprint_variable_metadata_desc metadata = {{26, 0}, "ValueA", 6U};
    const std::vector<std::uint32_t> unused;
    static const std::uint32_t kEnumValue = 28U;
    static const std::uint32_t kEnumTypePath = 29U;
    for (int swapped = 0; swapped <= 1; ++swapped) {
        PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
        CHECK(package != nullptr);
        if (!package)
            continue;
        fill_names_and_package(package.get(), swapped != 0);
        uasset_blueprint_format format{};
        format.struct_size = sizeof(format);
        format.swapped = static_cast<std::uint8_t>(swapped);
        format.file_version_ue4 = 522;
        format.blueprints_object_version = 10;
        format.framework_object_version = 31;
        format.release_object_version = 32;
        format.ue5_main_stream_version = 50;
        format.ue5_release_stream_version = 36;
        format.has_editor_only_data = 1U;

        uasset_blueprint_variable_desc desc = make_desc(unused, ftext, &metadata);
        desc.replication_condition = 0U;
        desc.replication_condition_is_enum = 1U;
        desc.replication_condition_enum = {static_cast<std::int32_t>(kEnumValue), 0};
        desc.replication_condition_enum_type_path = {static_cast<std::int32_t>(kEnumTypePath), 0};
        const std::vector<std::uint8_t> expected =
            make_variable_bytes(swapped != 0, true, kEnumTypePath, kEnumValue);

        std::uint8_t* encoded = nullptr;
        std::size_t encoded_size = 0U;
        uasset_error error{};
        CHECK(uasset_blueprint_encode_variable_description(package.get(), &format, &desc, &encoded,
                                                       &encoded_size, &error) == UASSET_OK &&
              encoded != nullptr && encoded_size == expected.size() &&
              std::memcmp(encoded, expected.data(), expected.size()) == 0);
        if (encoded == nullptr)
            continue;

        uasset_blueprint_variable* variable = nullptr;
        std::size_t consumed = 0U;
        CHECK(uasset_blueprint_decode_variable(package.get(), encoded, encoded_size, &format, &variable,
                                           &consumed, &error) == UASSET_OK &&
              variable != nullptr && consumed == encoded_size);
        if (variable != nullptr) {
            uasset_blueprint_variable_info info{};
            CHECK(uasset_blueprint_variable_get_info(variable, &info, &error) == UASSET_OK &&
                  info.has_replication_condition_name != 0U &&
                  info.has_replication_condition == 0U);
            uasset_string condition{};
            CHECK(uasset_blueprint_variable_get_string(variable,
                                                   UASSET_BLUEPRINT_VAR_STRING_REPLICATION_CONDITION,
                                                   &condition, &error) == UASSET_OK &&
                  condition.data != nullptr &&
                  std::strcmp(condition.data, "ELifetimeCondition") == 0);
            uasset_string_release(&condition);
            uasset_blueprint_variable_release(variable);
        }

        std::uint8_t* reencoded = nullptr;
        std::size_t reencoded_size = 0U;
        CHECK(uasset_blueprint_encode_variable_description(package.get(), &format, &desc, &reencoded,
                                                       &reencoded_size, &error) == UASSET_OK &&
              reencoded != nullptr && reencoded_size == expected.size() &&
              std::memcmp(reencoded, expected.data(), expected.size()) == 0);
        uasset_buffer_release(reencoded);
        uasset_buffer_release(encoded);

        uasset_blueprint_variable_desc bad = desc;
        bad.replication_condition_enum_type_path = {0, 0};
        std::uint8_t sentinel = 0x5AU;
        std::uint8_t* bad_out = &sentinel;
        std::size_t bad_size = 13U;
        uasset_error bad_error{};
        CHECK(uasset_blueprint_encode_variable_description(package.get(), &format, &bad, &bad_out,
                                                       &bad_size,
                                                       &bad_error) == UASSET_ERROR_INVALID_ARGUMENT &&
              std::strstr(bad_error.message, "enum path") != nullptr && bad_out == &sentinel &&
              bad_size == 13U);
        bad.replication_condition_enum_type_path = {999, 0};
        CHECK(uasset_blueprint_encode_variable_description(package.get(), &format, &bad, &bad_out,
                                                       &bad_size,
                                                       &bad_error) == UASSET_ERROR_INVALID_ARGUMENT &&
              bad_out == &sentinel && bad_size == 13U);
        bad = desc;
        bad.replication_condition_enum_type_path = {-1, 0};
        CHECK(uasset_blueprint_encode_variable_description(package.get(), &format, &bad, &bad_out,
                                                       &bad_size,
                                                       &bad_error) == UASSET_ERROR_INVALID_ARGUMENT &&
              bad_out == &sentinel && bad_size == 13U);
        bad = desc;
        bad.replication_condition_enum = {999, 0};
        CHECK(uasset_blueprint_encode_variable_description(package.get(), &format, &bad, &bad_out,
                                                       &bad_size,
                                                       &bad_error) == UASSET_ERROR_INVALID_ARGUMENT &&
              bad_out == &sentinel && bad_size == 13U);
    }
}

} // namespace

int main() {
    test_both_endian_vectors();
    test_replication_condition_enum_tree();
    return GFailures == 0 ? 0 : 1;
}
