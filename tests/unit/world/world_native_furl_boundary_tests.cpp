// SPDX-License-Identifier: MPL-2.0

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "world/world_native_decode.h"
#include "world/world_serialization_internal.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using namespace libuasset;

Package make_world_level_package(bool swapped, const char* class_name,
                                 std::vector<std::uint8_t> payload, bool script_offsets,
                                 std::int64_t script_start, std::int64_t script_end) {
    Package package;
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = 1018;
    const char* const names[] = {"None", "/Script/Engine", "Class", "Asset", class_name};
    for (const char* name : names) {
        NameEntry entry;
        entry.name = FString::from_ascii(name);
        package.names.push_back(std::move(entry));
    }
    ImportEntry import;
    import.class_package = {1, 0};
    import.class_name = {2, 0};
    import.object_name = {4, 0};
    import.package_name = {1, 0};
    import.has_package_name = true;
    package.imports.push_back(import);
    ExportEntry entry;
    entry.class_index = -1;
    entry.object_name = {3, 0};
    entry.serial_offset = 0;
    entry.serial_size = static_cast<std::int64_t>(payload.size());
    entry.has_script_offsets = script_offsets;
    entry.script_serialization_start_offset = script_start;
    entry.script_serialization_end_offset = script_end;
    package.exports.push_back(entry);
    package.export_payload_overrides.push_back(std::move(payload));
    return package;
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    BinaryWriter writer(swapped);
    writer.write_i32(value);
    const auto bytes = writer.take_bytes();
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void append_fstring(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    BinaryWriter writer(swapped);
    (void)writer.write_fstring(FString::from_ascii(text));
    const auto bytes = writer.take_bytes();
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void test_world_non_loading_furl_boundary() {
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> payload;
        append_i32(payload, 0, swapped); // PersistentLevel
        append_i32(payload, 1, swapped); // Levels count
        append_i32(payload, 0, swapped); // Levels[0]
        append_i32(payload, 0, swapped); // CurrentLevel
        const std::size_t boundary = payload.size();
        append_fstring(payload, "Multi/Field/URL", swapped);
        append_i32(payload, 77, swapped); // URL fields that must not become NetDriver
        append_i32(payload, 1, swapped);  // extra field
        append_i32(payload, 2, swapped);  // extra field
        Package package = make_world_level_package(swapped, "World", payload, false, 0, 0);
        const ValueResult<WorldNativePrefixDecoded> decoded =
            decode_world_native_prefix(package, 0U, 1U);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->persistent_level == 0 && decoded->levels.size() == 1U &&
                  decoded->current_level == 0);
            CHECK(decoded->url.empty());
            CHECK(decoded->net_driver == 0 && decoded->physics_field == 0);
            CHECK(decoded->native_end_offset == boundary);
            CHECK(decoded->opaque_tail_offset == boundary &&
                  decoded->opaque_tail_size == payload.size() - boundary);
        }
        // Encoder round-trips opaque tail and rejects a FURL substitute.
        WorldNativeEncodeInput input;
        input.archive_mode = 1U;
        input.persistent_level = 0;
        const std::int32_t levels[1] = {0};
        input.levels = levels;
        input.current_level = 0;
        const std::span<const std::uint8_t> tail(payload.data() + boundary,
                                                 payload.size() - boundary);
        input.opaque_tail = tail;
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_world_native_prefix_full(package, input);
        CHECK(encoded.has_value() && *encoded == payload);
        input.url = new FString(FString::from_ascii("Map"));
        const ValueResult<std::vector<std::uint8_t>> rejected =
            encode_world_native_prefix_full(package, input);
        CHECK(!rejected.has_value() &&
              rejected.error().category == ErrorCategory::unsupported_operation &&
              rejected.error().path == "World.URL");
        delete input.url;
    }
}

void test_level_furl_boundary() {
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> payload(4U, 0U); // script placeholder
        payload.insert(payload.end(), 4U, 0U);     // absent lazy GUID marker
        append_i32(payload, 1, swapped);           // Actors count
        append_i32(payload, 0, swapped);           // Actors[0]
        const std::size_t boundary = payload.size();
        append_fstring(payload, "Level/URL/Record", swapped);
        append_i32(payload, 55, swapped); // must not be read as Model
        append_i32(payload, 66, swapped);
        Package package = make_world_level_package(swapped, "Level", payload, true, 0, 4);
        const ValueResult<LevelNativeDecoded> decoded = decode_level_native(package, 0U);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->actors.size() == 1U && decoded->actors[0] == 0);
            CHECK(decoded->url.empty() && decoded->model == 0);
            CHECK(decoded->opaque_tail_offset == boundary &&
                  decoded->opaque_tail_size == payload.size() - boundary);
        }
        LevelNativeEncodeInput input;
        const std::int32_t actors[1] = {0};
        input.actors = actors;
        input.opaque_tail =
            std::span<const std::uint8_t>(payload.data() + boundary, payload.size() - boundary);
        const ValueResult<std::vector<std::uint8_t>> encoded = encode_level_native(package, input);
        CHECK(encoded.has_value());
        if (encoded) {
            std::vector<std::uint8_t> expected(8U, 0U);
            expected.insert(expected.end(), encoded->begin(), encoded->end());
            // Script marker prefix is only checked through decode round-trip here.
            std::vector<std::uint8_t> full_payload = expected;
            full_payload.resize(8U);
            full_payload.insert(full_payload.end(), encoded->begin(), encoded->end());
            Package rebuilt = make_world_level_package(swapped, "Level", full_payload, true, 0, 4);
            const ValueResult<LevelNativeDecoded> reparsed = decode_level_native(rebuilt, 0U);
            CHECK(reparsed.has_value() && reparsed->opaque_tail_size == payload.size() - boundary);
        }
        input.url = FString::from_ascii("LevelUrl");
        const ValueResult<std::vector<std::uint8_t>> rejected = encode_level_native(package, input);
        CHECK(!rejected.has_value() &&
              rejected.error().category == ErrorCategory::unsupported_operation &&
              rejected.error().path == "Level.URL");
    }
}

} // namespace

int main() {
    test_world_non_loading_furl_boundary();
    test_level_furl_boundary();
    return GFailures == 0 ? 0 : 1;
}
