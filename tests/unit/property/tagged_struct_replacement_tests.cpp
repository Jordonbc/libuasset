#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged_struct_writer.h>
#include <libuasset/advanced/property/values.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"
#include "support/property/tagged_reconstruction_fixture.h"

namespace {

using Bytes = std::vector<std::uint8_t>;
using PackageHandle = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using EditHandle = std::unique_ptr<lu_tagged_value_edit, decltype(&lu_tagged_value_edit_release)>;

enum Name : std::int32_t {
    GStruct = RE_NAME + 1U,
    GRecord,
    GPath,
    GChild,
    GNesting,
    GEnabled,
    GBoolean,
    GCount,
    GLabel,
    GRenamed,
    GFloat
};
enum class Variant {
    original,
    intermediate,
    updated,
    reversed,
    renamed,
    changed_guid,
    changed_index,
    changed_type
};
constexpr std::uint32_t GTargetOrdinal = 0;
constexpr std::uint32_t GFirstExport = 0;
constexpr std::uint32_t GLaterExport = 1;
constexpr std::uint8_t GNativeFlag = 0x08U;
constexpr std::uint8_t GSkippedFlag = 0x20U;
constexpr std::int32_t GArrayIndex = 2;
constexpr std::array<std::uint8_t, 5> GOpaqueBytes{0x97U, 0x3cU, 0x12U, 0x67U, 0xe4U};
constexpr std::array<std::uint8_t, 7> GPriorResize{0x16U, 0x12U, 0x82U, 0x62U, 0x7aU, 0x68U, 0xffU};
constexpr std::array<std::uint32_t, 4> GGuid{0x41203112U, 0xe4a93357U, 0x65273412U, 0x214abedcU};
constexpr std::array<std::uint32_t, 4> GChangedGuid{0x41203112U, 0xe4a93357U, 0x65273412U,
                                                    0x214abeddU};
int GFailures = 0;

/** Assertions must remain active in Release. */
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << line << ": " << expression << '\n';
        ++GFailures;
    }
}
#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

/** Create detached values via the public writer, not via the new transaction. */
Bytes body(const lu_package* package, Variant variant) {
    lu_tagged_struct_field enabled{};
    enabled.name = {GEnabled, 0};
    enabled.type_name = {GBoolean, 0};
    enabled.kind = LU_TAGGED_STRUCT_FIELD_BOOL;
    enabled.value.boolean = variant == Variant::updated ? 1 : 0;

    lu_tagged_struct_field count{};
    count.name = {GCount, 0};
    count.type_name = {RE_INT, 0};
    count.array_index = variant == Variant::changed_index ? GArrayIndex + 1 : GArrayIndex;
    count.kind = LU_TAGGED_STRUCT_FIELD_NUMERIC;
    count.property_guid_words =
        variant == Variant::changed_guid ? GChangedGuid.data() : GGuid.data();
    count.value.numeric.kind = LU_NUMERIC_INT32;
    count.value.numeric.value.i32 = variant == Variant::updated        ? 0x54761231
                                    : variant == Variant::intermediate ? 17
                                                                       : -42;
    if (variant == Variant::changed_type) {
        count.type_name = {GFloat, 0};
        count.value.numeric.kind = LU_NUMERIC_FLOAT;
        count.value.numeric.value.f32 = 1.25F;
    }

    const std::array<lu_tagged_struct_field, 2> children{enabled, count};
    const lu_name_ref outer{GPath, 0};
    lu_tagged_struct_field nested{};
    nested.name = {GNesting, 0};
    nested.type_name = {GStruct, 0};
    nested.kind = LU_TAGGED_STRUCT_FIELD_STRUCT;
    nested.value.children = {{GChild, 0}, &outer, 1U, nullptr, children.data(), children.size()};

    lu_tagged_struct_field label{};
    label.name = {variant == Variant::renamed ? GRenamed : GLabel, 0};
    label.type_name = {RE_NAME, 0};
    label.kind = LU_TAGGED_STRUCT_FIELD_NAME;
    label.value.name_value = {variant == Variant::updated ? GRenamed : GLabel, 3};
    std::array<lu_tagged_struct_field, 2> fields{nested, label};
    if (variant == Variant::reversed) {
        std::swap(fields[0], fields[1]);
    }

    std::uint8_t* encoded = nullptr;
    std::size_t size = 0;
    CHECK(lu_package_encode_tagged_struct_value(package, {RE_NONE, 0}, fields.data(), fields.size(),
                                                &encoded, &size, nullptr) == LU_OK);
    Bytes result;
    if (encoded != nullptr) {
        result.assign(encoded, encoded + size);
    }
    lu_buffer_release(encoded);
    CHECK(!result.empty());
    return result;
}

