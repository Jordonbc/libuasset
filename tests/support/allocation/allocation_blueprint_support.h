// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_ALLOCATION_BLUEPRINT_SUPPORT_H
#define LIBUASSET_TESTS_SUPPORT_ALLOCATION_BLUEPRINT_SUPPORT_H

/**
 * Shared Blueprint-family fixture builders and allocation-sweep helpers.
 *
 * Builds one synthetic package containing rich Blueprint, graph, node, animation
 * Blueprint, user-defined enum and user-defined struct exports using only the
 * public C ABI, plus reusable wire byte fixtures for pin decoding. The sweep
 * helpers verify structured errors, output atomicity, ownership cleanup, live
 * allocation restoration and that each swept export observes at least one
 * injected allocation failure point.
 */

#include <libuasset/advanced/blueprint/animation_blueprint.h>
#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/blueprint/blueprint_variants.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

#include "allocation_sweep_case.h"
#include "support/blueprint/blueprint_fixture.h"

namespace blueprint_allocation_fixture {

constexpr std::int32_t kUe4Version = 522;
constexpr std::int32_t kBlueprintsVersion = 10;
constexpr std::int32_t kFrameworkVersion = 40;
constexpr std::int32_t kReleaseVersion = 32;
constexpr std::int32_t kUe5MainVersion = 50;
constexpr std::int32_t kUe5ReleaseVersion = 36;
constexpr std::int32_t kNodeOwningRef = 3;

/** Fixture package plus reusable wire byte fixtures. */
struct BlueprintSweepFixture {
    blueprint_fixture_pkg package{};
    uasset_blueprint_format format{};
    uasset_blueprint_object_context struct_context{};
    std::uint32_t blueprint_export = 0U;
    std::uint32_t graph_export = 0U;
    std::uint32_t node_export = 0U;
    std::uint32_t anim_export = 0U;
    std::uint32_t enum_export = 0U;
    std::uint32_t struct_export = 0U;
    std::uint64_t node_pins_offset = 0U;
    std::vector<std::uint8_t> variable_bytes;
    std::vector<std::uint8_t> pin_type_bytes;
    std::vector<std::uint8_t> pin_ref_bytes;
    std::vector<std::uint8_t> pin_ref_array_bytes;
    std::vector<std::uint8_t> pin_body_bytes;
    std::vector<std::uint8_t> pin_array_bytes;
    uasset_blueprint_text_span pin_friendly_span{};
    std::uint8_t map_guid[16] = {};
};

/** Builds the Blueprint format snapshot used by every fixture decode. */
inline uasset_blueprint_format make_format() {
    uasset_blueprint_format format{};
    format.struct_size = static_cast<std::uint32_t>(sizeof(format));
    format.file_version_ue4 = kUe4Version;
    format.blueprints_object_version = kBlueprintsVersion;
    format.framework_object_version = kFrameworkVersion;
    format.release_object_version = kReleaseVersion;
    format.ue5_main_stream_version = kUe5MainVersion;
    format.ue5_release_stream_version = kUe5ReleaseVersion;
    format.has_editor_only_data = 1U;
    return format;
}

/** Appends one tag name to the package and returns its index. */
inline std::uint32_t tag_name(blueprint_fixture_pkg* package, const char* text) {
    return blueprint_fixture_tag_name(package, text);
}

/** Stores GUID words in the little-endian word order used by the C ABI. */
inline void store_guid_words(std::uint8_t out[16], std::uint32_t a, std::uint32_t b,
                             std::uint32_t c, std::uint32_t d) {
    const std::uint32_t words[4] = {a, b, c, d};
    for (std::size_t word = 0U; word < 4U; ++word) {
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>((words[word] >> (8U * byte)) & 0xFFU);
        }
    }
}

/** Appends one IEEE-754 float as little-endian bytes. */
inline void put_float(blueprint_fixture_buf* buffer, float value) {
    std::uint32_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    blueprint_fixture_put_u32(buffer, bits);
}

/** Copies an inline C fixture buffer into a vector owned by the fixture. */
inline void copy_buffer(const blueprint_fixture_buf& source, std::vector<std::uint8_t>& out) {
    out.assign(source.data, source.data + source.size);
}

/** Appends a simple leaf tag with the supplied value bytes. */
inline void put_simple_tag(blueprint_fixture_buf* out, blueprint_fixture_pkg* package,
                           const char* property, const char* type, std::uint8_t flags,
                           const std::uint8_t* value, std::size_t size) {
    blueprint_fixture_put_tag_simple(out, tag_name(package, property), tag_name(package, type),
                                     flags, value, size);
}

/** Appends one IntProperty tag. */
inline void put_i32_tag(blueprint_fixture_buf* out, blueprint_fixture_pkg* package,
                        const char* property, std::int32_t value) {
    blueprint_fixture_buf bytes{};
    blueprint_fixture_put_i32(&bytes, value);
    put_simple_tag(out, package, property, "IntProperty", 0U, bytes.data, bytes.size);
}

