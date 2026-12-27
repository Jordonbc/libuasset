// SPDX-License-Identifier: MPL-2.0

#include "c_abi_acceptance_fixture.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

enum TestName : std::int32_t {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_INT_PROPERTY,
    N_STR_PROPERTY,
    N_BOOL_PROPERTY,
    N_OBJECT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_GUID,
    N_CAPTION,
    N_COUNTER,
    N_ENABLED,
    N_REFERENCE,
    N_NUMBERS,
    N_ID,
    N_EXTRA,
    N_STRUCT_PROPERTY,
    N_INT64_PROPERTY,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None",          "/Script/CoreUObject",
                                     "Package",       "Class",
                                     "Object",        "Asset",
                                     "IntProperty",   "StrProperty",
                                     "BoolProperty",  "ObjectProperty",
                                     "ArrayProperty", "Guid",
                                     "Caption",       "Counter",
                                     "Enabled",       "Reference",
                                     "Numbers",       "Id",
                                     "Extra",         "StructProperty",
                                     "Int64Property"};

constexpr std::uint32_t GPackageTag = 0x9E2A83C1U;
constexpr std::size_t GExportRowSize = 112U;

std::uint64_t swap64(std::uint64_t value) noexcept {
    return ((value & 0x00000000000000FFULL) << 56U) | ((value & 0x000000000000FF00ULL) << 40U) |
           ((value & 0x0000000000FF0000ULL) << 24U) | ((value & 0x00000000FF000000ULL) << 8U) |
           ((value & 0x000000FF00000000ULL) >> 8U) | ((value & 0x0000FF0000000000ULL) >> 24U) |
           ((value & 0x00FF000000000000ULL) >> 40U) | ((value & 0xFF00000000000000ULL) >> 56U);
}

std::uint32_t swap32(std::uint32_t value) noexcept {
    return ((value & 0x000000FFU) << 24U) | ((value & 0x0000FF00U) << 8U) |
           ((value & 0x00FF0000U) >> 8U) | ((value & 0xFF000000U) >> 24U);
}

struct Writer {
    bool swapped = false;
    std::vector<std::uint8_t> bytes;
    void u8(std::uint8_t value) {
        bytes.push_back(value);
    }
    void u16(std::uint16_t value) {
        const std::uint16_t stored =
            swapped ? static_cast<std::uint16_t>((value >> 8U) | (value << 8U)) : value;
        bytes.push_back(static_cast<std::uint8_t>(stored & 0xFFU));
        bytes.push_back(static_cast<std::uint8_t>((stored >> 8U) & 0xFFU));
    }
    void u32(std::uint32_t value) {
        const std::uint32_t stored = swapped ? swap32(value) : value;
        for (std::uint32_t i = 0U; i < 4U; ++i)
            bytes.push_back(static_cast<std::uint8_t>((stored >> (8U * i)) & 0xFFU));
    }
    void i32(std::int32_t value) {
        u32(static_cast<std::uint32_t>(value));
    }
    void u64(std::uint64_t value) {
        const std::uint64_t stored = swapped ? swap64(value) : value;
        for (std::uint32_t i = 0U; i < 8U; ++i)
            bytes.push_back(static_cast<std::uint8_t>((stored >> (8U * i)) & 0xFFU));
    }
    void name(std::uint32_t index, std::int32_t number = 0) {
        u32(index);
        u32(static_cast<std::uint32_t>(number));
    }
    void ascii(const char* text) {
        const std::size_t length = std::strlen(text);
        i32(static_cast<std::int32_t>(length + 1U));
        bytes.insert(bytes.end(), text, text + length);
        u8(0U);
    }
};

void write_tag(Writer& writer, TestName name, TestName type, std::int32_t size,
               std::uint8_t flags = 0U) {
    writer.name(name);
    /* Modern complete type-name tree: root node with zero inner children. */
    writer.name(type);
    writer.i32(0);
    writer.i32(size);
    writer.u8(flags);
}

void patch_u32(std::vector<std::uint8_t>& out, std::size_t offset, std::uint32_t value, bool be) {
    const std::uint32_t stored = be ? swap32(value) : value;
    for (std::uint32_t i = 0U; i < 4U; ++i)
        out[offset + i] = static_cast<std::uint8_t>((stored >> (8U * i)) & 0xFFU);
}

void patch_u64(std::vector<std::uint8_t>& out, std::size_t offset, std::uint64_t value, bool be) {
    const std::uint64_t stored = be ? swap64(value) : value;
    for (std::uint32_t i = 0U; i < 8U; ++i)
        out[offset + i] = static_cast<std::uint8_t>((stored >> (8U * i)) & 0xFFU);
}

/** Builds one canonical single-export package whose payload is a proven
 * reconstructable tagged stream with four ordinary properties. */
