#include <libuasset/libuasset_numeric.h>
#include <libuasset/libuasset_object_properties.h>
#include <libuasset/libuasset_scalar_property.h>
#include <libuasset/libuasset_values.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "c_api_internal.h"

#ifdef LIBUASSET_TEST_EXPORT_VALUE_PARSE_COUNT
extern "C" void lu_test_reset_value_parser_count();
extern "C" std::size_t lu_test_value_parser_count();
#endif

namespace {
using Bytes = std::vector<std::uint8_t>;
using Package = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using Snapshot = std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)>;
using ScalarSnapshot = std::unique_ptr<lu_scalar_property_snapshot,
                                       decltype(&lu_scalar_property_snapshot_release)>;

enum Names { none, core, package, cls, object, health, int_property, asset, derived, other };
enum class ClassShape { exact, derived_type, spoofed_outer, wrong_metaclass, numbered };

using GenericValue = std::unique_ptr<lu_property_value, decltype(&lu_property_value_release)>;
constexpr std::uint32_t GFirstExport = 0;
constexpr std::uint32_t GFirstProperty = 0;
constexpr std::uint32_t GRootValue = 0;
constexpr std::int32_t GLegacyObjectVersion = 1009;
constexpr std::size_t GStreamLimit = 16U << 20;
constexpr std::size_t GNameReferenceWords = 2U;
constexpr std::size_t GGuidWords = 4U;
constexpr std::size_t GWordBytes = sizeof(std::uint32_t);
constexpr std::size_t GNoneBytes = GNameReferenceWords * GWordBytes;
constexpr std::size_t GLazyGuidBytes = (1U + GGuidWords) * GWordBytes;
constexpr std::size_t GLegacyTagHeaderWords = 6U;
constexpr std::size_t GLegacyTagHeaderBytes = GLegacyTagHeaderWords * GWordBytes + 1U;
constexpr std::int32_t GSerializedInt = 0x12345678;
constexpr std::uint32_t GZeroWord = 0;
constexpr std::uint8_t GNoPropertyGuid = 0;
constexpr std::uint8_t GInvalidLazyBool = 2;

/** Reset the optional independently wrapped parser counter. */
void reset_value_parse_count() {
#ifdef LIBUASSET_TEST_EXPORT_VALUE_PARSE_COUNT
    lu_test_reset_value_parser_count();
#endif
}

/** Verify a parser call count only in the independent instrumented build. */
bool value_parse_count_is(std::size_t expected) {
#ifdef LIBUASSET_TEST_EXPORT_VALUE_PARSE_COUNT
    return lu_test_value_parser_count() == expected;
#else
    (void)expected;
    return true;
#endif
}

/** Read the first legacy fixture property through the authoritative generic ABI. */
bool read_canonical_legacy_int(lu_package* package, GenericValue& out) {
    lu_property_value* raw = nullptr;
    reset_value_parse_count();
    const lu_status status = lu_package_decode_export_property_value(package, GFirstExport,
                                                                     GFirstProperty, &raw, nullptr);
    out.reset(raw);
    lu_value_node_info value{};
    return status == LU_OK && value_parse_count_is(1U) &&
           lu_property_value_get_node(out.get(), GRootValue, &value, nullptr) == LU_OK &&
           value.kind == LU_VALUE_INT32 && value.numeric.kind == LU_NUMERIC_INT32 &&
           value.numeric.value.i32 == GSerializedInt;
}

void word(Bytes& out, std::uint32_t value, bool swapped) {
    for (unsigned index = 0; index < 4; ++index) {
        out.push_back(static_cast<std::uint8_t>(value >> (8U * (swapped ? 3U - index : index))));
    }
}

Bytes wire(bool swapped, bool with_guid, bool empty = false) {
    Bytes out;
    if (!empty) {
        word(out, health, swapped); word(out, 0, swapped);
        word(out, int_property, swapped); word(out, 0, swapped);
        word(out, 4, swapped); // Size
        word(out, 0, swapped); // ArrayIndex
        out.push_back(0);      // Legacy optional property GUID not written
        word(out, 0x12345678, swapped);
    }
    word(out, none, swapped); word(out, 0, swapped);
    word(out, with_guid ? 1U : 0U, swapped);
    if (with_guid) {
        word(out, 0x11223344, swapped); word(out, 0x55667788, swapped);
        word(out, 0x99aabbcc, swapped); word(out, 0xddeeff00, swapped);
    }
    return out;
}