/** Appends one ObjectProperty tag containing a package index. */
inline void put_object_tag(blueprint_fixture_buf* out, blueprint_fixture_pkg* package,
                           const char* property, std::int32_t reference) {
    blueprint_fixture_buf bytes{};
    blueprint_fixture_put_i32(&bytes, reference);
    put_simple_tag(out, package, property, "ObjectProperty", 0U, bytes.data, bytes.size);
}

/** Appends one ByteProperty tag. */
inline void put_u8_tag(blueprint_fixture_buf* out, blueprint_fixture_pkg* package,
                       const char* property, const char* type, std::uint8_t value) {
    blueprint_fixture_buf bytes{};
    blueprint_fixture_put_u8(&bytes, value);
    put_simple_tag(out, package, property, type, 0U, bytes.data, bytes.size);
}

/** Appends one BoolProperty tag. */
inline void put_bool_tag(blueprint_fixture_buf* out, blueprint_fixture_pkg* package,
                         const char* property, bool value) {
    put_simple_tag(out, package, property, "BoolProperty", value ? 0x10U : 0U, nullptr, 0U);
}

/** Appends one UInt64Property tag. */
inline void put_u64_tag(blueprint_fixture_buf* out, blueprint_fixture_pkg* package,
                        const char* property, std::uint64_t value) {
    blueprint_fixture_buf bytes{};
    blueprint_fixture_put_u64(&bytes, value);
    put_simple_tag(out, package, property, "UInt64Property", 0U, bytes.data, bytes.size);
}

/** Appends one FString/StrProperty tag. */
inline void put_fstring_tag(blueprint_fixture_buf* out, blueprint_fixture_pkg* package,
                            const char* property, const char* type, const char* text) {
    blueprint_fixture_buf bytes{};
    blueprint_fixture_put_fstring(&bytes, text);
    put_simple_tag(out, package, property, type, 0U, bytes.data, bytes.size);
}

/** Appends one FName tag. */
inline void put_fname_tag(blueprint_fixture_buf* out, blueprint_fixture_pkg* package,
                          const char* property, const char* type, const char* text) {
    blueprint_fixture_buf bytes{};
    blueprint_fixture_put_name(&bytes, tag_name(package, text));
    put_simple_tag(out, package, property, type, 0U, bytes.data, bytes.size);
}

/** Appends one FGuid struct tag. */
inline void put_guid_tag(blueprint_fixture_buf* out, blueprint_fixture_pkg* package,
                         const char* property, std::uint32_t a, std::uint32_t b, std::uint32_t c,
                         std::uint32_t d) {
    blueprint_fixture_buf value{};
    blueprint_fixture_put_guid(&value, a, b, c, d);
    const blueprint_fixture_type_node nodes[] = {{tag_name(package, "StructProperty"), 1},
                                                 {tag_name(package, "Guid"), 1},
                                                 {package->n_core, 0}};
    blueprint_fixture_put_tag(out, tag_name(package, property), nodes, 3U, 0x08U, nullptr,
                              value.data, value.size);
}

/** Appends one ArrayProperty of a simple element type. */
inline void put_array_tag(blueprint_fixture_buf* out, blueprint_fixture_pkg* package,
                          const char* property, const char* element_type,
                          const blueprint_fixture_buf& value) {
    const blueprint_fixture_type_node nodes[] = {{tag_name(package, "ArrayProperty"), 1},
                                                 {tag_name(package, element_type), 0}};
    blueprint_fixture_put_tag(out, tag_name(package, property), nodes, 2U, 0U, nullptr, value.data,
                              value.size);
}

/** Appends one EdGraphPinType record value with distinct category text. */
inline void append_pin_type_value(blueprint_fixture_pkg* package, blueprint_fixture_buf* value) {
    blueprint_fixture_put_name(value, tag_name(package, "BlueprintPinCategoryValue"));
    blueprint_fixture_put_name(value, tag_name(package, "BlueprintPinSubCategoryValue"));
    blueprint_fixture_put_i32(value, 0);
    blueprint_fixture_put_u8(value, 0U);
    blueprint_fixture_put_bool32(value, 0);
    blueprint_fixture_put_bool32(value, 0);
    blueprint_fixture_put_i32(value, 0);
    blueprint_fixture_put_name(value, tag_name(package, "BlueprintPinMemberNameValue"));
    blueprint_fixture_put_guid(value, 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U);
    blueprint_fixture_put_bool32(value, 1);
    blueprint_fixture_put_bool32(value, 1);
    blueprint_fixture_put_bool32(value, 0);
}