static void build_proof_package(bool be, uint8_t** out_data, size_t* out_size,
                                size_t* out_script_end) {
    Writer stream{be, {}};
    stream.u8(0U);
    write_tag(stream, N_CAPTION, N_STR_PROPERTY, 7);
    stream.i32(3);
    const char text[] = {'H', 'i', '\0'};
    stream.bytes.insert(stream.bytes.end(), text, text + 3);
    write_tag(stream, N_COUNTER, N_INT_PROPERTY, 4);
    stream.i32(7);
    write_tag(stream, N_REFERENCE, N_OBJECT_PROPERTY, 4);
    stream.i32(0);
    stream.name(N_NUMBERS);
    stream.name(N_ARRAY_PROPERTY);
    stream.i32(1);
    stream.name(N_INT_PROPERTY);
    stream.i32(0);
    stream.i32(12);
    stream.u8(0U);
    stream.i32(2);
    stream.i32(11);
    stream.i32(22);
    stream.name(N_NONE);
    *out_script_end = stream.bytes.size();
    Writer payload{be, {}};
    payload.bytes = stream.bytes;
    payload.u32(0U);

    std::vector<std::uint8_t> names_bytes;
    for (std::int32_t i = 0; i < N_COUNT; ++i) {
        Writer nw{be, {}};
        nw.ascii(GNames[i]);
        names_bytes.insert(names_bytes.end(), nw.bytes.begin(), nw.bytes.end());
        names_bytes.insert(names_bytes.end(), 4U, 0U);
    }
    Writer imports{be, {}};
    imports.name(N_CORE);
    imports.name(N_PACKAGE);
    imports.i32(0);
    imports.name(N_CORE);
    imports.name(N_NONE);
    imports.i32(0);
    imports.name(N_CORE);
    imports.name(N_CLASS);
    imports.i32(-1);
    imports.name(N_OBJECT);
    imports.name(N_NONE);
    imports.i32(0);

    std::uint8_t exports[GExportRowSize] = {0};
    {
        std::size_t at = 0U;
        auto put = [&](std::uint32_t value) {
            const std::uint32_t stored = be ? swap32(value) : value;
            for (std::uint32_t i = 0U; i < 4U; ++i)
                exports[at++] = static_cast<std::uint8_t>((stored >> (8U * i)) & 0xFFU);
        };
        auto put64 = [&](std::uint64_t value) {
            const std::uint64_t stored = be ? swap64(value) : value;
            for (std::uint32_t i = 0U; i < 8U; ++i)
                exports[at++] = static_cast<std::uint8_t>((stored >> (8U * i)) & 0xFFU);
        };
        put(static_cast<std::uint32_t>(-2));
        put(0U);
        put(0U);
        put(0U);
        put(N_ASSET);
        put(0U);
        put(0U);
        put64(payload.bytes.size());
        put64(0U); /* patched below */
        for (int i = 0; i < 8; ++i)
            put(0U);
        put(static_cast<std::uint32_t>(-1));
        for (int i = 0; i < 4; ++i)
            put(0U);
        put64(0U);
        put64(*out_script_end);
    }
    (void)exports;
    Writer summary{be, {}};
    summary.u32(GPackageTag);
    summary.i32(-9);
    summary.i32(864);
    summary.i32(522);
    summary.i32(1018);
    summary.i32(0);
    for (int i = 0; i < 20; ++i)
        summary.u8(0U);
    const std::size_t header_size_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    summary.ascii("/Game/Test");
    summary.u32(0U);
    summary.i32(N_COUNT);
    const std::size_t name_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t soft_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0); /* empty LocalizationId */
    summary.i32(0);
    const std::size_t gatherable_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(1);
    const std::size_t export_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(2);
    const std::size_t import_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t cell_export_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t cell_import_offset_pos = summary.bytes.size();
    summary.i32(0);
    const std::size_t metadata_offset_pos = summary.bytes.size();
    summary.i32(0);
    const std::size_t depends_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t soft_ref_offset_pos = summary.bytes.size();
    summary.i32(0);
    const std::size_t searchable_offset_pos = summary.bytes.size();
    summary.i32(0);
    const std::size_t thumbnail_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t ith_offset_pos = summary.bytes.size();
    summary.i32(0);
    for (int i = 0; i < 16; ++i)
        summary.u8(0U);
    summary.i32(1);
    summary.i32(1);
    summary.i32(N_COUNT);
    for (int i = 0; i < 28; ++i)
        summary.u8(0U);
    summary.u32(0U);
    summary.i32(0);
    summary.u32(0x12345678U);
    summary.i32(0);
    const std::size_t registry_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.u64(0U);
    const std::size_t world_tile_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(1);
    summary.i32(101);
    summary.i32(-1);
    const std::size_t preload_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(N_COUNT);
    const std::size_t payload_toc_position = summary.bytes.size();
    summary.u64(0U);
    summary.i32(-1);

    const std::size_t names_offset = summary.bytes.size();
    const std::size_t imports_offset = names_offset + names_bytes.size();
    const std::size_t exports_offset = imports_offset + imports.bytes.size();
    std::vector<std::uint8_t> depends;
    {
        Writer dep{be, {}};
        dep.i32(0);
        depends = dep.bytes;
    }
    const std::size_t depends_offset = exports_offset + GExportRowSize;
    const std::size_t payload_offset = depends_offset + depends.size();
    const std::size_t header_size = payload_offset;

    /* Patch the export SerialOffset now that payload offset is known. */
    {
        const std::uint64_t stored = be ? swap64(payload_offset) : payload_offset;
        for (std::uint32_t i = 0U; i < 8U; ++i)
            exports[36U + i] = static_cast<std::uint8_t>((stored >> (8U * i)) & 0xFFU);
    }
    patch_u32(summary.bytes, header_size_pos, static_cast<std::uint32_t>(header_size), be);
    patch_u32(summary.bytes, name_offset_pos, static_cast<std::uint32_t>(names_offset), be);
    patch_u32(summary.bytes, soft_offset_pos, static_cast<std::uint32_t>(imports_offset), be);
    patch_u32(summary.bytes, gatherable_offset_pos, static_cast<std::uint32_t>(imports_offset), be);
    patch_u32(summary.bytes, export_offset_pos, static_cast<std::uint32_t>(exports_offset), be);
    patch_u32(summary.bytes, import_offset_pos, static_cast<std::uint32_t>(imports_offset), be);
    patch_u32(summary.bytes, metadata_offset_pos, 0U, be);
    patch_u32(summary.bytes, depends_offset_pos, static_cast<std::uint32_t>(depends_offset), be);
    patch_u32(summary.bytes, soft_ref_offset_pos, 0U, be);
    patch_u32(summary.bytes, searchable_offset_pos, 0U, be);
    patch_u32(summary.bytes, thumbnail_offset_pos, 0U, be);
    patch_u32(summary.bytes, ith_offset_pos, 0U, be);
    patch_u32(summary.bytes, registry_offset_pos, 0U, be);
    patch_u32(summary.bytes, world_tile_offset_pos, 0U, be);
    patch_u32(summary.bytes, preload_offset_pos,
              static_cast<std::uint32_t>(depends_offset + depends.size()), be);
    patch_u32(summary.bytes, cell_export_offset_pos, static_cast<std::uint32_t>(depends_offset),
              be);
    patch_u32(summary.bytes, cell_import_offset_pos, static_cast<std::uint32_t>(depends_offset),
              be);

    std::vector<std::uint8_t> out;
    out.insert(out.end(), summary.bytes.begin(), summary.bytes.end());
    out.insert(out.end(), names_bytes.begin(), names_bytes.end());
    out.insert(out.end(), imports.bytes.begin(), imports.bytes.end());
    out.insert(out.end(), exports, exports + GExportRowSize);
    out.insert(out.end(), depends.begin(), depends.end());
    out.insert(out.end(), payload.bytes.begin(), payload.bytes.end());
    const std::size_t trailer_offset = out.size() + 4U;
    patch_u64(out, payload_toc_position, trailer_offset, be);
    Writer tag{be, {}};
    tag.u32(GPackageTag);
    out.insert(out.end(), tag.bytes.begin(), tag.bytes.end());
    Writer trailer{be, {}};
    trailer.u64(0xD1C43B2E80A5F697ULL);
    trailer.u32(2U);
    trailer.u32(28U);
    trailer.u64(0U);
    trailer.i32(0);
    trailer.u64(0x29BFCA045138DE76ULL);
    trailer.u64(48U);
    trailer.u32(GPackageTag);
    out.insert(out.end(), trailer.bytes.begin(), trailer.bytes.end());

    *out_size = out.size();
    *out_data = static_cast<std::uint8_t*>(std::malloc(out.size()));
    if (*out_data != nullptr)
        std::memcpy(*out_data, out.data(), out.size());
}

} // namespace