/** Change the last field's known type to an opaque type without altering its extent. */
Bytes with_unknown_descendant(Bytes value, bool swapped) {
    recon_bytes needle{};
    re_name(&needle, GLabel, swapped);
    re_name(&needle, RE_NAME, swapped);
    const std::vector<std::uint8_t>::iterator it =
        std::search(value.begin(), value.end(), needle.data, needle.data + needle.size);
    CHECK(it != value.end());
    if (it != value.end()) {
        recon_bytes type{};
        re_name(&type, RE_UNKNOWN, swapped);
        std::copy_n(type.data, RE_NAME_BYTES, it + RE_NAME_BYTES);
    }
    return value;
}

struct ExportWire {
    recon_bytes raw{};
    std::size_t value_offset = 0;
};

/** Independently frame the outer property, unknown sibling, None and lazy GUID. */
ExportWire export_wire(std::span<const std::uint8_t> value, bool swapped,
                       std::uint8_t target_flags = RE_FLAG_STANDARD, bool default_object = false) {
    ExportWire result;
    recon_bytes& out = result.raw;
    out.data[out.size++] = RE_ROOT_CONTROL;
    re_name(&out, RE_TEXTS, swapped);
    re_type(&out, GStruct, RE_ARITY_ONE, swapped);
    re_type(&out, GRecord, RE_ARITY_ONE, swapped);
    re_type(&out, GPath, RE_NO_CHILDREN, swapped);
    re_word(&out, static_cast<std::uint32_t>(value.size()), swapped);
    out.data[out.size++] = target_flags;
    if (target_flags == RE_FLAG_EXTENSION) {
        out.data[out.size++] = 0; // Even inert extensions are outside this edit.
    }
    result.value_offset = out.size;
    if (!value.empty()) {
        std::memcpy(out.data + out.size, value.data(), value.size());
        out.size += value.size();
    }
    re_name(&out, RE_SIBLING, swapped);
    re_type(&out, RE_UNKNOWN, RE_NO_CHILDREN, swapped);
    re_word(&out, static_cast<std::uint32_t>(GOpaqueBytes.size()), swapped);
    out.data[out.size++] = RE_FLAG_STANDARD;
    std::memcpy(out.data + out.size, GOpaqueBytes.data(), GOpaqueBytes.size());
    out.size += GOpaqueBytes.size();
    re_name(&out, RE_NONE, swapped);
    out.script_end = out.size;
    if (!default_object) {
        re_word(&out, RE_PRESENT, swapped);
        for (const std::uint32_t word : GGuid) {
            re_word(&out, word, swapped);
        }
    }
    return result;
}