/** Builds one rich FBPVariableDescription nested tagged stream. */
inline void build_variable_stream(blueprint_fixture_pkg* package, blueprint_fixture_buf* var) {
    put_fname_tag(var, package, "VarName", "NameProperty", "VarA");
    put_guid_tag(var, package, "VarGuid", 0x10U, 0x44U, 0x55U, 0x66U);
    blueprint_fixture_buf value{};
    append_pin_type_value(package, &value);
    {
        const blueprint_fixture_type_node nodes[] = {{tag_name(package, "StructProperty"), 1},
                                                     {tag_name(package, "EdGraphPinType"), 1},
                                                     {package->n_core, 0}};
        blueprint_fixture_put_tag(var, tag_name(package, "VarType"), nodes, 3U, 0U, nullptr,
                                  value.data, value.size);
    }
    put_fstring_tag(var, package, "FriendlyName", "StrProperty", "Friendly");
    value.size = 0U;
    blueprint_fixture_put_ftext_base(&value, "NS", "Key", "CategoryText");
    put_simple_tag(var, package, "Category", "TextProperty", 0U, value.data, value.size);
    put_u64_tag(var, package, "PropertyFlags", 0x1122334455667788ULL);
    put_fname_tag(var, package, "RepNotifyFunc", "NameProperty", "DataKey");
    put_u8_tag(var, package, "ReplicationCondition", "ByteProperty", 1U);

    blueprint_fixture_buf entry_a{};
    blueprint_fixture_buf entry_b{};
    put_fname_tag(&entry_a, package, "DataKey", "NameProperty", "DataKey");
    put_fstring_tag(&entry_a, package, "DataValue", "StrProperty", "ValueA");
    blueprint_fixture_put_terminator(&entry_a);
    put_fname_tag(&entry_b, package, "DataKey", "NameProperty", "DataValue");
    put_fstring_tag(&entry_b, package, "DataValue", "StrProperty", "ValueB");
    blueprint_fixture_put_terminator(&entry_b);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_bytes(&value, entry_a.data, entry_a.size);
    blueprint_fixture_put_bytes(&value, entry_b.data, entry_b.size);
    {
        const blueprint_fixture_type_node nodes[] = {
            {tag_name(package, "ArrayProperty"), 1},
            {tag_name(package, "StructProperty"), 1},
            {tag_name(package, "BPVariableMetaDataEntry"), 1},
            {package->n_core, 0}};
        blueprint_fixture_put_tag(var, tag_name(package, "MetaDataArray"), nodes, 4U, 0U, nullptr,
                                  value.data, value.size);
    }
    put_fstring_tag(var, package, "DefaultValue", "StrProperty", "42");
    put_i32_tag(var, package, "UnknownCustomProperty", 7);
    blueprint_fixture_put_terminator(var);
}