extern "C" void uasset_test_build_c_abi_acceptance_proof_package(int swapped, uint8_t** out_data,
                                                                 size_t* out_size,
                                                                 size_t* out_script_end) {
    build_proof_package(swapped != 0, out_data, out_size, out_script_end);
}

namespace {

enum ReferenceEditName : std::int32_t {
    R_NONE,
    R_CORE,
    R_PACKAGE,
    R_CLASS,
    R_OBJECT,
    R_ASSET,
    R_TARGET,
    R_HARD,
    R_WEAK,
    R_LAZY,
    R_CLASS_REF,
    R_INTERFACE,
    R_OBJECT_PROPERTY,
    R_WEAK_OBJECT_PROPERTY,
    R_LAZY_OBJECT_PROPERTY,
    R_CLASS_PROPERTY,
    R_INTERFACE_PROPERTY,
    R_COUNT
};

const char* const GReferenceNames[R_COUNT] = {"None",
                                              "/Script/CoreUObject",
                                              "Package",
                                              "Class",
                                              "Object",
                                              "Asset",
                                              "Target",
                                              "Hard",
                                              "Weak",
                                              "Lazy",
                                              "ClassRef",
                                              "Interface",
                                              "ObjectProperty",
                                              "WeakObjectProperty",
                                              "LazyObjectProperty",
                                              "ClassProperty",
                                              "InterfaceProperty"};

constexpr std::uint32_t GReferenceGuidWords[4]{0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEeff00U};

void write_reference_tag(Writer& writer, ReferenceEditName name, ReferenceEditName type,
                         std::int32_t package_index) {
    writer.name(static_cast<std::uint32_t>(name));
    writer.name(static_cast<std::uint32_t>(type));
    writer.i32(0);
    writer.i32(4);
    writer.u8(0U);
    writer.i32(package_index);
}

/** Builds the reference-edit workflow package for the simple public header. */
void build_reference_edit_package(bool be, uint8_t** out_data, size_t* out_size) {
    Writer stream{be, {}};
    stream.u8(0U);
    write_reference_tag(stream, R_HARD, R_OBJECT_PROPERTY, 0);
    write_reference_tag(stream, R_WEAK, R_WEAK_OBJECT_PROPERTY, 0);
    write_reference_tag(stream, R_LAZY, R_LAZY_OBJECT_PROPERTY, 0);
    write_reference_tag(stream, R_CLASS_REF, R_CLASS_PROPERTY, 0);
    write_reference_tag(stream, R_INTERFACE, R_INTERFACE_PROPERTY, 0);
    write_reference_tag(stream, R_HARD, R_OBJECT_PROPERTY, -2); /* import 1 */
    stream.name(R_NONE);
    const std::size_t holder_script_end = stream.bytes.size();
    Writer holder_payload{be, {}};
    holder_payload.bytes = stream.bytes;
    holder_payload.u32(0U);

    Writer target_stream{be, {}};
    target_stream.u8(0U);
    target_stream.name(R_NONE);
    const std::size_t target_script_end = target_stream.bytes.size();
    Writer target_payload{be, {}};
    target_payload.bytes = target_stream.bytes;
    target_payload.u32(1U); /* bHasGuid = true */
    for (const std::uint32_t word : GReferenceGuidWords)
        target_payload.u32(word);

    Writer duplicate_stream{be, {}};
    duplicate_stream.u8(0U);
    duplicate_stream.name(R_NONE);
    const std::size_t duplicate_script_end = duplicate_stream.bytes.size();
    Writer duplicate_payload{be, {}};
    duplicate_payload.bytes = duplicate_stream.bytes;
    duplicate_payload.u32(0U);

    std::vector<std::uint8_t> names_bytes;
    for (std::int32_t index = 0; index < R_COUNT; ++index) {
        Writer name_writer{be, {}};
        name_writer.ascii(GReferenceNames[index]);
        names_bytes.insert(names_bytes.end(), name_writer.bytes.begin(), name_writer.bytes.end());
        names_bytes.insert(names_bytes.end(), 4U, 0U);
    }
    Writer imports{be, {}};
    /* Import 0: /Script/CoreUObject.Package. */
    imports.name(R_CORE);
    imports.name(R_PACKAGE);
    imports.i32(0);
    imports.name(R_CORE);
    imports.name(R_NONE);
    imports.i32(0);
    /* Import 1: Class /Script/CoreUObject.Object, outer -1. */
    imports.name(R_CORE);
    imports.name(R_CLASS);
    imports.i32(-1);
    imports.name(R_OBJECT);
    imports.name(R_NONE);
    imports.i32(0);

    std::vector<std::uint8_t> exports(3U * GExportRowSize, 0U);
    auto fill_export = [&](std::size_t index, std::int32_t object_name, std::uint64_t serial_size,
                           std::uint64_t serial_offset, std::uint64_t script_end) {
        std::size_t at = index * GExportRowSize;
        auto put = [&](std::uint32_t value) {
            const std::uint32_t stored = be ? swap32(value) : value;
            for (std::uint32_t i = 0U; i < 4U; ++i)
                exports[at++] = static_cast<std::uint8_t>((stored >> (8U * i)) & 0xFFU);
        };
        auto put64 = [&](std::uint64_t value) {
            const std::uint64_t stored = be ? swap64(value) : value;
            for (std::uint32_t i = 0U; i < 8U; ++i)
                exports[at++] = static_cast<std::uint8_t>((stored >> (8U * i)) & 0xFFU);
        };
        put(static_cast<std::uint32_t>(-2));
        put(0U);
        put(0U);
        put(0U);
        put(static_cast<std::uint32_t>(object_name));
        put(0U);
        put(0U);
        put64(serial_size);
        put64(serial_offset);
        for (int i = 0; i < 8; ++i)
            put(0U);
        put(static_cast<std::uint32_t>(-1));
        for (int i = 0; i < 4; ++i)
            put(0U);
        put64(0U);
        put64(script_end);
    };

    Writer summary{be, {}};
    summary.u32(GPackageTag);
    summary.i32(-9);
    summary.i32(864);
    summary.i32(522);
    summary.i32(1018);
    summary.i32(0);
    for (int i = 0; i < 20; ++i)
        summary.u8(0U);
    const std::size_t header_size_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    summary.ascii("/Game/Test");
    summary.u32(0U);
    summary.i32(R_COUNT);
    const std::size_t name_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t soft_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    summary.i32(0);
    const std::size_t gatherable_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(3);
    const std::size_t export_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(2);
    const std::size_t import_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t cell_export_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t cell_import_offset_pos = summary.bytes.size();
    summary.i32(0);
    const std::size_t metadata_offset_pos = summary.bytes.size();
    summary.i32(0);
    const std::size_t depends_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t soft_ref_offset_pos = summary.bytes.size();
    summary.i32(0);
    const std::size_t searchable_offset_pos = summary.bytes.size();
    summary.i32(0);
    const std::size_t thumbnail_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t ith_offset_pos = summary.bytes.size();
    summary.i32(0);
    for (int i = 0; i < 16; ++i)
        summary.u8(0U);
    summary.i32(1);
    summary.i32(3);
    summary.i32(R_COUNT);
    for (int i = 0; i < 28; ++i)
        summary.u8(0U);
    summary.u32(0U);
    summary.i32(0);
    summary.u32(0x12345678U);
    summary.i32(0);
    const std::size_t registry_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.u64(0U);
    const std::size_t world_tile_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(1);
    summary.i32(101);
    summary.i32(-1);
    const std::size_t preload_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(R_COUNT);
    const std::size_t payload_toc_position = summary.bytes.size();
    summary.u64(0U);
    summary.i32(-1);

    const std::size_t names_offset = summary.bytes.size();
    const std::size_t imports_offset = names_offset + names_bytes.size();
    const std::size_t exports_offset = imports_offset + imports.bytes.size();
    std::vector<std::uint8_t> depends;
    {
        Writer dep{be, {}};
        dep.i32(0);
        dep.i32(0);
        dep.i32(0);
        depends = dep.bytes;
    }
    const std::size_t depends_offset = exports_offset + exports.size();
    const std::size_t holder_payload_offset = depends_offset + depends.size();
    const std::size_t target_payload_offset = holder_payload_offset + holder_payload.bytes.size();
    const std::size_t duplicate_payload_offset =
        target_payload_offset + target_payload.bytes.size();
    const std::size_t header_size = holder_payload_offset;
    patch_u32(summary.bytes, header_size_pos, static_cast<std::uint32_t>(header_size), be);
    patch_u32(summary.bytes, name_offset_pos, static_cast<std::uint32_t>(names_offset), be);
    patch_u32(summary.bytes, soft_offset_pos, static_cast<std::uint32_t>(imports_offset), be);
    patch_u32(summary.bytes, gatherable_offset_pos, static_cast<std::uint32_t>(imports_offset), be);
    patch_u32(summary.bytes, export_offset_pos, static_cast<std::uint32_t>(exports_offset), be);
    patch_u32(summary.bytes, import_offset_pos, static_cast<std::uint32_t>(imports_offset), be);
    patch_u32(summary.bytes, metadata_offset_pos, 0U, be);
    patch_u32(summary.bytes, depends_offset_pos, static_cast<std::uint32_t>(depends_offset), be);
    patch_u32(summary.bytes, soft_ref_offset_pos, 0U, be);
    patch_u32(summary.bytes, searchable_offset_pos, 0U, be);
    patch_u32(summary.bytes, thumbnail_offset_pos, 0U, be);
    patch_u32(summary.bytes, ith_offset_pos, 0U, be);
    patch_u32(summary.bytes, registry_offset_pos, 0U, be);
    patch_u32(summary.bytes, world_tile_offset_pos, 0U, be);
    patch_u32(summary.bytes, preload_offset_pos,
              static_cast<std::uint32_t>(depends_offset + depends.size()), be);
    patch_u32(summary.bytes, cell_export_offset_pos, static_cast<std::uint32_t>(depends_offset),
              be);
    patch_u32(summary.bytes, cell_import_offset_pos, static_cast<std::uint32_t>(depends_offset),
              be);
    fill_export(0U, R_ASSET, holder_payload.bytes.size(), holder_payload_offset, holder_script_end);
    fill_export(1U, R_TARGET, target_payload.bytes.size(), target_payload_offset,
                target_script_end);
    fill_export(2U, R_ASSET, duplicate_payload.bytes.size(), duplicate_payload_offset,
                duplicate_script_end);

    std::vector<std::uint8_t> out;
    const std::size_t trailer_offset = holder_payload_offset + holder_payload.bytes.size() +
                                       target_payload.bytes.size() +
                                       duplicate_payload.bytes.size() + 4U;
    patch_u64(summary.bytes, payload_toc_position, trailer_offset, be);
    out.insert(out.end(), summary.bytes.begin(), summary.bytes.end());
    out.insert(out.end(), names_bytes.begin(), names_bytes.end());
    out.insert(out.end(), imports.bytes.begin(), imports.bytes.end());
    out.insert(out.end(), exports.begin(), exports.end());
    out.insert(out.end(), depends.begin(), depends.end());
    out.insert(out.end(), holder_payload.bytes.begin(), holder_payload.bytes.end());
    out.insert(out.end(), target_payload.bytes.begin(), target_payload.bytes.end());
    out.insert(out.end(), duplicate_payload.bytes.begin(), duplicate_payload.bytes.end());
    Writer tag{be, {}};
    tag.u32(GPackageTag);
    out.insert(out.end(), tag.bytes.begin(), tag.bytes.end());
    Writer trailer{be, {}};
    trailer.u64(0xD1C43B2E80A5F697ULL);
    trailer.u32(2U);
    trailer.u32(28U);
    trailer.u64(0U);
    trailer.i32(0);
    trailer.u64(0x29BFCA045138DE76ULL);
    trailer.u64(48U);
    trailer.u32(GPackageTag);
    out.insert(out.end(), trailer.bytes.begin(), trailer.bytes.end());
    *out_size = out.size();
    *out_data = static_cast<std::uint8_t*>(std::malloc(out.size()));
    if (*out_data != nullptr)
        std::memcpy(*out_data, out.data(), out.size());
}

} // namespace

