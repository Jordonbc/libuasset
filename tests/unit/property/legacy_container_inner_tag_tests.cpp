// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/container_semantics.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/error.h"
#include "property/container_value_encode.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

void put32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>(value >> (8U * index)));
    }
}

void putName(std::vector<std::uint8_t>& out, std::uint32_t index) {
    put32(out, index);
    put32(out, 0U);
}

libuasset::Status hook_decode(void*, const libuasset::container_detail::PackageCallbackHandle*,
                              std::uint8_t, const void*, const std::uint8_t* data, std::size_t size,
                              std::size_t* out_consumed) {
    if (data == nullptr || size < 3U) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                                     "struct element too short", "test"));
    }
    *out_consumed = 3U;
    return {};
}

libuasset::Status hook_encode(void*, const libuasset::container_detail::PackageCallbackHandle*,
                              std::uint8_t, const void*, const void*, const std::uint8_t** out_data,
                              std::size_t* out_size) {
    static const std::uint8_t GStruct[] = {0x5AU, 0xA5U, 0x11U};
    *out_data = GStruct;
    *out_size = sizeof GStruct;
    return {};
}

PackageOwner make_package(std::int32_t ue4, std::int32_t ue5) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    std::uint32_t index = 0U;
    const char* const names[] = {"None", "Property", "ArrayProperty", "StructProperty", "MyStruct"};
    for (const char* name : names) {
        CHECK(uasset_package_add_name(package.get(), name, &index, nullptr) == UASSET_OK);
    }
    package->package.summary.versions.ue4 = ue4;
    package->package.summary.versions.ue5 = ue5;
    return package;
}

libuasset::container_detail::ContainerSchemaStep array_step(bool inner_tag) {
    libuasset::container_detail::ContainerSchemaStep step{};
    step.kind = libuasset::container_detail::ContainerValueKind::array;
    step.type_name = "ArrayProperty";
    step.flags = inner_tag ? libuasset::container_detail::GStepFlagLegacyInnerTag : 0U;
    step.legacy_tag_present = true;
    step.legacy_property_name = {1, 0};
    step.legacy_type_name = {3, 0};
    step.legacy_struct_name = {4, 0};
    step.legacy_has_struct_guid = true;
    step.legacy_struct_guid = {1, 2, 3, 4};
    return step;
}

libuasset::container_detail::ContainerSchemaStep struct_step() {
    libuasset::container_detail::ContainerSchemaStep step{};
    step.kind = libuasset::container_detail::ContainerValueKind::structure;
    step.type_name = "StructProperty";
    step.struct_codec.user = nullptr;
    step.struct_codec.schema = nullptr;
    step.struct_codec.decode = hook_decode;
    step.struct_codec.encode = hook_encode;
    return step;
}

void append_inner_tag(std::vector<std::uint8_t>& out, std::uint32_t elements_size) {
    putName(out, 1U); /* inner property name */
    putName(out, 3U); /* StructProperty */
    put32(out, elements_size);
    put32(out, 0U);    /* ArrayIndex */
    putName(out, 4U);  /* StructName */
    put32(out, 1U);    /* StructGuid A */
    put32(out, 2U);    /* StructGuid B */
    put32(out, 3U);    /* StructGuid C */
    put32(out, 4U);    /* StructGuid D */
    out.push_back(0U); /* HasPropertyGuid */
    out.push_back(0U); /* extension mask */
}

std::vector<std::uint8_t> make_array_wire(std::uint32_t tagged_size) {
    std::vector<std::uint8_t> wire;
    put32(wire, 1U); /* element count */
    append_inner_tag(wire, tagged_size);
    wire.push_back(0x5AU);
    wire.push_back(0xA5U);
    wire.push_back(0x11U);
    return wire;
}

libuasset::ValueResult<std::vector<std::uint8_t>>
encode_array(const libuasset::container_detail::TypeSpec& type, const PackageOwner& package) {
    libuasset::container_detail::Value value;
    value.kind = libuasset::container_detail::ContainerValueKind::array;
    libuasset::container_detail::Value element;
    element.kind = libuasset::container_detail::ContainerValueKind::structure;
    const std::uint8_t bytes[] = {0x5AU, 0xA5U, 0x11U};
    element.struct_data = bytes;
    value.children.push_back(element);
    const libuasset::container_detail::Context context =
        libuasset::container_detail::make_context(&package->package, false);
    return libuasset::container_detail::encode_value(type, value, context);
}