bool save(lu_package* source, Bytes& out) {
    lu_error error{};
    std::uint8_t* data = nullptr;
    std::size_t size = 0;
    if (lu_package_write_memory(source, nullptr, &data, &size, &error) != LU_OK) {
        std::fprintf(stderr, "save: %s\n", error.message);
        return false;
    }
    const std::unique_ptr<std::uint8_t, decltype(&lu_buffer_release)> buffer(data, lu_buffer_release);
    out.assign(data, data + size);
    return true;
}

bool encode(const Bytes& payload, std::int32_t ue5, bool swapped, ClassShape shape,
            bool cdo, Bytes& serialized) {
    Package source(lu_package_create(nullptr), lu_package_release);
    if (!source) {
        return false;
    }
    // The private fields here only seed independent fixture versions. Reads,
    // typed edits, writes and all checks on the reopened package use the C ABI.
    source->package.summary.versions.ue5 = ue5;
    source->package.summary.byte_swapped = swapped;
    source->package.byte_swapped = swapped;
    const char* strings[]{"None", "/Script/CoreUObject", "Package", "Class", "Object",
                          "Health", "IntProperty", "Asset", "Derived", "/Game/Other"};
    std::uint32_t index = 0;
    for (const auto* name : strings) {
        if (lu_package_add_name(source.get(), name, &index, nullptr) != LU_OK) {
            return false;
        }
    }
    lu_import_info outer{};
    outer.class_name.index = package;
    outer.class_package.index = core;
    outer.object_name.index = shape == ClassShape::spoofed_outer ? other : core;
    if (lu_package_add_import(source.get(), &outer, &index, nullptr) != LU_OK || index != 0) {
        return false;
    }
    lu_import_info type{};
    type.class_name.index = shape == ClassShape::wrong_metaclass ? package : cls;
    type.class_package.index = core;
    type.object_name.index = shape == ClassShape::derived_type ? derived : object;
    type.object_name.number = shape == ClassShape::numbered ? 1 : 0;
    type.outer_index = -1;
    if (shape == ClassShape::spoofed_outer) {
        // Path resolution alone reports the exact native name because this
        // explicit name masks the structurally contradictory outer import.
        type.has_package_name = 1;
        type.package_name.index = core;
    }
    if (lu_package_add_import(source.get(), &type, &index, nullptr) != LU_OK || index != 1) {
        return false;
    }
    lu_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = asset;
    entry.object_flags = cdo ? 0x10U : 0U;
    entry.first_export_dependency = -1;
    return lu_package_add_export(source.get(), &entry, payload.data(), payload.size(), &index,
                                 nullptr) == LU_OK && save(source.get(), serialized);
}

/** Distinguish two live lifetimes of a handle occupying the same storage. */
bool refuses_reused_package_address(const lu_package& model) {
    std::optional<lu_package> storage;
    lu_package& first = storage.emplace();
    first.package = model.package;
    const std::uintptr_t address = reinterpret_cast<std::uintptr_t>(&first);
    lu_scalar_property_snapshot* old_handle = nullptr;
    const lu_status old_status = lu_package_read_export_scalar(&first, 0, 0, &old_handle, nullptr);
    const ScalarSnapshot old(old_handle, lu_scalar_property_snapshot_release);
    lu_scalar_property_info info{};
    if (old_status != LU_OK || lu_scalar_property_snapshot_get_info(old.get(), &info, nullptr) != LU_OK) {
        return false;
    }
    storage.reset();
    lu_package& replacement_owner = storage.emplace();
    replacement_owner.package = model.package;
    lu_scalar_property_snapshot* new_handle = nullptr;
    const lu_status new_status =
        lu_package_read_export_scalar(&replacement_owner, 0, 0, &new_handle, nullptr);
    const ScalarSnapshot current(new_handle, lu_scalar_property_snapshot_release);
    if (new_status != LU_OK || reinterpret_cast<std::uintptr_t>(&replacement_owner) != address) {
        return false;
    }
    // This is a live replacement object at the exact same address with the
    // same bytes; only the owner marker distinguishes the stale snapshot.
    info.value.value.numeric.value.i32 = 0x55;
    return lu_package_set_export_scalar(&replacement_owner, old.get(), &info.value, nullptr) ==
           LU_ERROR_PRESERVATION;
}

