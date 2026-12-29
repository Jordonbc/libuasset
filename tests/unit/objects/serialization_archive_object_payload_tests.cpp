// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "objects/native_object_wire.h"
#include "objects/object_payload.h"
#include "objects/object_payload_wire.h"

namespace {

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::array<std::uint32_t, 4> GGuidWords = {0x11223344U, 0x55667788U, 0x99AABBCCU,
                                                     0xDDEEFF00U};

void put32(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

void put_name(Bytes& out, std::uint32_t index, bool swapped) {
    put32(out, index, swapped);
    put32(out, 0U, swapped);
}

void append_empty_script(Bytes& out, bool swapped) {
    out.push_back(0U);
    put_name(out, 0U, swapped);
}

void append_script(Bytes& out, bool swapped);

void append_script(Bytes& out, bool swapped) {
    append_empty_script(out, swapped);
}

void append_marker(Bytes& out, bool swapped, bool with_guid) {
    put32(out, with_guid ? 1U : 0U, swapped);
    if (with_guid) {
        for (std::uint32_t word : GGuidWords) {
            put32(out, word, swapped);
        }
    }
}

PackageOwner make_package(const Bytes& payload, int64_t script_start, int64_t script_end,
                          uint32_t object_flags, bool swapped, bool exact_uclass, int32_t ue5,
                          bool has_offsets = true) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (package == nullptr) {
        return package;
    }
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = ue5;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    const char* names[] = {"None",  "/Script/CoreUObject", "Package", "Class", "Object", "Asset",
                           "Object"};
    std::uint32_t indices[7] = {};
    for (std::size_t index = 0U; index < 7U; ++index) {
        if (uasset_package_add_name(package.get(), names[index], &indices[index], nullptr) !=
            UASSET_OK) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info import{};
    import.class_package.index = static_cast<std::int32_t>(indices[1]);
    import.class_name.index = static_cast<std::int32_t>(indices[2]);
    import.object_name.index = static_cast<std::int32_t>(indices[1]);
    std::uint32_t added = 0U;
    if (uasset_package_add_import(package.get(), &import, &added, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    import.class_name.index = static_cast<std::int32_t>(indices[3]);
    import.object_name.index = static_cast<std::int32_t>(indices[4]);
    import.outer_index = -1;
    if (uasset_package_add_import(package.get(), &import, &added, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_export_info entry{};
    entry.class_index = exact_uclass ? 0 : -2;
    entry.object_name.index = exact_uclass ? static_cast<std::int32_t>(indices[3])
                                           : static_cast<std::int32_t>(indices[5]);
    entry.first_export_dependency = -1;
    entry.object_flags = object_flags;
    if (has_offsets) {
        entry.has_script_offsets = (has_offsets && ue5 >= 1010) ? 1U : 0U;
        entry.script_serialization_start_offset = script_start;
        entry.script_serialization_end_offset = script_end;
    }
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(), &added,
                                  nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

libuasset::ValueResult<std::vector<std::uint8_t>> compose(bool swapped, bool has_script,
                                                          bool include_marker, bool has_guid,
                                                          std::span<const std::uint8_t> prefix,
                                                          std::span<const std::uint8_t> script,
                                                          std::span<const std::uint8_t> tail) {
    PackageOwner package = make_package({}, 0, 0, 0U, swapped, false, 1018);
    CHECK(package != nullptr);
    libuasset::ObjectPayloadFrameInput input{};
    input.has_script = has_script;
    input.include_marker = include_marker;
    input.has_lazy_guid = has_guid;
    if (has_guid) {
        input.lazy_guid_words = GGuidWords;
    }
    input.prefix = prefix;
    input.script = script;
    input.tail = tail;
    return libuasset::compose_object_payload(package->package, input);
}

void test_compose_marker_forms(bool swapped) {
    const std::uint8_t prefix[] = {0xAAU, 0xBBU};
    Bytes script;
    append_script(script, swapped);
    const std::uint8_t tail[] = {0xDEU, 0xADU, 0xBEU};
    for (const bool has_guid : {false, true}) {
        const libuasset::ValueResult<std::vector<std::uint8_t>> written =
            compose(swapped, true, true, has_guid, prefix, script, tail);
        CHECK(written.has_value());
        if (!written.has_value()) {
            continue;
        }
        Bytes expected(prefix, prefix + sizeof(prefix));
        expected.insert(expected.end(), script.begin(), script.end());
        const std::size_t marker_start = expected.size();
        append_marker(expected, swapped, has_guid);
        expected.insert(expected.end(), tail, tail + sizeof(tail));
        CHECK(*written == expected);
        CHECK(written->size() - marker_start - sizeof(tail) ==
              libuasset::object_payload_wire::lazy_marker_size(has_guid));
        const std::uint8_t first_stored = swapped ? 0x00U : static_cast<std::uint8_t>(has_guid);
        CHECK((*written)[marker_start] == first_stored);
        if (has_guid && !swapped) {
            CHECK((*written)[marker_start + 4U] == 0x44U);
        }
    }
}

void test_compose_exact_uclass_and_cdo(bool swapped) {
    const std::uint8_t tail[] = {0x22U};
    const libuasset::ValueResult<std::vector<std::uint8_t>> exact =
        compose(swapped, false, true, false, {}, {}, tail);
    CHECK(exact.has_value());
    if (exact.has_value()) {
        Bytes expected;
        append_marker(expected, swapped, false);
        expected.insert(expected.end(), tail, tail + sizeof(tail));
        CHECK(exact->size() == expected.size() && *exact == expected);
        CHECK(exact->size() == libuasset::object_payload_wire::lazy_marker_size(false) + 1U);
    }
    Bytes empty_script;
    append_script(empty_script, swapped);
    const libuasset::ValueResult<std::vector<std::uint8_t>> cdo =
        compose(swapped, true, false, false, {}, empty_script, {});
    CHECK(cdo.has_value());
    if (cdo.has_value()) {
        CHECK(*cdo == empty_script);
    }
    const libuasset::ValueResult<std::vector<std::uint8_t>> empty =
        compose(swapped, false, false, false, {}, {}, {});
    CHECK(empty.has_value());
    if (empty.has_value()) {
        CHECK(empty->empty());
    }
}

void test_marker_boundaries(bool swapped) {
    const libuasset::ValueResult<std::vector<std::uint8_t>> no_guid =
        compose(swapped, false, true, false, {}, {}, {});
    const libuasset::ValueResult<std::vector<std::uint8_t>> with_guid =
        compose(swapped, false, true, true, {}, {}, {});
    CHECK(no_guid.has_value() && no_guid->size() == 4U);
    CHECK(with_guid.has_value() && with_guid->size() == 20U);
    if (with_guid.has_value()) {
        CHECK((*with_guid)[0] == (swapped ? 0x00U : 0x01U));
        CHECK((*with_guid)[3] == (swapped ? 0x01U : 0x00U));
    }
    // The lazy marker bool32 is strict: values other than 0/1 are rejected.
    for (const std::uint32_t value : {2U, 0xFFFFFFFFU}) {
        Bytes bad;
        put32(bad, value, swapped);
        PackageOwner package = make_package(bad, 0, 0, 0U, swapped, true, 1018);
        CHECK(package != nullptr);
        if (package == nullptr) {
            continue;
        }
        libuasset::ObjectPayloadDecodeFailure failure = libuasset::ObjectPayloadDecodeFailure::none;
        const libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> snapshot =
            libuasset::decode_payload_frame(package->package, 0U, failure);
        CHECK(!snapshot.has_value());
        if (snapshot.has_value()) {
            continue;
        }
        CHECK(failure == libuasset::ObjectPayloadDecodeFailure::malformed);
        CHECK(snapshot.error().category == libuasset::ErrorCategory::malformed_property);
        CHECK(std::strcmp(snapshot.error().section.c_str(), "object-payload") == 0);
        CHECK(snapshot.error().offset == 0U);
        CHECK(std::strcmp(snapshot.error().message.c_str(),
                          "Missing or malformed lazy GUID marker") == 0);
        // The shared archive marker helper reports the same diagnostic directly.
        libuasset::BinaryReader reader(bad, swapped);
        libuasset::LoadArchive archive(reader);
        libuasset::native_wire::LazyMarkerWire marker{};
        const libuasset::Status direct = libuasset::object_payload_wire::serialize_lazy_marker(
            archive, marker, "object-payload");
        CHECK(!direct.has_value());
        if (!direct.has_value()) {
            CHECK(direct.error().category == snapshot.error().category);
            CHECK(direct.error().message == snapshot.error().message);
            CHECK(direct.error().section == snapshot.error().section);
            CHECK(direct.error().offset == snapshot.error().offset);
        }
    }
}

void test_marker_truncation_and_zero_guid(bool swapped) {
    {
        Bytes bad;
        put32(bad, 1U, swapped);
        put32(bad, 0x12345678U, swapped);
        PackageOwner package = make_package(bad, 0, 0, 0U, swapped, true, 1018);
        CHECK(package != nullptr);
        if (package != nullptr) {
            libuasset::ObjectPayloadDecodeFailure failure =
                libuasset::ObjectPayloadDecodeFailure::none;
            const libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> snapshot =
                libuasset::decode_payload_frame(package->package, 0U, failure);
            CHECK(!snapshot.has_value());
            if (!snapshot.has_value()) {
                CHECK(failure == libuasset::ObjectPayloadDecodeFailure::malformed);
                CHECK(std::strcmp(snapshot.error().message.c_str(),
                                  "Truncated lazy GUID annotation") == 0);
                CHECK(snapshot.error().offset == 4U);
            }
        }
    }
    {
        Bytes bad;
        put32(bad, 1U, swapped);
        for (int index = 0; index < 4; ++index) {
            put32(bad, 0U, swapped);
        }
        PackageOwner package = make_package(bad, 0, 0, 0U, swapped, true, 1018);
        CHECK(package != nullptr);
        if (package != nullptr) {
            libuasset::ObjectPayloadDecodeFailure failure =
                libuasset::ObjectPayloadDecodeFailure::none;
            const libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> snapshot =
                libuasset::decode_payload_frame(package->package, 0U, failure);
            CHECK(!snapshot.has_value());
            if (!snapshot.has_value()) {
                CHECK(failure == libuasset::ObjectPayloadDecodeFailure::malformed);
                CHECK(std::strcmp(snapshot.error().message.c_str(),
                                  "Lazy GUID annotation is zero") == 0);
                CHECK(snapshot.error().offset == 4U);
            }
        }
    }
    {
        // A missing script range locates no marker; the diagnostic stays missing context.
        const Bytes short_payload{0x00U, 0x00U};
        PackageOwner package = make_package(short_payload, 0, 0, 0U, swapped, false, 1018);
        CHECK(package != nullptr);
        if (package != nullptr) {
            libuasset::ObjectPayloadDecodeFailure failure =
                libuasset::ObjectPayloadDecodeFailure::none;
            const libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> snapshot =
                libuasset::decode_payload_frame(package->package, 0U, failure);
            CHECK(!snapshot.has_value());
            if (!snapshot.has_value()) {
                CHECK(failure == libuasset::ObjectPayloadDecodeFailure::missing_context);
                CHECK(std::strcmp(
                          snapshot.error().message.c_str(),
                          "Object has no authoritative script range to locate its lazy marker") ==
                      0);
            }
        }
    }
}

void test_script_and_tail_ranges(bool swapped) {
    Bytes payload{0xAAU};
    append_empty_script(payload, swapped);
    const std::size_t script_end = payload.size();
    append_marker(payload, swapped, true);
    const std::size_t tail_start = payload.size();
    payload.push_back(0xCCU);
    payload.push_back(0xDDU);
    PackageOwner package =
        make_package(payload, 1, static_cast<int64_t>(script_end), 0U, swapped, false, 1018);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    libuasset::ObjectPayloadDecodeFailure failure = libuasset::ObjectPayloadDecodeFailure::none;
    const libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> decoded =
        libuasset::decode_payload_frame(package->package, 0U, failure);
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
        const libuasset::ObjectPayloadInfo& info = decoded->info;
        CHECK(info.prefix_offset == 0U && info.prefix_size == 1U);
        CHECK(info.script_offset == 1U && info.script_size == script_end - 1U);
        CHECK(info.marker_offset == script_end && info.marker_size == 20U);
        CHECK(info.native_tail_offset == tail_start && info.native_tail_size == 2U);
        CHECK(info.lazy_guid_words == GGuidWords);
        CHECK(info.payload_size == payload.size());
        CHECK(decoded->payload_bytes.empty());
        const std::uint8_t prefix[] = {0xAAU};
        Bytes script;
        append_script(script, swapped);
        const std::uint8_t tail[] = {0xCCU, 0xDDU};
        const libuasset::ValueResult<std::vector<std::uint8_t>> composed =
            compose(swapped, true, true, true, prefix, script, tail);
        CHECK(composed.has_value());
        if (composed.has_value()) {
            CHECK(*composed == payload);
        }
    }

    // A nonempty stored range that is valid at the table level but points at
    // malformed script bytes fails through the shared script validation.
    {
        Bytes bad_script_payload{0x7FU, 0x7FU, 0x7FU};
        PackageOwner invalid = make_package(bad_script_payload, 0, 3, 0U, swapped, false, 1018);
        CHECK(invalid != nullptr);
        if (invalid != nullptr) {
            libuasset::ObjectPayloadDecodeFailure range_failure =
                libuasset::ObjectPayloadDecodeFailure::none;
            const libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> result =
                libuasset::decode_payload_frame(invalid->package, 0U, range_failure);
            CHECK(!result.has_value());
            if (!result.has_value()) {
                CHECK(range_failure == libuasset::ObjectPayloadDecodeFailure::malformed);
            }
        }
    }
    {
        Bytes script_with_trailing;
        append_script(script_with_trailing, swapped);
        script_with_trailing.push_back(0x7FU);
        const int64_t end = static_cast<int64_t>(script_with_trailing.size());
        PackageOwner trailing =
            make_package(script_with_trailing, 0, end, 0U, swapped, false, 1018);
        CHECK(trailing != nullptr);
        if (trailing != nullptr) {
            libuasset::ObjectPayloadDecodeFailure trailing_failure =
                libuasset::ObjectPayloadDecodeFailure::none;
            const libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> result =
                libuasset::decode_payload_frame(trailing->package, 0U, trailing_failure);
            CHECK(!result.has_value());
            if (!result.has_value()) {
                CHECK(trailing_failure == libuasset::ObjectPayloadDecodeFailure::malformed);
                CHECK(std::strcmp(result.error().message.c_str(),
                                  "Script stream does not end at the None terminator") == 0);
                CHECK(result.error().offset == static_cast<std::uint64_t>(end));
            }
        }
    }
    {
        PackageOwner exact =
            make_package(payload, 0, static_cast<int64_t>(script_end), 0U, swapped, true, 1018);
        CHECK(exact != nullptr);
        if (exact != nullptr) {
            libuasset::ObjectPayloadDecodeFailure exact_failure =
                libuasset::ObjectPayloadDecodeFailure::none;
            const libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> result =
                libuasset::decode_payload_frame(exact->package, 0U, exact_failure);
            CHECK(!result.has_value());
            if (!result.has_value()) {
                CHECK(exact_failure == libuasset::ObjectPayloadDecodeFailure::malformed);
                CHECK(std::strcmp(result.error().message.c_str(),
                                  "Exact UClass export must not record a script range") == 0);
            }
        }
    }
    // Empty CDO frame keeps the whole payload as opaque tail.
    {
        const Bytes cdo_payload{0x11U, 0x22U, 0x33U};
        PackageOwner cdo = make_package(cdo_payload, 0, 0, 0x10U, swapped, false, 1018);
        libuasset::ObjectPayloadDecodeFailure cdo_failure =
            libuasset::ObjectPayloadDecodeFailure::none;
        const libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> result =
            cdo != nullptr ? libuasset::decode_payload_frame(cdo->package, 0U, cdo_failure)
                           : libuasset::ValueResult<libuasset::ObjectPayloadSnapshot>(
                                 std::unexpected(libuasset::make_error(
                                     libuasset::ErrorCategory::internal_error, "fixture", "test")));
        CHECK(result.has_value());
        if (result.has_value()) {
            CHECK(result->info.is_class_default_object);
            CHECK(result->info.prefix_size == 0U && result->info.has_script_block == false);
            CHECK(result->info.marker_size == 0U && result->info.native_tail_offset == 0U);
            CHECK(result->info.native_tail_size == 3U);
        }
    }
}

void test_opaque_preservation_and_roundtrip() {
    const std::uint8_t prefix[] = {0xAAU, 0xBBU, 0xCCU};
    const std::uint8_t tail[] = {0xDEU, 0xADU, 0xBEU, 0xEFU};
    for (const bool swapped : {false, true}) {
        Bytes script;
        append_script(script, swapped);
        const libuasset::ValueResult<std::vector<std::uint8_t>> written =
            compose(swapped, true, true, true, prefix, script, tail);
        CHECK(written.has_value());
        if (!written.has_value()) {
            continue;
        }
        const Bytes& payload = *written;
        PackageOwner package = make_package(payload, 3, 12, 0U, swapped, false, 1018);
        CHECK(package != nullptr);
        if (package == nullptr) {
            continue;
        }
        libuasset::ObjectPayloadDecodeFailure failure = libuasset::ObjectPayloadDecodeFailure::none;
        const libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> decoded =
            libuasset::decode_payload_frame(package->package, 0U, failure);
        CHECK(decoded.has_value());
        if (!decoded.has_value()) {
            continue;
        }
        const libuasset::ObjectPayloadInfo& info = decoded->info;
        CHECK(info.payload_size == payload.size());
        CHECK(info.prefix_offset == 0U && info.prefix_size == 3U);
        CHECK(info.script_offset == 3U && info.script_size == 9U);
        CHECK(info.marker_offset == 12U && info.marker_size == 20U);
        CHECK(info.native_tail_offset == 32U && info.native_tail_size == 4U);
        CHECK(info.has_lazy_guid && info.lazy_guid_words == GGuidWords);
        CHECK(std::equal(payload.begin(), payload.begin() + 3, prefix));
        CHECK(std::equal(payload.begin() + 32, payload.end(), tail));
    }
}

void test_shared_predicates() {
    using namespace libuasset::object_payload_wire;
    CHECK(lazy_marker_size(false) == 4U);
    CHECK(lazy_marker_size(true) == 20U);
    CHECK(lazy_guid_words_all_zero({0U, 0U, 0U, 0U}));
    CHECK(!lazy_guid_words_all_zero({0U, 0U, 0U, 1U}));
    CHECK(script_offset_range_empty(0, 0));
    CHECK(!script_offset_range_empty(0, 1));
    CHECK(!script_offset_range_empty(1, 0));
    CHECK(script_offset_range_valid(0, 1, 1U));
    CHECK(!script_offset_range_valid(-1, 1, 1U));
    CHECK(!script_offset_range_valid(1, 1, 1U));
    CHECK(!script_offset_range_valid(0, 2, 1U));
    CHECK(exact_uclass_marker_frame(false, true));
    CHECK(!exact_uclass_marker_frame(true, true));
    CHECK(!exact_uclass_marker_frame(true, false));
    const std::size_t maximum = std::numeric_limits<std::size_t>::max();
    std::size_t total = 0U;
    CHECK(compose_payload_size(1U, 9U, 20U, 4U, total) && total == 34U);
    CHECK(!compose_payload_size(maximum, 1U, 0U, 0U, total));
    CHECK(!compose_payload_size(maximum - 1U, 1U, 1U, 0U, total));
    CHECK(!compose_payload_size(0U, 0U, maximum, 1U, total));
    CHECK(!compose_payload_size(0U, maximum, 0U, 1U, total));
}

void test_compose_rejections(bool swapped) {
    PackageOwner package = make_package({}, 0, 0, 0U, swapped, false, 1018);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::uint8_t prefix[] = {0xAAU};
    libuasset::ObjectPayloadFrameInput input{};
    input.has_script = false;
    input.include_marker = true;
    input.has_lazy_guid = false;
    input.prefix = prefix;
    const libuasset::ValueResult<std::vector<std::uint8_t>> rejected =
        libuasset::compose_object_payload(package->package, input);
    CHECK(!rejected.has_value());
    if (!rejected.has_value()) {
        CHECK(rejected.error().category == libuasset::ErrorCategory::invalid_argument);
        CHECK(std::strcmp(rejected.error().section.c_str(), "object-payload-write") == 0);
        CHECK(std::strcmp(rejected.error().message.c_str(),
                          "An exact UClass marker frame must start at payload byte zero") == 0);
    }
    input.prefix = {};
    input.has_script = true;
    input.script = {};
    const libuasset::ValueResult<std::vector<std::uint8_t>> empty_script =
        libuasset::compose_object_payload(package->package, input);
    CHECK(!empty_script.has_value());
    if (!empty_script.has_value()) {
        CHECK(std::strcmp(empty_script.error().message.c_str(),
                          "Encoded property stream is empty") == 0);
    }
    libuasset::Status frame =
        libuasset::validate_object_payload_frame(false, true, true, {1U, 0U, 0U, 0U}, true);
    CHECK(!frame.has_value());
    if (!frame.has_value()) {
        CHECK(std::strcmp(frame.error().message.c_str(),
                          "An exact UClass marker frame must start at payload byte zero") == 0);
    }
    frame = libuasset::validate_object_payload_frame(true, false, true, {1U, 0U, 0U, 0U}, false);
    CHECK(!frame.has_value());
    if (!frame.has_value()) {
        CHECK(std::strcmp(frame.error().message.c_str(), "A lazy GUID requires the lazy marker") ==
              0);
    }
    frame = libuasset::validate_object_payload_frame(true, true, true, {0U, 0U, 0U, 0U}, false);
    CHECK(!frame.has_value());
    if (!frame.has_value()) {
        CHECK(std::strcmp(frame.error().message.c_str(), "A present lazy GUID must be nonzero") ==
              0);
    }
    frame = libuasset::validate_object_payload_frame(true, true, false, {1U, 0U, 0U, 0U}, false);
    CHECK(!frame.has_value());
    if (!frame.has_value()) {
        CHECK(std::strcmp(frame.error().message.c_str(),
                          "Lazy GUID words must be zero when has_lazy_guid is zero") == 0);
    }
    frame = libuasset::validate_object_payload_frame(true, true, false, {0U, 0U, 0U, 0U}, true);
    CHECK(frame.has_value());
}

void test_classification_parity(bool swapped) {
    Bytes payload;
    append_empty_script(payload, swapped);
    const int64_t script_end = static_cast<int64_t>(payload.size());
    append_marker(payload, swapped, true);
    payload.push_back(0x55U);
    PackageOwner package = make_package(payload, 0, script_end, 0U, swapped, false, 1018);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_export_payload_state state = UASSET_EXPORT_PAYLOAD_MALFORMED;
    uasset_object_payload_info info{};
    uasset_error detail{};
    CHECK(uasset_package_classify_export_payload(package.get(), 0U, &state, &info, &detail,
                                                 nullptr) == UASSET_OK);
    CHECK(state == UASSET_EXPORT_PAYLOAD_DECODED_OPAQUE_TAIL);
    CHECK(detail.code == UASSET_OK);
    CHECK(info.script_offset == 0U && info.script_size == static_cast<uint64_t>(script_end));
    CHECK(info.marker_offset == static_cast<uint64_t>(script_end) && info.marker_size == 20U);
    CHECK(info.native_tail_offset == static_cast<uint64_t>(script_end) + 20U &&
          info.native_tail_size == 1U);
    CHECK(info.lazy_guid_words[0] == 0x11223344U && info.lazy_guid_words[3] == 0xDDEEFF00U);

    Bytes truncated(payload.begin(), payload.begin() + static_cast<std::ptrdiff_t>(script_end) + 3);
    PackageOwner bad = make_package(truncated, 0, script_end, 0U, swapped, false, 1018);
    CHECK(bad != nullptr);
    if (bad != nullptr) {
        state = UASSET_EXPORT_PAYLOAD_DECODED;
        detail = uasset_error{};
        CHECK(uasset_package_classify_export_payload(bad.get(), 0U, &state, nullptr, &detail,
                                                     nullptr) == UASSET_OK);
        CHECK(state == UASSET_EXPORT_PAYLOAD_MALFORMED);
        CHECK(detail.code != UASSET_OK);
    }
}

void test_empty_legacy_exact_uobject_direct_decode(bool swapped) {
    // Legacy exact UObject has no stored range: the whole (empty) payload goes
    // through the tag parser, which reports a truncated FName from binary-reader.
    PackageOwner package = make_package({}, 0, 0, 0U, swapped, false, 1000, false);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    libuasset::ObjectPayloadDecodeFailure failure = libuasset::ObjectPayloadDecodeFailure::none;
    const libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> decoded =
        libuasset::decode_payload_frame(package->package, 0U, failure);
    CHECK(!decoded.has_value());
    if (!decoded.has_value()) {
        CHECK(failure == libuasset::ObjectPayloadDecodeFailure::malformed);
        CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(std::strcmp(decoded.error().section.c_str(), "binary-reader") == 0);
        CHECK(decoded.error().offset == 0U);
        CHECK(decoded.error().message.find("Truncated input") != std::string::npos);
    }
    // The unwrapped decode mirrors the direct decode failure.
    const libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> public_decode =
        libuasset::decode_object_payload(package->package, 0U);
    CHECK(!public_decode.has_value());
    if (!public_decode.has_value()) {
        CHECK(public_decode.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(std::strcmp(public_decode.error().section.c_str(), "binary-reader") == 0);
        CHECK(public_decode.error().offset == 0U);
    }
    // The C API decode fails with the same category and keeps the output pointer.
    uasset_object_payload* object = reinterpret_cast<uasset_object_payload*>(1U);
    uasset_error error{};
    CHECK(uasset_package_decode_object_payload(package.get(), 0U, &object, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(object == reinterpret_cast<uasset_object_payload*>(1U));
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::strstr(error.message, "Truncated input") != nullptr);
    CHECK(std::strcmp(error.section, "binary-reader") == 0);
    // Classification keeps its separate EMPTY result with a cleared diagnostic.
    uasset_export_payload_state state = UASSET_EXPORT_PAYLOAD_MALFORMED;
    uasset_error detail{};
    CHECK(uasset_package_classify_export_payload(package.get(), 0U, &state, nullptr, &detail,
                                                 nullptr) == UASSET_OK);
    CHECK(state == UASSET_EXPORT_PAYLOAD_EMPTY);
    CHECK(detail.code == UASSET_OK);
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_compose_marker_forms(swapped);
        test_compose_exact_uclass_and_cdo(swapped);
        test_marker_boundaries(swapped);
        test_marker_truncation_and_zero_guid(swapped);
        test_script_and_tail_ranges(swapped);
        test_compose_rejections(swapped);
        test_classification_parity(swapped);
    }
    test_opaque_preservation_and_roundtrip();
    test_shared_predicates();
    for (const bool swapped : {false, true}) {
        test_empty_legacy_exact_uobject_direct_decode(swapped);
    }
    return GFailures == 0 ? 0 : 1;
}
