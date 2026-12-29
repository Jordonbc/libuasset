// SPDX-License-Identifier: MPL-2.0

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using libuasset::ArchiveMode;
using libuasset::ArchiveReferenceResolver;
using libuasset::BinaryReader;
using libuasset::BinaryWriter;
using libuasset::BoundedCountOptions;
using libuasset::BoundedCountWording;
using libuasset::CustomVersionContainer;
using libuasset::Diagnostics;
using libuasset::EngineVersion;
using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::FAnsiString;
using libuasset::FString;
using libuasset::FUtf8String;
using libuasset::Guid;
using libuasset::LoadArchive;
using libuasset::NameRef;
using libuasset::PackageFileVersion;
using libuasset::ParseLimits;
using libuasset::SaveArchive;
using libuasset::SerializationArchive;
using libuasset::SerializationContext;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::VersionView;

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

std::vector<std::uint8_t> make_bytes(std::initializer_list<unsigned int> values) {
    std::vector<std::uint8_t> out;
    out.reserve(values.size());
    for (unsigned int value : values) {
        out.push_back(static_cast<std::uint8_t>(value));
    }
    return out;
}

void check_same_error(const Error& left, const Error& right) {
    CHECK(left.category == right.category);
    CHECK(left.message == right.message);
    CHECK(left.section == right.section);
    CHECK(left.offset == right.offset);
    CHECK(left.has_offset == right.has_offset);
}

FString make_wide_fstring(char16_t unit) {
    FString value;
    value.encoding = FString::Encoding::utf16;
    value.encoded_as_zero_length = false;
    value.utf16.push_back(unit);
    return value;
}

struct TestElement {
    std::int32_t value = 0;

    template <typename Archive> Status serialize(this auto&& self, Archive& archive) {
        return archive.i32(self.value);
    }
};

struct VersionedRecord {
    std::int32_t id = 0;
    std::int32_t gated = 0;
    bool loaded = false;

    template <typename Archive> Status serialize(this auto&& self, Archive& archive) {
        const Status id_status = archive.i32(self.id);
        if (!id_status) {
            return id_status;
        }
        if constexpr (Archive::is_loading) {
            self.loaded = true;
            if (archive.ue5_at_least(libuasset::ue5_version::kTrackObjectExportIsInherited)) {
                return archive.i32(self.gated);
            }
            return {};
        } else {
            if (archive.ue5_at_least(libuasset::ue5_version::kTrackObjectExportIsInherited)) {
                return archive.i32(self.gated);
            }
            return {};
        }
    }
};

void test_context_versions_and_limits() {
    {
        SerializationContext context;
        CHECK(!context.has_versions());
        CHECK(context.file_versions() == nullptr);
        CHECK(!context.ue4_at_least(0));
        CHECK(!context.ue5_at_least(0));
        CHECK(!context.custom_version(libuasset::kEditorObjectVersionKey).has_value());
        CHECK(!context.custom_at_least(libuasset::kEditorObjectVersionKey, 0));
        CHECK(context.limits().max_string_characters == ParseLimits{}.max_string_characters);
        CHECK(context.diagnostics() == nullptr);
        CHECK(context.references() == nullptr);
    }
    {
        PackageFileVersion versions;
        versions.ue4 = 500;
        versions.ue5 = 1000;
        ParseLimits limits;
        limits.max_string_characters = 123;
        Diagnostics diagnostics;
        SerializationContext context(versions, limits, &diagnostics);
        CHECK(context.has_versions());
        CHECK(context.file_versions() != nullptr);
        if (context.file_versions() != nullptr) {
            CHECK(context.file_versions()->ue4 == 500);
            CHECK(context.file_versions()->ue5 == 1000);
        }
        CHECK(context.ue4_at_least(500));
        CHECK(!context.ue4_at_least(501));
        CHECK(context.ue5_at_least(1000));
        CHECK(!context.ue5_at_least(1001));
        CHECK(!context.custom_version(libuasset::kEditorObjectVersionKey).has_value());
        CHECK(!context.custom_at_least(libuasset::kEditorObjectVersionKey,
                                       std::numeric_limits<std::int32_t>::min()));
        CHECK(context.limits().max_string_characters == 123U);
        CHECK(context.diagnostics() == &diagnostics);
    }
    {
        PackageFileVersion versions;
        versions.ue4 = 522;
        versions.ue5 = 1018;
        CustomVersionContainer custom;
        custom.set(libuasset::kEditorObjectVersionKey, 5);
        VersionView view(versions, custom);
        ParseLimits limits;
        limits.max_container_elements = 7;
        Diagnostics diagnostics;
        SerializationContext context(view, limits, &diagnostics);
        const std::optional<std::int32_t> present =
            context.custom_version(libuasset::kEditorObjectVersionKey);
        CHECK(present.has_value());
        if (present.has_value()) {
            CHECK(*present == 5);
        }
        CHECK(!context.custom_version(libuasset::kReleaseObjectVersionKey).has_value());
        CHECK(context.custom_at_least(libuasset::kEditorObjectVersionKey, 5));
        CHECK(!context.custom_at_least(libuasset::kEditorObjectVersionKey, 6));
        CHECK(!context.custom_at_least(libuasset::kReleaseObjectVersionKey, -100));
        CHECK(context.limits().max_container_elements == 7U);
        CHECK(context.diagnostics() == &diagnostics);
    }
    {
        PackageFileVersion versions;
        versions.ue4 = 400;
        CustomVersionContainer custom;
        custom.set(libuasset::kReleaseObjectVersionKey, 21);
        ArchiveReferenceResolver resolver;
        Diagnostics diagnostics;
        SerializationContext context(versions, custom, ParseLimits{}, &diagnostics);
        CHECK(context.file_versions() != nullptr);
        CHECK(context.custom_version(libuasset::kReleaseObjectVersionKey) == 21);
        CHECK(context.custom_at_least(libuasset::kReleaseObjectVersionKey, 21));
        CHECK(!context.custom_at_least(libuasset::kReleaseObjectVersionKey, 22));
        ParseLimits limits;
        limits.max_name_characters = 9;
        context.set_limits(limits);
        CHECK(context.limits().max_name_characters == 9U);
        CHECK(context.diagnostics() == &diagnostics);
        context.set_references(&resolver);
        CHECK(context.references() == &resolver);
        SerializationContext copy = context;
        CHECK(copy.diagnostics() == &diagnostics);
        CHECK(copy.references() == &resolver);
        CHECK(copy.has_versions());
        CHECK(copy.custom_version(libuasset::kReleaseObjectVersionKey) == 21);
    }
}

