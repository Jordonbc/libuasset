// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/delegates.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr libuasset::Guid GFortnite{0x601d1886U, 0xac644f84U, 0xaa16d3deU, 0x0deac7d6U};

enum NameIndex : std::uint32_t {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_HOLDER,
    N_FUNC,
    N_FUNC_SUFFIX,
    N_DELEGATE_TYPE,
    N_INLINE_TYPE,
    N_SPARSE_TYPE,
    N_LEGACY_MULTICAST_TYPE,
    N_DELEGATE_VAL,
    N_MULTI_VAL
};

const char* const GNames[] = {
    "None",
    "/Script/CoreUObject",
    "Package",
    "Class",
    "Object",
    "Holder",
    "Func",
    "Func[bHasPayload]",
    "DelegateProperty",
    "MulticastInlineDelegateProperty",
    "MulticastSparseDelegateProperty",
    "MulticastDelegateProperty",
    "DelegateVal",
    "MultiVal",
};

void word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        const unsigned shift = static_cast<unsigned>(swapped ? 3U - index : index) * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void name(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number, bool swapped) {
    word(out, index, swapped);
    word(out, number, swapped);
}

void put_bool32(std::vector<std::uint8_t>& out, bool value, bool swapped) {
    word(out, value ? 1U : 0U, swapped);
}

Owner make_package(int32_t ue5, bool swapped, bool with_export = true) {
    Owner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return package;
    }
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = ue5;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    std::uint32_t index = 0U;
    for (const char* text : GNames) {
        CHECK(uasset_package_add_name(package.get(), text, &index, nullptr) == UASSET_OK);
    }
    uasset_import_info import{};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    import.class_name.index = N_CLASS;
    import.outer_index = -1;
    import.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    if (with_export) {
        const std::uint8_t holder_payload[] = {0x19U};
        uasset_export_info entry{};
        entry.class_index = -2;
        entry.object_name.index = N_HOLDER;
        entry.first_export_dependency = -1;
        CHECK(uasset_package_add_export(package.get(), &entry, holder_payload,
                                        sizeof(holder_payload), &index, nullptr) == UASSET_OK);
    }
    return package;
}

void set_payload_version(Owner& package, int32_t version) {
    if (version >= 0) {
        package->package.summary.custom_versions.set(GFortnite, version);
    }
}

std::vector<std::uint8_t> delegate_record(std::uint32_t object, std::uint32_t function,
                                          std::uint32_t number,
                                          const std::vector<std::uint8_t>& tail, bool swapped) {
    std::vector<std::uint8_t> out;
    word(out, object, swapped);
    name(out, function, number, swapped);
    out.insert(out.end(), tail.begin(), tail.end());
    return out;
}

struct PayloadProbe {
    std::size_t consume = 0U;
    std::size_t calls = 0U;
    std::size_t last_available = 0U;
    std::uint32_t schema_kind = 9U;
    std::uint64_t scalar = 0U;
};

uasset_status decode_payload_probe(void* user_data, const uint8_t* data, size_t available_size,
                                   uasset_delegate_payload_value* out_value, size_t* consumed,
                                   uasset_error* error) {
    (void)data;
    (void)error;
    PayloadProbe* state = static_cast<PayloadProbe*>(user_data);
    ++state->calls;
    state->last_available = available_size;
    if (state->consume > available_size) {
        return UASSET_ERROR_MALFORMED_PROPERTY;
    }
    out_value->schema_kind = state->schema_kind;
    out_value->scalar = state->scalar;
    *consumed = state->consume;
    return UASSET_OK;
}

constexpr std::size_t GMaxTextProbeTexts = 4U;

/** Scripted payload decoder returning distinct owned text values per call. */
struct TextPayloadProbe {
    std::size_t consume = 0U;
    std::size_t calls = 0U;
    const char* texts[GMaxTextProbeTexts] = {};
    std::size_t text_count = 0U;
};