/** Appends one full two-pin owning-node Pins array with a null and a real pin. */
inline void build_pin_fixtures(blueprint_fixture_pkg* package, BlueprintSweepFixture& fixture) {
    const std::uint32_t pin_name = tag_name(package, "PinNameValue");
    const std::uint32_t pin_category = tag_name(package, "PinCategory");
    const std::uint32_t pin_sub_category = tag_name(package, "PinSubCategory");
    const std::uint32_t member_name = tag_name(package, "MemberName");

    blueprint_fixture_buf type{};
    append_pin_type_value(package, &type);
    copy_buffer(type, fixture.pin_type_bytes);

    blueprint_fixture_buf ref{};
    blueprint_fixture_put_bool32(&ref, 0);
    blueprint_fixture_put_i32(&ref, 1);
    blueprint_fixture_put_guid(&ref, 0x21U, 0x22U, 0x23U, 0x24U);
    copy_buffer(ref, fixture.pin_ref_bytes);

    blueprint_fixture_buf ref_array{};
    blueprint_fixture_put_i32(&ref_array, 1);
    blueprint_fixture_put_bytes(&ref_array, ref.data, ref.size);
    copy_buffer(ref_array, fixture.pin_ref_array_bytes);

    blueprint_fixture_buf body{};
    blueprint_fixture_put_i32(&body, kNodeOwningRef);
    blueprint_fixture_put_guid(&body, 0x31U, 0x32U, 0x33U, 0x34U);
    blueprint_fixture_put_name(&body, pin_name);
    blueprint_fixture_put_ftext_base(&body, "PinNS", "PinKey", "FriendlyText");
    blueprint_fixture_put_i32(&body, 5);
    blueprint_fixture_put_fstring(&body, "Tip");
    blueprint_fixture_put_u8(&body, 1U);
    blueprint_fixture_put_name(&body, pin_category);
    blueprint_fixture_put_name(&body, pin_sub_category);
    blueprint_fixture_put_i32(&body, 0);
    blueprint_fixture_put_u8(&body, 0U);
    blueprint_fixture_put_bool32(&body, 0);
    blueprint_fixture_put_bool32(&body, 0);
    blueprint_fixture_put_i32(&body, 0);
    blueprint_fixture_put_name(&body, member_name);
    blueprint_fixture_put_guid(&body, 1U, 2U, 3U, 4U);
    blueprint_fixture_put_bool32(&body, 0);
    blueprint_fixture_put_bool32(&body, 0);
    blueprint_fixture_put_bool32(&body, 0);
    blueprint_fixture_put_fstring(&body, "Default");
    blueprint_fixture_put_fstring(&body, "Auto");
    blueprint_fixture_put_i32(&body, 0);
    blueprint_fixture_put_ftext_none(&body, nullptr);
    blueprint_fixture_put_i32(&body, 0);
    blueprint_fixture_put_i32(&body, 0);
    blueprint_fixture_put_bool32(&body, 1);
    blueprint_fixture_put_bool32(&body, 1);
    blueprint_fixture_put_guid(&body, 0x91U, 0x92U, 0x93U, 0x94U);
    blueprint_fixture_put_u32(&body, 0xA5U);
    copy_buffer(body, fixture.pin_body_bytes);

    blueprint_fixture_buf array{};
    blueprint_fixture_put_i32(&array, 2);
    blueprint_fixture_put_bool32(&array, 1);
    blueprint_fixture_put_bool32(&array, 0);
    blueprint_fixture_put_i32(&array, kNodeOwningRef);
    blueprint_fixture_put_guid(&array, 0x41U, 0x42U, 0x43U, 0x44U);
    blueprint_fixture_put_i32(&array, kNodeOwningRef);
    blueprint_fixture_put_guid(&array, 0x41U, 0x42U, 0x43U, 0x44U);
    blueprint_fixture_put_name(&array, pin_name);
    blueprint_fixture_put_ftext_base(&array, "PinNS", "PinKey", "FriendlyText");
    blueprint_fixture_put_i32(&array, 6);
    blueprint_fixture_put_fstring(&array, "TipArray");
    blueprint_fixture_put_u8(&array, 1U);
    blueprint_fixture_put_name(&array, pin_category);
    blueprint_fixture_put_name(&array, pin_sub_category);
    blueprint_fixture_put_i32(&array, 0);
    blueprint_fixture_put_u8(&array, 0U);
    blueprint_fixture_put_bool32(&array, 0);
    blueprint_fixture_put_bool32(&array, 0);
    blueprint_fixture_put_i32(&array, 0);
    blueprint_fixture_put_name(&array, member_name);
    blueprint_fixture_put_guid(&array, 5U, 6U, 7U, 8U);
    blueprint_fixture_put_bool32(&array, 0);
    blueprint_fixture_put_bool32(&array, 0);
    blueprint_fixture_put_bool32(&array, 0);
    blueprint_fixture_put_fstring(&array, "DefaultArray");
    blueprint_fixture_put_fstring(&array, "AutoArray");
    blueprint_fixture_put_i32(&array, 0);
    blueprint_fixture_put_ftext_none(&array, nullptr);
    blueprint_fixture_put_i32(&array, 0);
    blueprint_fixture_put_i32(&array, 0);
    blueprint_fixture_put_bool32(&array, 1);
    blueprint_fixture_put_bool32(&array, 1);
    blueprint_fixture_put_guid(&array, 0xA1U, 0xA2U, 0xA3U, 0xA4U);
    blueprint_fixture_put_u32(&array, 0x5AU);
    copy_buffer(array, fixture.pin_array_bytes);
}

/** Decodes the standalone pin body once package exports exist and captures its text span. */
inline bool capture_pin_friendly_span(BlueprintSweepFixture& fixture) {
    uasset_blueprint_pin pin{};
    std::size_t consumed = 0U;
    uasset_error error{};
    const uasset_status decoded = uasset_blueprint_decode_pin(
        fixture.package.package, fixture.pin_body_bytes.data(), fixture.pin_body_bytes.size(),
        &fixture.format, &pin, &consumed, &error);
    if (decoded == UASSET_OK) {
        fixture.pin_friendly_span = pin.friendly_name;
    }
    uasset_blueprint_pin_release(&pin);
    return decoded == UASSET_OK && fixture.pin_friendly_span.present != 0U;
}