/** Seed a known class/import chain and an unrelated opaque second export. */
PackageHandle make_package(bool swapped) {
    PackageHandle package(lu_package_create(nullptr), lu_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    const recon_bytes seed_value = re_nested_value("seed", swapped);
    const recon_bytes seed = re_export(&seed_value, swapped, 0, RE_INT, RE_FLAG_STANDARD, 0);
    CHECK(re_add_exports(package.get(), &seed, GOpaqueBytes.data(), GOpaqueBytes.size()) == LU_OK);
    constexpr std::array<const char*, 11> names{
        "StructProperty", "Record", "/Game/Synthetic", "Child",   "Nested",       "Enabled",
        "BoolProperty",   "Count",  "Label",           "Renamed", "FloatProperty"};
    for (std::size_t index = 0; index < names.size(); ++index) {
        std::uint32_t added = 0;
        CHECK(lu_package_add_name(package.get(), names[index], &added, nullptr) == LU_OK);
        CHECK(added == GStruct + index);
    }
    return package;
}

/** Set an independently framed source body at its exact script length. */
void set_source(lu_package* package, const ExportWire& source) {
    CHECK(lu_package_set_export_payload(package, GFirstExport, source.raw.data, source.raw.size, 0,
                                        static_cast<std::int64_t>(source.raw.script_end),
                                        nullptr) == LU_OK);
}

/** Reopen a written package with its stored hash checked. */
PackageHandle open(const char* path) {
    lu_open_options options{};
    lu_open_options_init(&options);
    options.verify_saved_hash = 1;
    PackageHandle package(lu_package_open_file(path, &options, nullptr), lu_package_release);
    CHECK(package != nullptr);
    return package;
}

/** Read the observed file and public export view rather than reproducing serialization. */
Bytes disk(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

/** Copy the borrowed export bytes so later changes cannot alter the expectation. */
Bytes payload(lu_package* package, std::uint32_t index) {
    const std::uint8_t* data = nullptr;
    std::size_t length = 0;
    CHECK(lu_package_get_export_payload(package, index, &data, &length, nullptr) == LU_OK);
    return data != nullptr ? Bytes(data, data + length) : Bytes{};
}

/** Capture a real library-issued edit token. */
EditHandle prepare(lu_package* package) {
    lu_tagged_value_edit* raw = nullptr;
    const lu_status status =
        lu_package_prepare_tagged_value_edit(package, GFirstExport, GTargetOrdinal, &raw, nullptr);
    CHECK(status == LU_OK && raw != nullptr);
    return EditHandle(raw, lu_tagged_value_edit_release);
}

/** Prove the refusal exercises a real non-default parsed outer tag, not a broken fixture. */
void check_discovered(lu_package* package, bool modern, std::uint8_t flags,
                      bool default_object = false) {
    lu_object_property_frame frame{};
    lu_tagged_property_list* raw = nullptr;
    CHECK(lu_package_read_export_properties(package, GFirstExport, &frame, &raw, nullptr) == LU_OK);
    const std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)> list(
        raw, lu_tagged_property_list_release);
    CHECK(list != nullptr && lu_tagged_property_list_count(list.get()) >= 1U);
    lu_tagged_property_info property{};
    CHECK(lu_tagged_property_list_get(list.get(), GTargetOrdinal, &property, nullptr) == LU_OK);
    CHECK(property.root_type.index == GStruct && property.root_type.number == 0);
    CHECK((property.modern != 0) == modern && property.flags == flags);
    CHECK((property.skipped_serialize != 0) == (flags == GSkippedFlag));
    CHECK((property.binary_or_native_serialize != 0) == (flags == GNativeFlag));
    CHECK((frame.is_class_default_object != 0) == default_object);
}

/** The normal public reader sees the edited scalars and still preserves an unrelated unknown. */
void check_canonical_values(lu_package* package, bool revised, bool swapped) {
    lu_object_property_frame frame{};
    lu_tagged_property_list* tags = nullptr;
    CHECK(lu_package_read_export_properties(package, GFirstExport, &frame, &tags, nullptr) ==
          LU_OK);
    const std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)> list(
        tags, lu_tagged_property_list_release);
    if (!list) {
        return;
    }
    lu_property_value* raw = nullptr;
    const lu_status selected = revised ? lu_package_decode_export_property_value(
                                             package, GFirstExport, GTargetOrdinal, &raw, nullptr)
                                       : lu_package_decode_property_value(
                                             package, &frame.stream, GTargetOrdinal, &raw, nullptr);
    CHECK(selected == LU_OK);
    const std::unique_ptr<lu_property_value, decltype(&lu_property_value_release)> values(
        raw, lu_property_value_release);
    if (!values) {
        return;
    }

    constexpr std::uint32_t GRootNode = 0;
    constexpr std::uint32_t GUnknownSiblingOrdinal = 1;
    constexpr std::uint32_t GNodes = 5;
    lu_value_node_info root{}, nested{}, enabled{}, count{}, label{};
    CHECK(lu_property_value_node_count(values.get()) == GNodes);
    CHECK(lu_property_value_get_node(values.get(), GRootNode, &root, nullptr) == LU_OK &&
          root.kind == LU_VALUE_STRUCT && root.child_count == 2U);
    CHECK(lu_property_value_get_node(values.get(), root.first_child, &nested, nullptr) == LU_OK &&
          nested.kind == LU_VALUE_STRUCT && nested.child_count == 2U);
    CHECK(lu_property_value_get_node(values.get(), nested.first_child, &enabled, nullptr) ==
              LU_OK &&
          enabled.kind == LU_VALUE_BOOL && enabled.boolean == static_cast<std::uint8_t>(revised));
    CHECK(lu_property_value_get_node(values.get(), enabled.next_sibling, &count, nullptr) ==
              LU_OK &&
          count.kind == LU_VALUE_INT32 && count.numeric.kind == LU_NUMERIC_INT32 &&
          count.numeric.value.i32 == (revised ? 0x54761231 : -42) && count.has_property_guid &&
          count.has_array_index && count.array_index == GArrayIndex);
    CHECK(lu_property_value_get_node(values.get(), nested.next_sibling, &label, nullptr) == LU_OK &&
          label.kind == LU_VALUE_NAME && label.has_name_ref &&
          label.name_ref.index == (revised ? GRenamed : GLabel) && label.name_ref.number == 3);

    lu_property_value* raw_unknown = nullptr;
    const lu_status sibling =
        revised ? lu_package_decode_export_property_value(
                      package, GFirstExport, GUnknownSiblingOrdinal, &raw_unknown, nullptr)
                : lu_package_decode_property_value(package, &frame.stream, GUnknownSiblingOrdinal,
                                                   &raw_unknown, nullptr);
    CHECK(sibling == LU_OK);
    const std::unique_ptr<lu_property_value, decltype(&lu_property_value_release)> unknown(
        raw_unknown, lu_property_value_release);
    lu_value_node_info fallback{};
    lu_value_wire_view wire{};
    CHECK(lu_property_value_get_node(unknown.get(), GRootNode, &fallback, nullptr) == LU_OK &&
          fallback.kind == LU_VALUE_UNKNOWN);
    CHECK(lu_property_value_get_wire(unknown.get(), GRootNode, &wire, nullptr) == LU_OK &&
          wire.data != nullptr && (wire.swapped != 0) == swapped &&
          std::ranges::equal(std::span(wire.data, wire.size), GOpaqueBytes));
}