/** Returns owned payload text per call to exercise release on compaction. */
uasset_status decode_text_payload_probe(void* user_data, const uint8_t* data, size_t available_size,
                                        uasset_delegate_payload_value* out_value, size_t* consumed,
                                        uasset_error* error) {
    (void)data;
    (void)error;
    TextPayloadProbe* state = static_cast<TextPayloadProbe*>(user_data);
    if (state->calls >= state->text_count || state->consume > available_size) {
        return UASSET_ERROR_MALFORMED_PROPERTY;
    }
    const char* text = state->texts[state->calls];
    const std::size_t length = std::strlen(text);
    char* buffer = static_cast<char*>(std::malloc(length + 1U));
    if (buffer == nullptr) {
        return UASSET_ERROR_INTERNAL;
    }
    std::memcpy(buffer, text, length + 1U);
    out_value->text.data = buffer;
    out_value->text.length = length;
    out_value->scalar = state->calls + 1U;
    ++state->calls;
    *consumed = state->consume;
    return UASSET_OK;
}

struct StreamFixture {
    Owner owner{nullptr, uasset_package_release};
    uasset_tagged_stream_range range{};
};

StreamFixture make_stream(const std::vector<std::uint8_t>& stream, int32_t ue5, bool swapped) {
    StreamFixture fixture;
    fixture.owner = make_package(ue5, swapped, false);
    if (fixture.owner == nullptr) {
        return fixture;
    }
    std::vector<std::uint8_t> payload = {0x77U};
    const std::size_t begin = payload.size();
    payload.push_back(0U); /* Root class-control byte. */
    payload.insert(payload.end(), stream.begin(), stream.end());
    const std::size_t end = payload.size();
    word(payload, 0U, swapped); /* Lazy GUID marker bool32 false. */
    payload.push_back(0x88U);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_HOLDER;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = static_cast<std::int64_t>(begin);
    entry.script_serialization_end_offset = static_cast<std::int64_t>(end);
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_export(fixture.owner.get(), &entry, payload.data(), payload.size(),
                                    &index, nullptr) == UASSET_OK);
    fixture.range = {begin, end - begin, index, 1};
    return fixture;
}

void modern_tag(std::vector<std::uint8_t>& stream, std::uint32_t property, std::uint32_t type,
                const std::vector<std::uint8_t>& value, bool swapped) {
    name(stream, property, 0U, swapped);
    name(stream, type, 0U, swapped);
    word(stream, 0U, swapped);
    word(stream, static_cast<std::uint32_t>(value.size()), swapped);
    stream.push_back(0U);
    stream.insert(stream.end(), value.begin(), value.end());
}

void legacy_tag(std::vector<std::uint8_t>& stream, std::uint32_t property, std::uint32_t type,
                std::uint32_t size, bool swapped) {
    name(stream, property, 0U, swapped);
    name(stream, type, 0U, swapped);
    word(stream, size, swapped);
    word(stream, 0U, swapped);
    stream.push_back(0U);
    stream.push_back(0U);
}