/** Builds the rich Blueprint export payload and stores the nested variable bytes. */
inline bool add_blueprint_export(BlueprintSweepFixture& fixture) {
    blueprint_fixture_pkg* package = &fixture.package;
    blueprint_fixture_buf variable{};
    build_variable_stream(package, &variable);
    copy_buffer(variable, fixture.variable_bytes);

    blueprint_fixture_buf payload{};
    blueprint_fixture_put_u8(&payload, 0U);
    put_guid_tag(&payload, package, "BlueprintGuid", 0x01020304U, 0x05060708U, 0x090A0B0CU,
                 0x0D0E0F10U);
    put_object_tag(&payload, package, "ParentClass", package->class_core_class_ref);
    put_u8_tag(&payload, package, "BlueprintType", "ByteProperty", 2U);
    put_bool_tag(&payload, package, "bRecompileOnLoad", true);
    put_i32_tag(&payload, package, "BlueprintSystemVersion", 9);
    put_i32_tag(&payload, package, "NumReplicatedProperties", 4);
    put_u8_tag(&payload, package, "CompileMode", "ByteProperty", 1U);
    put_object_tag(&payload, package, "SimpleConstructionScript", 0);
    blueprint_fixture_buf value{};
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_i32(&value, package->class_ed_graph_ref);
    blueprint_fixture_put_i32(&value, 0);
    put_array_tag(&payload, package, "UbergraphPages", "ObjectProperty", value);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_i32(&value, package->class_extension_ref);
    put_array_tag(&payload, package, "Extensions", "ObjectProperty", value);
    put_fstring_tag(&payload, package, "Status", "StrProperty",
                    "Blueprint status string long enough to allocate");
    put_fstring_tag(&payload, package, "BlueprintDisplayName", "StrProperty",
                    "Blueprint display name long enough to allocate");
    put_i32_tag(&payload, package, "UnknownCustomProperty", 123);

    value.size = 0U;
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_name(&value, tag_name(package, "CatA"));
    blueprint_fixture_put_name(&value, tag_name(package, "CatB"));
    put_array_tag(&payload, package, "CategorySorting", "NameProperty", value);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 0);
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_fstring(&value, "Imported namespace one long enough to allocate");
    blueprint_fixture_put_fstring(&value, "Imported namespace two long enough to allocate");
    {
        const blueprint_fixture_type_node nodes[] = {{tag_name(package, "SetProperty"), 1},
                                                     {tag_name(package, "StrProperty"), 0}};
        blueprint_fixture_put_tag(&payload, tag_name(package, "ImportedNamespaces"), nodes, 2U, 0U,
                                  nullptr, value.data, value.size);
    }
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_fstring(&value, "Hidden category A long enough to allocate");
    blueprint_fixture_put_fstring(&value, "Hidden category B long enough to allocate");
    put_array_tag(&payload, package, "HideCategories", "StrProperty", value);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 0);
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_name(&value, tag_name(package, "CompA"));
    blueprint_fixture_put_i32(&value, 11);
    blueprint_fixture_put_name(&value, tag_name(package, "CompB"));
    blueprint_fixture_put_i32(&value, -2);
    {
        const blueprint_fixture_type_node nodes[] = {{tag_name(package, "MapProperty"), 2},
                                                     {tag_name(package, "NameProperty"), 0},
                                                     {tag_name(package, "IntProperty"), 0}};
        blueprint_fixture_put_tag(&payload, tag_name(package, "ComponentTemplateNameIndex"), nodes,
                                  3U, 0U, nullptr, value.data, value.size);
    }
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 0);
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_name(&value, tag_name(package, "VarA"));
    blueprint_fixture_put_guid(&value, 0x10U, 0x44U, 0x55U, 0x66U);
    blueprint_fixture_put_name(&value, tag_name(package, "VarA"));
    blueprint_fixture_put_guid(&value, 0x20U, 0x44U, 0x55U, 0x66U);
    {
        const blueprint_fixture_type_node nodes[] = {{tag_name(package, "MapProperty"), 2},
                                                     {tag_name(package, "NameProperty"), 0},
                                                     {tag_name(package, "StructProperty"), 1},
                                                     {tag_name(package, "Guid"), 1},
                                                     {package->n_core, 0}};
        blueprint_fixture_put_tag(&payload, tag_name(package, "PropertyGuids"), nodes, 5U, 0U,
                                  nullptr, value.data, value.size);
    }
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_bytes(&value, variable.data, variable.size);
    {
        const blueprint_fixture_type_node nodes[] = {
            {tag_name(package, "ArrayProperty"), 1},
            {tag_name(package, "StructProperty"), 1},
            {tag_name(package, "BPVariableDescription"), 1},
            {package->n_core, 0}};
        blueprint_fixture_put_tag(&payload, tag_name(package, "NewVariables"), nodes, 4U, 0U,
                                  nullptr, value.data, value.size);
    }
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 0);
    {
        const blueprint_fixture_type_node nodes[] = {
            {tag_name(package, "ArrayProperty"), 1},
            {tag_name(package, "StructProperty"), 1},
            {tag_name(package, "BPVariableDescription"), 1},
            {package->n_core, 0}};
        blueprint_fixture_put_tag(&payload, tag_name(package, "GeneratedVariables"), nodes, 4U, 0U,
                                  nullptr, value.data, value.size);
    }
    blueprint_fixture_put_terminator(&payload);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size);
    blueprint_fixture_put_bool32(&payload, 0);
    fixture.blueprint_export = static_cast<std::uint32_t>(blueprint_fixture_add_export(
        package, package->class_blueprint_ref, tag_name(package, "RichBP"), payload.data,
        payload.size, script_end, 0U));
    return fixture.blueprint_export == 0U;
}

