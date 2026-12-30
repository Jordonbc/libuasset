// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/transaction.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/property_mutation.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <rapidcheck.h>

namespace {

enum Name : std::uint32_t {
    kNone = 0,
    kCore,
    kPackage,
    kClass,
    kObject,
    kAsset,
    kIntProperty,
    kBoolProperty,
    kStrProperty,
    kArrayProperty,
    kMapProperty,
    kOptionalProperty,
    kNumbers,
    kMapValue,
    kOpt,
    kLabel,
    kFlag,
    kCount,
    kNameCount,
};

constexpr const char* kNames[kNameCount] = {"None",        "/Script/CoreUObject",
                                            "Package",     "Class",
                                            "Object",      "Asset",
                                            "IntProperty", "BoolProperty",
                                            "StrProperty", "ArrayProperty",
                                            "MapProperty", "OptionalProperty",
                                            "Numbers",     "MapValue",
                                            "Opt",         "Label",
                                            "Flag",        "Count"};

constexpr uasset_custom_version_key GFortniteMain{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                  0x0DEAC7D6U};
constexpr std::int32_t GFortniteMainLatest = 273;

using Bytes = std::vector<std::uint8_t>;

struct Initial {
    std::string label;
    bool flag = false;
    std::int32_t count = 0;
    std::int32_t array_a = 0;
    std::int32_t array_b = 0;
    std::int32_t map_key = 0;
    std::int32_t map_value = 0;
    std::int32_t optional = 0;
};

void put_i32(Bytes& out, std::int32_t value) {
    const std::uint32_t word = static_cast<std::uint32_t>(value);
    for (unsigned int shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((word >> shift) & 0xFFU));
    }
}

void put_name(Bytes& out, Name value) {
    put_i32(out, static_cast<std::int32_t>(value));
    put_i32(out, 0);
}

void put_fstring(Bytes& out, std::string_view text) {
    put_i32(out, static_cast<std::int32_t>(text.size() + 1U));
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0U);
}

// The type list is a flat preorder tree whose root owns every following node.
void put_tag(Bytes& out, Name property, std::initializer_list<Name> types, std::uint8_t flags,
             const Bytes& value) {
    put_name(out, property);
    bool root = true;
    for (Name type : types) {
        put_name(out, type);
        put_i32(out, root ? static_cast<std::int32_t>(types.size() - 1U) : 0);
        root = false;
    }
    put_i32(out, static_cast<std::int32_t>(value.size()));
    out.push_back(flags);
    out.insert(out.end(), value.begin(), value.end());
}

void put_int_property(Bytes& out, Name property, std::int32_t value) {
    Bytes body;
    put_i32(body, value);
    put_tag(out, property, {kIntProperty}, 0U, body);
}

Bytes fixture_stream(const Initial& initial) {
    Bytes stream;
    {
        Bytes array;
        put_i32(array, 2);
        put_i32(array, initial.array_a);
        put_i32(array, initial.array_b);
        put_tag(stream, kNumbers, {kArrayProperty, kIntProperty}, 0U, array);
    }
    {
        Bytes map;
        put_i32(map, 0); // removal count
        put_i32(map, 1); // entry count
        put_i32(map, initial.map_key);
        put_i32(map, initial.map_value);
        put_tag(stream, kMapValue, {kMapProperty, kIntProperty, kIntProperty}, 0U, map);
    }
    {
        Bytes opt;
        put_i32(opt, 1); // presence
        put_i32(opt, initial.optional);
        put_tag(stream, kOpt, {kOptionalProperty, kIntProperty}, 0U, opt);
    }
    {
        Bytes label;
        put_fstring(label, initial.label);
        put_tag(stream, kLabel, {kStrProperty}, 0U, label);
    }
    put_tag(stream, kFlag, {kBoolProperty}, initial.flag ? 0x10U : 0x00U, Bytes{});
    put_int_property(stream, kCount, initial.count);
    put_name(stream, kNone);
    return stream;
}