extern "C" void uasset_test_build_c_abi_reference_edit_package(int swapped, uint8_t** out_data,
                                                               size_t* out_size) {
    build_reference_edit_package(swapped != 0, out_data, out_size);
}

extern "C" void uasset_test_build_c_abi_acceptance_package(int swapped, uint8_t** out_data,
                                                           size_t* out_size, size_t* out_script_end,
                                                           uint8_t out_opaque[4]) {
    const bool be = swapped != 0;
    Writer stream{be, {}};
    stream.u8(0U); /* standard root class control */
    write_tag(stream, N_CAPTION, N_STR_PROPERTY, 7);
    stream.i32(3);
    const char text[] = {'H', 'i', '\0'};
    stream.bytes.insert(stream.bytes.end(), text, text + 3);
    write_tag(stream, N_COUNTER, N_INT_PROPERTY, 4);
    stream.i32(7);
    write_tag(stream, N_REFERENCE, N_OBJECT_PROPERTY, 4);
    stream.i32(0);
    /* ArrayProperty with one inner IntProperty type node. */
    stream.name(N_NUMBERS);
    stream.name(N_ARRAY_PROPERTY);
    stream.i32(1); /* InnerCount */
    stream.name(N_INT_PROPERTY);
    stream.i32(0);  /* IntProperty has no children */
    stream.i32(12); /* Size */
    stream.u8(0U);  /* Flags */
    stream.i32(2);  /* array count */
    stream.i32(11);
    stream.i32(22);
    stream.name(N_NONE);
    const std::size_t script_end = stream.bytes.size();
    *out_script_end = script_end;

    const std::uint8_t opaque[4] = {0x11U, 0x22U, 0x33U, 0x44U};
    std::memcpy(out_opaque, opaque, 4U);
    Writer payload{be, {}};
    payload.bytes.insert(payload.bytes.end(), stream.bytes.begin(), stream.bytes.end());
    payload.u32(0U); /* bHasGuid = false lazy UObject marker */

    /* Export 2: a proved UObject whose single IntProperty carries the four
       preserved opaque bytes 11 22 33 44 (value offset 26). */
    Writer unrelated_stream{be, {}};
    unrelated_stream.u8(0U); /* root class control */
    write_tag(unrelated_stream, N_EXTRA, N_INT_PROPERTY, 4);
    const std::uint8_t unrelated[4] = {0x11U, 0x22U, 0x33U, 0x44U};
    unrelated_stream.bytes.insert(unrelated_stream.bytes.end(), unrelated, unrelated + 4U);
    unrelated_stream.name(N_NONE);
    const std::size_t unrelated_script_end = unrelated_stream.bytes.size();
    Writer unrelated_payload{be, {}};
    unrelated_payload.bytes.insert(unrelated_payload.bytes.end(), unrelated_stream.bytes.begin(),
                                   unrelated_stream.bytes.end());
    unrelated_payload.u32(0U); /* bHasGuid = false lazy UObject marker */
    (void)unrelated_script_end;
    std::vector<std::uint8_t> names_bytes;
    for (std::int32_t i = 0; i < N_COUNT; ++i) {
        Writer name_writer{be, {}};
        name_writer.ascii(GNames[i]);
        names_bytes.insert(names_bytes.end(), name_writer.bytes.begin(), name_writer.bytes.end());
        names_bytes.insert(names_bytes.end(), 4U, 0U);
    }
    Writer imports{be, {}};
    /* Import 0: /Script/CoreUObject.Package (class of Package objects). */
    imports.name(N_CORE);
    imports.name(N_PACKAGE);
    imports.i32(0);
    imports.name(N_CORE);
    imports.name(N_NONE);
    imports.i32(0);
    /* Import 1: Class /Script/CoreUObject.Object, outer -1. */
    imports.name(N_CORE);
    imports.name(N_CLASS);
    imports.i32(-1);
    imports.name(N_OBJECT);
    imports.name(N_NONE);
    imports.i32(0);

    /* Export 1: separate stream holding a single BoolProperty. */
    Writer bool_stream{be, {}};
    bool_stream.u8(0U);                                           /* standard root class control */
    write_tag(bool_stream, N_ENABLED, N_BOOL_PROPERTY, 0, 0x10U); /* BoolTrue */
    /* Native Guid stock core struct: StructProperty -> Guid -> /Script/CoreUObject. */
    bool_stream.name(N_ID);
    bool_stream.name(N_STRUCT_PROPERTY);
    bool_stream.i32(1); /* inner Guid */
    bool_stream.name(N_GUID);
    bool_stream.i32(1); /* inner owner */
    bool_stream.name(N_CORE);
    bool_stream.i32(0);
    bool_stream.i32(16);
    bool_stream.u8(0x08U); /* BinaryOrNativeSerialize */
    for (std::uint32_t word = 0U; word < 4U; ++word)
        bool_stream.u32(0x01020304U + word);
    bool_stream.name(N_NONE);
    const std::size_t bool_script_end = bool_stream.bytes.size();
    Writer bool_payload{be, {}};
    bool_payload.bytes.insert(bool_payload.bytes.end(), bool_stream.bytes.begin(),
                              bool_stream.bytes.end());
    bool_payload.u32(0U); /* bHasGuid = false lazy UObject marker */

    std::vector<std::uint8_t> exports(3U * GExportRowSize, 0U);
    auto fill_export = [&](std::size_t index, std::int32_t object_name, std::uint64_t serial_size,
                           std::uint64_t serial_offset, std::uint64_t script_start,
                           std::uint64_t script_end_value) {
        std::size_t at = index * GExportRowSize;
        auto put = [&](std::uint32_t value) {
            const std::uint32_t stored = be ? swap32(value) : value;
            for (std::uint32_t i = 0U; i < 4U; ++i)
                exports[at++] = static_cast<std::uint8_t>((stored >> (8U * i)) & 0xFFU);
        };
        auto put64 = [&](std::uint64_t value) {
            const std::uint64_t stored = be ? swap64(value) : value;
            for (std::uint32_t i = 0U; i < 8U; ++i)
                exports[at++] = static_cast<std::uint8_t>((stored >> (8U * i)) & 0xFFU);
        };
        put(static_cast<std::uint32_t>(-2)); /* ClassIndex */
        put(0U);
        put(0U);
        put(0U); /* Super, Template, Outer */
        put(static_cast<std::uint32_t>(object_name));
        put(0U); /* ObjectName */
        put(0U); /* ObjectFlags */
        put64(serial_size);
        put64(serial_offset);
        for (int i = 0; i < 8; ++i)
            put(0U);                         /* bools, flags, dependency counts */
        put(static_cast<std::uint32_t>(-1)); /* FirstExportDependency */
        for (int i = 0; i < 4; ++i)
            put(0U); /* dependency counts */
        put64(script_start);
        put64(script_end_value);
    };

    const bool summary_be = be;
    Writer summary{summary_be, {}};
    summary.u32(GPackageTag); /* Writer emits swapped magic when summary_be is true */
    summary.i32(-9);
    summary.i32(864);
    summary.i32(522);
    summary.i32(1018);
    summary.i32(0);
    for (int i = 0; i < 20; ++i)
        summary.u8(0U);
    const std::size_t header_size_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0); /* CustomVersions.Count */
    summary.ascii("/Game/Test");
    summary.u32(0U); /* package flags: stock editor layout */
    summary.i32(N_COUNT);
    const std::size_t name_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t soft_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0); /* empty LocalizationId */
    summary.i32(0);
    const std::size_t gatherable_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(3);
    const std::size_t export_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(2);
    const std::size_t import_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t cell_export_offset_pos = summary.bytes.size();
    summary.i32(0); /* CellExportCount, CellExportOffset */
    summary.i32(0);
    const std::size_t cell_import_offset_pos = summary.bytes.size();
    summary.i32(0); /* CellImportCount, CellImportOffset */
    const std::size_t metadata_offset_pos = summary.bytes.size();
    summary.i32(0);
    const std::size_t depends_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t soft_ref_offset_pos = summary.bytes.size();
    summary.i32(0);
    const std::size_t searchable_offset_pos = summary.bytes.size();
    summary.i32(0);
    const std::size_t thumbnail_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(0);
    const std::size_t ith_offset_pos = summary.bytes.size();
    summary.i32(0);
    for (int i = 0; i < 16; ++i)
        summary.u8(0U); /* PersistentGuid */
    summary.i32(1);     /* GenerationCount */
    summary.i32(2);
    summary.i32(N_COUNT);
    for (int i = 0; i < 28; ++i)
        summary.u8(0U); /* two empty engine versions */
    summary.u32(0U);
    summary.i32(0);           /* compression flags, chunks */
    summary.u32(0x12345678U); /* PackageSource */
    summary.i32(0);           /* AdditionalPackagesToCook */
    const std::size_t registry_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.u64(0U); /* BulkDataStartOffset */
    const std::size_t world_tile_offset_pos = summary.bytes.size();
    summary.i32(0);
    summary.i32(1);
    summary.i32(101); /* ChunkIDs */
    summary.i32(-1);
    const std::size_t preload_offset_pos = summary.bytes.size();
    summary.i32(0);       /* absent preload dependencies */
    summary.i32(N_COUNT); /* NamesReferencedFromExportDataCount */
    const std::size_t payload_toc_position = summary.bytes.size();
    summary.u64(0U);
    summary.i32(-1); /* DataResourceOffset */

    const std::size_t names_offset = summary.bytes.size();
    const std::size_t imports_offset = names_offset + names_bytes.size();
    const std::size_t exports_offset = imports_offset + imports.bytes.size();
    /* Depends map: one empty dependency list per export, placed before payloads. */
    std::vector<std::uint8_t> depends;
    {
        Writer dep{summary_be, {}};
        dep.i32(0);
        dep.i32(0);
        dep.i32(0);
        depends = dep.bytes;
    }
    const std::size_t depends_offset = exports_offset + exports.size();
    /* Export order matches file order: 0 bool/guid, 1 opaque int, 2 editable
       main stream last so growth never relocates earlier exports. */
    const std::size_t payload1_offset = depends_offset + depends.size();
    const std::size_t payload2_offset = payload1_offset + bool_payload.bytes.size();
    const std::size_t payload0_offset = payload2_offset + unrelated_payload.bytes.size();
    const std::size_t final_header_size = payload1_offset;

    std::vector<std::uint8_t> out;
    out.reserve(final_header_size + 4U);
    patch_u32(summary.bytes, header_size_pos, static_cast<std::uint32_t>(final_header_size),
              summary_be);
    patch_u32(summary.bytes, name_offset_pos, static_cast<std::uint32_t>(names_offset), summary_be);
    patch_u32(summary.bytes, soft_offset_pos, static_cast<std::uint32_t>(imports_offset),
              summary_be);
    patch_u32(summary.bytes, gatherable_offset_pos, static_cast<std::uint32_t>(imports_offset),
              summary_be);
    patch_u32(summary.bytes, export_offset_pos, static_cast<std::uint32_t>(exports_offset),
              summary_be);
    patch_u32(summary.bytes, import_offset_pos, static_cast<std::uint32_t>(imports_offset),
              summary_be);
    patch_u32(summary.bytes, metadata_offset_pos, 0U, summary_be);
    patch_u32(summary.bytes, depends_offset_pos, static_cast<std::uint32_t>(depends_offset),
              summary_be);
    patch_u32(summary.bytes, soft_ref_offset_pos, 0U, summary_be);
    patch_u32(summary.bytes, searchable_offset_pos, 0U, summary_be);
    patch_u32(summary.bytes, thumbnail_offset_pos, 0U, summary_be);
    patch_u32(summary.bytes, ith_offset_pos, 0U, summary_be);
    patch_u32(summary.bytes, registry_offset_pos, 0U, summary_be);
    patch_u32(summary.bytes, world_tile_offset_pos, 0U, summary_be);
    patch_u32(summary.bytes, preload_offset_pos,
              static_cast<std::uint32_t>(depends_offset + depends.size()), summary_be);
    patch_u32(summary.bytes, cell_export_offset_pos,
              static_cast<std::uint32_t>(exports_offset + exports.size()), summary_be);
    patch_u32(summary.bytes, cell_import_offset_pos,
              static_cast<std::uint32_t>(exports_offset + exports.size()), summary_be);
    fill_export(0U, N_ASSET, bool_payload.bytes.size(), payload1_offset, 0U, bool_script_end);
    fill_export(1U, N_EXTRA, unrelated_payload.bytes.size(), payload2_offset, 0U,
                unrelated_script_end);
    fill_export(2U, N_ASSET, payload.bytes.size(), payload0_offset, 0U, script_end);
    out.insert(out.end(), summary.bytes.begin(), summary.bytes.end());
    out.insert(out.end(), names_bytes.begin(), names_bytes.end());
    out.insert(out.end(), imports.bytes.begin(), imports.bytes.end());
    out.insert(out.end(), exports.begin(), exports.end());
    out.insert(out.end(), depends.begin(), depends.end());
    out.insert(out.end(), bool_payload.bytes.begin(), bool_payload.bytes.end());
    out.insert(out.end(), unrelated_payload.bytes.begin(), unrelated_payload.bytes.end());
    out.insert(out.end(), payload.bytes.begin(), payload.bytes.end());
    /* Trailer follows the package end tag. */
    const std::size_t trailer_offset_final = out.size() + 4U;
    patch_u64(out, payload_toc_position, trailer_offset_final, summary_be);
    Writer tag{be, {}};
    tag.u32(GPackageTag);
    out.insert(out.end(), tag.bytes.begin(), tag.bytes.end());

    /* Empty package trailer v2 in the package's byte order. */
    Writer trailer{be, {}};
    trailer.u64(0xD1C43B2E80A5F697ULL);
    trailer.u32(2U);
    trailer.u32(28U);
    trailer.u64(0U);
    trailer.i32(0);
    trailer.u64(0x29BFCA045138DE76ULL);
    trailer.u64(48U);
    trailer.u32(GPackageTag);
    out.insert(out.end(), trailer.bytes.begin(), trailer.bytes.end());
    *out_size = out.size();
    *out_data = static_cast<std::uint8_t*>(std::malloc(out.size()));
    if (*out_data != nullptr)
        std::memcpy(*out_data, out.data(), out.size());
}
