#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_types.h>
#include "support/blueprint/blueprint_fixture.h"
#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::int32_t kUe4Version = 522;
constexpr std::int32_t kBlueprintsVersion = 10;
constexpr std::int32_t kFrameworkVersion = 40;
constexpr std::int32_t kReleaseVersion = 32;
constexpr std::int32_t kUe5MainVersion = 50;
constexpr std::int32_t kUe5ReleaseVersion = 36;
constexpr std::uint32_t kTextCount = 2U;
constexpr std::uint32_t kMapCount = 2U;
constexpr std::int32_t kMapValueA = 11;
constexpr std::int32_t kMapValueB = -2;
constexpr std::uint32_t kRemovalCount = 1U;
constexpr std::uint32_t kInvalidField = UASSET_BLUEPRINT_FIELD_B_RECOMPILE_ON_LOAD;

struct TypeNode {
    std::uint32_t name;
    std::int32_t children;
};

/** Appends one 32-bit word in the selected package byte order. */
void put_word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (3U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

/** Appends one signed 32-bit value in the selected byte order. */
void put_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    put_word(out, static_cast<std::uint32_t>(value), swapped);
}

/** Appends an FName reference with number zero. */
void put_name(std::vector<std::uint8_t>& out, std::uint32_t name_index, bool swapped) {
    put_word(out, name_index, swapped);
    put_word(out, 0U, swapped);
}

/** Appends an ANSI FString with trailing NUL. */
void put_fstring(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    const std::size_t length = std::strlen(text);
    put_i32(out, static_cast<std::int32_t>(length + 1U), swapped);
    out.insert(out.end(), text, text + length);
    out.push_back(0U);
}