using PackageHandle = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using ValueHandle =
    std::unique_ptr<uasset_property_value, decltype(&uasset_property_value_release)>;

PackageHandle make_package(const Bytes& stream) {
    PackageHandle package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    if (uasset_package_declare_custom_version(package.get(), GFortniteMain, GFortniteMainLatest,
                                              nullptr) != UASSET_OK) {
        package.reset();
        return package;
    }
    for (std::uint32_t index = 0U; index < static_cast<std::uint32_t>(kNameCount); ++index) {
        std::uint32_t added = 0U;
        if (uasset_package_add_name(package.get(), kNames[index], &added, nullptr) != UASSET_OK ||
            added != index) {
            package.reset();
            return package;
        }
    }
    uasset_import_info package_import{};
    package_import.class_package.index = static_cast<std::int32_t>(kCore);
    package_import.class_name.index = static_cast<std::int32_t>(kPackage);
    package_import.object_name.index = static_cast<std::int32_t>(kCore);
    std::uint32_t import_index = 0U;
    if (uasset_package_add_import(package.get(), &package_import, &import_index, nullptr) !=
            UASSET_OK ||
        import_index != 0U) {
        package.reset();
        return package;
    }
    uasset_import_info class_import{};
    class_import.class_package.index = static_cast<std::int32_t>(kCore);
    class_import.class_name.index = static_cast<std::int32_t>(kClass);
    class_import.outer_index = -1;
    class_import.object_name.index = static_cast<std::int32_t>(kObject);
    if (uasset_package_add_import(package.get(), &class_import, &import_index, nullptr) !=
            UASSET_OK ||
        import_index != 1U) {
        package.reset();
        return package;
    }
    Bytes payload;
    payload.push_back(0U); // UClass root class-control mask
    payload.insert(payload.end(), stream.begin(), stream.end());
    const std::size_t script_end = payload.size();
    put_i32(payload, 0); // lazy GUID marker: bHasGuid = false
    uasset_export_info export_info{};
    export_info.class_index = -2;
    export_info.object_name.index = static_cast<std::int32_t>(kAsset);
    export_info.first_export_dependency = -1;
    export_info.script_serialization_start_offset = 0;
    export_info.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    const uasset_status export_status = uasset_package_add_export(
        package.get(), &export_info, payload.data(), payload.size(), &export_index, nullptr);
    if (export_status != UASSET_OK || export_index != 0U) {
        package.reset();
    }
    return package;
}

uasset_property_path_segment field(const char* name) {
    uasset_property_path_segment segment{};
    segment.struct_size = static_cast<std::uint32_t>(sizeof(segment));
    segment.kind = UASSET_PROPERTY_PATH_SEGMENT_FIELD;
    segment.field_name = name;
    return segment;
}

uasset_property_path_segment container(std::uint32_t kind, std::uint32_t index) {
    uasset_property_path_segment segment{};
    segment.struct_size = static_cast<std::uint32_t>(sizeof(segment));
    segment.kind = kind;
    segment.index = index;
    return segment;
}

ValueHandle decode_named(uasset_package* package, std::string_view name) {
    uasset_object_property_frame frame{};
    uasset_tagged_property_list* list = nullptr;
    if (uasset_package_read_export_properties(package, 0U, &frame, &list, nullptr) != UASSET_OK ||
        list == nullptr) {
        return {nullptr, uasset_property_value_release};
    }
    const std::uint32_t count = uasset_tagged_property_list_count(list);
    for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
        uasset_tagged_property_info info{};
        if (uasset_tagged_property_list_get(list, ordinal, &info, nullptr) != UASSET_OK) {
            continue;
        }
        if (info.name.number != 0) {
            continue;
        }
        uasset_string text{};
        const bool resolved =
            uasset_package_resolve_name(package, info.name, &text, nullptr) == UASSET_OK;
        const bool match = resolved && text.data != nullptr && text.length == name.size() &&
                           std::memcmp(text.data, name.data(), text.length) == 0;
        uasset_string_release(&text);
        if (!match) {
            continue;
        }
        uasset_property_value* value = nullptr;
        const uasset_status status =
            uasset_package_decode_export_property_value(package, 0U, ordinal, &value, nullptr);
        uasset_tagged_property_list_release(list);
        if (status != UASSET_OK) {
            return {nullptr, uasset_property_value_release};
        }
        return {value, uasset_property_value_release};
    }
    uasset_tagged_property_list_release(list);
    return {nullptr, uasset_property_value_release};
}

