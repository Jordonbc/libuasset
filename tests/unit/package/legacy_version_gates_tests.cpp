// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/enum_property.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_tables.h"
#include "schema/schema_list.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::uint32_t GWordBytes = 4U;
constexpr std::uint32_t GGuidWordCount = 4U;
constexpr std::uint32_t GLegacyTagUe5 = 1011U;
constexpr std::uint32_t GModernUe5 = libuasset::kCurrentUE5Version;
constexpr std::uint32_t GCurrentUe4 = libuasset::kCurrentUE4Version;
constexpr std::uint32_t GPreNativeUe4 = libuasset::ue4_version::kNativeImmutableStructs - 1;
constexpr std::uint32_t GNativeUe4 = libuasset::ue4_version::kNativeImmutableStructs;
constexpr std::uint32_t GPreCasePreservingUe4 = libuasset::ue4_version::kCasePreservingName - 1;
constexpr std::uint32_t GCasePreservingUe4 = libuasset::ue4_version::kCasePreservingName;
constexpr std::size_t GNameTableOffset = 8U;
constexpr std::uint32_t GEnumTypeChildren = 2U;
constexpr std::uint32_t GEnumValueBytes = 8U;

enum NameIndex : std::uint32_t {
    N_NONE = 0U,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_STRUCT_PROPERTY,
    N_FLOAT_PROPERTY,
    N_VECTOR,
    N_FIELD,
    N_X,
    N_Y,
    N_Z,
    N_ENUM_PROPERTY,
    N_BYTE_PROPERTY,
    N_ENUM_NAME,
    N_ENUM_VALUE,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {"None",
                                          "/Script/CoreUObject",
                                          "Package",
                                          "Class",
                                          "Object",
                                          "Asset",
                                          "StructProperty",
                                          "FloatProperty",
                                          "Vector",
                                          "Field",
                                          "X",
                                          "Y",
                                          "Z",
                                          "EnumProperty",
                                          "ByteProperty",
                                          "EStatus",
                                          "EStatus::First"};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t word) {
    for (std::uint32_t index = 0U; index < GWordBytes; ++index) {
        out.push_back(static_cast<std::uint8_t>(word >> (8U * index)));
    }
}

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t word) {
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        out.push_back(static_cast<std::uint8_t>(word >> (8U * index)));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index) {
    put_word(out, index);
    put_word(out, 0U);
}

void put_float(std::vector<std::uint8_t>& out, float value) {
    std::uint32_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    put_word(out, bits);
}

void put_double(std::vector<std::uint8_t>& out, double value) {
    std::uint64_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    put_u64(out, bits);
}

void append_fstring(std::vector<std::uint8_t>& out, const char* text) {
    const std::size_t length = std::strlen(text);
    put_word(out, static_cast<std::uint32_t>(length + 1U));
    for (std::size_t index = 0U; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
    out.push_back(0U);
}

/** Writes a UE4 <503, UE5=1011 legacy tag with optional struct identity. */
void put_legacy_tag(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t type,
                    std::uint32_t size, bool has_struct_extra, std::uint32_t struct_name) {
    put_name(out, name);
    put_name(out, type);
    put_word(out, size);
    put_word(out, 0U); /* ArrayIndex */
    if (has_struct_extra) {
        put_name(out, struct_name);
        for (std::uint32_t word = 0U; word < GGuidWordCount; ++word) {
            put_word(out, 0U); /* StructGuid, present for UE4 >= 441 */
        }
    }
    out.push_back(0U); /* UE5 >= 1011 extension mask */
}

/** Writes one modern EnumProperty tag with an enum path and byte underlying type. */
void put_modern_enum_tag(std::vector<std::uint8_t>& out, std::uint32_t property_name,
                         std::uint32_t enum_name, std::uint32_t underlying_type,
                         std::uint32_t value_name) {
    put_name(out, property_name);
    put_name(out, N_ENUM_PROPERTY);
    put_word(out, GEnumTypeChildren);
    put_name(out, enum_name);
    put_word(out, 0U);
    put_name(out, underlying_type);
    put_word(out, 0U);
    put_word(out, GEnumValueBytes);
    out.push_back(0U); /* Flags */
    put_name(out, value_name);
}

std::size_t count_duplicate_warnings(const libuasset::Diagnostics& diagnostics) {
    std::size_t count = 0U;
    for (const libuasset::Diagnostic& diagnostic : diagnostics.items()) {
        if (diagnostic.severity == libuasset::Severity::warning &&
            diagnostic.message.find("Duplicate name table entry") != std::string::npos) {
            ++count;
        }
    }
    return count;
}

void test_name_duplicate_case_gate() {
    std::vector<std::uint8_t> bytes(GNameTableOffset, 0U);
    append_fstring(bytes, "Dup");
    append_fstring(bytes, "dup");
    const libuasset::ParseLimits limits;

    const std::uint32_t versions[2] = {GPreCasePreservingUe4, GCasePreservingUe4};
    const std::size_t expected[2] = {1U, 0U};
    for (std::size_t index = 0U; index < 2U; ++index) {
        libuasset::PackageFileVersion version;
        version.ue4 = static_cast<std::int32_t>(versions[index]);
        version.ue5 = static_cast<std::int32_t>(libuasset::kCurrentUE5Version);
        libuasset::BinaryReader reader(bytes);
        libuasset::NameTable table;
        libuasset::Diagnostics diagnostics;
        std::uint64_t end_offset = 0U;
        const libuasset::Status status =
            table.read(reader, 2, static_cast<std::int32_t>(GNameTableOffset), version,
                       bytes.size(), limits, diagnostics, end_offset);
        CHECK(status.has_value());
        CHECK(table.size() == 2U);
        if (table.size() == 2U) {
            CHECK(table.entries()[0].name.to_utf8() == "Dup");
            CHECK(table.entries()[1].name.to_utf8() == "dup");
        }
        CHECK(count_duplicate_warnings(diagnostics) == expected[index]);
    }
}

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
};