/** Builds the reflected UEdGraph export payload. */
inline bool add_graph_export(BlueprintSweepFixture& fixture) {
    blueprint_fixture_pkg* package = &fixture.package;
    blueprint_fixture_buf payload{};
    blueprint_fixture_put_u8(&payload, 0U);
    put_object_tag(&payload, package, "Schema", package->obj_ed_graph_schema_ref);
    blueprint_fixture_buf value{};
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_i32(&value, kNodeOwningRef);
    blueprint_fixture_put_i32(&value, 0);
    put_array_tag(&payload, package, "Nodes", "ObjectProperty", value);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_i32(&value, 2); /* positive local graph export index 1 + 1 */
    put_array_tag(&payload, package, "SubGraphs", "ObjectProperty", value);
    put_bool_tag(&payload, package, "bEditable", true);
    put_bool_tag(&payload, package, "bAllowDeletion", false);
    put_bool_tag(&payload, package, "bAllowRenaming", true);
    put_guid_tag(&payload, package, "GraphGuid", 0x55U, 0x66U, 0x77U, 0x88U);
    put_guid_tag(&payload, package, "InterfaceGuid", 0x99U, 0xAAU, 0xBBU, 0xCCU);
    put_i32_tag(&payload, package, "ExtraGraphData", 9);
    blueprint_fixture_put_terminator(&payload);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size);
    blueprint_fixture_put_bool32(&payload, 0);
    fixture.graph_export = static_cast<std::uint32_t>(blueprint_fixture_add_export(
        package, package->class_ed_graph_ref, tag_name(package, "GraphAsset"), payload.data,
        payload.size, script_end, 0U));
    return fixture.graph_export == 1U;
}

/** Builds the UEdGraphNode export payload ending in the pinned Pins array. */
inline bool add_node_export(BlueprintSweepFixture& fixture) {
    blueprint_fixture_pkg* package = &fixture.package;
    blueprint_fixture_buf payload{};
    blueprint_fixture_put_u8(&payload, 0U);
    put_i32_tag(&payload, package, "NodePosX", -120);
    put_i32_tag(&payload, package, "NodePosY", 45);
    put_i32_tag(&payload, package, "NodeWidth", 200);
    put_i32_tag(&payload, package, "NodeHeight", 80);
    put_i32_tag(&payload, package, "ErrorType", 3);
    put_u8_tag(&payload, package, "AdvancedPinDisplay", "ByteProperty", 1U);
    put_u8_tag(&payload, package, "EnabledState", "ByteProperty", 2U);
    put_fstring_tag(&payload, package, "NodeComment", "StrProperty",
                    "Node comment long enough to allocate");
    put_fstring_tag(&payload, package, "ErrorMsg", "StrProperty",
                    "Error message long enough to allocate");
    put_guid_tag(&payload, package, "NodeGuid", 0xDEU, 0xADU, 0xBEU, 0xEFU);
    blueprint_fixture_put_terminator(&payload);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size);
    blueprint_fixture_put_bool32(&payload, 0);
    fixture.node_pins_offset = static_cast<std::uint64_t>(payload.size);
    blueprint_fixture_put_bytes(&payload, fixture.pin_array_bytes.data(),
                                fixture.pin_array_bytes.size());
    fixture.node_export = static_cast<std::uint32_t>(blueprint_fixture_add_export(
        package, package->class_ed_graph_node_ref, tag_name(package, "NodeAsset"), payload.data,
        payload.size, script_end, 0U));
    return fixture.node_export == 2U;
}

/** Builds the animation Blueprint export payload. */
inline bool add_anim_export(BlueprintSweepFixture& fixture) {
    blueprint_fixture_pkg* package = &fixture.package;
    blueprint_fixture_buf payload{};
    blueprint_fixture_put_u8(&payload, 0U);
    put_object_tag(&payload, package, "TargetSkeleton", package->obj_ed_graph_schema_ref);
    blueprint_fixture_buf group{};
    put_fname_tag(&group, package, "Name", "NameProperty", "GroupA");
    blueprint_fixture_buf value{};
    put_float(&value, 1.0F);
    put_float(&value, 0.5F);
    put_float(&value, 0.25F);
    put_float(&value, 1.0F);
    {
        const blueprint_fixture_type_node nodes[] = {{tag_name(package, "StructProperty"), 1},
                                                     {tag_name(package, "LinearColor"), 1},
                                                     {package->n_core, 0}};
        blueprint_fixture_put_tag(&group, tag_name(package, "Color"), nodes, 3U, 0x08U, nullptr,
                                  value.data, value.size);
    }
    blueprint_fixture_put_terminator(&group);
    value.size = 0U;
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_bytes(&value, group.data, group.size);
    {
        const blueprint_fixture_type_node nodes[] = {{tag_name(package, "ArrayProperty"), 1},
                                                     {tag_name(package, "StructProperty"), 1},
                                                     {tag_name(package, "BlueprintGroup"), 1},
                                                     {package->n_core, 0}};
        blueprint_fixture_put_tag(&payload, tag_name(package, "Groups"), nodes, 4U, 0U, nullptr,
                                  value.data, value.size);
    }
    put_bool_tag(&payload, package, "bIsTemplate", true);
    put_bool_tag(&payload, package, "bUseMultiThreadedAnimationUpdate", false);
    put_bool_tag(&payload, package, "bWarnAboutBlueprintUsage", true);
    put_bool_tag(&payload, package, "bEnableLinkedAnimLayerInstanceSharing", false);
    blueprint_fixture_put_terminator(&payload);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size);
    blueprint_fixture_put_bool32(&payload, 0);
    fixture.anim_export = static_cast<std::uint32_t>(blueprint_fixture_add_export(
        package, package->class_anim_blueprint_ref, tag_name(package, "AnimBP"), payload.data,
        payload.size, script_end, 0U));
    return fixture.anim_export == 3U;
}

