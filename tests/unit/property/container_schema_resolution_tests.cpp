#include <libuasset/advanced/property/container_semantics.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/name_table.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;

constexpr std::uint32_t kUe4Version = 522U;
constexpr std::uint32_t kLegacyUe5Version = 1011U;
constexpr std::uint32_t kPlainByteCount = 1U;
constexpr std::uint8_t kPlainByteValue = 0x7FU;
constexpr std::uint32_t kEnumCount = 1U;
constexpr std::int32_t kNestedFirstInteger = 3;
constexpr std::int32_t kNestedSecondInteger = 4;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_COUNT,
    N_INT_PROPERTY,
    N_BYTE_PROPERTY,
    N_ARRAY_PROPERTY,
    N_SET_PROPERTY,
    N_MAP_PROPERTY,
    N_OPTIONAL_PROPERTY,
    N_EVALUE,
    N_ENUM_TYPE,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {"None",
                                          "/Script/CoreUObject",
                                          "Package",
                                          "Class",
                                          "Object",
                                          "Asset",
                                          "Count",
                                          "IntProperty",
                                          "ByteProperty",
                                          "ArrayProperty",
                                          "SetProperty",
                                          "MapProperty",
                                          "OptionalProperty",
                                          "EValue",
                                          "EnumType"};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t word) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>(word >> (8U * index)));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index) {
    put_word(out, index);
    put_word(out, 0U);
}

void put_name_ref(std::vector<std::uint8_t>& out, std::uint32_t index, std::int32_t number) {
    put_word(out, index);
    put_word(out, static_cast<std::uint32_t>(number));
}

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
};

Fixture make_fixture(std::vector<std::uint8_t> stream) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    if (fixture.owner == nullptr) {
        return fixture;
    }
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_NAME_COUNT; ++name) {
        if (uasset_package_add_name(fixture.owner.get(), GNames[name], &index, nullptr) != UASSET_OK) {
            return fixture;
        }
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    fixture.payload = std::move(stream);
    const std::size_t stream_length = fixture.payload.size();
    fixture.payload.push_back(0xE5U);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(N_ASSET);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    if (uasset_package_add_export(fixture.owner.get(), &entry, fixture.payload.data(),
                              fixture.payload.size(), &index, nullptr) != UASSET_OK) {
        return fixture;
    }
    fixture.owner->package.summary.versions.ue4 = static_cast<std::int32_t>(kUe4Version);
    fixture.owner->package.summary.versions.ue5 = static_cast<std::int32_t>(kLegacyUe5Version);
    fixture.owner->package.byte_swapped = false;
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = 0U;
    fixture.range.class_stream = 0U;
    return fixture;
}

void put_legacy_array_header(std::vector<std::uint8_t>& out, std::uint32_t inner_type,
                             std::uint32_t value_size) {
    put_name(out, N_COUNT);
    put_name(out, N_ARRAY_PROPERTY);
    put_word(out, value_size);
    put_word(out, 0U);
    put_name(out, inner_type);
    out.push_back(0U);
    out.push_back(0U);
}

uasset_value_type_desc leaf(const char* name) {
    uasset_value_type_desc descriptor;
    std::memset(&descriptor, 0, sizeof(descriptor));
    descriptor.struct_size = sizeof(descriptor);
    descriptor.type_name = name;
    return descriptor;
}

uasset_value_node_info node_at(const uasset_property_value* value, std::uint32_t index) {
    uasset_value_node_info info;
    std::memset(&info, 0, sizeof(info));
    if (uasset_property_value_get_node(value, index, &info, nullptr) != UASSET_OK) {
        std::fprintf(stderr, "line %d: node_at(%u) failed\n", __LINE__, index);
        ++GFailures;
    }
    return info;
}