template <bool Swapped> void test_primitives_roundtrip() {
    const Guid guid{0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
    const NameRef reference{5, 2};
    const FString ansi = FString::from_ascii("Hi");
    const FString wide = make_wide_fstring(static_cast<char16_t>(0x00E9U));
    EngineVersion engine;
    engine.major = 5;
    engine.minor = 9;
    engine.patch = 1;
    engine.changelist = 0x8000002AU;
    engine.branch = FString::from_ascii("Main");
    const FUtf8String utf8{"Utf8"};
    const FAnsiString ansi_compact{"Ansi"};

    BinaryWriter writer(Swapped);
    SaveArchive save(writer, SerializationContext{});
    CHECK(save.mode == ArchiveMode::save);
    CHECK(save.is_saving);
    CHECK(!save.is_loading);
    CHECK(save.position() == 0U);
    CHECK(save.u8(0x12U).has_value());
    CHECK(save.i8(-3).has_value());
    CHECK(save.u16(0x1234U).has_value());
    CHECK(save.i16(-1234).has_value());
    CHECK(save.u32(0x11223344U).has_value());
    CHECK(save.i32(-123456).has_value());
    CHECK(save.u64(0x0102030405060708ULL).has_value());
    CHECK(save.i64(-0x0102030405060708LL).has_value());
    CHECK(save.f32(1.5F).has_value());
    CHECK(save.f64(-2.0).has_value());
    CHECK(save.bool8(true).has_value());
    CHECK(save.bool32(false).has_value());
    CHECK(save.guid(guid).has_value());
    CHECK(save.name_ref(reference).has_value());
    CHECK(save.fstring(ansi).has_value());
    CHECK(save.fstring(wide).has_value());
    CHECK(save.compact_bytes(std::string_view("Raw")).has_value());
    CHECK(save.utf8_string(utf8).has_value());
    CHECK(save.ansi_string(ansi_compact).has_value());
    CHECK(save.engine_version(engine).has_value());
    CHECK(save.packed_u32(300U).has_value());
    CHECK(save.packed_u64(0x100000000ULL).has_value());
    CHECK(save.position() == writer.size());
    CHECK(save.byte_swapped() == Swapped);

    BinaryWriter expected(Swapped);
    expected.write_u8(0x12U);
    expected.write_i8(-3);
    expected.write_u16(0x1234U);
    expected.write_i16(-1234);
    expected.write_u32(0x11223344U);
    expected.write_i32(-123456);
    expected.write_u64(0x0102030405060708ULL);
    expected.write_i64(-0x0102030405060708LL);
    expected.write_f32(1.5F);
    expected.write_f64(-2.0);
    expected.write_bool8(true);
    expected.write_bool32(false);
    expected.write_guid(guid);
    expected.write_name_ref(reference);
    CHECK(expected.write_fstring(ansi).has_value());
    CHECK(expected.write_fstring(wide).has_value());
    CHECK(expected.write_compact_bytes("Raw").has_value());
    CHECK(expected.write_utf8_string(utf8).has_value());
    CHECK(expected.write_ansi_string(ansi_compact).has_value());
    expected.write_engine_version(engine);
    expected.write_packed_u32(300U);
    expected.write_packed_u64(0x100000000ULL);
    CHECK(writer.bytes() == expected.bytes());

    BinaryReader reader(writer.bytes(), Swapped);
    LoadArchive load(reader, SerializationContext{});
    CHECK(load.mode == ArchiveMode::load);
    CHECK(load.is_loading);
    CHECK(!load.is_saving);
    CHECK(load.position() == 0U);
    CHECK(load.remaining() == writer.size());
    std::uint8_t u8_value = 0;
    std::int8_t i8_value = 0;
    std::uint16_t u16_value = 0;
    std::int16_t i16_value = 0;
    std::uint32_t u32_value = 0;
    std::int32_t i32_value = 0;
    std::uint64_t u64_value = 0;
    std::int64_t i64_value = 0;
    float f32_value = 0.0F;
    double f64_value = 0.0;
    bool bool8_value = false;
    bool bool32_value = true;
    Guid guid_value;
    NameRef ref_value;
    FString ansi_value;
    FString wide_value;
    std::string compact_value;
    FUtf8String utf8_value;
    FAnsiString ansi_compact_value;
    EngineVersion engine_value;
    std::uint32_t packed_u32_value = 0;
    std::uint64_t packed_u64_value = 0;
    CHECK(load.u8(u8_value).has_value());
    CHECK(load.i8(i8_value).has_value());
    CHECK(load.u16(u16_value).has_value());
    CHECK(load.i16(i16_value).has_value());
    CHECK(load.u32(u32_value).has_value());
    CHECK(load.i32(i32_value).has_value());
    CHECK(load.u64(u64_value).has_value());
    CHECK(load.i64(i64_value).has_value());
    CHECK(load.f32(f32_value).has_value());
    CHECK(load.f64(f64_value).has_value());
    CHECK(load.bool8(bool8_value).has_value());
    CHECK(load.bool32(bool32_value).has_value());
    CHECK(load.guid(guid_value).has_value());
    CHECK(load.name_ref(ref_value).has_value());
    CHECK(load.fstring(ansi_value).has_value());
    CHECK(load.fstring(wide_value).has_value());
    CHECK(load.compact_bytes(compact_value).has_value());
    CHECK(load.utf8_string(utf8_value).has_value());
    CHECK(load.ansi_string(ansi_compact_value).has_value());
    CHECK(load.engine_version(engine_value).has_value());
    CHECK(load.packed_u32(packed_u32_value).has_value());
    CHECK(load.packed_u64(packed_u64_value).has_value());
    CHECK(u8_value == 0x12U);
    CHECK(i8_value == -3);
    CHECK(u16_value == 0x1234U);
    CHECK(i16_value == -1234);
    CHECK(u32_value == 0x11223344U);
    CHECK(i32_value == -123456);
    CHECK(u64_value == 0x0102030405060708ULL);
    CHECK(i64_value == -0x0102030405060708LL);
    CHECK(f32_value == 1.5F);
    CHECK(f64_value == -2.0);
    CHECK(bool8_value);
    CHECK(!bool32_value);
    CHECK(guid_value == guid);
    CHECK(ref_value == reference);
    CHECK(ansi_value == ansi);
    CHECK(wide_value == wide);
    CHECK(compact_value == "Raw");
    CHECK(utf8_value == utf8);
    CHECK(ansi_compact_value == ansi_compact);
    CHECK(engine_value == engine);
    CHECK(packed_u32_value == 300U);
    CHECK(packed_u64_value == 0x100000000ULL);
    CHECK(load.remaining() == 0U);
    CHECK(load.position() == writer.size());
    CHECK(load.byte_swapped() == Swapped);
}

void test_primitives_exact_bytes() {
    {
        BinaryWriter writer;
        SaveArchive save(writer, SerializationContext{});
        CHECK(save.u16(0x1234U).has_value());
        CHECK(save.u32(0x11223344U).has_value());
        CHECK(save.packed_u32(300U).has_value());
        CHECK(writer.bytes() == make_bytes({0x34, 0x12, 0x44, 0x33, 0x22, 0x11, 0x59, 0x04}));
    }
    {
        BinaryWriter writer(true);
        SaveArchive save(writer, SerializationContext{});
        CHECK(save.u16(0x1234U).has_value());
        CHECK(save.u32(0x11223344U).has_value());
        CHECK(save.packed_u32(300U).has_value());
        CHECK(writer.bytes() == make_bytes({0x12, 0x34, 0x11, 0x22, 0x33, 0x44, 0x59, 0x04}));
    }
    test_primitives_roundtrip<false>();
    test_primitives_roundtrip<true>();
}

void test_mode_and_type_value_dispatch() {
    static_assert(LoadArchive::mode == ArchiveMode::load);
    static_assert(LoadArchive::is_loading);
    static_assert(!LoadArchive::is_saving);
    static_assert(SaveArchive::mode == ArchiveMode::save);
    static_assert(SaveArchive::is_saving);
    static_assert(!SaveArchive::is_loading);
    static_assert(SerializationArchive<LoadArchive>);
    static_assert(SerializationArchive<SaveArchive>);
    static_assert(!std::is_copy_constructible_v<LoadArchive>);
    static_assert(!std::is_copy_assignable_v<LoadArchive>);
    static_assert(std::is_move_constructible_v<LoadArchive>);
    static_assert(std::is_move_assignable_v<LoadArchive>);
    static_assert(!std::is_copy_constructible_v<SaveArchive>);
    static_assert(!std::is_copy_assignable_v<SaveArchive>);
    static_assert(std::is_move_constructible_v<SaveArchive>);
    static_assert(std::is_move_assignable_v<SaveArchive>);

    PackageFileVersion gated_versions;
    gated_versions.ue5 = libuasset::ue5_version::kTrackObjectExportIsInherited;
    PackageFileVersion legacy_versions;
    legacy_versions.ue5 = 1000;
    {
        BinaryWriter writer;
        const VersionedRecord source{7, 9, false};
        SaveArchive save(writer, SerializationContext(gated_versions));
        const Status status = save.value(source);
        CHECK(status.has_value());
        CHECK(!source.loaded);
        BinaryReader reader(writer.bytes());
        LoadArchive load(reader, SerializationContext(gated_versions));
        VersionedRecord target;
        CHECK(load.value(target).has_value());
        CHECK(target.id == 7);
        CHECK(target.gated == 9);
        CHECK(target.loaded);
        CHECK(load.remaining() == 0U);
    }
    {
        BinaryWriter writer;
        const VersionedRecord source{7, 9, false};
        SaveArchive save(writer, SerializationContext(legacy_versions));
        CHECK(save.value(source).has_value());
        CHECK(writer.bytes().size() == 4U);
        BinaryReader reader(writer.bytes());
        LoadArchive load(reader, SerializationContext(legacy_versions));
        VersionedRecord target;
        CHECK(load.value(target).has_value());
        CHECK(target.id == 7);
        CHECK(target.gated == 0);
        CHECK(target.loaded);
        CHECK(load.remaining() == 0U);
    }
    {
        BinaryWriter writer;
        SaveArchive save(writer, SerializationContext(gated_versions));
        const TestElement element{42};
        CHECK(save.value(element).has_value());
        BinaryReader reader(writer.bytes());
        LoadArchive load(reader, SerializationContext(gated_versions));
        TestElement read;
        CHECK(load.value(read).has_value());
        CHECK(read.value == 42);
    }
}

void test_position_seek_skip_and_subarchive() {
    {
        const std::vector<std::uint8_t> data = make_bytes({1, 2, 3, 4, 5, 6, 7, 8});
        BinaryReader reader(data);
        LoadArchive load(reader, SerializationContext{});
        CHECK(load.position() == 0U);
        CHECK(load.remaining() == 8U);
        std::uint8_t first = 0;
        CHECK(load.u8(first).has_value());
        CHECK(first == 1U);
        CHECK(load.position() == 1U);
        CHECK(load.remaining() == 7U);
        CHECK(load.seek(4).has_value());
        CHECK(load.position() == 4U);
        CHECK(load.skip(1).has_value());
        CHECK(load.position() == 5U);
        std::span<const std::uint8_t> span;
        CHECK(load.bytes(span, 2).has_value());
        CHECK(span.size() == 2U);
        if (span.size() == 2U) {
            CHECK(span[0] == 6U);
            CHECK(span[1] == 7U);
        }
        CHECK(load.remaining() == 1U);
        CHECK(!load.skip(2).has_value());
        CHECK(!load.seek(9).has_value());
        CHECK(load.position() == 7U);
        CHECK(!load.bytes(span, 2).has_value());
        CHECK(load.position() == 7U);
    }
    {
        PackageFileVersion versions;
        versions.ue4 = 522;
        CustomVersionContainer custom;
        custom.set(libuasset::kEditorObjectVersionKey, 3);
        Diagnostics diagnostics;
        ArchiveReferenceResolver resolver;
        SerializationContext context(versions, custom, ParseLimits{}, &diagnostics);
        context.set_references(&resolver);
        const std::vector<std::uint8_t> data =
            make_bytes({0x10, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0xAA});
        BinaryReader reader(data);
        LoadArchive parent(reader, context);
        std::uint8_t prefix = 0;
        CHECK(parent.u8(prefix).has_value());
        CHECK(prefix == 0x10U);
        ValueResult<LoadArchive> sub = parent.subarchive(8U);
        CHECK(sub.has_value());
        if (sub.has_value()) {
            CHECK(parent.position() == 9U);
            CHECK(parent.remaining() == 1U);
            CHECK(sub->position() == 0U);
            CHECK(sub->remaining() == 8U);
            CHECK(sub->has_versions());
            CHECK(sub->ue4_at_least(522));
            CHECK(sub->custom_version(libuasset::kEditorObjectVersionKey) == 3);
            CHECK(sub->context().custom_version(libuasset::kEditorObjectVersionKey) == 3);
            CHECK(sub->diagnostics() == &diagnostics);
            CHECK(sub->references() == &resolver);
            ValueResult<LoadArchive> nested = sub->subarchive(4U);
            CHECK(nested.has_value());
            if (nested.has_value()) {
                CHECK(sub->position() == 4U);
                CHECK(sub->remaining() == 4U);
                CHECK(nested->position() == 0U);
                CHECK(nested->remaining() == 4U);
                std::int32_t first = 0;
                std::int32_t second = 0;
                CHECK(nested->i32(first).has_value());
                CHECK(first == 1);
                CHECK(nested->remaining() == 0U);
                CHECK(sub->i32(second).has_value());
                CHECK(second == 2);
                CHECK(sub->remaining() == 0U);
            }
            CHECK(!sub->seek(9).has_value());
        }
        ValueResult<LoadArchive> truncated = parent.subarchive(2U);
        CHECK(!truncated.has_value());
        if (!truncated.has_value()) {
            CHECK(truncated.error().category == ErrorCategory::malformed_structure);
            CHECK(truncated.error().section == "binary-reader");
        }
        CHECK(parent.position() == 9U);
    }
    {
        const std::vector<std::uint8_t> data =
            make_bytes({0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02});
        BinaryReader reader(data, true);
        LoadArchive parent(reader, SerializationContext{});
        ValueResult<LoadArchive> sub = parent.subarchive(4U);
        CHECK(sub.has_value());
        if (sub.has_value()) {
            CHECK(sub->byte_swapped());
            std::int32_t value = 0;
            CHECK(sub->i32(value).has_value());
            CHECK(value == 1);
        }
        CHECK(parent.position() == 4U);
        std::int32_t second = 0;
        CHECK(parent.i32(second).has_value());
        CHECK(second == 2);
    }
}

void test_bounded_count() {
    {
        BinaryWriter source;
        source.write_i32(2);
        source.write_i32(11);
        source.write_i32(22);
        BinaryReader reader(source.bytes());
        LoadArchive load(reader, SerializationContext{});
        std::int32_t count = 0;
        CHECK(load.bounded_count(count, 4U, 10U, "test.section").has_value());
        CHECK(count == 2);
        CHECK(load.remaining() == 8U);
    }
    {
        BinaryWriter source;
        source.write_i32(-1);
        {
            BinaryReader reader(source.bytes());
            LoadArchive load(reader, SerializationContext{});
            std::int32_t count = 0;
            const Status status = load.bounded_count(count, 0U, 10U, "test.section");
            CHECK(!status.has_value());
            if (!status.has_value()) {
                CHECK(status.error().category == ErrorCategory::malformed_structure);
                CHECK(status.error().message == "Negative collection count in test.section");
                CHECK(status.error().section == "test.section");
                CHECK(status.error().offset == 0U);
                CHECK(status.error().has_offset);
            }
        }
        {
            BinaryReader reader(source.bytes());
            LoadArchive load(reader, SerializationContext{});
            std::int32_t count = 0;
            const Status status =
                load.bounded_count(count, 0U, 10U, "test.section", BoundedCountWording::array);
            CHECK(!status.has_value());
            if (!status.has_value()) {
                CHECK(status.error().message == "Negative array count in test.section");
            }
        }
        {
            BinaryReader reader(source.bytes());
            LoadArchive load(reader, SerializationContext{});
            BoundedCountOptions options;
            options.max_entries = 10U;
            options.section = "test.section";
            options.label = "widget";
            std::int32_t count = 0;
            const Status status = load.bounded_count(count, options);
            CHECK(!status.has_value());
            if (!status.has_value()) {
                CHECK(status.error().message == "Negative widget count in test.section");
            }
        }
    }
    {
        BinaryWriter source;
        source.write_i32(11);
        {
            BinaryReader reader(source.bytes());
            LoadArchive load(reader, SerializationContext{});
            std::int32_t count = 0;
            const Status status = load.bounded_count(count, 0U, 10U, "test.section");
            CHECK(!status.has_value());
            if (!status.has_value()) {
                CHECK(status.error().category == ErrorCategory::malformed_structure);
                CHECK(status.error().message ==
                      "Collection count 11 exceeds limit 10 in test.section");
                CHECK(status.error().offset == 0U);
                CHECK(status.error().has_offset);
            }
        }
        {
            BinaryReader reader(source.bytes());
            LoadArchive load(reader, SerializationContext{});
            std::int32_t count = 0;
            const Status status =
                load.bounded_count(count, 0U, 10U, "test.section", BoundedCountWording::array);
            CHECK(!status.has_value());
            if (!status.has_value()) {
                CHECK(status.error().message ==
                      "Array count exceeds configured limit in test.section");
            }
        }
    }
    {
        BinaryWriter source;
        source.write_i32(4);
        source.write_i32(1);
        source.write_i32(2);
        {
            BinaryReader reader(source.bytes());
            LoadArchive load(reader, SerializationContext{});
            std::int32_t count = 0;
            const Status status = load.bounded_count(count, 4U, 10U, "test.section");
            CHECK(!status.has_value());
            if (!status.has_value()) {
                CHECK(status.error().category == ErrorCategory::malformed_structure);
                CHECK(status.error().message ==
                      "Collection count exceeds remaining input in test.section");
                CHECK(status.error().offset == 4U);
                CHECK(status.error().has_offset);
            }
        }
        {
            BinaryReader reader(source.bytes());
            LoadArchive load(reader, SerializationContext{});
            std::int32_t count = 0;
            const Status status =
                load.bounded_count(count, 4U, 10U, "test.section", BoundedCountWording::array);
            CHECK(!status.has_value());
            if (!status.has_value()) {
                CHECK(status.error().message ==
                      "Array elements exceed remaining input in test.section");
                CHECK(status.error().offset == 4U);
            }
        }
    }
    {
        const std::vector<std::uint8_t> truncated_bytes = make_bytes({0x01, 0x00});
        BinaryReader reader(truncated_bytes);
        LoadArchive load(reader, SerializationContext{});
        std::int32_t count = 0;
        const Status status = load.bounded_count(count, 0U, 10U, "test.section");
        CHECK(!status.has_value());
        if (!status.has_value()) {
            CHECK(status.error().category == ErrorCategory::malformed_structure);
            CHECK(status.error().section == "binary-reader");
            CHECK(status.error().offset == 0U);
        }
    }
    {
        BinaryWriter writer;
        SaveArchive save(writer, SerializationContext{});
        CHECK(save.bounded_count(2, 10U, "test.section").has_value());
        CHECK(writer.bytes() == make_bytes({0x02, 0x00, 0x00, 0x00}));
        const std::uint64_t before_negative = writer.size();
        const Status negative = save.bounded_count(-1, 10U, "test.section");
        CHECK(!negative.has_value());
        if (!negative.has_value()) {
            CHECK(negative.error().category == ErrorCategory::invalid_argument);
            CHECK(negative.error().message == "Negative collection count in test.section");
            CHECK(negative.error().offset == before_negative);
            CHECK(negative.error().has_offset);
        }
        CHECK(writer.size() == before_negative);
        const Status over = save.bounded_count(11, 10U, "test.section");
        CHECK(!over.has_value());
        if (!over.has_value()) {
            CHECK(over.error().category == ErrorCategory::invalid_argument);
            CHECK(over.error().message == "Collection count 11 exceeds limit 10 in test.section");
        }
        const Status array_over =
            save.bounded_count(11, 10U, "test.section", BoundedCountWording::array);
        CHECK(!array_over.has_value());
        if (!array_over.has_value()) {
            CHECK(array_over.error().message ==
                  "Array count exceeds configured limit in test.section");
        }
        CHECK(writer.size() == before_negative);
    }
}

void test_array_helper() {
    const std::vector<TestElement> elements = {{1}, {2}, {3}};
    {
        BinaryWriter writer;
        SaveArchive save(writer, SerializationContext{});
        CHECK(save.array(elements, 10U, "array.section").has_value());
        CHECK(writer.size() == 16U);
        BinaryReader reader(writer.bytes());
        LoadArchive load(reader, SerializationContext{});
        std::vector<TestElement> read;
        CHECK(load.array(read, 4U, 10U, "array.section").has_value());
        CHECK(read.size() == 3U);
        if (read.size() == 3U) {
            CHECK(read[0].value == 1);
            CHECK(read[1].value == 2);
            CHECK(read[2].value == 3);
        }
        CHECK(load.remaining() == 0U);
    }
    {
        BinaryWriter writer(true);
        SaveArchive save(writer, SerializationContext{});
        CHECK(save.array(elements, 10U, "array.section", BoundedCountWording::array).has_value());
        BinaryReader reader(writer.bytes(), true);
        LoadArchive load(reader, SerializationContext{});
        std::vector<TestElement> read;
        CHECK(load.array(read, 4U, 10U, "array.section", BoundedCountWording::array).has_value());
        CHECK(read.size() == 3U);
        if (read.size() == 3U) {
            CHECK(read[2].value == 3);
        }
    }
    {
        BinaryWriter writer;
        SaveArchive save(writer, SerializationContext{});
        const Status status = save.array(elements, 2U, "array.section");
        CHECK(!status.has_value());
        if (!status.has_value()) {
            CHECK(status.error().category == ErrorCategory::invalid_argument);
            CHECK(status.error().message == "Collection count 3 exceeds limit 2 in array.section");
        }
        CHECK(writer.size() == 0U);
    }
    {
        BinaryWriter writer;
        SaveArchive save(writer, SerializationContext{});
        CHECK(save.array(elements, 10U, "array.section").has_value());
        BinaryReader reader(writer.bytes());
        LoadArchive load(reader, SerializationContext{});
        std::vector<TestElement> read;
        const Status status = load.array(read, 4U, 2U, "array.section");
        CHECK(!status.has_value());
        if (!status.has_value()) {
            CHECK(status.error().category == ErrorCategory::malformed_structure);
            CHECK(status.error().message == "Collection count 3 exceeds limit 2 in array.section");
            CHECK(status.error().offset == 0U);
        }
    }
    {
        const std::vector<std::uint8_t> malformed = make_bytes({
            0x03,
            0x00,
            0x00,
            0x00,
            0x01,
            0x00,
            0x00,
            0x00,
        });
        BinaryReader reader(malformed);
        LoadArchive load(reader, SerializationContext{});
        std::vector<TestElement> read;
        const Status status = load.array(read, 0U, 10U, "array.section");
        CHECK(!status.has_value());
        if (!status.has_value()) {
            CHECK(status.error().category == ErrorCategory::malformed_structure);
            CHECK(status.error().message == "Truncated input: need 4 bytes, have 0");
            CHECK(status.error().section == "binary-reader");
            CHECK(status.error().offset == 8U);
            CHECK(status.error().has_offset);
        }
    }
}

struct ReferenceCall {
    int kind = 0;
    NameRef name;
    std::int32_t index = 0;
    std::string field;
    std::string section;
    std::uint64_t offset = 0;
};

struct ResolverState {
    std::vector<ReferenceCall> calls;
    bool fail_name = false;
    bool fail_index = false;
};

Status validate_name_callback(void* context, const NameRef& reference, std::string_view field,
                              const char* section, std::uint64_t offset) {
    ResolverState* state = static_cast<ResolverState*>(context);
    ReferenceCall call;
    call.kind = 1;
    call.name = reference;
    call.field = std::string(field);
    call.section = section;
    call.offset = offset;
    state->calls.push_back(call);
    if (state->fail_name) {
        return std::unexpected(libuasset::make_error(ErrorCategory::malformed_property,
                                                     "rejected name reference",
                                                     std::string(section), offset));
    }
    return {};
}

Status validate_index_callback(void* context, std::int32_t index, std::string_view field,
                               const char* section, std::uint64_t offset) {
    ResolverState* state = static_cast<ResolverState*>(context);
    ReferenceCall call;
    call.kind = 2;
    call.index = index;
    call.field = std::string(field);
    call.section = section;
    call.offset = offset;
    state->calls.push_back(call);
    if (state->fail_index) {
        return std::unexpected(libuasset::make_error(ErrorCategory::malformed_property,
                                                     "rejected package index", std::string(section),
                                                     offset));
    }
    return {};
}

void test_reference_resolution() {
    {
        const std::vector<std::uint8_t> data = make_bytes({
            0x05,
            0x00,
            0x00,
            0x00,
            0x01,
            0x00,
            0x00,
            0x00,
            0xFF,
            0xFF,
            0xFF,
            0xFF,
        });
        BinaryReader reader(data);
        LoadArchive load(reader, SerializationContext{});
        NameRef reference;
        CHECK(load.name_ref(reference).has_value());
        CHECK(load.validate_name_ref(reference, "name", "ref.section").has_value());
        CHECK(load.validate_package_index(-1, "index", "ref.section").has_value());
        CHECK(load.validate_name_ref(reference, "name", "ref.section", 0U).has_value());
    }
    {
        ResolverState state;
        ArchiveReferenceResolver resolver;
        resolver.context = &state;
        resolver.validate_name_ref = &validate_name_callback;
        resolver.validate_package_index = &validate_index_callback;
        const std::vector<std::uint8_t> data = make_bytes({
            0x05,
            0x00,
            0x00,
            0x00,
            0x01,
            0x00,
            0x00,
            0x00,
            0xFF,
            0xFF,
            0xFF,
            0xFF,
        });
        BinaryReader reader(data);
        SerializationContext context;
        context.set_references(&resolver);
        LoadArchive load(reader, context);
        NameRef reference;
        CHECK(load.name_ref(reference).has_value());
        CHECK(load.validate_name_ref(reference, "name", "ref.section").has_value());
        CHECK(load.validate_name_ref(reference, "name_explicit", "ref.section", 0U).has_value());
        std::int32_t index = 0;
        CHECK(load.i32(index).has_value());
        CHECK(index == -1);
        CHECK(load.validate_package_index(index, "index", "ref.section").has_value());
        CHECK(state.calls.size() == 3U);
        if (state.calls.size() == 3U) {
            CHECK(state.calls[0].kind == 1);
            CHECK(state.calls[0].name == reference);
            CHECK(state.calls[0].field == "name");
            CHECK(state.calls[0].section == "ref.section");
            CHECK(state.calls[0].offset == 8U);
            CHECK(state.calls[1].field == "name_explicit");
            CHECK(state.calls[1].offset == 0U);
            CHECK(state.calls[2].kind == 2);
            CHECK(state.calls[2].index == -1);
            CHECK(state.calls[2].field == "index");
            CHECK(state.calls[2].offset == 12U);
        }
        state.fail_name = true;
        const Status name_error = load.validate_name_ref(reference, "bad", "ref.section", 3U);
        CHECK(!name_error.has_value());
        if (!name_error.has_value()) {
            CHECK(name_error.error().category == ErrorCategory::malformed_property);
            CHECK(name_error.error().message == "rejected name reference");
            CHECK(name_error.error().section == "ref.section");
            CHECK(name_error.error().offset == 3U);
            CHECK(name_error.error().has_offset);
        }
        state.fail_index = true;
        const Status index_error = load.validate_package_index(7, "bad_index", "ref.section", 4U);
        CHECK(!index_error.has_value());
        if (!index_error.has_value()) {
            CHECK(index_error.error().category == ErrorCategory::malformed_property);
            CHECK(index_error.error().message == "rejected package index");
            CHECK(index_error.error().section == "ref.section");
            CHECK(index_error.error().offset == 4U);
        }
        state.fail_name = false;
        state.fail_index = false;
        BinaryWriter writer;
        SaveArchive save(writer, context);
        CHECK(save.validate_name_ref(reference, "save_name", "ref.section").has_value());
        CHECK(save.validate_package_index(4, "save_index", "ref.section", 9U).has_value());
        CHECK(state.calls.size() == 7U);
        if (state.calls.size() == 7U) {
            CHECK(state.calls[5].field == "save_name");
            CHECK(state.calls[5].offset == 0U);
            CHECK(state.calls[6].field == "save_index");
            CHECK(state.calls[6].offset == 9U);
        }
    }
    {
        ArchiveReferenceResolver empty_resolver;
        SerializationContext context;
        context.set_references(&empty_resolver);
        const std::vector<std::uint8_t> empty;
        BinaryReader reader(empty);
        LoadArchive load(reader, context);
        CHECK(load.validate_name_ref(NameRef{}, "name", "section").has_value());
        CHECK(load.validate_package_index(0, "index", "section").has_value());
    }
}

void test_error_preservation() {
    {
        const std::vector<std::uint8_t> empty;
        BinaryReader direct_reader(empty);
        std::uint32_t direct_value = 0;
        const Status direct = direct_reader.read_u32(direct_value);
        BinaryReader archive_reader(empty);
        LoadArchive load(archive_reader, SerializationContext{});
        std::uint32_t archive_value = 0;
        const Status archived = load.u32(archive_value);
        CHECK(!direct.has_value());
        CHECK(!archived.has_value());
        if (!direct.has_value() && !archived.has_value()) {
            check_same_error(archived.error(), direct.error());
        }
        CHECK(load.remaining() == 0U);
    }
    {
        const std::vector<std::uint8_t> partial = make_bytes({1, 2, 3});
        BinaryReader direct_reader(partial);
        std::uint64_t direct_value = 0;
        const Status direct = direct_reader.read_u64(direct_value);
        BinaryReader archive_reader(partial);
        LoadArchive load(archive_reader, SerializationContext{});
        std::uint64_t archive_value = 0;
        const Status archived = load.u64(archive_value);
        CHECK(!direct.has_value());
        CHECK(!archived.has_value());
        if (!direct.has_value() && !archived.has_value()) {
            check_same_error(archived.error(), direct.error());
        }
    }
    {
        const std::vector<std::uint8_t> invalid_bool = make_bytes({2, 0, 0, 0});
        BinaryReader direct_reader(invalid_bool);
        bool direct_value = false;
        const Status direct = direct_reader.read_bool32(direct_value);
        BinaryReader archive_reader(invalid_bool);
        LoadArchive load(archive_reader, SerializationContext{});
        bool archive_value = false;
        const Status archived = load.bool32(archive_value);
        CHECK(!direct.has_value());
        CHECK(!archived.has_value());
        if (!direct.has_value() && !archived.has_value()) {
            check_same_error(archived.error(), direct.error());
        }
    }
    {
        BinaryWriter source;
        source.write_i32(-1);
        BinaryReader direct_reader(source.bytes());
        const ValueResult<std::string> direct = direct_reader.read_compact_bytes(ParseLimits{});
        BinaryReader archive_reader(source.bytes());
        LoadArchive load(archive_reader, SerializationContext{});
        std::string value;
        const Status archived = load.compact_bytes(value);
        CHECK(!direct.has_value());
        CHECK(!archived.has_value());
        if (!direct.has_value() && !archived.has_value()) {
            check_same_error(archived.error(), direct.error());
        }
        CHECK(load.remaining() == 0U);
    }
    {
        const std::vector<std::uint8_t> missing_terminator =
            make_bytes({3, 0, 0, 0, 'H', 'i', 'X'});
        BinaryReader direct_reader(missing_terminator);
        const ValueResult<FString> direct = direct_reader.read_fstring(ParseLimits{});
        BinaryReader archive_reader(missing_terminator);
        LoadArchive load(archive_reader, SerializationContext{});
        FString value;
        const Status archived = load.fstring(value);
        CHECK(!direct.has_value());
        CHECK(!archived.has_value());
        if (!direct.has_value() && !archived.has_value()) {
            check_same_error(archived.error(), direct.error());
        }
    }
}

void test_strings_engine_version_and_raw_bytes() {
    {
        const std::vector<std::uint8_t> legacy_ansi = make_bytes({1, 0, 0, 0, 0});
        BinaryReader reader(legacy_ansi);
        LoadArchive load(reader, SerializationContext{});
        FString value;
        CHECK(load.fstring(value).has_value());
        CHECK(value.is_legacy_empty_nul());
        BinaryWriter writer;
        SaveArchive save(writer, SerializationContext{});
        CHECK(save.fstring(value).has_value());
        CHECK(writer.bytes() == legacy_ansi);
    }
    {
        const std::vector<std::uint8_t> legacy_wide = make_bytes({0xFF, 0xFF, 0xFF, 0xFF, 0, 0});
        BinaryReader reader(legacy_wide);
        LoadArchive load(reader, SerializationContext{});
        FString value;
        CHECK(load.fstring(value).has_value());
        CHECK(value.encoding == FString::Encoding::utf16);
        CHECK(value.is_legacy_empty_nul());
        BinaryWriter writer;
        SaveArchive save(writer, SerializationContext{});
        CHECK(save.fstring(value).has_value());
        CHECK(writer.bytes() == legacy_wide);
    }
    {
        BinaryWriter writer;
        SaveArchive save(writer, SerializationContext{});
        const FUtf8String utf8{"Hi"};
        const FAnsiString ansi{"Hi"};
        CHECK(save.utf8_string(utf8).has_value());
        CHECK(save.ansi_string(ansi).has_value());
        CHECK(save.compact_bytes(std::string_view("Hi")).has_value());
        const std::vector<std::uint8_t> expected = make_bytes({
            2,
            0,
            0,
            0,
            'H',
            'i',
            2,
            0,
            0,
            0,
            'H',
            'i',
            2,
            0,
            0,
            0,
            'H',
            'i',
        });
        CHECK(writer.bytes() == expected);
        BinaryReader reader(writer.bytes());
        LoadArchive load(reader, SerializationContext{});
        FUtf8String read_utf8;
        FAnsiString read_ansi;
        std::string read_compact;
        CHECK(load.utf8_string(read_utf8).has_value());
        CHECK(load.ansi_string(read_ansi).has_value());
        CHECK(load.compact_bytes(read_compact).has_value());
        CHECK(read_utf8 == utf8);
        CHECK(read_ansi == ansi);
        CHECK(read_compact == "Hi");
    }
    {
        EngineVersion version;
        version.major = 5;
        version.minor = 9;
        version.patch = 1;
        version.changelist = 0x8000002AU;
        version.branch = FString::from_ascii("Main");
        BinaryWriter writer;
        SaveArchive save(writer, SerializationContext{});
        CHECK(save.engine_version(version).has_value());
        CHECK(writer.bytes() == make_bytes({
                                    0x05, 0x00, 0x09, 0x00, 0x01, 0x00, 0x2A, 0x00, 0x00, 0x80,
                                    0x05, 0x00, 0x00, 0x00, 0x4D, 0x61, 0x69, 0x6E, 0x00,
                                }));
        BinaryReader reader(writer.bytes());
        LoadArchive load(reader, SerializationContext{});
        EngineVersion read;
        CHECK(load.engine_version(read).has_value());
        CHECK(read == version);
    }
    {
        BinaryWriter writer;
        SaveArchive save(writer, SerializationContext{});
        const std::vector<std::uint8_t> raw = make_bytes({0xAA, 0xBB});
        CHECK(save.bytes(std::span<const std::uint8_t>(raw)).has_value());
        CHECK(writer.bytes() == raw);
        CHECK(save.position() == raw.size());
    }
    {
        BinaryWriter writer;
        SaveArchive save(writer, SerializationContext{});
        CHECK(save.guid(Guid{1, 2, 3, 4}).has_value());
        CHECK(save.name_ref(NameRef{5, 0}).has_value());
        CHECK(save.bool8(false).has_value());
        CHECK(save.bool32(true).has_value());
        BinaryReader reader(writer.bytes());
        LoadArchive load(reader, SerializationContext{});
        Guid guid;
        NameRef reference;
        bool bool8_value = true;
        bool bool32_value = false;
        CHECK(load.guid(guid).has_value());
        CHECK(load.name_ref(reference).has_value());
        CHECK(load.bool8(bool8_value).has_value());
        CHECK(load.bool32(bool32_value).has_value());
        CHECK((guid == Guid{1, 2, 3, 4}));
        CHECK((reference == NameRef{5, 0}));
        CHECK(!bool8_value);
        CHECK(bool32_value);
    }
}

} // namespace

int main() {
    test_context_versions_and_limits();
    test_primitives_exact_bytes();
    test_mode_and_type_value_dispatch();
    test_position_seek_skip_and_subarchive();
    test_bounded_count();
    test_array_helper();
    test_reference_resolution();
    test_error_preservation();
    test_strings_engine_version_and_raw_bytes();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.format.serialization_archive\n";
        return 0;
    }
    std::cerr << GFailures << " serialization archive check(s) failed\n";
    return 1;
}