/** Appends one modern tagged property. */
void put_tag(std::vector<std::uint8_t>& out, std::uint32_t property_name, const TypeNode* nodes,
             std::size_t node_count, const std::vector<std::uint8_t>& value, bool swapped) {
    put_name(out, property_name, swapped);
    for (std::size_t index = 0U; index < node_count; ++index) {
        put_name(out, nodes[index].name, swapped);
        put_i32(out, nodes[index].children, swapped);
    }
    put_i32(out, static_cast<std::int32_t>(value.size()), swapped);
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

/** Stable stored name indexes asserted by the collection checks. */
struct CollectionNames {
    std::uint32_t cat_a = 0U;
    std::uint32_t comp_a = 0U;
    std::uint32_t comp_b = 0U;
};

/** Builds the synthetic UBlueprint payload with documented collection fields. */
std::vector<std::uint8_t> build_payload(blueprint_fixture_pkg& pkg, bool swapped,
                                        CollectionNames& names) {
    const std::uint32_t n_category_sorting = blueprint_fixture_tag_name(&pkg, "CategorySorting");
    const std::uint32_t n_imported_namespaces =
        blueprint_fixture_tag_name(&pkg, "ImportedNamespaces");
    const std::uint32_t n_component_index =
        blueprint_fixture_tag_name(&pkg, "ComponentTemplateNameIndex");
    const std::uint32_t n_hide_categories = blueprint_fixture_tag_name(&pkg, "HideCategories");
    const std::uint32_t n_array_property = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    const std::uint32_t n_set_property = blueprint_fixture_tag_name(&pkg, "SetProperty");
    const std::uint32_t n_map_property = blueprint_fixture_tag_name(&pkg, "MapProperty");
    const std::uint32_t n_name_property = blueprint_fixture_tag_name(&pkg, "NameProperty");
    const std::uint32_t n_str_property = blueprint_fixture_tag_name(&pkg, "StrProperty");
    const std::uint32_t n_int_property = blueprint_fixture_tag_name(&pkg, "IntProperty");
    const std::uint32_t n_cat_a = blueprint_fixture_tag_name(&pkg, "CatA");
    const std::uint32_t n_cat_b = blueprint_fixture_tag_name(&pkg, "CatB");
    const std::uint32_t n_removed_key = blueprint_fixture_tag_name(&pkg, "RemovedKey");
    const std::uint32_t n_comp_a = blueprint_fixture_tag_name(&pkg, "CompA");
    const std::uint32_t n_comp_b = blueprint_fixture_tag_name(&pkg, "CompB");
    names.cat_a = n_cat_a;
    names.comp_a = n_comp_a;
    names.comp_b = n_comp_b;

    std::vector<std::uint8_t> payload;
    payload.push_back(0U); /* root class-control byte */

    std::vector<std::uint8_t> value;
    put_i32(value, static_cast<std::int32_t>(kTextCount), swapped);
    put_name(value, n_cat_a, swapped);
    put_name(value, n_cat_b, swapped);
    const TypeNode category_nodes[] = {{n_array_property, 1}, {n_name_property, 0}};
    put_tag(payload, n_category_sorting, category_nodes, 2U, value, swapped);

    value.clear();
    put_i32(value, static_cast<std::int32_t>(kRemovalCount), swapped);
    put_fstring(value, "RemovedNS", swapped);
    put_i32(value, static_cast<std::int32_t>(kTextCount), swapped);
    put_fstring(value, "NS1", swapped);
    put_fstring(value, "NS3", swapped);
    const TypeNode namespace_nodes[] = {{n_set_property, 1}, {n_str_property, 0}};
    put_tag(payload, n_imported_namespaces, namespace_nodes, 2U, value, swapped);

    value.clear();
    put_i32(value, static_cast<std::int32_t>(kRemovalCount), swapped);
    put_name(value, n_removed_key, swapped);
    put_i32(value, static_cast<std::int32_t>(kMapCount), swapped);
    put_name(value, n_comp_a, swapped);
    put_i32(value, kMapValueA, swapped);
    put_name(value, n_comp_b, swapped);
    put_i32(value, kMapValueB, swapped);
    const TypeNode map_nodes[] = {{n_map_property, 2}, {n_name_property, 0}, {n_int_property, 0}};
    put_tag(payload, n_component_index, map_nodes, 3U, value, swapped);

    value.clear();
    put_i32(value, static_cast<std::int32_t>(kTextCount), swapped);
    put_fstring(value, "HiddenA", swapped);
    put_fstring(value, "HiddenB", swapped);
    const TypeNode hide_nodes[] = {{n_array_property, 1}, {n_str_property, 0}};
    put_tag(payload, n_hide_categories, hide_nodes, 2U, value, swapped);

    put_name(payload, pkg.n_none, swapped);
    return payload;
}

/** Returns true when text equals the expected owned string and releases it. */
bool text_is(uasset_string* value, const char* expected) {
    const bool equal = value->data != nullptr && std::strcmp(value->data, expected) == 0;
    uasset_string_release(value);
    return equal;
}

/** Verifies documented UBlueprint collection field access in one byte order. */
void test_collections(bool swapped) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    pkg.package->package.summary.byte_swapped = swapped;
    pkg.package->package.byte_swapped = swapped;
    CollectionNames names;
    std::vector<std::uint8_t> payload = build_payload(pkg, swapped, names);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    put_word(payload, 0U, swapped); /* lazy-object GUID marker without GUID */
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "CollectionBP"),
                                       payload.data(), payload.size(), script_end, 0U) == 0);

    uasset_blueprint_format format{};
    format.struct_size = static_cast<std::uint32_t>(sizeof(format));
    format.swapped = swapped ? 1U : 0U;
    format.file_version_ue4 = kUe4Version;
    format.blueprints_object_version = kBlueprintsVersion;
    format.framework_object_version = kFrameworkVersion;
    format.release_object_version = kReleaseVersion;
    format.ue5_main_stream_version = kUe5MainVersion;
    format.ue5_release_stream_version = kUe5ReleaseVersion;
    format.has_editor_only_data = 1U;
    uasset_blueprint_object* object = nullptr;
    uasset_error error{};
    const uasset_status status =
        uasset_blueprint_decode_object(pkg.package, 0U, &format, nullptr, &object, &error);
    CHECK(status == UASSET_OK && object != nullptr);
    if (status != UASSET_OK || object == nullptr) {
        std::fprintf(stderr, "blueprint decode failed: %s\n", error.message);
        blueprint_fixture_release_package(&pkg);
        return;
    }

    std::uint32_t count = 0U;
    CHECK(uasset_blueprint_object_text_collection_count(object, UASSET_BLUEPRINT_FIELD_CATEGORY_SORTING,
                                                    &count, &error) == UASSET_OK &&
          count == kTextCount);
    uasset_name_ref name{};
    std::uint8_t has_name = 0U;
    uasset_string text{};
    CHECK(uasset_blueprint_object_get_text_collection_entry(object, UASSET_BLUEPRINT_FIELD_CATEGORY_SORTING,
                                                        0U, &name, &has_name, &text,
                                                        &error) == UASSET_OK);
    CHECK(has_name == 1U && name.index == static_cast<std::int32_t>(names.cat_a));
    CHECK(text_is(&text, "CatA"));
    CHECK(uasset_blueprint_object_get_text_collection_entry(object, UASSET_BLUEPRINT_FIELD_CATEGORY_SORTING,
                                                        1U, &name, &has_name, &text,
                                                        &error) == UASSET_OK);
    CHECK(has_name == 1U && text_is(&text, "CatB"));

    CHECK(uasset_blueprint_object_text_collection_count(object, UASSET_BLUEPRINT_FIELD_IMPORTED_NAMESPACES,
                                                    &count, &error) == UASSET_OK &&
          count == kTextCount);
    CHECK(uasset_blueprint_object_get_text_collection_entry(object,
                                                        UASSET_BLUEPRINT_FIELD_IMPORTED_NAMESPACES, 0U,
                                                        &name, &has_name, &text, &error) == UASSET_OK);
    CHECK(has_name == 0U && text_is(&text, "NS1"));
    CHECK(uasset_blueprint_object_get_text_collection_entry(object,
                                                        UASSET_BLUEPRINT_FIELD_IMPORTED_NAMESPACES, 1U,
                                                        &name, &has_name, &text, &error) == UASSET_OK);
    CHECK(has_name == 0U && text_is(&text, "NS3"));

    CHECK(uasset_blueprint_object_text_collection_count(object, UASSET_BLUEPRINT_FIELD_HIDE_CATEGORIES,
                                                    &count, &error) == UASSET_OK &&
          count == kTextCount);
    CHECK(uasset_blueprint_object_get_text_collection_entry(object, UASSET_BLUEPRINT_FIELD_HIDE_CATEGORIES,
                                                        1U, &name, &has_name, &text,
                                                        &error) == UASSET_OK);
    CHECK(has_name == 0U && text_is(&text, "HiddenB"));

    CHECK(uasset_blueprint_object_name_int_map_count(
              object, UASSET_BLUEPRINT_FIELD_COMPONENT_TEMPLATE_NAME_INDEX, &count, &error) == UASSET_OK &&
          count == kMapCount);
    uasset_name_ref key{};
    std::int32_t map_value = 0;
    CHECK(uasset_blueprint_object_get_name_int_map_entry(
              object, UASSET_BLUEPRINT_FIELD_COMPONENT_TEMPLATE_NAME_INDEX, 0U, &key, &text, &map_value,
              &error) == UASSET_OK);
    CHECK(key.index == static_cast<std::int32_t>(names.comp_a) && map_value == kMapValueA &&
          text_is(&text, "CompA"));
    CHECK(uasset_blueprint_object_get_name_int_map_entry(
              object, UASSET_BLUEPRINT_FIELD_COMPONENT_TEMPLATE_NAME_INDEX, 1U, &key, &text, &map_value,
              &error) == UASSET_OK);
    CHECK(key.index == static_cast<std::int32_t>(names.comp_b) && map_value == kMapValueB &&
          text_is(&text, "CompB"));

    /* Missing and out-of-range fields leave outputs unchanged. */
    CHECK(uasset_blueprint_object_text_collection_count(object, kInvalidField, &count, &error) ==
              UASSET_OK &&
          count == 0U);
    uasset_string sentinel_text{};
    sentinel_text.data = reinterpret_cast<char*>(0x1234U);
    sentinel_text.length = 77U;
    uasset_string unchanged_text = sentinel_text;
    std::uint8_t sentinel_has_name = 9U;
    uasset_name_ref sentinel_name{};
    sentinel_name.index = 123;
    sentinel_name.number = 4;
    uasset_name_ref unchanged_name = sentinel_name;
    CHECK(uasset_blueprint_object_get_text_collection_entry(object, kInvalidField, 0U, &sentinel_name,
                                                        &sentinel_has_name, &sentinel_text,
                                                        &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(sentinel_name.index == unchanged_name.index &&
          sentinel_name.number == unchanged_name.number && sentinel_has_name == 9U &&
          sentinel_text.data == unchanged_text.data &&
          sentinel_text.length == unchanged_text.length);
    CHECK(uasset_blueprint_object_get_text_collection_entry(
              object, UASSET_BLUEPRINT_FIELD_CATEGORY_SORTING, 99U, &sentinel_name, &sentinel_has_name,
              &sentinel_text, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel_text.data == unchanged_text.data &&
          sentinel_text.length == unchanged_text.length);
    CHECK(uasset_blueprint_object_name_int_map_count(object, kInvalidField, &count, &error) == UASSET_OK &&
          count == 0U);
    std::int32_t sentinel_value = 55;
    CHECK(uasset_blueprint_object_get_name_int_map_entry(object, kInvalidField, 0U, &sentinel_name,
                                                     &sentinel_text, &sentinel_value,
                                                     &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(sentinel_value == 55 && sentinel_text.data == unchanged_text.data &&
          sentinel_text.length == unchanged_text.length);

    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);
}

} // namespace

int main() {
    test_collections(false);
    test_collections(true);
    return GFailures == 0 ? 0 : 1;
}