void test_legacy_array_inner_tag() {
    const std::vector<libuasset::container_detail::ContainerSchemaStep> steps = {array_step(true),
                                                                                 struct_step()};
    const libuasset::ValueResult<libuasset::container_detail::TypeSpec> type =
        libuasset::container_detail::compile_public_schema(steps);
    CHECK(type.has_value());
    if (!type) {
        return;
    }
    const PackageOwner package = make_package(522, 1011);
    const libuasset::container_detail::Context context =
        libuasset::container_detail::make_context(&package->package, false);
    const std::vector<std::uint8_t> wire = make_array_wire(3U);
    const libuasset::ValueResult<libuasset::container_detail::Value> decoded =
        libuasset::container_detail::decode_value(*type, wire, context);
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->children.size() == 1U &&
              decoded->children[0].kind ==
                  libuasset::container_detail::ContainerValueKind::structure &&
              decoded->children[0].has_raw && decoded->children[0].raw.size() == 3U);
    }
    const libuasset::ValueResult<std::vector<std::uint8_t>> encoded = encode_array(*type, package);
    CHECK(encoded.has_value() && *encoded == wire);

    /* Inner-tag Size covers only the elements region; mismatch is corrupt. */
    const std::vector<std::uint8_t> bad_size = make_array_wire(2U);
    CHECK(!libuasset::container_detail::decode_value(*type, bad_size, context).has_value());
    /* Non-StructProperty inner tag is corrupt. */
    std::vector<std::uint8_t> bad_type = make_array_wire(3U);
    bad_type[12U] = 2U; /* inner Type FName -> ArrayProperty */
    CHECK(!libuasset::container_detail::decode_value(*type, bad_type, context).has_value());
}

void test_legacy_inner_tag_gates() {
    const std::vector<libuasset::container_detail::ContainerSchemaStep> tagged = {array_step(true),
                                                                                  struct_step()};
    const libuasset::ValueResult<libuasset::container_detail::TypeSpec> type =
        libuasset::container_detail::compile_public_schema(tagged);
    CHECK(type.has_value());
    if (!type) {
        return;
    }
    const std::vector<std::uint8_t> wire = make_array_wire(3U);
    for (const std::pair<std::int32_t, std::int32_t>& versions :
         {std::pair<std::int32_t, std::int32_t>{499, 1011},
          std::pair<std::int32_t, std::int32_t>{522, 1012}}) {
        const PackageOwner package = make_package(versions.first, versions.second);
        const libuasset::container_detail::Context context =
            libuasset::container_detail::make_context(&package->package, false);
        CHECK(!libuasset::container_detail::decode_value(*type, wire, context).has_value());
        CHECK(!encode_array(*type, package).has_value());
    }
    /* At UE4 >= 500 / UE5 < 1012 an array of structs without the inner tag is unsupported. */
    const std::vector<libuasset::container_detail::ContainerSchemaStep> untagged = {
        array_step(false), struct_step()};
    const libuasset::ValueResult<libuasset::container_detail::TypeSpec> plain =
        libuasset::container_detail::compile_public_schema(untagged);
    CHECK(plain.has_value());
    if (plain) {
        const PackageOwner package = make_package(522, 1011);
        const libuasset::container_detail::Context context =
            libuasset::container_detail::make_context(&package->package, false);
        std::vector<std::uint8_t> bare;
        put32(bare, 1U);
        bare.push_back(0x5AU);
        bare.push_back(0xA5U);
        bare.push_back(0x11U);
        CHECK(!libuasset::container_detail::decode_value(*plain, bare, context).has_value());
        CHECK(!encode_array(*plain, package).has_value());
    }
}

} // namespace

int main() {
    test_legacy_array_inner_tag();
    test_legacy_inner_tag_gates();
    if (GFailures != 0) {
        std::fprintf(stderr, "%d legacy inner-tag check(s) failed\n", GFailures);
        return 1;
    }
    std::printf("[PASS] unit.legacy_container_inner_tag\n");
    return 0;
}