bool inspect(std::string_view label, const Bytes& serialized, const Bytes& wire_bytes,
             lu_status expected, bool swapped = false, bool with_guid = false, bool empty = false) {
    lu_error error{};
    Package loaded(lu_package_open_memory(serialized.data(), serialized.size(), nullptr, &error),
                   lu_package_release);
    if (!loaded) {
        std::fprintf(stderr, "%.*s open: %s\n", static_cast<int>(label.size()), label.data(),
                     error.message);
        return false;
    }
    lu_object_property_frame frame{};
    frame.native_tail_offset = 0xbeef;
    lu_tagged_property_list* list = nullptr;
    const auto status = lu_package_read_export_properties(loaded.get(), 0, &frame, &list, &error);
    const Snapshot properties(list, lu_tagged_property_list_release);
    if (status != expected) {
        std::fprintf(stderr, "%.*s discovery: status %d, expected %d; %s\n",
                     static_cast<int>(label.size()), label.data(), status, expected, error.message);
        return false;
    }
    if (expected != LU_OK) {
        return !properties && frame.native_tail_offset == 0xbeef && error.code == expected;
    }
    const auto expected_tag_bytes = wire_bytes.size() - (with_guid ? 20U : 4U);
    if (!properties || lu_tagged_property_list_count(properties.get()) != (empty ? 0U : 1U) ||
        frame.stream.offset != 0 || frame.stream.length != expected_tag_bytes ||
        frame.stream.class_stream != 1 || frame.native_tail_offset != wire_bytes.size() ||
        frame.is_class_default_object || !frame.has_lazy_guid_marker ||
        (frame.has_lazy_guid != with_guid) ||
        (with_guid && (frame.lazy_guid_words[0] != 0x11223344 || frame.lazy_guid_words[3] != 0xddeeff00))) {
        return false;
    }
    if (empty) {
        return true;
    }
    lu_tagged_property_info info{};
    lu_numeric_value value{};
    if (lu_tagged_property_list_get(properties.get(), 0, &info, &error) != LU_OK || info.modern ||
        !info.has_value_bytes || info.value_size != 4 ||
        lu_package_get_numeric_property(loaded.get(), &frame.stream, 0, &value, &error) != LU_OK ||
        value.kind != LU_NUMERIC_INT32 || value.value.i32 != 0x12345678) {
        return false;
    }
    GenericValue generic(nullptr, lu_property_value_release);
    if (!read_canonical_legacy_int(loaded.get(), generic)) {
        return false;
    }
    lu_scalar_property_snapshot* raw_scalar = nullptr;
    const lu_status scalar_status =
        lu_package_read_export_scalar(loaded.get(), 0, 0, &raw_scalar, &error);
    const ScalarSnapshot scalar(raw_scalar, lu_scalar_property_snapshot_release);
    lu_scalar_property_info resolved{};
    if (scalar_status != LU_OK ||
        lu_scalar_property_snapshot_get_info(scalar.get(), &resolved, &error) != LU_OK ||
        resolved.tag.modern || resolved.value.kind != LU_SCALAR_PROPERTY_NUMERIC ||
        resolved.value.value.numeric.kind != LU_NUMERIC_INT32 ||
        resolved.value.value.numeric.value.i32 != 0x12345678 ||
        (!swapped && with_guid && !refuses_reused_package_address(*loaded))) {
        return false;
    }
    resolved.value.value.numeric.value.i32 = 0x01020304;
    if (lu_package_set_export_scalar(loaded.get(), scalar.get(), &resolved.value, &error) != LU_OK ||
        lu_package_set_export_scalar(loaded.get(), scalar.get(), &resolved.value, &error) !=
            LU_ERROR_PRESERVATION) {
        return false;
    }
    value.value.i32 = 0x01020304;
    if (lu_package_set_numeric_property(loaded.get(), &frame.stream, 0, &value, &error) != LU_OK) {
        return false;
    }
    Bytes after;
    if (!save(loaded.get(), after)) {
        return false;
    }
    Package moved(lu_package_open_memory(after.data(), after.size(), nullptr, &error),
                  lu_package_release);
    const std::uint8_t* payload = nullptr;
    std::size_t moved_size = 0;
    Bytes expected_wire = wire_bytes;
    Bytes value_bytes;
    word(value_bytes, 0x01020304, swapped);
    std::copy(value_bytes.begin(), value_bytes.end(),
              expected_wire.begin() + static_cast<std::ptrdiff_t>(info.value_offset));
    if (!moved || lu_package_get_export_payload(moved.get(), 0, &payload, &moved_size, &error) != LU_OK ||
        !payload || moved_size != expected_wire.size() ||
        !std::equal(expected_wire.begin(), expected_wire.end(), payload)) {
        return false;
    }
    list = nullptr;
    const auto rediscovered = lu_package_read_export_properties(moved.get(), 0, &frame, &list, &error);
    const Snapshot new_properties(list, lu_tagged_property_list_release);
    return rediscovered == LU_OK && lu_tagged_property_list_count(new_properties.get()) == 1 &&
           lu_package_get_numeric_property(moved.get(), &frame.stream, 0, &value, nullptr) == LU_OK &&
           value.kind == LU_NUMERIC_INT32 && value.value.i32 == 0x01020304;
}