/** Builds the user-defined enum export payload. */
inline bool add_enum_export(BlueprintSweepFixture& fixture) {
    blueprint_fixture_pkg* package = &fixture.package;
    blueprint_fixture_buf payload{};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value{};
    blueprint_fixture_put_i32(&value, 0);
    blueprint_fixture_put_i32(&value, 1);
    blueprint_fixture_put_name(&value, tag_name(package, "EValue"));
    blueprint_fixture_put_ftext_base(&value, "EnumNS", "EnumKey", "EnumDisplayA");
    {
        const blueprint_fixture_type_node nodes[] = {{tag_name(package, "MapProperty"), 2},
                                                     {tag_name(package, "NameProperty"), 0},
                                                     {tag_name(package, "TextProperty"), 0}};
        blueprint_fixture_put_tag(&payload, tag_name(package, "DisplayNameMap"), nodes, 3U, 0U,
                                  nullptr, value.data, value.size);
    }
    blueprint_fixture_put_terminator(&payload);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size);
    blueprint_fixture_put_bool32(&payload, 0);
    fixture.enum_export = static_cast<std::uint32_t>(blueprint_fixture_add_export(
        package, package->class_user_enum_ref, tag_name(package, "EnumAsset"), payload.data,
        payload.size, script_end, 0U));
    return fixture.enum_export == 4U;
}

/** Builds the user-defined struct export payload with PropertyIDs and Data. */
inline bool add_struct_export(BlueprintSweepFixture& fixture) {
    blueprint_fixture_pkg* package = &fixture.package;
    blueprint_fixture_buf payload{};
    blueprint_fixture_put_u8(&payload, 0U);
    put_u8_tag(&payload, package, "Status", "ByteProperty", 3U);
    put_guid_tag(&payload, package, "BlueprintGuid", 0x31U, 0x32U, 0x33U, 0x34U);
    put_object_tag(&payload, package, "EditorData", package->obj_ed_graph_schema_ref);

    blueprint_fixture_buf element_a{};
    blueprint_fixture_buf element_b{};
    put_guid_tag(&element_a, package, "Guid", 0x41U, 0x42U, 0x43U, 0x44U);
    put_fname_tag(&element_a, package, "Name", "NameProperty", "PropA");
    blueprint_fixture_put_terminator(&element_a);
    put_guid_tag(&element_b, package, "Guid", 0x51U, 0x52U, 0x53U, 0x54U);
    put_fname_tag(&element_b, package, "Name", "NameProperty", "PropB");
    blueprint_fixture_put_terminator(&element_b);
    blueprint_fixture_buf value{};
    blueprint_fixture_put_i32(&value, 2);
    blueprint_fixture_put_bytes(&value, element_a.data, element_a.size);
    blueprint_fixture_put_bytes(&value, element_b.data, element_b.size);
    {
        const blueprint_fixture_type_node nodes[] = {{tag_name(package, "ArrayProperty"), 1},
                                                     {tag_name(package, "StructProperty"), 1},
                                                     {tag_name(package, "UserPropertyId"), 1},
                                                     {package->n_core, 0}};
        blueprint_fixture_put_tag(&payload, tag_name(package, "PropertyIDs"), nodes, 4U, 0U,
                                  nullptr, value.data, value.size);
    }
    blueprint_fixture_buf data_stream{};
    put_i32_tag(&data_stream, package, "Health", 11);
    blueprint_fixture_put_terminator(&data_stream);
    value.size = 0U;
    blueprint_fixture_put_bytes(&value, data_stream.data, data_stream.size);
    {
        const blueprint_fixture_type_node nodes[] = {{tag_name(package, "StructProperty"), 1},
                                                     {tag_name(package, "UserStructDefault"), 1},
                                                     {package->n_core, 0}};
        blueprint_fixture_put_tag(&payload, tag_name(package, "Data"), nodes, 3U, 0U, nullptr,
                                  value.data, value.size);
    }
    blueprint_fixture_put_terminator(&payload);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size);
    blueprint_fixture_put_bool32(&payload, 0);
    fixture.struct_export = static_cast<std::uint32_t>(blueprint_fixture_add_export(
        package, package->class_user_struct_ref, tag_name(package, "StructAsset"), payload.data,
        payload.size, script_end, 0U));
    return fixture.struct_export == 5U;
}