Fixture make_fixture(std::vector<std::uint8_t> stream, std::uint32_t ue4, std::uint32_t ue5) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    if (fixture.owner == nullptr) {
        return fixture;
    }
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_NAME_COUNT; ++name) {
        if (uasset_package_add_name(fixture.owner.get(), GNames[name], &index, nullptr) !=
            UASSET_OK) {
            return Fixture{};
        }
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    if (uasset_package_add_import(fixture.owner.get(), &import, &index, nullptr) != UASSET_OK) {
        return Fixture{};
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
        return Fixture{};
    }
    fixture.owner->package.summary.versions.ue4 = static_cast<std::int32_t>(ue4);
    fixture.owner->package.summary.versions.ue5 = static_cast<std::int32_t>(ue5);
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = 0U;
    fixture.range.class_stream = 0U;
    return fixture;
}

void check_vector_fields(const uasset_property_value* value, std::uint32_t expected_kind,
                         bool expect_native_flag) {
    uasset_value_node_info root{};
    root.struct_size = static_cast<std::uint32_t>(sizeof(root));
    CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK);
    CHECK(root.kind == UASSET_VALUE_STRUCT);
    CHECK(root.child_count == 3U);
    CHECK(((root.flags & UASSET_VALUE_FLAG_BINARY_OR_NATIVE) != 0U) == expect_native_flag);
    std::uint32_t child_index = root.first_child;
    for (std::uint32_t component = 0U; component < 3U; ++component) {
        uasset_value_node_info child{};
        child.struct_size = static_cast<std::uint32_t>(sizeof(child));
        CHECK(uasset_property_value_get_node(value, child_index, &child, nullptr) == UASSET_OK);
        CHECK(child.kind == expected_kind);
        if (expected_kind == UASSET_VALUE_FLOAT) {
            CHECK(child.numeric.value.f32 == static_cast<float>(component + 1U));
        } else {
            CHECK(child.numeric.value.f64 == static_cast<double>(component + 1U));
        }
        child_index = child.next_sibling;
    }
    CHECK(child_index == UASSET_VALUE_NO_INDEX);
}

void test_native_struct_version_gate() {
    std::vector<std::uint8_t> nested;
    put_legacy_tag(nested, N_X, N_FLOAT_PROPERTY, 4U, false, 0U);
    put_float(nested, 1.0F);
    put_legacy_tag(nested, N_Y, N_FLOAT_PROPERTY, 4U, false, 0U);
    put_float(nested, 2.0F);
    put_legacy_tag(nested, N_Z, N_FLOAT_PROPERTY, 4U, false, 0U);
    put_float(nested, 3.0F);
    put_name(nested, N_NONE);

    std::vector<std::uint8_t> tagged_stream;
    put_legacy_tag(tagged_stream, N_FIELD, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(nested.size()), true, N_VECTOR);
    tagged_stream.insert(tagged_stream.end(), nested.begin(), nested.end());
    put_name(tagged_stream, N_NONE);
    Fixture tagged = make_fixture(std::move(tagged_stream), GPreNativeUe4, GLegacyTagUe5);
    CHECK(tagged.owner != nullptr);
    if (tagged.owner != nullptr) {
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_property_value(tagged.owner.get(), &tagged.range, 0U, &value,
                                                   nullptr) == UASSET_OK &&
              value != nullptr);
        if (value != nullptr) {
            check_vector_fields(value, UASSET_VALUE_FLOAT, false);
            uasset_property_value_release(value);
        }
    }

    std::vector<std::uint8_t> native_value;
    put_double(native_value, 1.0);
    put_double(native_value, 2.0);
    put_double(native_value, 3.0);
    std::vector<std::uint8_t> native_stream;
    put_legacy_tag(native_stream, N_FIELD, N_STRUCT_PROPERTY,
                   static_cast<std::uint32_t>(native_value.size()), true, N_VECTOR);
    native_stream.insert(native_stream.end(), native_value.begin(), native_value.end());
    put_name(native_stream, N_NONE);
    Fixture native = make_fixture(std::move(native_stream), GNativeUe4, GLegacyTagUe5);
    CHECK(native.owner != nullptr);
    if (native.owner != nullptr) {
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_property_value(native.owner.get(), &native.range, 0U, &value,
                                                   nullptr) == UASSET_OK &&
              value != nullptr);
        if (value != nullptr) {
            check_vector_fields(value, UASSET_VALUE_DOUBLE, true);
            uasset_property_value_release(value);
        }
    }
}