bool positive(const std::filesystem::path& output_dir) {
    for (const auto version : {1000, 1009}) {
        for (const bool endian : {false, true}) {
            for (const bool guid : {false, true}) {
                const auto payload = wire(endian, guid);
                Bytes serialized;
                if (!encode(payload, version, endian, ClassShape::exact, false, serialized) ||
                    !inspect("exact legacy UObject", serialized, payload, LU_OK, endian, guid)) {
                    return false;
                }
                if (version == 1009 && guid && !output_dir.empty()) {
                    std::ofstream file(output_dir / (endian ? "legacy-object-be.uasset" :
                                                               "legacy-object-le.uasset"),
                                       std::ios::binary);
                    file.write(reinterpret_cast<const char*>(serialized.data()),
                               static_cast<std::streamsize>(serialized.size()));
                    if (!file) {
                        return false;
                    }
                }
            }
        }
    }
    const auto payload = wire(false, false, true);
    Bytes serialized;
    return encode(payload, 1009, false, ClassShape::exact, false, serialized) &&
           inspect("genuine legacy empty stream", serialized, payload, LU_OK, false, false, true);
}

bool negative() {
    Bytes canonical = wire(false, false);
    const auto expect = [&](std::string_view label, const Bytes& bytes, lu_status result,
                            ClassShape shape = ClassShape::exact, bool cdo = false,
                            std::int32_t ue5 = 1009) {
        Bytes serialized;
        return encode(bytes, ue5, false, shape, cdo, serialized) &&
               inspect(label, serialized, bytes, result);
    };
    Bytes prefixed = canonical;
    prefixed.insert(prefixed.begin(), 4, 0xff);
    Bytes suffixed = canonical;
    suffixed.push_back(0x7f);
    Bytes invalid_marker = canonical;
    invalid_marker[canonical.size() - 4] = 2;
    Bytes missing_marker = canonical;
    missing_marker.resize(canonical.size() - 4);
    Bytes partial_guid = wire(false, true);
    partial_guid.pop_back();
    return expect("known derived class", canonical, LU_ERROR_UNSUPPORTED_OPERATION, ClassShape::derived_type) &&
           expect("explicit path spoof", canonical, LU_ERROR_UNSUPPORTED_OPERATION, ClassShape::spoofed_outer) &&
           expect("wrong metaclass", canonical, LU_ERROR_UNSUPPORTED_OPERATION, ClassShape::wrong_metaclass) &&
           expect("numbered class name", canonical, LU_ERROR_UNSUPPORTED_OPERATION, ClassShape::numbered) &&
           expect("legacy CDO", canonical, LU_ERROR_UNSUPPORTED_OPERATION, ClassShape::exact, true) &&
           expect("unsupported UE4 fallback", canonical, LU_ERROR_UNSUPPORTED_OPERATION,
                  ClassShape::exact, false, 0) &&
           expect("no >=1010 fallback", canonical, LU_ERROR_UNSUPPORTED_OPERATION,
                  ClassShape::exact, false, 1010) &&
           expect("native-looking prefix followed by real tags", prefixed, LU_ERROR_MALFORMED_STRUCTURE) &&
           expect("unexpected native tail", suffixed, LU_ERROR_MALFORMED_PROPERTY) &&
           expect("invalid marker", invalid_marker, LU_ERROR_MALFORMED_PROPERTY) &&
           expect("absent marker", missing_marker, LU_ERROR_MALFORMED_PROPERTY) &&
           expect("partial GUID", partial_guid, LU_ERROR_MALFORMED_PROPERTY);
}
/** Insert one opaque structurally valid sibling without materializing its value. */
Bytes legacy_payload_with_exact_stream_size(std::size_t stream_size) {
    const Bytes small = wire(false, true);
    const std::size_t first_tag_end = small.size() - GNoneBytes - GLazyGuidBytes;
    const std::size_t sibling_size = stream_size - first_tag_end - GLegacyTagHeaderBytes - GNoneBytes;
    Bytes payload(small.begin(), small.begin() + static_cast<std::ptrdiff_t>(first_tag_end));
    payload.reserve(stream_size + GLazyGuidBytes);
    word(payload, health, false); word(payload, GZeroWord, false);
    word(payload, derived, false); word(payload, GZeroWord, false);
    word(payload, static_cast<std::uint32_t>(sibling_size), false);
    word(payload, GZeroWord, false); // Static array index.
    payload.push_back(GNoPropertyGuid);
    payload.resize(payload.size() + sibling_size, GNoPropertyGuid);
    payload.insert(payload.end(), small.begin() + static_cast<std::ptrdiff_t>(first_tag_end),
                   small.end());
    return payload;
}