uasset_value_node_info node_info(const uasset_property_value* value, std::uint32_t node) {
    uasset_value_node_info info{};
    uasset_property_value_get_node(value, node, &info, nullptr);
    return info;
}

std::vector<std::int32_t> int32_children(const uasset_property_value* value, std::uint32_t node,
                                         std::size_t limit) {
    std::vector<std::int32_t> result;
    const uasset_value_node_info root = node_info(value, node);
    if (root.first_child == UASSET_VALUE_NO_INDEX && root.child_count != 0U) {
        return {};
    }
    std::uint32_t child = root.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        const uasset_value_node_info info = node_info(value, child);
        if (info.kind != UASSET_VALUE_INT32) {
            return {};
        }
        if (result.size() < limit) {
            result.push_back(info.numeric.value.i32);
        }
        child = info.next_sibling;
    }
    return result;
}

std::string string_payload(const uasset_property_value* value, std::uint32_t node) {
    uasset_string text{};
    if (uasset_property_value_get_string(value, node, &text, nullptr) != UASSET_OK ||
        text.data == nullptr) {
        return {};
    }
    std::string result(text.data, text.length);
    uasset_string_release(&text);
    return result;
}

Bytes export_payload(uasset_package* package) {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    RC_ASSERT(uasset_package_get_export_payload(package, 0U, &data, &size, nullptr) == UASSET_OK);
    return Bytes(data, data + size);
}

struct Model {
    std::vector<std::int32_t> array;
    std::int32_t map_key = 0;
    std::int32_t map_value = 0;
    bool optional = false;
    std::int32_t optional_value = 0;
};

enum class OpKind : std::uint8_t {
    array_replace = 0,
    array_insert = 1,
    array_remove = 2,
    optional_set = 3,
    optional_unset = 4,
    map_key_replace = 5,
    map_value_replace = 6,
};