void set_core_version(Fixture& fixture, std::int32_t version) {
    fixture.owner->package.summary.custom_versions.set(libuasset::kCoreObjectVersionKey, version);
}

void test_enum_property_version_gate() {
    std::vector<std::uint8_t> stream;
    put_modern_enum_tag(stream, N_FIELD, N_ENUM_NAME, N_BYTE_PROPERTY, N_ENUM_VALUE);
    put_name(stream, N_NONE);

    Fixture pre = make_fixture(stream, GCurrentUe4, GModernUe5);
    CHECK(pre.owner != nullptr);
    if (pre.owner != nullptr) {
        set_core_version(pre, libuasset::custom_version::kCoreEnumProperties - 1);
        uasset_property_value* value = nullptr;
        uasset_error error{};
        CHECK(uasset_package_decode_property_value(pre.owner.get(), &pre.range, 0U, &value,
                                                   &error) == UASSET_ERROR_UNSUPPORTED_OPERATION &&
              value == nullptr);
        uasset_stored_enum_value stored{};
        CHECK(uasset_package_get_enum_property(pre.owner.get(), &pre.range, 0U, &stored, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }

    Fixture allowed = make_fixture(stream, GCurrentUe4, GModernUe5);
    CHECK(allowed.owner != nullptr);
    if (allowed.owner != nullptr) {
        set_core_version(allowed, libuasset::custom_version::kCoreEnumProperties);
        uasset_property_value* value = nullptr;
        uasset_error error{};
        CHECK(uasset_package_decode_property_value(allowed.owner.get(), &allowed.range, 0U, &value,
                                                   &error) == UASSET_OK &&
              value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            root.struct_size = static_cast<std::uint32_t>(sizeof(root));
            CHECK(uasset_property_value_get_node(value, 0U, &root, nullptr) == UASSET_OK);
            CHECK(root.kind == UASSET_VALUE_ENUM && root.has_name_ref &&
                  root.name_ref.index == static_cast<std::int32_t>(N_ENUM_VALUE));
            uasset_property_value_release(value);
        }
        uasset_stored_enum_value stored{};
        CHECK(uasset_package_get_enum_property(allowed.owner.get(), &allowed.range, 0U, &stored,
                                               &error) == UASSET_OK);
        CHECK(stored.kind == UASSET_ENUM_STRONG &&
              stored.entry.index == static_cast<std::int32_t>(N_ENUM_VALUE) &&
              stored.enum_path.index == static_cast<std::int32_t>(N_ENUM_NAME) &&
              stored.underlying_type.index == static_cast<std::int32_t>(N_BYTE_PROPERTY));
    }

    Fixture absent = make_fixture(stream, GCurrentUe4, GModernUe5);
    CHECK(absent.owner != nullptr);
    if (absent.owner != nullptr) {
        uasset_stored_enum_value stored{};
        uasset_error error{};
        CHECK(uasset_package_get_enum_property(absent.owner.get(), &absent.range, 0U, &stored,
                                               &error) == UASSET_OK);
    }
}

void test_schema_properties_version_gate() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::vector<std::uint8_t> schema;
    put_word(schema, 0U);
    const std::span<const std::uint8_t> bytes(schema.data(), schema.size());
    package->package.summary.custom_versions.set(libuasset::kCoreObjectVersionKey,
                                                 libuasset::custom_version::kCoreFProperties - 1);
    libuasset::ValueResult<libuasset::ParsedSchemaList> rejected =
        libuasset::decode_schema_list(package->package, bytes, true);
    CHECK(!rejected.has_value());
    if (!rejected.has_value()) {
        CHECK(rejected.error().category == libuasset::ErrorCategory::unsupported_operation);
    }
    package->package.summary.custom_versions.set(libuasset::kCoreObjectVersionKey,
                                                 libuasset::custom_version::kCoreFProperties);
    libuasset::ValueResult<libuasset::ParsedSchemaList> accepted =
        libuasset::decode_schema_list(package->package, bytes, true);
    CHECK(accepted.has_value());
    if (accepted.has_value()) {
        CHECK(accepted->consumed == GWordBytes);
        CHECK(accepted->nodes.size() == 1U);
    }
}

} // namespace

int main() {
    test_name_duplicate_case_gate();
    test_native_struct_version_gate();
    test_enum_property_version_gate();
    test_schema_properties_version_gate();
    if (GFailures != 0) {
        return 1;
    }
    return 0;
}