void test_single_delegate_versions_both_endian() {
    for (const bool swapped : {false, true}) {
        Owner package = make_package(1018, swapped);
        if (package == nullptr) {
            continue;
        }
        uasset_script_delegate_value value{};
        std::size_t consumed = 0U;

        const std::vector<std::uint8_t> unbound = delegate_record(0U, N_NONE, 0U, {}, swapped);
        CHECK(uasset_package_decode_script_delegate(package.get(), unbound.data(), unbound.size(),
                                                    nullptr, &value, &consumed,
                                                    nullptr) == UASSET_OK);
        CHECK(consumed == 12U && value.is_unbound == 1U && value.is_compactable == 1U &&
              value.has_function_name == 0U && value.reference_kind == UASSET_REFERENCE_NULL &&
              value.table_index == -1 && value.payload_offset == 0U && value.payload_size == 0U);
        uasset_script_delegate_value_release(&value);

        const std::vector<std::uint8_t> bound = delegate_record(1U, N_FUNC, 3U, {}, swapped);
        CHECK(uasset_package_decode_script_delegate(package.get(), bound.data(), bound.size(),
                                                    nullptr, &value, &consumed,
                                                    nullptr) == UASSET_OK);
        CHECK(consumed == 12U && value.is_unbound == 0U && value.is_compactable == 0U &&
              value.has_function_name == 1U && value.package_index == 1 &&
              value.reference_kind == UASSET_REFERENCE_EXPORT && value.table_index == 0 &&
              value.function_name.index == N_FUNC && value.function_name.number == 3U);
        uasset_script_delegate_value_release(&value);

        const std::vector<std::uint8_t> null_target = delegate_record(0U, N_FUNC, 0U, {}, swapped);
        CHECK(uasset_package_decode_script_delegate(package.get(), null_target.data(),
                                                    null_target.size(), nullptr, &value, &consumed,
                                                    nullptr) == UASSET_OK);
        CHECK(value.is_unbound == 0U && value.is_compactable == 1U &&
              value.has_function_name == 1U && value.reference_kind == UASSET_REFERENCE_NULL);
        uasset_script_delegate_value_release(&value);

        const std::vector<std::uint8_t> no_function = delegate_record(1U, N_NONE, 0U, {}, swapped);
        CHECK(uasset_package_decode_script_delegate(package.get(), no_function.data(),
                                                    no_function.size(), nullptr, &value, &consumed,
                                                    nullptr) == UASSET_OK);
        CHECK(value.is_unbound == 0U && value.is_compactable == 1U &&
              value.has_function_name == 0U && value.reference_kind == UASSET_REFERENCE_EXPORT);
        uasset_script_delegate_value_release(&value);

        std::vector<std::uint8_t> trailing = unbound;
        trailing.push_back(0xAAU);
        value = uasset_script_delegate_value{};
        value.struct_size = 77U;
        CHECK(uasset_package_decode_script_delegate(package.get(), trailing.data(), trailing.size(),
                                                    nullptr, &value, &consumed,
                                                    nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
              value.struct_size == 77U);

        /* v262 marker/payload variants. */
        set_payload_version(package, 262);
        std::vector<std::uint8_t> marker = unbound;
        put_bool32(marker, false, swapped);
        CHECK(uasset_package_decode_script_delegate(package.get(), marker.data(), marker.size(),
                                                    nullptr, &value, &consumed,
                                                    nullptr) == UASSET_OK);
        CHECK(consumed == 16U && value.has_payload_marker == 1U && value.payload_marker == 0U &&
              value.has_payload == 0U && value.payload_offset == 0U && value.payload_size == 0U);
        uasset_script_delegate_value_release(&value);

        std::vector<std::uint8_t> marker_payload = bound;
        put_bool32(marker_payload, true, swapped);
        marker_payload.insert(marker_payload.end(), {0x11U, 0x22U, 0x33U, 0x44U});
        PayloadProbe probe;
        probe.consume = 4U;
        probe.scalar = 0x5566U;
        uasset_delegate_payload_hook hook{};
        hook.struct_size = sizeof(hook);
        hook.user_data = &probe;
        hook.decode = decode_payload_probe;
        CHECK(uasset_package_decode_script_delegate(package.get(), marker_payload.data(),
                                                    marker_payload.size(), &hook, &value, &consumed,
                                                    nullptr) == UASSET_OK);
        CHECK(consumed == 20U && value.has_payload_marker == 1U && value.payload_marker == 1U &&
              value.has_payload == 1U && value.payload_offset == 16U && value.payload_size == 4U &&
              value.payload_schema_kind == 9U && value.payload_scalar == 0x5566U &&
              probe.calls == 1U);
        uasset_script_delegate_value_release(&value);

        value = uasset_script_delegate_value{};
        value.struct_size = 88U;
        CHECK(uasset_package_decode_script_delegate(
                  package.get(), marker_payload.data(), marker_payload.size(), nullptr, &value,
                  &consumed, nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
              value.struct_size == 88U);
        std::vector<std::uint8_t> bad_marker = unbound;
        word(bad_marker, 2U, swapped);
        CHECK(uasset_package_decode_script_delegate(package.get(), bad_marker.data(),
                                                    bad_marker.size(), nullptr, &value, &consumed,
                                                    nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
        PayloadProbe short_probe;
        short_probe.consume = 2U;
        hook.user_data = &short_probe;
        CHECK(uasset_package_decode_script_delegate(package.get(), marker_payload.data(),
                                                    marker_payload.size(), &hook, &value, &consumed,
                                                    nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);

        /* v263 compact suffix/payload variants, including non-zero name number. */
        set_payload_version(package, 263);
        const std::vector<std::uint8_t> plain = delegate_record(1U, N_FUNC, 0U, {}, swapped);
        CHECK(uasset_package_decode_script_delegate(package.get(), plain.data(), plain.size(),
                                                    nullptr, &value, &consumed,
                                                    nullptr) == UASSET_OK);
        CHECK(consumed == 12U && value.compact_payload_suffix == 0U && value.has_payload == 0U);
        uasset_script_delegate_value_release(&value);

        const std::vector<std::uint8_t> suffix =
            delegate_record(1U, N_FUNC_SUFFIX, 5U, {0x11U, 0x22U, 0x33U, 0x44U}, swapped);
        probe = PayloadProbe{};
        probe.consume = 4U;
        probe.scalar = 0x7788U;
        hook.user_data = &probe;
        CHECK(uasset_package_decode_script_delegate(package.get(), suffix.data(), suffix.size(),
                                                    &hook, &value, &consumed,
                                                    nullptr) == UASSET_OK);
        CHECK(consumed == 16U && value.compact_payload_suffix == 1U && value.has_payload == 1U &&
              value.payload_offset == 12U && value.payload_size == 4U &&
              value.function_name.number == 5U && value.payload_scalar == 0x7788U);
        uasset_script_delegate_value_release(&value);

        value = uasset_script_delegate_value{};
        value.struct_size = 99U;
        CHECK(uasset_package_decode_script_delegate(package.get(), suffix.data(), suffix.size(),
                                                    nullptr, &value, &consumed,
                                                    nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
              value.struct_size == 99U);

        const std::vector<std::uint8_t> suffix_zero =
            delegate_record(1U, N_FUNC_SUFFIX, 0U, {}, swapped);
        probe = PayloadProbe{};
        probe.consume = 0U;
        CHECK(uasset_package_decode_script_delegate(package.get(), suffix_zero.data(),
                                                    suffix_zero.size(), &hook, &value, &consumed,
                                                    nullptr) == UASSET_OK);
        CHECK(consumed == 12U && value.has_payload == 1U && value.reserved0 == 1U &&
              value.payload_offset == 12U && value.payload_size == 0U);
        uasset_script_delegate_value_release(&value);
    }
}

void test_multicast_versions_both_endian() {
    for (const bool swapped : {false, true}) {
        Owner package = make_package(1018, swapped);
        if (package == nullptr) {
            continue;
        }
        set_payload_version(package, 263);
        const std::vector<std::uint8_t> first = delegate_record(1U, N_FUNC, 0U, {}, swapped);
        const std::vector<std::uint8_t> second = delegate_record(0U, N_NONE, 0U, {}, swapped);

        std::vector<std::uint8_t> empty;
        word(empty, 0U, swapped);
        uasset_delegate_list_value* list = nullptr;
        CHECK(uasset_package_decode_multicast_delegate(package.get(), empty.data(), empty.size(),
                                                       nullptr, &list, nullptr) == UASSET_OK &&
              list != nullptr && uasset_delegate_list_count(list) == 0U);
        uasset_delegate_list_release(list);
        list = nullptr;

        std::vector<std::uint8_t> valid;
        word(valid, 2U, swapped);
        valid.insert(valid.end(), first.begin(), first.end());
        valid.insert(valid.end(), second.begin(), second.end());
        CHECK(uasset_package_decode_multicast_delegate(package.get(), valid.data(), valid.size(),
                                                       nullptr, &list, nullptr) == UASSET_OK &&
              list != nullptr && uasset_delegate_list_count(list) == 1U);
        const uasset_script_delegate_value* entry = nullptr;
        CHECK(uasset_delegate_list_get(list, 0U, &entry, nullptr) == UASSET_OK &&
              entry != nullptr && entry->package_index == 1 && entry->is_compactable == 0U &&
              entry->has_function_name == 1U);
        CHECK(uasset_delegate_list_get(list, 1U, &entry, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_delegate_list_release(list);
        list = nullptr;

        const std::vector<std::uint8_t> third = delegate_record(1U, N_FUNC, 4U, {}, swapped);
        std::vector<std::uint8_t> compacted_order;
        word(compacted_order, 4U, swapped);
        compacted_order.insert(compacted_order.end(), third.begin(), third.end());
        compacted_order.insert(compacted_order.end(), second.begin(), second.end());
        compacted_order.insert(compacted_order.end(), first.begin(), first.end());
        compacted_order.insert(compacted_order.end(), second.begin(), second.end());
        CHECK(uasset_package_decode_multicast_delegate(package.get(), compacted_order.data(),
                                                       compacted_order.size(), nullptr, &list,
                                                       nullptr) == UASSET_OK &&
              list != nullptr && uasset_delegate_list_count(list) == 2U);
        CHECK(uasset_delegate_list_get(list, 0U, &entry, nullptr) == UASSET_OK &&
              entry != nullptr && entry->function_name.number == 4U && entry->is_compactable == 0U);
        CHECK(uasset_delegate_list_get(list, 1U, &entry, nullptr) == UASSET_OK &&
              entry != nullptr && entry->function_name.number == 0U && entry->package_index == 1 &&
              entry->is_compactable == 0U);
        CHECK(uasset_delegate_list_get(list, 2U, &entry, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_delegate_list_release(list);
        list = nullptr;

        std::vector<std::uint8_t> negative;
        word(negative, 0xFFFFFFFFU, swapped);
        CHECK(uasset_package_decode_multicast_delegate(package.get(), negative.data(),
                                                       negative.size(), nullptr, &list,
                                                       nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
        std::vector<std::uint8_t> trailing = valid;
        trailing.push_back(0xAAU);
        CHECK(uasset_package_decode_multicast_delegate(package.get(), trailing.data(),
                                                       trailing.size(), nullptr, &list,
                                                       nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);

        const std::vector<std::uint8_t> suffix =
            delegate_record(1U, N_FUNC_SUFFIX, 0U, {0x11U, 0x22U, 0x33U, 0x44U}, swapped);
        std::vector<std::uint8_t> payload_list;
        word(payload_list, 2U, swapped);
        payload_list.insert(payload_list.end(), suffix.begin(), suffix.end());
        payload_list.insert(payload_list.end(), first.begin(), first.end());
        PayloadProbe probe;
        probe.consume = 4U;
        probe.scalar = 0x1234U;
        uasset_delegate_payload_hook hook{};
        hook.struct_size = sizeof(hook);
        hook.user_data = &probe;
        hook.decode = decode_payload_probe;
        CHECK(uasset_package_decode_multicast_delegate(package.get(), payload_list.data(),
                                                       payload_list.size(), &hook, &list,
                                                       nullptr) == UASSET_OK &&
              list != nullptr && uasset_delegate_list_count(list) == 2U);
        CHECK(probe.calls == 1U && probe.last_available == 16U);
        CHECK(uasset_delegate_list_get(list, 0U, &entry, nullptr) == UASSET_OK &&
              entry != nullptr && entry->has_payload == 1U && entry->payload_offset == 12U &&
              entry->payload_size == 4U && entry->compact_payload_suffix == 1U &&
              entry->payload_scalar == 0x1234U);
        CHECK(uasset_delegate_list_get(list, 1U, &entry, nullptr) == UASSET_OK &&
              entry != nullptr && entry->has_payload == 0U && entry->payload_offset == 0U &&
              entry->payload_size == 0U);
        uasset_delegate_list_release(list);
        list = nullptr;
        CHECK(uasset_package_decode_multicast_delegate(package.get(), payload_list.data(),
                                                       payload_list.size(), nullptr, &list,
                                                       nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
              list == nullptr);

        const std::vector<std::uint8_t> compactable_payload =
            delegate_record(0U, N_FUNC_SUFFIX, 0U, {0xAAU, 0xBBU, 0xCCU, 0xDDU}, swapped);
        std::vector<std::uint8_t> text_list;
        word(text_list, 2U, swapped);
        text_list.insert(text_list.end(), compactable_payload.begin(), compactable_payload.end());
        text_list.insert(text_list.end(), suffix.begin(), suffix.end());
        TextPayloadProbe text_probe;
        text_probe.consume = 4U;
        text_probe.texts[0] = "removed";
        text_probe.texts[1] = "kept";
        text_probe.text_count = 2U;
        hook.user_data = &text_probe;
        hook.decode = decode_text_payload_probe;
        CHECK(uasset_package_decode_multicast_delegate(package.get(), text_list.data(),
                                                       text_list.size(), &hook, &list,
                                                       nullptr) == UASSET_OK &&
              list != nullptr && uasset_delegate_list_count(list) == 1U);
        CHECK(text_probe.calls == 2U);
        CHECK(uasset_delegate_list_get(list, 0U, &entry, nullptr) == UASSET_OK &&
              entry != nullptr && entry->has_payload == 1U && entry->payload_text.length == 4U &&
              entry->payload_text.data != nullptr &&
              std::memcmp(entry->payload_text.data, "kept", 4U) == 0 &&
              entry->payload_scalar == 2U);
        uasset_delegate_list_release(list);
        list = nullptr;

        set_payload_version(package, 262);
        std::vector<std::uint8_t> v262;
        word(v262, 1U, swapped);
        v262.insert(v262.end(), first.begin(), first.end());
        put_bool32(v262, false, swapped);
        CHECK(uasset_package_decode_multicast_delegate(package.get(), v262.data(), v262.size(),
                                                       nullptr, &list, nullptr) == UASSET_OK &&
              list != nullptr && uasset_delegate_list_count(list) == 1U);
        CHECK(uasset_delegate_list_get(list, 0U, &entry, nullptr) == UASSET_OK &&
              entry != nullptr && entry->has_payload_marker == 1U && entry->payload_marker == 0U);
        uasset_delegate_list_release(list);
        list = nullptr;

        std::vector<std::uint8_t> v262_payload = v262;
        v262_payload[v262_payload.size() - (swapped ? 1U : 4U)] = 1U;
        v262_payload.insert(v262_payload.end(), {0x55U, 0x66U});
        probe = PayloadProbe{};
        probe.consume = 2U;
        hook.user_data = &probe;
        hook.decode = decode_payload_probe;
        CHECK(uasset_package_decode_multicast_delegate(package.get(), v262_payload.data(),
                                                       v262_payload.size(), &hook, &list,
                                                       nullptr) == UASSET_OK &&
              list != nullptr && uasset_delegate_list_count(list) == 1U);
        CHECK(uasset_delegate_list_get(list, 0U, &entry, nullptr) == UASSET_OK &&
              entry != nullptr && entry->payload_marker == 1U && entry->payload_offset == 16U &&
              entry->payload_size == 2U && probe.calls == 1U);
        uasset_delegate_list_release(list);
    }
}

void test_property_getters_both_endian() {
    for (const bool swapped : {false, true}) {
        Owner package = make_package(1018, swapped);
        if (package == nullptr) {
            continue;
        }
        set_payload_version(package, 263);
        const std::vector<std::uint8_t> single = delegate_record(1U, N_FUNC, 0U, {}, swapped);
        std::vector<std::uint8_t> multicast;
        word(multicast, 1U, swapped);
        multicast.insert(multicast.end(), single.begin(), single.end());
        std::vector<std::uint8_t> stream;
        modern_tag(stream, N_DELEGATE_VAL, N_DELEGATE_TYPE, single, swapped);
        modern_tag(stream, N_MULTI_VAL, N_INLINE_TYPE, multicast, swapped);
        modern_tag(stream, N_MULTI_VAL, N_SPARSE_TYPE, multicast, swapped);
        name(stream, N_NONE, 0U, swapped);
        StreamFixture fixture = make_stream(stream, 1018, swapped);
        if (fixture.owner == nullptr) {
            continue;
        }
        set_payload_version(fixture.owner, 263);
        uasset_script_delegate_value value{};
        CHECK(uasset_package_get_delegate_property(fixture.owner.get(), &fixture.range, 0U, nullptr,
                                                   &value, nullptr) == UASSET_OK);
        CHECK(value.package_index == 1 && value.reference_kind == UASSET_REFERENCE_EXPORT &&
              value.is_compactable == 0U && value.function_name.index == N_FUNC);
        uasset_script_delegate_value_release(&value);
        for (std::uint32_t ordinal = 1U; ordinal <= 2U; ++ordinal) {
            uasset_delegate_list_value* list = nullptr;
            CHECK(uasset_package_get_multicast_delegate_property(fixture.owner.get(),
                                                                 &fixture.range, ordinal, nullptr,
                                                                 &list, nullptr) == UASSET_OK &&
                  list != nullptr && uasset_delegate_list_count(list) == 1U);
            const uasset_script_delegate_value* entry = nullptr;
            CHECK(uasset_delegate_list_get(list, 0U, &entry, nullptr) == UASSET_OK &&
                  entry != nullptr && entry->package_index == 1 &&
                  entry->function_name.index == N_FUNC && entry->is_compactable == 0U);
            uasset_delegate_list_release(list);
        }
    }

    /* Legacy single and multicast delegate tags, both endian. */
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> record = delegate_record(1U, N_FUNC, 0U, {}, swapped);
        std::vector<std::uint8_t> multicast;
        word(multicast, 1U, swapped);
        multicast.insert(multicast.end(), record.begin(), record.end());
        std::vector<std::uint8_t> stream;
        legacy_tag(stream, N_DELEGATE_VAL, N_DELEGATE_TYPE,
                   static_cast<std::uint32_t>(record.size()), swapped);
        stream.insert(stream.end(), record.begin(), record.end());
        legacy_tag(stream, N_MULTI_VAL, N_LEGACY_MULTICAST_TYPE,
                   static_cast<std::uint32_t>(multicast.size()), swapped);
        stream.insert(stream.end(), multicast.begin(), multicast.end());
        name(stream, N_NONE, 0U, swapped);
        StreamFixture fixture = make_stream(stream, 1011, swapped);
        if (fixture.owner == nullptr) {
            continue;
        }
        set_payload_version(fixture.owner, 263);
        uasset_script_delegate_value value{};
        CHECK(uasset_package_get_delegate_property(fixture.owner.get(), &fixture.range, 0U, nullptr,
                                                   &value, nullptr) == UASSET_OK);
        CHECK(value.package_index == 1 && value.function_name.index == N_FUNC);
        uasset_script_delegate_value_release(&value);
        uasset_delegate_list_value* list = nullptr;
        CHECK(uasset_package_get_multicast_delegate_property(
                  fixture.owner.get(), &fixture.range, 1U, nullptr, &list, nullptr) == UASSET_OK &&
              list != nullptr && uasset_delegate_list_count(list) == 1U);
        const uasset_script_delegate_value* entry = nullptr;
        CHECK(uasset_delegate_list_get(list, 0U, &entry, nullptr) == UASSET_OK &&
              entry != nullptr && entry->package_index == 1 &&
              entry->function_name.index == N_FUNC);
        uasset_delegate_list_release(list);
    }
}

} // namespace

int main() {
    test_single_delegate_versions_both_endian();
    test_multicast_versions_both_endian();
    test_property_getters_both_endian();
    return GFailures == 0 ? 0 : 1;
}