void verify_model(uasset_package* package, const Model& model) {
    ValueHandle numbers = decode_named(package, "Numbers");
    RC_ASSERT(numbers != nullptr);
    RC_ASSERT(int32_children(numbers.get(), 0U, 64U) == model.array);

    ValueHandle map = decode_named(package, "MapValue");
    RC_ASSERT(map != nullptr);
    const uasset_value_node_info map_root = node_info(map.get(), 0U);
    RC_ASSERT(map_root.kind == UASSET_VALUE_MAP);
    RC_ASSERT(map_root.first_child != UASSET_VALUE_NO_INDEX);
    const uasset_value_node_info pair = node_info(map.get(), map_root.first_child);
    RC_ASSERT(pair.kind == UASSET_VALUE_MAP_PAIR);
    const uasset_value_node_info key = node_info(map.get(), pair.first_child);
    const uasset_value_node_info value = node_info(map.get(), key.next_sibling);
    RC_ASSERT(key.kind == UASSET_VALUE_INT32 && value.kind == UASSET_VALUE_INT32);
    RC_ASSERT(key.numeric.value.i32 == model.map_key);
    RC_ASSERT(value.numeric.value.i32 == model.map_value);

    ValueHandle opt = decode_named(package, "Opt");
    RC_ASSERT(opt != nullptr);
    const uasset_value_node_info opt_root = node_info(opt.get(), 0U);
    RC_ASSERT(opt_root.kind == UASSET_VALUE_OPTIONAL);
    const bool present = (opt_root.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U;
    RC_ASSERT(present == model.optional);
    if (model.optional) {
        RC_ASSERT(opt_root.first_child != UASSET_VALUE_NO_INDEX);
        RC_ASSERT(node_info(opt.get(), opt_root.first_child).numeric.value.i32 ==
                  model.optional_value);
    }
}

/** Applies one generated valid edit through the C ABI and updates the model. */
void apply_edit(uasset_package* package, Model& model, OpKind kind, std::uint32_t choice,
                std::int32_t value) {
    uasset_property_path_segment path[2] = {field(""), field("")};
    uasset_property_mutation mutation{};
    mutation.struct_size = static_cast<std::uint32_t>(sizeof(mutation));
    mutation.path = path;
    uasset_property_mutation_value mutation_value{};
    mutation_value.struct_size = static_cast<std::uint32_t>(sizeof(mutation_value));
    mutation_value.kind = UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER;
    mutation_value.signed_integer = value;

    switch (kind) {
    case OpKind::array_replace: {
        if (model.array.empty()) {
            return;
        }
        const std::uint32_t index = choice % model.array.size();
        path[0] = field("Numbers");
        path[1] = container(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT, index);
        mutation.path_count = 2U;
        mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
        mutation.value = &mutation_value;
        RC_ASSERT(uasset_package_apply_property_mutation(package, 0U, &mutation, nullptr,
                                                         nullptr) == UASSET_OK);
        model.array[index] = value;
        return;
    }
    case OpKind::array_insert: {
        const std::uint32_t index = choice % static_cast<std::uint32_t>(model.array.size() + 1U);
        path[0] = field("Numbers");
        path[1] = container(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT, index);
        mutation.path_count = 2U;
        mutation.operation = UASSET_PROPERTY_MUTATION_INSERT;
        mutation.value = &mutation_value;
        RC_ASSERT(uasset_package_apply_property_mutation(package, 0U, &mutation, nullptr,
                                                         nullptr) == UASSET_OK);
        model.array.insert(model.array.begin() + static_cast<std::ptrdiff_t>(index), value);
        return;
    }
    case OpKind::array_remove: {
        if (model.array.empty()) {
            return;
        }
        const std::uint32_t index = choice % model.array.size();
        path[0] = field("Numbers");
        path[1] = container(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT, index);
        mutation.path_count = 2U;
        mutation.operation = UASSET_PROPERTY_MUTATION_REMOVE;
        mutation.value = nullptr;
        RC_ASSERT(uasset_package_apply_property_mutation(package, 0U, &mutation, nullptr,
                                                         nullptr) == UASSET_OK);
        model.array.erase(model.array.begin() + static_cast<std::ptrdiff_t>(index));
        return;
    }
    case OpKind::optional_set: {
        path[0] = field("Opt");
        mutation.path_count = 1U;
        mutation.operation = UASSET_PROPERTY_MUTATION_OPTIONAL_SET;
        mutation.value = &mutation_value;
        RC_ASSERT(uasset_package_apply_property_mutation(package, 0U, &mutation, nullptr,
                                                         nullptr) == UASSET_OK);
        model.optional = true;
        model.optional_value = value;
        return;
    }
    case OpKind::optional_unset: {
        path[0] = field("Opt");
        mutation.path_count = 1U;
        mutation.operation = UASSET_PROPERTY_MUTATION_OPTIONAL_UNSET;
        mutation.value = nullptr;
        RC_ASSERT(uasset_package_apply_property_mutation(package, 0U, &mutation, nullptr,
                                                         nullptr) == UASSET_OK);
        model.optional = false;
        return;
    }
    case OpKind::map_key_replace:
    case OpKind::map_value_replace: {
        const bool key_edit = kind == OpKind::map_key_replace;
        path[0] = field("MapValue");
        path[1] = container(key_edit ? UASSET_PROPERTY_PATH_SEGMENT_MAP_KEY
                                     : UASSET_PROPERTY_PATH_SEGMENT_MAP_VALUE,
                            0U);
        mutation.path_count = 2U;
        mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
        mutation.value = &mutation_value;
        RC_ASSERT(uasset_package_apply_property_mutation(package, 0U, &mutation, nullptr,
                                                         nullptr) == UASSET_OK);
        if (key_edit) {
            model.map_key = value;
        } else {
            model.map_value = value;
        }
        return;
    }
    }
}

} // namespace