/** Preserve the complete allowed 20-byte annotation at the exact script cap. */
bool bounded_legacy_value() {
    Bytes payload = legacy_payload_with_exact_stream_size(GStreamLimit);
    if (payload.size() != GStreamLimit + GLazyGuidBytes) {
        return false;
    }
    Bytes serialized;
    if (!encode(payload, GLegacyObjectVersion, false, ClassShape::exact, false, serialized)) {
        return false;
    }
    Package loaded(lu_package_open_memory(serialized.data(), serialized.size(), nullptr, nullptr),
                   lu_package_release);
    GenericValue generic(nullptr, lu_property_value_release);
    if (!loaded || !read_canonical_legacy_int(loaded.get(), generic)) {
        return false;
    }
    lu_property_value* untouched = generic.get();
    lu_error error{};
    payload[GStreamLimit] = GInvalidLazyBool;
    if (lu_package_set_export_payload(loaded.get(), GFirstExport, payload.data(), payload.size(),
                                      0, 0, &error) != LU_OK) {
        return false;
    }
    reset_value_parse_count();
    if (lu_package_decode_export_property_value(loaded.get(), GFirstExport, GFirstProperty,
                                                 &untouched, &error) != LU_ERROR_MALFORMED_PROPERTY ||
        untouched != generic.get() || !value_parse_count_is(1U)) {
        return false;
    }

    payload = legacy_payload_with_exact_stream_size(GStreamLimit + 1U);
    if (payload.size() != GStreamLimit + GLazyGuidBytes + 1U ||
        lu_package_set_export_payload(loaded.get(), GFirstExport, payload.data(), payload.size(),
                                      0, 0, &error) != LU_OK) {
        return false;
    }
    reset_value_parse_count();
    return lu_package_decode_export_property_value(loaded.get(), GFirstExport, GFirstProperty,
                                                    &untouched, &error) ==
               LU_ERROR_UNSUPPORTED_OPERATION &&
           untouched == generic.get() && value_parse_count_is(0U);
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path output_dir;
    if (argc == 2) {
        output_dir = argv[1];
        std::error_code error;
        std::filesystem::create_directories(output_dir, error);
        if (error) {
            return 1;
        }
    }
    return positive(output_dir) && negative() && bounded_legacy_value() ? 0 : 1;
}