/** Independently frame a genuinely readable legacy StructProperty at UE5 object version 1010. */
void reject_legacy(const char* path, bool swapped) {
    PackageHandle author = make_package(swapped);
    if (!author) {
        return;
    }
    author->package.summary.versions.ue5 = libuasset::ue5_version::kScriptSerializationOffset;
    ExportWire legacy;
    recon_bytes& out = legacy.raw;
    // This version has an authoritative script span but no root control, flags
    // byte or complete type tree. The empty nested body is exactly a None FName.
    re_name(&out, RE_TEXTS, swapped);
    re_name(&out, GStruct, swapped);
    re_word(&out, RE_NAME_BYTES, swapped);
    re_word(&out, RE_NO_CHILDREN, swapped);
    re_name(&out, GRecord, swapped);
    for (const std::uint32_t word : GGuid) {
        re_word(&out, word, swapped);
    }
    out.data[out.size++] = RE_UNSET; // Legacy HasPropertyGuid marker, not the type GUID above.
    legacy.value_offset = out.size;
    re_name(&out, RE_NONE, swapped);
    re_name(&out, RE_NONE, swapped);
    out.script_end = out.size;
    re_word(&out, RE_PRESENT, swapped);
    for (const std::uint32_t word : GGuid) {
        re_word(&out, word, swapped);
    }
    set_source(author.get(), legacy);
    CHECK(lu_package_write_file(author.get(), path, nullptr, nullptr) == LU_OK);
    const PackageHandle loaded = open(path);
    if (loaded) {
        check_discovered(loaded.get(), false, RE_FLAG_STANDARD);
        const Bytes before = disk(path);
        lu_tagged_value_edit* token = nullptr;
        CHECK(lu_package_prepare_tagged_value_edit(loaded.get(), GFirstExport, GTargetOrdinal,
                                                   &token,
                                                   nullptr) == LU_ERROR_UNSUPPORTED_OPERATION);
        CHECK(token == nullptr && disk(path) == before);
        CHECK(
            std::ranges::equal(payload(loaded.get(), GFirstExport), std::span(out.data, out.size)));
        lu_tagged_value_edit_release(token);
    }
}