bool test_legacy_byte_container_schema() {
    {
        std::vector<std::uint8_t> stream;
        put_legacy_array_header(stream, N_BYTE_PROPERTY, 5U);
        put_word(stream, kPlainByteCount);
        stream.push_back(kPlainByteValue);
        put_name(stream, N_NONE);
        Fixture fixture = make_fixture(std::move(stream));
        CHECK(fixture.owner != nullptr);

        uasset_property_value* ambiguous = nullptr;
        CHECK(uasset_package_decode_property_value(fixture.owner.get(), &fixture.range, 0U, &ambiguous,
                                               nullptr) == UASSET_OK &&
              ambiguous != nullptr);
        const uasset_value_node_info unknown = node_at(ambiguous, 0U);
        CHECK(unknown.kind == UASSET_VALUE_UNKNOWN && unknown.value_size == 5U);
        uasset_property_value_release(ambiguous);

        uasset_value_type_desc byte_schema = leaf("ByteProperty");
        uasset_value_type_desc array_schema = leaf("ArrayProperty");
        array_schema.child_count = 1U;
        array_schema.children = &byte_schema;
        uasset_property_value* decoded = nullptr;
        CHECK(uasset_package_decode_container_value_with_schema(fixture.owner.get(), &fixture.range, 0U,
                                                            &array_schema, &decoded,
                                                            nullptr) == UASSET_OK);
        CHECK(decoded != nullptr);
        const uasset_value_node_info root = node_at(decoded, 0U);
        CHECK(root.kind == UASSET_VALUE_ARRAY && root.element_count == 1U && root.child_count == 1U &&
              root.value_size == 5U);
        const uasset_value_node_info element = node_at(decoded, root.first_child);
        CHECK(element.kind == UASSET_VALUE_UINT8 && element.byte_value == kPlainByteValue &&
              element.role == UASSET_VALUE_ROLE_ELEMENT && element.value_size == 1U);
        uasset_property_value_release(decoded);
    }
    {
        std::vector<std::uint8_t> stream;
        put_legacy_array_header(stream, N_BYTE_PROPERTY, 12U);
        put_word(stream, kEnumCount);
        put_name_ref(stream, N_EVALUE, 0);
        put_name(stream, N_NONE);
        Fixture fixture = make_fixture(std::move(stream));
        CHECK(fixture.owner != nullptr);

        uasset_value_type_desc enum_schema = leaf("EnumType");
        uasset_value_type_desc byte_schema = leaf("ByteProperty");
        byte_schema.child_count = 1U;
        byte_schema.children = &enum_schema;
        uasset_value_type_desc array_schema = leaf("ArrayProperty");
        array_schema.child_count = 1U;
        array_schema.children = &byte_schema;
        uasset_property_value* decoded = nullptr;
        CHECK(uasset_package_decode_container_value_with_schema(fixture.owner.get(), &fixture.range, 0U,
                                                            &array_schema, &decoded,
                                                            nullptr) == UASSET_OK);
        CHECK(decoded != nullptr);
        const uasset_value_node_info root = node_at(decoded, 0U);
        CHECK(root.kind == UASSET_VALUE_ARRAY && root.element_count == 1U && root.child_count == 1U &&
              root.value_size == 12U);
        const uasset_value_node_info element = node_at(decoded, root.first_child);
        CHECK(element.kind == UASSET_VALUE_ENUM && element.has_name_ref != 0U &&
              element.name_ref.index == static_cast<std::int32_t>(N_EVALUE) &&
              element.value_size == 8U);
        uasset_string name_text = {nullptr, 0U};
        CHECK(uasset_property_value_get_name_text(decoded, root.first_child, &name_text, nullptr) ==
                  UASSET_OK &&
              name_text.data != nullptr && std::strcmp(name_text.data, "EValue") == 0);
        uasset_string_release(&name_text);
        uasset_property_value_release(decoded);
    }
    return true;
}

bool test_legacy_nested_container_schema() {
    std::vector<std::uint8_t> stream;
    put_legacy_array_header(stream, N_ARRAY_PROPERTY, 16U);
    put_word(stream, 1U);
    put_word(stream, 2U);
    put_word(stream, static_cast<std::uint32_t>(kNestedFirstInteger));
    put_word(stream, static_cast<std::uint32_t>(kNestedSecondInteger));
    put_name(stream, N_NONE);
    Fixture fixture = make_fixture(std::move(stream));
    CHECK(fixture.owner != nullptr);

    uasset_value_type_desc int_schema = leaf("IntProperty");
    uasset_value_type_desc inner_schema = leaf("ArrayProperty");
    inner_schema.child_count = 1U;
    inner_schema.children = &int_schema;
    uasset_value_type_desc outer_schema = leaf("ArrayProperty");
    outer_schema.child_count = 1U;
    outer_schema.children = &inner_schema;
    uasset_property_value* decoded = nullptr;
    CHECK(uasset_package_decode_container_value_with_schema(fixture.owner.get(), &fixture.range, 0U,
                                                        &outer_schema, &decoded, nullptr) == UASSET_OK);
    CHECK(decoded != nullptr);
    const uasset_value_node_info root = node_at(decoded, 0U);
    CHECK(root.kind == UASSET_VALUE_ARRAY && root.element_count == 1U && root.child_count == 1U &&
          root.value_size == 16U);
    const uasset_value_node_info inner = node_at(decoded, root.first_child);
    CHECK(inner.kind == UASSET_VALUE_ARRAY && inner.element_count == 2U && inner.child_count == 2U &&
          inner.value_size == 12U);
    const uasset_value_node_info first = node_at(decoded, inner.first_child);
    CHECK(first.kind == UASSET_VALUE_INT32 && first.numeric.value.i32 == kNestedFirstInteger);
    const uasset_value_node_info second = node_at(decoded, first.next_sibling);
    CHECK(second.kind == UASSET_VALUE_INT32 && second.numeric.value.i32 == kNestedSecondInteger);
    uasset_property_value_release(decoded);
    return true;
}