/** Builds the complete synthetic package and wire fixtures. */
inline bool build_fixture(BlueprintSweepFixture& fixture) {
    if (!blueprint_fixture_setup_package(&fixture.package)) {
        return false;
    }
    fixture.format = make_format();
    fixture.struct_context.struct_size = static_cast<std::uint32_t>(sizeof(fixture.struct_context));
    fixture.struct_context.user_defined_struct_status_up_to_date = 1U;
    store_guid_words(fixture.map_guid, 0x10U, 0x44U, 0x55U, 0x66U);
    build_pin_fixtures(&fixture.package, fixture);
    if (!add_blueprint_export(fixture) || !add_graph_export(fixture) || !add_node_export(fixture) ||
        !add_anim_export(fixture) || !add_enum_export(fixture) || !add_struct_export(fixture)) {
        return false;
    }
    return capture_pin_friendly_span(fixture);
}

} // namespace blueprint_allocation_fixture

namespace blueprint_allocation_test {

/** Sweeps one Blueprint operation, checking failure containment and atomic outputs. */
template <typename Outputs, typename Operation, typename Verify, typename Cleanup>
void sweep_case(const char* label, Operation operation, Verify verify, Cleanup cleanup) {
    using namespace allocation_test;
    {
        Outputs warmup{};
        uasset_error warmup_error{};
        std::memset(&warmup_error, 0x5A, sizeof(warmup_error));
        SweepResult warm = injected_call(
            kFailureDisabled, [&]() -> uasset_status { return operation(warmup, &warmup_error); });
        check(!warm.escaped_exception, "!warmup.escaped_exception", __LINE__);
        check(warm.status == UASSET_OK, "warmup.status == UASSET_OK", __LINE__);
        if (warm.status == UASSET_OK) {
            verify(warmup, warm);
        }
        cleanup(warmup);
    }
    const long baseline = live_allocations();
    long failure_points = 0;
    bool saw_success = false;
    for (long failure_index = 0; failure_index <= kMaximumFailurePoints; ++failure_index) {
        Outputs outputs{};
        const std::array<unsigned char, sizeof(Outputs)> before = snapshot_object_bytes(outputs);
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(
            failure_index, [&]() -> uasset_status { return operation(outputs, &error); });
        end_injection();
        check(!result.escaped_exception, "!result.escaped_exception", __LINE__);
        if (result.escaped_exception) {
            break;
        }
        const bool failure_injected = result.allocation_attempts > failure_index;
        if (!failure_injected) {
            check(result.status == UASSET_OK, "result.status == UASSET_OK", __LINE__);
            if (result.status == UASSET_OK) {
                saw_success = true;
                verify(outputs, result);
                cleanup(outputs);
            }
            check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
            break;
        }
        if (result.status == UASSET_OK) {
            saw_success = true;
            verify(outputs, result);
            cleanup(outputs);
        } else {
            ++failure_points;
            check(object_bytes_equal(outputs, before), "outputs unchanged on failure", __LINE__);
            if (error.section[0] == '\0') {
                std::fprintf(stderr, "empty error section for %s at failure index %ld: '%s'\n",
                             label, failure_index, error.message);
            }
            check_structured_internal(error);
        }
        if (live_allocations() != baseline) {
            std::fprintf(stderr, "allocation imbalance for %s at failure index %ld: %ld vs %ld\n",
                         label, failure_index, live_allocations(), baseline);
        }
        check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
    }
    check(saw_success, "saw_success", __LINE__);
    check(failure_points > 0, "failure_points > 0", __LINE__);
    std::printf("[INFO] allocation sweep %s: %ld failure point(s)\n", label, failure_points);
}

/** Verifies an allocation-free export performs zero tracked allocations. */
template <typename Outputs, typename Operation, typename Verify, typename Cleanup>
void free_case(const char* label, Operation operation, Verify verify, Cleanup cleanup) {
    using namespace allocation_test;
    const long baseline = live_allocations();
    Outputs outputs{};
    uasset_error error{};
    std::memset(&error, 0x5A, sizeof(error));
    SweepResult result = injected_call(
        kFailureDisabled, [&]() -> uasset_status { return operation(outputs, &error); });
    end_injection();
    check(!result.escaped_exception, "!result.escaped_exception", __LINE__);
    check(result.allocation_attempts == 0, "result.allocation_attempts == 0", __LINE__);
    check(result.status == UASSET_OK, "result.status == UASSET_OK", __LINE__);
    if (result.status == UASSET_OK) {
        verify(outputs, result);
        cleanup(outputs);
    }
    check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
    std::printf("[INFO] allocation-free %s: 0 allocation attempt(s)\n", label);
}

} // namespace blueprint_allocation_test

#endif // LIBUASSET_TESTS_SUPPORT_ALLOCATION_BLUEPRINT_SUPPORT_H