/** Confirm no byte outside the checked target or stored hash changed. */
void check_file(const Bytes& before, const Bytes& after, const lu_package_info& info,
                const lu_export_info& entry, std::size_t value_offset, std::size_t extent) {
    CHECK(after.size() == before.size() && info.saved_hash_verified);
    const std::size_t header = static_cast<std::size_t>(info.total_header_size);
    CHECK(header <= before.size() && entry.serial_offset >= 0);
    if (header > before.size() || entry.serial_offset < 0 || before.size() != after.size()) {
        return;
    }
    const std::span<const std::uint8_t> b(before), a(after);
    const std::span<const std::uint8_t> header_bytes = b.first(header);
    const std::span<const std::uint8_t> digest(info.saved_hash);
    const std::span<const std::uint8_t>::iterator hash_it =
        std::search(header_bytes.begin(), header_bytes.end(), digest.begin(), digest.end());
    CHECK(hash_it != header_bytes.end());
    const std::size_t hash = static_cast<std::size_t>(hash_it - header_bytes.begin());
    const std::size_t target = static_cast<std::size_t>(entry.serial_offset) + value_offset;
    CHECK(hash < header && target >= header && target <= b.size() && extent <= b.size() - target);
    if (hash >= header || target < header || target > b.size() || extent > b.size() - target) {
        return;
    }
    CHECK(std::ranges::equal(b.first(hash), a.first(hash)));
    const std::size_t skip_hash = hash + digest.size();
    CHECK(std::ranges::equal(b.subspan(skip_hash, target - skip_hash),
                             a.subspan(skip_hash, target - skip_hash)));
    CHECK(std::ranges::equal(b.subspan(target + extent), a.subspan(target + extent)));
}