bool test_schema_mismatch_and_failure_invariants() {
    std::vector<std::uint8_t> stream;
    put_legacy_array_header(stream, N_BYTE_PROPERTY, 5U);
    put_word(stream, kPlainByteCount);
    stream.push_back(kPlainByteValue);
    put_name(stream, N_NONE);
    Fixture fixture = make_fixture(std::move(stream));
    CHECK(fixture.owner != nullptr);

    uasset_value_type_desc int_schema = leaf("IntProperty");
    uasset_value_type_desc array_int_schema = leaf("ArrayProperty");
    array_int_schema.child_count = 1U;
    array_int_schema.children = &int_schema;
    uasset_value_type_desc byte_schema = leaf("ByteProperty");
    uasset_value_type_desc missing_child_schema = leaf("ArrayProperty");
    uasset_value_type_desc not_container_schema = leaf("ByteProperty");

    uasset_property_value* sentinel =
        reinterpret_cast<uasset_property_value*>(static_cast<std::uintptr_t>(1U));
    uasset_property_value* output = sentinel;
    CHECK(uasset_package_decode_container_value_with_schema(fixture.owner.get(), &fixture.range, 0U,
                                                        &array_int_schema, &output,
                                                        nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          output == sentinel);
    output = sentinel;
    CHECK(uasset_package_decode_container_value_with_schema(fixture.owner.get(), &fixture.range, 0U,
                                                        &missing_child_schema, &output,
                                                        nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          output == sentinel);
    output = sentinel;
    CHECK(uasset_package_decode_container_value_with_schema(fixture.owner.get(), &fixture.range, 0U,
                                                        &not_container_schema, &output,
                                                        nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          output == sentinel);
    output = sentinel;
    CHECK(uasset_package_decode_container_value_with_schema(fixture.owner.get(), &fixture.range, 0U,
                                                        &byte_schema, &output,
                                                        nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          output == sentinel);
    CHECK(uasset_package_decode_container_value_with_schema(fixture.owner.get(), &fixture.range, 0U,
                                                        &byte_schema, nullptr,
                                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_decode_container_value_with_schema(nullptr, &fixture.range, 0U, &byte_schema,
                                                        &output,
                                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_decode_container_value_with_schema(fixture.owner.get(), &fixture.range, 0U,
                                                        nullptr, &output,
                                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    const std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_get_export_payload(fixture.owner.get(), 0U, &bytes, &size, nullptr) == UASSET_OK &&
          bytes != nullptr && size == fixture.payload.size() &&
          std::memcmp(bytes, fixture.payload.data(), size) == 0);

    std::vector<std::uint8_t> scalar_stream;
    put_name(scalar_stream, N_COUNT);
    put_name(scalar_stream, N_BYTE_PROPERTY);
    put_word(scalar_stream, 1U);
    put_word(scalar_stream, 0U);
    put_name(scalar_stream, N_NONE);
    scalar_stream.push_back(0U);
    scalar_stream.push_back(0U);
    scalar_stream.push_back(kPlainByteValue);
    put_name(scalar_stream, N_NONE);
    Fixture scalar = make_fixture(std::move(scalar_stream));
    CHECK(scalar.owner != nullptr);
    output = sentinel;
    CHECK(uasset_package_decode_container_value_with_schema(scalar.owner.get(), &scalar.range, 0U,
                                                        &byte_schema, &output, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION &&
          output == sentinel);
    return true;
}

} // namespace

int main() {
    if (!test_legacy_byte_container_schema()) {
        return 1;
    }
    if (!test_legacy_nested_container_schema()) {
        return 1;
    }
    if (!test_schema_mismatch_and_failure_invariants()) {
        return 1;
    }
    return GFailures == 0 ? 0 : 1;
}
