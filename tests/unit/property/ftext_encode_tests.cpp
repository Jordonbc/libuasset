// SPDX-License-Identifier: MPL-2.0

#include "support/property/ftext_encode_fixture.h"
#include <libuasset/advanced/property/ftext.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {
using namespace ftext_encode_test;

unsigned GFailures = 0;

#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

bool equal_bytes(const std::vector<std::uint8_t>& actual,
                 const std::vector<std::uint8_t>& expected) {
    return actual.size() == expected.size() &&
           (actual.empty() || std::memcmp(actual.data(), expected.data(), actual.size()) == 0);
}

void test_number_formatting_options() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        CHECK(p != nullptr);
        if (!p)
            continue;
        uasset_number_formatting_options options{};
        options.struct_size = sizeof(options);
        options.always_sign = 0U;
        options.use_grouping = 1U;
        options.rounding_mode = 3U;
        options.always_sign_serialized = 0U;
        options.minimum_integral_digits = 1;
        options.maximum_integral_digits = 2;
        options.minimum_fractional_digits = 3;
        options.maximum_fractional_digits = 4;
        std::uint8_t output[25]{};
        CHECK(uasset_ftext_encode_number_formatting_options(p.get(), &options, output, 21U,
                                                            nullptr) == UASSET_OK);
        std::vector<std::uint8_t> expected;
        append_i32(expected, 1, swapped);
        append_i8(expected, 3U);
        append_i32(expected, 1, swapped);
        append_i32(expected, 2, swapped);
        append_i32(expected, 3, swapped);
        append_i32(expected, 4, swapped);
        CHECK(expected.size() == 21U && std::memcmp(output, expected.data(), expected.size()) == 0);
        options.always_sign = 1U;
        options.always_sign_serialized = 1U;
        CHECK(uasset_ftext_encode_number_formatting_options(p.get(), &options, output, 25U,
                                                            nullptr) == UASSET_OK);
        expected.clear();
        append_i32(expected, 1, swapped);
        append_i32(expected, 1, swapped);
        append_i8(expected, 3U);
        append_i32(expected, 1, swapped);
        append_i32(expected, 2, swapped);
        append_i32(expected, 3, swapped);
        append_i32(expected, 4, swapped);
        CHECK(expected.size() == 25U && std::memcmp(output, expected.data(), expected.size()) == 0);
        // Wrong output size, bad rounding, unsynchronized AlwaysSign.
        std::uint8_t untouched[25];
        std::memset(untouched, 0xaa, sizeof(untouched));
        uasset_error error{};
        CHECK(uasset_ftext_encode_number_formatting_options(
                  p.get(), &options, untouched, 21U, &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(untouched[0] == 0xaa && untouched[24] == 0xaa);
        options.rounding_mode = 7U;
        CHECK(uasset_ftext_encode_number_formatting_options(
                  p.get(), &options, output, 25U, &error) == UASSET_ERROR_INVALID_ARGUMENT);
        options.rounding_mode = 0U;
        options.always_sign = 1U;
        options.always_sign_serialized = 0U;
        CHECK(uasset_ftext_encode_number_formatting_options(
                  p.get(), &options, output, 21U, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    }
}

void test_none_and_base_histories() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        CHECK(p != nullptr);
        if (!p)
            continue;
        set_editor(p, static_cast<std::int32_t>(GEditorInvariantKeyStability));
        // None with no invariant string.
        Desc none = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NONE);
        CHECK(none != nullptr);
        if (none) {
            Encoded encoded = encode(p, none.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(0xffU);
            word(expected, 0U, swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        // None with a culture-invariant string.
        Desc invariant = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NONE);
        Str ci = make_ansi("CI");
        if (invariant && ci) {
            CHECK(uasset_ftext_encode_desc_set_none_invariant(invariant.get(), 1U, ci.get(),
                                                              nullptr) == UASSET_OK);
            Encoded encoded = encode(p, invariant.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(0xffU);
            word(expected, 1U, swapped);
            append_fstring_ansi(expected, "CI", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        // Save-only flags are masked to zero; unknown flags are refused at create.
        Desc masked = make_desc(0x15U, UASSET_FTEXT_ENCODE_HISTORY_NONE);
        CHECK(masked != nullptr);
        if (masked) {
            Encoded encoded = encode(p, masked.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0x01U, swapped);
            expected.push_back(0xffU);
            word(expected, 0U, swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        uasset_ftext_encode_desc* invalid_desc = nullptr;
        uasset_error error{};
        CHECK(uasset_ftext_encode_desc_create(0x20U, &invalid_desc, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(invalid_desc == nullptr);
        // Older EditorObjectVersion omits the invariant marker entirely.
        set_editor(p, static_cast<std::int32_t>(GEditorInvariantKeyStability) - 1);
        Desc old_none = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NONE);
        if (old_none) {
            Encoded encoded = encode(p, old_none.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(0xffU);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        Desc old_invariant = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NONE);
        if (old_invariant && ci) {
            CHECK(uasset_ftext_encode_desc_set_none_invariant(old_invariant.get(), 1U, ci.get(),
                                                              nullptr) == UASSET_OK);
            CHECK(encode(p, old_invariant.get()).status == UASSET_ERROR_UNSUPPORTED_VERSION);
        }
    }

    // Base history without dev notes, with UTF-16 source, and gated dev notes.
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        CHECK(p != nullptr);
        if (!p)
            continue;
        Str ns = make_ansi("NS");
        Str key = make_ansi("KEY");
        Str source = make_ansi("Source");
        Desc base = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_BASE);
        CHECK(base && ns && key && source);
        if (base && ns && key && source) {
            CHECK(uasset_ftext_encode_desc_set_base(base.get(), ns.get(), key.get(), source.get(),
                                                    nullptr, nullptr) == UASSET_OK);
            Encoded encoded = encode(p, base.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(0U);
            append_fstring_ansi(expected, "NS", swapped);
            append_fstring_ansi(expected, "KEY", swapped);
            append_fstring_ansi(expected, "Source", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        const char16_t wide_text[] = {u'H', u'i', 0x03a9};
        Str wide = make_utf16(wide_text, 3U);
        Desc wide_desc = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_BASE);
        if (wide_desc && ns && key && wide) {
            CHECK(uasset_ftext_encode_desc_set_base(wide_desc.get(), ns.get(), key.get(),
                                                    wide.get(), nullptr, nullptr) == UASSET_OK);
            Encoded encoded = encode(p, wide_desc.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(0U);
            append_fstring_ansi(expected, "NS", swapped);
            append_fstring_ansi(expected, "KEY", swapped);
            append_fstring_utf16(expected, u"Hi\u03a9", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        // DevNotes serialized when FortniteMain >= 260 and not filter-editor-only.
        set_fortnite(p, 260);
        Str notes = make_ansi("DN");
        Desc notes_desc = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_BASE);
        if (notes_desc && ns && key && source && notes) {
            CHECK(uasset_ftext_encode_desc_set_base(notes_desc.get(), ns.get(), key.get(),
                                                    source.get(), notes.get(),
                                                    nullptr) == UASSET_OK);
            Encoded encoded = encode(p, notes_desc.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(0U);
            append_fstring_ansi(expected, "NS", swapped);
            append_fstring_ansi(expected, "KEY", swapped);
            append_fstring_ansi(expected, "Source", swapped);
            append_fstring_ansi(expected, "DN", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        set_fortnite(p, 259);
        if (notes_desc) {
            CHECK(encode(p, notes_desc.get()).status == UASSET_ERROR_UNSUPPORTED_VERSION);
        }
        // Serialized history cannot carry the culture-invariant flag.
        Desc flagged =
            make_desc(UASSET_FTEXT_FLAG_CULTURE_INVARIANT, UASSET_FTEXT_ENCODE_HISTORY_BASE);
        if (flagged && ns && key && source) {
            CHECK(uasset_ftext_encode_desc_set_base(flagged.get(), ns.get(), key.get(),
                                                    source.get(), nullptr, nullptr) == UASSET_OK);
            CHECK(encode(p, flagged.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
        // Base requires all core strings.
        Desc incomplete = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_BASE);
        if (incomplete && ns && key) {
            CHECK(uasset_ftext_encode_desc_set_base(incomplete.get(), ns.get(), key.get(), nullptr,
                                                    nullptr,
                                                    nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(encode(p, incomplete.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
        // Out-of-range history is refused by the setter.
        uasset_ftext_encode_desc* bad_history = nullptr;
        CHECK(uasset_ftext_encode_desc_create(0U, &bad_history, nullptr) == UASSET_OK &&
              bad_history != nullptr);
        if (bad_history) {
            CHECK(uasset_ftext_encode_desc_set_history(bad_history, 13, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            uasset_ftext_encode_desc_release(bad_history);
        }
    }
}

void test_format_histories() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        CHECK(p != nullptr);
        if (!p)
            continue;
        set_editor(p, static_cast<std::int32_t>(GEditorInvariantKeyStability));
        Desc nested_desc = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NONE);
        if (!nested_desc)
            continue;
        Encoded nested_encoded = encode(p, nested_desc.get());
        CHECK(nested_encoded.status == UASSET_OK);
        const std::vector<std::uint8_t>& nested = nested_encoded.bytes;
        std::vector<std::uint8_t> prefix;
        word(prefix, 0U, swapped);

        // NamedFormat count 0.
        Desc named0 = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NAMED_FORMAT);
        if (named0) {
            CHECK(uasset_ftext_encode_desc_set_format_text(named0.get(), nested.data(),
                                                           nested.size(), nullptr) == UASSET_OK);
            Encoded encoded = encode(p, named0.get());
            std::vector<std::uint8_t> expected = prefix;
            expected.push_back(1U);
            expected.insert(expected.end(), nested.begin(), nested.end());
            append_i32(expected, 0, swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        // NamedFormat count 1 requires and validates the U-001 hook.
        Desc named1 = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NAMED_FORMAT);
        const std::vector<std::uint8_t> key_bytes{0x11U, 0x22U};
        const std::vector<std::uint8_t> value_wire = arg_int_wire(5, swapped);
        if (named1) {
            CHECK(uasset_ftext_encode_desc_set_format_text(named1.get(), nested.data(),
                                                           nested.size(), nullptr) == UASSET_OK);
            const std::uint8_t* key_ptr = key_bytes.data();
            const std::uint8_t* value_ptr = value_wire.data();
            const std::size_t key_size = key_bytes.size();
            const std::size_t value_size = value_wire.size();
            CHECK(uasset_ftext_encode_desc_set_named_format(named1.get(), &key_ptr, &key_size,
                                                            &value_ptr, &value_size, 1U,
                                                            nullptr) == UASSET_OK);
            CHECK(encode(p, named1.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
            KeyHookState hook_state{};
            uasset_ftext_named_format_hook hook{};
            hook.struct_size = sizeof(hook);
            hook.user_data = &hook_state;
            hook.decode = &key_hook;
            uasset_ftext_decode_gates gates = make_gates();
            gates.named_format_hook = &hook;
            Encoded encoded = encode(p, named1.get(), &gates);
            std::vector<std::uint8_t> expected = prefix;
            expected.push_back(1U);
            expected.insert(expected.end(), nested.begin(), nested.end());
            append_i32(expected, 1, swapped);
            expected.insert(expected.end(), key_bytes.begin(), key_bytes.end());
            expected.insert(expected.end(), value_wire.begin(), value_wire.end());
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
            CHECK(hook_state.calls == 1U);
            hook_state.bad_consumed = true;
            CHECK(encode(p, named1.get(), &gates).status == UASSET_ERROR_INVALID_ARGUMENT);
            hook_state.bad_consumed = false;
            hook_state.fail = true;
            CHECK(encode(p, named1.get(), &gates).status != UASSET_OK);
        }
        // OrderedFormat with two argument value wires.
        Desc ordered = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_ORDERED_FORMAT);
        const std::vector<std::uint8_t> first = arg_int_wire(1, swapped);
        const std::vector<std::uint8_t> second = arg_float_wire(0x3f800000U, swapped);
        if (ordered) {
            CHECK(uasset_ftext_encode_desc_set_format_text(ordered.get(), nested.data(),
                                                           nested.size(), nullptr) == UASSET_OK);
            const std::uint8_t* values[] = {first.data(), second.data()};
            const std::size_t sizes[] = {first.size(), second.size()};
            CHECK(uasset_ftext_encode_desc_set_ordered_arguments(ordered.get(), values, sizes, 2U,
                                                                 nullptr) == UASSET_OK);
            Encoded encoded = encode(p, ordered.get());
            std::vector<std::uint8_t> expected = prefix;
            expected.push_back(2U);
            expected.insert(expected.end(), nested.begin(), nested.end());
            append_i32(expected, 2, swapped);
            expected.insert(expected.end(), first.begin(), first.end());
            expected.insert(expected.end(), second.begin(), second.end());
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        // ArgumentFormat float and gated int-width variants.
        std::vector<std::uint8_t> data_wire;
        append_fstring_ansi(data_wire, "Arg", swapped);
        data_wire.push_back(2U);
        word(data_wire, 0x40000000U, swapped);
        Desc arg_fmt = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_ARGUMENT_FORMAT);
        if (arg_fmt) {
            CHECK(uasset_ftext_encode_desc_set_format_text(arg_fmt.get(), nested.data(),
                                                           nested.size(), nullptr) == UASSET_OK);
            const std::uint8_t* values[] = {data_wire.data()};
            const std::size_t sizes[] = {data_wire.size()};
            CHECK(uasset_ftext_encode_desc_set_argument_data(arg_fmt.get(), values, sizes, 1U,
                                                             nullptr) == UASSET_OK);
            CHECK(encode(p, arg_fmt.get()).status == UASSET_ERROR_SCHEMA_UNRESOLVED);
            uasset_ftext_decode_gates gates = make_gates();
            gates.argument_name_is_fstring = 2U;
            gates.argument_data_has_variant_type = 2U;
            Encoded encoded = encode(p, arg_fmt.get(), &gates);
            std::vector<std::uint8_t> expected = prefix;
            expected.push_back(3U);
            expected.insert(expected.end(), nested.begin(), nested.end());
            append_i32(expected, 1, swapped);
            expected.insert(expected.end(), data_wire.begin(), data_wire.end());
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        std::vector<std::uint8_t> int_data;
        append_fstring_ansi(int_data, "A", swapped);
        int_data.push_back(0U);
        append_i64(int_data, 7, swapped);
        Desc int_fmt = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_ARGUMENT_FORMAT);
        if (int_fmt) {
            CHECK(uasset_ftext_encode_desc_set_format_text(int_fmt.get(), nested.data(),
                                                           nested.size(), nullptr) == UASSET_OK);
            const std::uint8_t* values[] = {int_data.data()};
            const std::size_t sizes[] = {int_data.size()};
            CHECK(uasset_ftext_encode_desc_set_argument_data(int_fmt.get(), values, sizes, 1U,
                                                             nullptr) == UASSET_OK);
            uasset_ftext_decode_gates gates = make_gates();
            gates.argument_name_is_fstring = 2U;
            gates.argument_data_has_variant_type = 2U;
            CHECK(encode(p, int_fmt.get(), &gates).status == UASSET_ERROR_SCHEMA_UNRESOLVED);
            gates.argument_data_int64_support = 2U;
            Encoded encoded = encode(p, int_fmt.get(), &gates);
            CHECK(encoded.status == UASSET_OK);
        }
        // FormatText is required for all format histories.
        Desc no_format = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_ORDERED_FORMAT);
        if (no_format) {
            CHECK(encode(p, no_format.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
}

void test_encode_record_and_gates() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        CHECK(p != nullptr);
        if (!p)
            continue;
        set_editor(p, static_cast<std::int32_t>(GEditorInvariantKeyStability));
        Str ns = make_ansi("N");
        Str key = make_ansi("K");
        Str src = make_ansi("S");
        Desc base = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_BASE);
        if (!base || !ns || !key || !src)
            continue;
        CHECK(uasset_ftext_encode_desc_set_base(base.get(), ns.get(), key.get(), src.get(), nullptr,
                                                nullptr) == UASSET_OK);
        Encoded encoded = encode(p, base.get());
        CHECK(encoded.status == UASSET_OK);
        std::uint8_t* raw = nullptr;
        std::size_t size = 0;
        std::size_t consumed = 0;
        uasset_error error{};
        CHECK(uasset_ftext_encode_record(p.get(), encoded.bytes.data(), encoded.bytes.size(),
                                         nullptr, &raw, &size, &consumed, nullptr) == UASSET_OK);
        Buffer owner(raw, uasset_buffer_release);
        CHECK(size == encoded.bytes.size() && consumed == size &&
              std::memcmp(raw, encoded.bytes.data(), size) == 0);
        // Truncated input fails without changing caller outputs.
        raw = reinterpret_cast<std::uint8_t*>(0x1);
        size = 77U;
        consumed = 88U;
        CHECK(uasset_ftext_encode_record(p.get(), encoded.bytes.data(), encoded.bytes.size() - 1U,
                                         nullptr, &raw, &size, &consumed, &error) != UASSET_OK);
        CHECK(raw == reinterpret_cast<std::uint8_t*>(0x1) && size == 77U && consumed == 88U);
        // Invalid gate structures fail closed.
        uasset_ftext_decode_gates bad_struct = make_gates();
        bad_struct.struct_size = 1U;
        CHECK(uasset_ftext_encode_record(p.get(), encoded.bytes.data(), encoded.bytes.size(),
                                         &bad_struct, &raw, &size, &consumed,
                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_ftext_decode_gates reserved = make_gates();
        reserved.reserved[0] = 1U;
        CHECK(uasset_ftext_encode_record(p.get(), encoded.bytes.data(), encoded.bytes.size(),
                                         &reserved, &raw, &size, &consumed,
                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
        // NamedFormat count 1 with a malformed FString key fails through record encode.
        Desc nested = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NONE);
        Encoded nested_encoded = encode(p, nested.get());
        std::vector<std::uint8_t> named_wire;
        word(named_wire, 0U, swapped);
        named_wire.push_back(1U);
        named_wire.insert(named_wire.end(), nested_encoded.bytes.begin(),
                          nested_encoded.bytes.end());
        append_i32(named_wire, 1, swapped);
        named_wire.push_back(0x33U);
        const std::vector<std::uint8_t> arg = arg_int_wire(1, swapped);
        named_wire.insert(named_wire.end(), arg.begin(), arg.end());
        raw = reinterpret_cast<std::uint8_t*>(0x1);
        size = 77U;
        consumed = 0U;
        CHECK(uasset_ftext_encode_record(p.get(), named_wire.data(), named_wire.size(), nullptr,
                                         &raw, &size, &consumed,
                                         &error) == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(raw == reinterpret_cast<std::uint8_t*>(0x1) && size == 77U);
    }
}
/* Maps one wire key byte to an owned key text with ordering distinct from wire bytes. */
uasset_status sorting_key_hook(void* /*user_data*/, const uint8_t* data, size_t available,
                               size_t* consumed, uasset_string* out_text, uasset_error*) {
    if (data == nullptr || available < 1U || out_text == nullptr || consumed == nullptr)
        return UASSET_ERROR_MALFORMED_PROPERTY;
    const char mapped = data[0] == 1U ? 'b' : data[0] == 2U ? 'A' : 'x';
    char* heap = static_cast<char*>(std::malloc(2U));
    if (heap == nullptr)
        return UASSET_ERROR_INTERNAL;
    heap[0] = mapped;
    heap[1] = '\0';
    out_text->data = heap;
    out_text->length = 1U;
    *consumed = 1U;
    return UASSET_OK;
}

void test_named_format_hook_sorts_keys() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        CHECK(p != nullptr);
        if (!p)
            continue;
        set_editor(p, static_cast<std::int32_t>(GEditorInvariantKeyStability));
        Desc nested = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NONE);
        if (!nested)
            continue;
        Encoded nested_encoded = encode(p, nested.get());
        CHECK(nested_encoded.status == UASSET_OK);
        Desc desc = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NAMED_FORMAT);
        if (!desc)
            continue;
        CHECK(uasset_ftext_encode_desc_set_format_text(desc.get(), nested_encoded.bytes.data(),
                                                       nested_encoded.bytes.size(),
                                                       nullptr) == UASSET_OK);
        const std::vector<std::uint8_t> key_b = {1U};
        const std::vector<std::uint8_t> key_a = {2U};
        const std::vector<std::uint8_t> value_b = arg_int_wire(11, swapped);
        const std::vector<std::uint8_t> value_a = arg_int_wire(22, swapped);
        const std::uint8_t* keys[] = {key_b.data(), key_a.data()};
        const std::size_t key_sizes[] = {key_b.size(), key_a.size()};
        const std::uint8_t* values[] = {value_b.data(), value_a.data()};
        const std::size_t value_sizes[] = {value_b.size(), value_a.size()};
        CHECK(uasset_ftext_encode_desc_set_named_format(desc.get(), keys, key_sizes, values,
                                                        value_sizes, 2U, nullptr) == UASSET_OK);
        uasset_ftext_named_format_hook hook{};
        hook.struct_size = sizeof(hook);
        hook.decode = &sorting_key_hook;
        uasset_ftext_decode_gates gates = make_gates();
        gates.named_format_hook = &hook;
        const Encoded encoded = encode(p, desc.get(), &gates);
        CHECK(encoded.status == UASSET_OK);
        if (encoded.status != UASSET_OK)
            continue;
        std::vector<std::uint8_t> expected;
        word(expected, 0U, swapped);
        expected.push_back(1U);
        expected.insert(expected.end(), nested_encoded.bytes.begin(), nested_encoded.bytes.end());
        append_i32(expected, 2, swapped);
        expected.insert(expected.end(), key_a.begin(), key_a.end());
        expected.insert(expected.end(), value_a.begin(), value_a.end());
        expected.insert(expected.end(), key_b.begin(), key_b.end());
        expected.insert(expected.end(), value_b.begin(), value_b.end());
        CHECK(equal_bytes(encoded.bytes, expected));
    }
}

} // namespace

int main() {
    test_number_formatting_options();
    test_none_and_base_histories();
    test_format_histories();
    test_encode_record_and_gates();
    test_named_format_hook_sorts_keys();
    if (GFailures != 0) {
        std::fprintf(stderr, "%u failure(s)\n", GFailures);
        return 1;
    }
    return 0;
}