/** Exercise an actual file-backed transaction, wrong owners, stale and malformed inputs. */
void run(const char* path, bool swapped) {
    PackageHandle author = make_package(swapped);
    if (!author) {
        return;
    }
    const Bytes original = body(author.get(), Variant::original);
    const Bytes proposed = body(author.get(), Variant::updated);
    const ExportWire source = export_wire(original, swapped);
    const ExportWire expected = export_wire(proposed, swapped);
    set_source(author.get(), source);
    CHECK(lu_package_write_file(author.get(), path, nullptr, nullptr) == LU_OK);
    PackageHandle package = open(path);
    if (!package) {
        return;
    }
    const Bytes before = disk(path);
    check_canonical_values(package.get(), false, swapped);
    lu_package_info info{};
    lu_export_info first{}, later{};
    CHECK(lu_package_get_info(package.get(), &info, nullptr) == LU_OK);
    CHECK(lu_package_get_export(package.get(), GFirstExport, &first, nullptr) == LU_OK);
    CHECK(lu_package_get_export(package.get(), GLaterExport, &later, nullptr) == LU_OK);
    const EditHandle edit = prepare(package.get());
    if (!edit) {
        return;
    }
    const std::uint8_t* captured = nullptr;
    std::size_t length = 0;
    CHECK(lu_tagged_value_edit_get_original_value(edit.get(), &captured, &length, nullptr) ==
          LU_OK);
    CHECK(captured != nullptr && std::ranges::equal(std::span(captured, length), original));
    const Bytes original_export = payload(package.get(), GFirstExport);
    for (const Variant variant : {Variant::reversed, Variant::renamed, Variant::changed_guid,
                                  Variant::changed_index, Variant::changed_type}) {
        const Bytes mismatch = body(package.get(), variant);
        CHECK(mismatch.size() == original.size());
        CHECK(lu_package_apply_tagged_value_edit(package.get(), edit.get(), mismatch.data(),
                                                 mismatch.size(),
                                                 nullptr) == LU_ERROR_MALFORMED_PROPERTY);
        CHECK(payload(package.get(), GFirstExport) == original_export && disk(path) == before);
    }
    const Bytes opaque = with_unknown_descendant(proposed, swapped);
    CHECK(lu_package_apply_tagged_value_edit(package.get(), edit.get(), opaque.data(),
                                             opaque.size(),
                                             nullptr) == LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(payload(package.get(), GFirstExport) == original_export && disk(path) == before);
    Bytes malformed = proposed;
    if (malformed.size() >= RE_NAME_BYTES) {
        recon_bytes invalid_none{};
        re_name(&invalid_none, GLabel, swapped);
        std::copy_n(invalid_none.data, RE_NAME_BYTES, malformed.end() - RE_NAME_BYTES);
        CHECK(lu_package_apply_tagged_value_edit(package.get(), edit.get(), malformed.data(),
                                                 malformed.size(), nullptr) != LU_OK);
        CHECK(payload(package.get(), GFirstExport) == original_export && disk(path) == before);
    }
    CHECK(lu_package_apply_tagged_value_edit(package.get(), edit.get(), proposed.data(),
                                             proposed.size() - 1U,
                                             nullptr) == LU_ERROR_UNSUPPORTED_OPERATION);
    const PackageHandle another = open(path);
    CHECK(lu_package_apply_tagged_value_edit(another.get(), edit.get(), proposed.data(),
                                             proposed.size(),
                                             nullptr) == LU_ERROR_INVALID_ARGUMENT);

    const Bytes intermediate = body(package.get(), Variant::intermediate);
    const ExportWire intermediate_wire = export_wire(intermediate, swapped);
    CHECK(lu_package_apply_tagged_value_edit(package.get(), edit.get(), intermediate.data(),
                                             intermediate.size(), nullptr) == LU_OK);
    const EditHandle current = prepare(package.get());
    if (!current) {
        return;
    }

    // A separate pending size change cannot piggyback on the edit. On refusal,
    // retain BOTH a genuine prior target override and the unrelated growth.
    CHECK(lu_package_set_export_payload(package.get(), GLaterExport, GPriorResize.data(),
                                        GPriorResize.size(), 0, 0, nullptr) == LU_OK);
    CHECK(lu_package_apply_tagged_value_edit(package.get(), current.get(), proposed.data(),
                                             proposed.size(), nullptr) == LU_ERROR_PRESERVATION);
    const Bytes preserved_override = payload(package.get(), GFirstExport);
    CHECK(std::ranges::equal(preserved_override,
                             std::span(intermediate_wire.raw.data, intermediate_wire.raw.size)));
    CHECK(preserved_override != original_export && disk(path) == before);
    CHECK(std::ranges::equal(payload(package.get(), GLaterExport), GPriorResize));
    CHECK(lu_package_set_export_payload(package.get(), GLaterExport, GOpaqueBytes.data(),
                                        GOpaqueBytes.size(), 0, 0, nullptr) == LU_OK);

    CHECK(lu_package_apply_tagged_value_edit(package.get(), current.get(), proposed.data(),
                                             proposed.size(), nullptr) == LU_OK);
    CHECK(std::ranges::equal(payload(package.get(), GFirstExport),
                             std::span(expected.raw.data, expected.raw.size)));
    CHECK(lu_package_apply_tagged_value_edit(package.get(), edit.get(), proposed.data(),
                                             proposed.size(),
                                             nullptr) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(disk(path) == before);
    CHECK(lu_package_write_file(package.get(), path, nullptr, nullptr) == LU_OK);
    package = open(path);
    if (package) {
        lu_export_info written_first{}, written_later{};
        CHECK(lu_package_get_export(package.get(), GFirstExport, &written_first, nullptr) == LU_OK);
        CHECK(lu_package_get_export(package.get(), GLaterExport, &written_later, nullptr) == LU_OK);
        CHECK(written_first.serial_offset == first.serial_offset &&
              written_first.serial_size == first.serial_size &&
              written_first.script_serialization_end_offset ==
                  first.script_serialization_end_offset);
        CHECK(written_later.serial_offset == later.serial_offset &&
              written_later.serial_size == later.serial_size);
        CHECK(std::ranges::equal(payload(package.get(), GLaterExport), GOpaqueBytes));
        CHECK(std::ranges::equal(payload(package.get(), GFirstExport),
                                 std::span(expected.raw.data, expected.raw.size)));
        check_file(before, disk(path), info, first, source.value_offset, original.size());
        check_canonical_values(package.get(), true, swapped);
    }

    // Old opaque targets, native/extension outer tags and CDO wrappers never yield tokens.
    constexpr std::array<std::uint8_t, 4> invalid_flags{RE_FLAG_STANDARD, GNativeFlag,
                                                        RE_FLAG_EXTENSION, GSkippedFlag};
    for (const std::uint8_t flags : invalid_flags) {
        const Bytes invalid_body = flags == RE_FLAG_STANDARD
                                       ? with_unknown_descendant(original, swapped)
                                   : flags == GSkippedFlag ? Bytes{}
                                                           : original;
        const ExportWire invalid = export_wire(invalid_body, swapped, flags);
        set_source(author.get(), invalid);
        check_discovered(author.get(), true, flags);
        lu_tagged_value_edit* sentinel = edit.get();
        CHECK(lu_package_prepare_tagged_value_edit(author.get(), GFirstExport, GTargetOrdinal,
                                                   &sentinel,
                                                   nullptr) == LU_ERROR_UNSUPPORTED_OPERATION);
        CHECK(sentinel == edit.get());
    }
    constexpr std::uint32_t GClassDefaultObject = 0x00000010U;
    author->package.exports.entries()[GFirstExport].object_flags |= GClassDefaultObject;
    const ExportWire cdo = export_wire(original, swapped, RE_FLAG_STANDARD, true);
    set_source(author.get(), cdo);
    check_discovered(author.get(), true, RE_FLAG_STANDARD, true);
    lu_tagged_value_edit* sentinel = edit.get();
    CHECK(lu_package_prepare_tagged_value_edit(author.get(), GFirstExport, GTargetOrdinal,
                                               &sentinel, nullptr) == LU_ERROR_PRESERVATION);
    CHECK(sentinel == edit.get());
    reject_legacy(path, swapped);
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    run(argv[1], false);
    run(argv[1], true);
    std::error_code ignored;
    std::filesystem::remove(argv[1], ignored);
    return GFailures != 0;
}