int main() {
    uasset_custom_version_register(GFortniteMain, "FFortniteMainBranchObjectVersion",
                                   GFortniteMainLatest, 1U, nullptr);
    const bool passed =
        rc::check("property.semantic_mutation: edited containers round-trip to the model", [] {
            const std::vector<std::uint8_t> op_bytes =
                *rc::gen::resize(5, rc::gen::arbitrary<std::vector<std::uint8_t>>()).as("ops");
            const std::vector<std::int32_t> op_values =
                *rc::gen::resize(5, rc::gen::arbitrary<std::vector<std::int32_t>>()).as("values");
            Initial state;
            state.label = *rc::gen::resize(8, rc::gen::string<std::string>()).as("label");
            state.flag = *rc::gen::arbitrary<bool>().as("flag");
            state.count = *rc::gen::arbitrary<std::int32_t>().as("count");
            state.array_a = *rc::gen::arbitrary<std::int32_t>().as("array a");
            state.array_b = *rc::gen::arbitrary<std::int32_t>().as("array b");
            state.map_key = *rc::gen::arbitrary<std::int32_t>().as("map key");
            state.map_value = *rc::gen::arbitrary<std::int32_t>().as("map value");
            state.optional = *rc::gen::arbitrary<std::int32_t>().as("optional");

            PackageHandle package = make_package(fixture_stream(state));
            RC_ASSERT(package != nullptr);

            Model model;
            model.array = {state.array_a, state.array_b};
            model.map_key = state.map_key;
            model.map_value = state.map_value;
            model.optional = true;
            model.optional_value = state.optional;
            verify_model(package.get(), model);

            for (std::size_t step = 0ULL; step < op_bytes.size() && step < op_values.size();
                 ++step) {
                const std::uint8_t raw = op_bytes[step];
                const OpKind kind = static_cast<OpKind>(raw % 7U);
                const std::uint32_t choice = static_cast<std::uint32_t>(raw) / 7U;
                apply_edit(package.get(), model, kind, choice, op_values[step]);
                verify_model(package.get(), model);
            }

            // Invalid edits fail closed: bytes unchanged and model unchanged.
            const Bytes before = export_payload(package.get());
            {
                uasset_property_path_segment path[2] = {
                    field("Numbers"),
                    container(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT,
                              static_cast<std::uint32_t>(model.array.size() + 5U))};
                uasset_property_mutation_value value{};
                value.struct_size = static_cast<std::uint32_t>(sizeof(value));
                value.kind = UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER;
                value.signed_integer = 7;
                uasset_property_mutation mutation{};
                mutation.struct_size = static_cast<std::uint32_t>(sizeof(mutation));
                mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
                mutation.path = path;
                mutation.path_count = 2U;
                mutation.value = &value;
                RC_ASSERT(uasset_package_apply_property_mutation(package.get(), 0U, &mutation,
                                                                 nullptr, nullptr) != UASSET_OK);
            }
            {
                uasset_property_path_segment path[2] = {
                    field("MapValue"),
                    container(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT, 1U)};
                uasset_property_mutation_value key{};
                key.struct_size = static_cast<std::uint32_t>(sizeof(key));
                key.kind = UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER;
                key.signed_integer = model.map_key;
                uasset_property_mutation_value map_value{};
                map_value.struct_size = static_cast<std::uint32_t>(sizeof(map_value));
                map_value.kind = UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER;
                map_value.signed_integer = model.map_value;
                uasset_property_mutation_value pair{};
                pair.struct_size = static_cast<std::uint32_t>(sizeof(pair));
                pair.map_key = &key;
                pair.map_value = &map_value;
                uasset_property_mutation mutation{};
                mutation.struct_size = static_cast<std::uint32_t>(sizeof(mutation));
                mutation.operation = UASSET_PROPERTY_MUTATION_INSERT;
                mutation.path = path;
                mutation.path_count = 2U;
                mutation.value = &pair;
                RC_ASSERT(uasset_package_apply_property_mutation(package.get(), 0U, &mutation,
                                                                 nullptr, nullptr) != UASSET_OK);
            }
            RC_ASSERT(export_payload(package.get()) == before);
            verify_model(package.get(), model);

            // Untouched neighbors stay intact.
            {
                ValueHandle count = decode_named(package.get(), "Count");
                RC_ASSERT(count != nullptr &&
                          node_info(count.get(), 0U).numeric.value.i32 == state.count);
                ValueHandle label = decode_named(package.get(), "Label");
                RC_ASSERT(label != nullptr && string_payload(label.get(), 0U) == state.label);
                ValueHandle flag = decode_named(package.get(), "Flag");
                RC_ASSERT(flag != nullptr &&
                          (node_info(flag.get(), 0U).boolean != 0U) == state.flag);
            }

            // Save, reopen and check the model survives serialization.
            uasset_write_options write_options{};
            uasset_write_options_init(&write_options);
            std::uint8_t* data = nullptr;
            std::size_t size = 0U;
            RC_ASSERT(uasset_package_write_memory(package.get(), &write_options, &data, &size,
                                                  nullptr) == UASSET_OK);
            RC_ASSERT(data != nullptr && size > 0U);
            uasset_open_options open_options{};
            uasset_open_options_init(&open_options);
            open_options.verify_saved_hash = 1U;
            uasset_package* reopened =
                uasset_package_open_memory(data, size, &open_options, nullptr);
            uasset_buffer_release(data);
            RC_ASSERT(reopened != nullptr);
            verify_model(reopened, model);
            uasset_package_release(reopened);

            // A transaction stages one more edit; the live package changes only on commit.
            uasset_package_transaction* transaction = nullptr;
            RC_ASSERT(uasset_package_transaction_begin(package.get(), &transaction, nullptr) ==
                      UASSET_OK);
            RC_ASSERT(transaction != nullptr);
            uasset_package* staged = uasset_package_transaction_package(transaction);
            RC_ASSERT(staged != nullptr);
            {
                uasset_property_path_segment path[2] = {
                    field("Numbers"),
                    container(UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT, 0U)};
                uasset_property_mutation_value value{};
                value.struct_size = static_cast<std::uint32_t>(sizeof(value));
                value.kind = UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER;
                value.signed_integer = 1234567;
                uasset_property_mutation mutation{};
                mutation.struct_size = static_cast<std::uint32_t>(sizeof(mutation));
                mutation.operation = UASSET_PROPERTY_MUTATION_INSERT;
                mutation.path = path;
                mutation.path_count = 2U;
                mutation.value = &value;
                RC_ASSERT(uasset_package_apply_property_mutation(staged, 0U, &mutation, nullptr,
                                                                 nullptr) == UASSET_OK);
            }
            verify_model(package.get(), model);
            std::uint8_t* committed = nullptr;
            std::size_t committed_size = 0U;
            RC_ASSERT(uasset_package_transaction_commit(transaction, &write_options, &committed,
                                                        &committed_size, nullptr) == UASSET_OK);
            RC_ASSERT(committed != nullptr && committed_size > 0U);
            uasset_buffer_release(committed);
            uasset_package_transaction_release(transaction);
            model.array.insert(model.array.begin(), 1234567);
            verify_model(package.get(), model);
        });
    return passed ? 0 : 1;
}
