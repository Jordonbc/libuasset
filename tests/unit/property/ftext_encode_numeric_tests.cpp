// SPDX-License-Identifier: MPL-2.0

#include "support/property/ftext_encode_fixture.h"
#include <libuasset/advanced/property/ftext.h>

#include <cstdio>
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

void append_number_options(std::vector<std::uint8_t>& out,
                           const uasset_number_formatting_options& options,
                           bool include_always_sign, bool swapped) {
    if (include_always_sign)
        append_i32(out, options.always_sign != 0U ? 1U : 0U, swapped);
    append_i32(out, options.use_grouping != 0U ? 1U : 0U, swapped);
    append_i8(out, options.rounding_mode);
    append_i32(out, options.minimum_integral_digits, swapped);
    append_i32(out, options.maximum_integral_digits, swapped);
    append_i32(out, options.minimum_fractional_digits, swapped);
    append_i32(out, options.maximum_fractional_digits, swapped);
}

void test_numeric_histories() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        CHECK(p != nullptr);
        if (!p)
            continue;
        Str culture = make_ansi("en");
        CHECK(culture != nullptr);
        const std::vector<std::uint8_t> source = arg_int_wire(42, swapped);
        uasset_number_formatting_options options{};
        options.struct_size = sizeof(options);
        options.always_sign = 0U;
        options.use_grouping = 1U;
        options.rounding_mode = 2U;
        options.always_sign_serialized = 0U;
        options.minimum_integral_digits = 1;
        options.maximum_integral_digits = 2;
        options.minimum_fractional_digits = 3;
        options.maximum_fractional_digits = 4;

        Desc number = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_NUMBER);
        if (number && culture) {
            CHECK(uasset_ftext_encode_desc_set_number_common(number.get(), source.data(),
                                                             source.size(), 1U, &options,
                                                             culture.get(), nullptr) == UASSET_OK);
            // Auto AlwaysSign gate fails closed when options are present.
            CHECK(encode(p, number.get()).status == UASSET_ERROR_SCHEMA_UNRESOLVED);
            uasset_ftext_decode_gates gates = make_gates();
            gates.options_always_sign = 1U; /* absent AlwaysSign */
            Encoded encoded = encode(p, number.get(), &gates);
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(4U);
            expected.insert(expected.end(), source.begin(), source.end());
            append_i32(expected, 1U, swapped);
            append_number_options(expected, options, false, swapped);
            append_fstring_ansi(expected, "en", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        // AsPercent without options requires no options gate.
        Desc percent = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_PERCENT);
        if (percent && culture) {
            CHECK(uasset_ftext_encode_desc_set_number_common(percent.get(), source.data(),
                                                             source.size(), 0U, nullptr,
                                                             culture.get(), nullptr) == UASSET_OK);
            Encoded encoded = encode(p, percent.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(5U);
            expected.insert(expected.end(), source.begin(), source.end());
            append_i32(expected, 0U, swapped);
            append_fstring_ansi(expected, "en", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        // AlwaysSign present requires synchronised options flag.
        Desc signed_number = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_NUMBER);
        if (signed_number && culture) {
            options.always_sign = 1U;
            options.always_sign_serialized = 1U;
            CHECK(uasset_ftext_encode_desc_set_number_common(signed_number.get(), source.data(),
                                                             source.size(), 1U, &options,
                                                             culture.get(), nullptr) == UASSET_OK);
            uasset_ftext_decode_gates gates = make_gates();
            gates.options_always_sign = 2U;
            Encoded encoded = encode(p, signed_number.get(), &gates);
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(4U);
            expected.insert(expected.end(), source.begin(), source.end());
            append_i32(expected, 1U, swapped);
            append_number_options(expected, options, true, swapped);
            append_fstring_ansi(expected, "en", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
            gates.options_always_sign = 1U;
            CHECK(encode(p, signed_number.get(), &gates).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
        // SourceValue and CultureName are required.
        Desc no_source = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_NUMBER);
        if (no_source && culture) {
            CHECK(uasset_ftext_encode_desc_set_number_common(no_source.get(), nullptr, 0U, 0U,
                                                             nullptr, culture.get(), nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(encode(p, no_source.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
}

void test_currency_histories() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        CHECK(p != nullptr);
        if (!p)
            continue;
        Str culture = make_ansi("en");
        Str usd = make_ansi("USD");
        const std::vector<std::uint8_t> source = arg_int_wire(7, swapped);
        if (!culture || !usd)
            continue;
        // CurrencyCode present.
        Desc with_code = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_CURRENCY);
        if (with_code) {
            CHECK(uasset_ftext_encode_desc_set_currency_code(with_code.get(), usd.get(), nullptr) ==
                  UASSET_OK);
            CHECK(uasset_ftext_encode_desc_set_number_common(with_code.get(), source.data(),
                                                             source.size(), 0U, nullptr,
                                                             culture.get(), nullptr) == UASSET_OK);
            CHECK(encode(p, with_code.get()).status == UASSET_ERROR_SCHEMA_UNRESOLVED);
            uasset_ftext_decode_gates gates = make_gates();
            gates.currency_code_present = 2U;
            Encoded encoded = encode(p, with_code.get(), &gates);
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(6U);
            append_fstring_ansi(expected, "USD", swapped);
            expected.insert(expected.end(), source.begin(), source.end());
            append_i32(expected, 0U, swapped);
            append_fstring_ansi(expected, "en", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
            gates.currency_code_present = 1U;
            CHECK(encode(p, with_code.get(), &gates).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
        // CurrencyCode absent.
        Desc no_code = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_CURRENCY);
        if (no_code) {
            CHECK(uasset_ftext_encode_desc_set_number_common(no_code.get(), source.data(),
                                                             source.size(), 0U, nullptr,
                                                             culture.get(), nullptr) == UASSET_OK);
            uasset_ftext_decode_gates gates = make_gates();
            gates.currency_code_present = 1U;
            Encoded encoded = encode(p, no_code.get(), &gates);
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(6U);
            expected.insert(expected.end(), source.begin(), source.end());
            append_i32(expected, 0U, swapped);
            append_fstring_ansi(expected, "en", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
            gates.currency_code_present = 2U;
            CHECK(encode(p, no_code.get(), &gates).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
}

void test_date_and_time_histories() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        CHECK(p != nullptr);
        if (!p)
            continue;
        Str zone = make_ansi("UTC");
        Str culture = make_ansi("en");
        Str pattern = make_ansi("yyyy");
        if (!zone || !culture || !pattern)
            continue;
        constexpr std::int64_t GTicks = -123456789;
        // AsDate with the time zone field (UE4 >= 422).
        Desc date = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_DATE);
        if (date) {
            CHECK(uasset_ftext_encode_desc_set_date_time(date.get(), GTicks, 4U, 0U, nullptr,
                                                         zone.get(), culture.get(),
                                                         nullptr) == UASSET_OK);
            Encoded encoded = encode(p, date.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(7U);
            append_i64(expected, GTicks, swapped);
            append_i8(expected, 4U);
            append_fstring_ansi(expected, "UTC", swapped);
            append_fstring_ansi(expected, "en", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        // AsDate before the time zone version.
        p->package.summary.versions.ue4 = 421;
        Desc old_date = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_DATE);
        if (old_date) {
            CHECK(uasset_ftext_encode_desc_set_date_time(old_date.get(), GTicks, 1U, 0U, nullptr,
                                                         zone.get(), culture.get(),
                                                         nullptr) == UASSET_OK);
            CHECK(encode(p, old_date.get()).status == UASSET_ERROR_UNSUPPORTED_VERSION);
        }
        Desc old_date_no_zone = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_DATE);
        if (old_date_no_zone) {
            CHECK(uasset_ftext_encode_desc_set_date_time(old_date_no_zone.get(), GTicks, 1U, 0U,
                                                         nullptr, nullptr, culture.get(),
                                                         nullptr) == UASSET_OK);
            Encoded encoded = encode(p, old_date_no_zone.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(7U);
            append_i64(expected, GTicks, swapped);
            append_i8(expected, 1U);
            append_fstring_ansi(expected, "en", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        p->package.summary.versions.ue4 = 522;
        // AsTime.
        Desc time = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_TIME);
        if (time) {
            CHECK(uasset_ftext_encode_desc_set_date_time(time.get(), GTicks, 0U, 3U, nullptr,
                                                         zone.get(), culture.get(),
                                                         nullptr) == UASSET_OK);
            Encoded encoded = encode(p, time.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(8U);
            append_i64(expected, GTicks, swapped);
            append_i8(expected, 3U);
            append_fstring_ansi(expected, "UTC", swapped);
            append_fstring_ansi(expected, "en", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        Desc time_missing = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_TIME);
        if (time_missing) {
            CHECK(uasset_ftext_encode_desc_set_date_time(time_missing.get(), GTicks, 0U, 3U,
                                                         nullptr, nullptr, culture.get(),
                                                         nullptr) == UASSET_OK);
            CHECK(encode(p, time_missing.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
        // AsDateTime with Custom DateStyle and pattern.
        Desc date_time = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_DATE_TIME);
        if (date_time) {
            CHECK(uasset_ftext_encode_desc_set_date_time(date_time.get(), GTicks, 5U, 2U,
                                                         pattern.get(), zone.get(), culture.get(),
                                                         nullptr) == UASSET_OK);
            Encoded encoded = encode(p, date_time.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(9U);
            append_i64(expected, GTicks, swapped);
            append_i8(expected, 5U);
            append_i8(expected, 2U);
            append_fstring_ansi(expected, "yyyy", swapped);
            append_fstring_ansi(expected, "UTC", swapped);
            append_fstring_ansi(expected, "en", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        Desc non_style_pattern = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_DATE_TIME);
        if (non_style_pattern) {
            CHECK(uasset_ftext_encode_desc_set_date_time(non_style_pattern.get(), GTicks, 1U, 2U,
                                                         pattern.get(), zone.get(), culture.get(),
                                                         nullptr) == UASSET_OK);
            CHECK(encode(p, non_style_pattern.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
        Desc custom_missing_pattern = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_DATE_TIME);
        if (custom_missing_pattern) {
            CHECK(uasset_ftext_encode_desc_set_date_time(custom_missing_pattern.get(), GTicks, 5U,
                                                         2U, nullptr, zone.get(), culture.get(),
                                                         nullptr) == UASSET_OK);
            CHECK(encode(p, custom_missing_pattern.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
        // Invalid style rejected by the setter.
        Desc bad_style = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_AS_DATE);
        if (bad_style) {
            CHECK(uasset_ftext_encode_desc_set_date_time(bad_style.get(), GTicks, 6U, 0U, nullptr,
                                                         zone.get(), culture.get(),
                                                         nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
}

void test_transform_and_table_histories() {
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
        // Transform history.
        Desc transform = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_TRANSFORM);
        if (transform) {
            CHECK(uasset_ftext_encode_desc_set_transform(
                      transform.get(), nested_encoded.bytes.data(), nested_encoded.bytes.size(), 1U,
                      nullptr) == UASSET_OK);
            Encoded encoded = encode(p, transform.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(10U);
            expected.insert(expected.end(), nested_encoded.bytes.begin(),
                            nested_encoded.bytes.end());
            expected.push_back(1U);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        Desc bad_transform = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_TRANSFORM);
        if (bad_transform) {
            CHECK(uasset_ftext_encode_desc_set_transform(
                      bad_transform.get(), nested_encoded.bytes.data(), nested_encoded.bytes.size(),
                      2U, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(encode(p, bad_transform.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
        // StringTableEntry history.
        Str key = make_ansi("EntryKey");
        if (!key)
            continue;
        Desc table = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_STRING_TABLE_ENTRY);
        if (table) {
            CHECK(uasset_ftext_encode_desc_set_string_table(table.get(), {N_TABLE, 0}, key.get(),
                                                            nullptr) == UASSET_OK);
            Encoded encoded = encode(p, table.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(11U);
            append_name(expected, N_TABLE, 0, swapped);
            append_fstring_ansi(expected, "EntryKey", swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        Desc bad_table = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_STRING_TABLE_ENTRY);
        if (bad_table) {
            CHECK(uasset_ftext_encode_desc_set_string_table(bad_table.get(), {999, 0}, key.get(),
                                                            nullptr) == UASSET_OK);
            CHECK(encode(p, bad_table.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
        Desc missing_table = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_STRING_TABLE_ENTRY);
        if (missing_table) {
            CHECK(encode(p, missing_table.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_ftext_encode_desc_set_string_table(missing_table.get(), {N_TABLE, 0},
                                                            nullptr, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
        }
        // TextGenerator history with contents and None generator id.
        const std::uint8_t contents[] = {1U, 2U, 3U};
        Desc generator = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_TEXT_GENERATOR);
        if (generator) {
            CHECK(uasset_ftext_encode_desc_set_text_generator(generator.get(), {N_GENERATOR, 0},
                                                              contents, sizeof(contents),
                                                              nullptr) == UASSET_OK);
            Encoded encoded = encode(p, generator.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(12U);
            append_name(expected, N_GENERATOR, 0, swapped);
            append_i32(expected, 3, swapped);
            expected.insert(expected.end(), contents, contents + sizeof(contents));
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        Desc empty_generator = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_TEXT_GENERATOR);
        if (empty_generator) {
            CHECK(uasset_ftext_encode_desc_set_text_generator(
                      empty_generator.get(), {N_GENERATOR, 0}, nullptr, 0U, nullptr) == UASSET_OK);
            Encoded encoded = encode(p, empty_generator.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(12U);
            append_name(expected, N_GENERATOR, 0, swapped);
            append_i32(expected, 0, swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        Desc none_generator = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_TEXT_GENERATOR);
        if (none_generator) {
            CHECK(uasset_ftext_encode_desc_set_text_generator(none_generator.get(), {N_NONE, 0},
                                                              nullptr, 0U, nullptr) == UASSET_OK);
            Encoded encoded = encode(p, none_generator.get());
            std::vector<std::uint8_t> expected;
            word(expected, 0U, swapped);
            expected.push_back(12U);
            append_name(expected, N_NONE, 0, swapped);
            CHECK(encoded.status == UASSET_OK && equal_bytes(encoded.bytes, expected));
        }
        Desc none_with_contents = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_TEXT_GENERATOR);
        if (none_with_contents) {
            CHECK(uasset_ftext_encode_desc_set_text_generator(none_with_contents.get(), {N_NONE, 0},
                                                              contents, sizeof(contents),
                                                              nullptr) == UASSET_OK);
            CHECK(encode(p, none_with_contents.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
        Desc missing_generator = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_TEXT_GENERATOR);
        if (missing_generator) {
            CHECK(encode(p, missing_generator.get()).status == UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
}
} // namespace

int main() {
    test_numeric_histories();
    test_currency_histories();
    test_date_and_time_histories();
    test_transform_and_table_histories();
    if (GFailures != 0) {
        std::fprintf(stderr, "%u failure(s)\n", GFailures);
        return 1;
    }
    return 0;
}
