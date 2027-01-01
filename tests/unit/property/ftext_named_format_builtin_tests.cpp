// SPDX-License-Identifier: MPL-2.0

#include "support/property/ftext_encode_fixture.h"
#include <libuasset/advanced/property/ftext.h>

#include <cstdio>
#include <cstring>
#include <string>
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

void append_base_text(std::vector<std::uint8_t>& out, const std::string& source, bool swapped) {
    word(out, 0U, swapped);
    out.push_back(0U);
    append_fstring_empty(out, swapped);
    append_fstring_empty(out, swapped);
    append_fstring_ansi(out, source, swapped);
}

void append_key_ansi(std::vector<std::uint8_t>& out, const std::string& key, bool swapped) {
    append_fstring_ansi(out, key, swapped);
}

void append_int_arg(std::vector<std::uint8_t>& out, std::int64_t value, bool swapped) {
    out.push_back(0U);
    append_i64(out, value, swapped);
}

std::string get_string(const uasset_property_value* value, uint32_t index) {
    uasset_string text{};
    if (uasset_property_value_get_string(value, index, &text, nullptr) != UASSET_OK)
        return {};
    std::string out(text.data, text.length);
    uasset_string_release(&text);
    return out;
}

bool find_type(const uasset_property_value* value, const std::string& type_name,
               uint32_t* out_index, uasset_value_node_info* out_info = nullptr) {
    for (uint32_t i = 0; i < uasset_property_value_node_count(value); ++i) {
        uasset_value_node_info info{};
        if (uasset_property_value_get_node(value, i, &info, nullptr) != UASSET_OK)
            continue;
        uasset_string type{};
        if (uasset_property_value_get_type_name(value, i, &type, nullptr) != UASSET_OK)
            continue;
        const bool match = std::string(type.data, type.length) == type_name;
        uasset_string_release(&type);
        if (match) {
            if (out_index != nullptr)
                *out_index = i;
            if (out_info != nullptr)
                *out_info = info;
            return true;
        }
    }
    return false;
}

struct KeyValue {
    std::string key;
    std::int64_t value = 0;
};

std::vector<KeyValue> collect_named_pairs(const uasset_property_value* decoded) {
    std::vector<KeyValue> result;
    uint32_t args = 0;
    uasset_value_node_info args_info{};
    if (!find_type(decoded, "Array", &args, &args_info))
        return result;
    uasset_value_node_info pair{};
    if (uasset_property_value_get_node(decoded, static_cast<uint32_t>(args), &pair, nullptr) !=
        UASSET_OK)
        return result;
    uint32_t cursor = pair.first_child;
    while (cursor != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info info{};
        if (uasset_property_value_get_node(decoded, cursor, &info, nullptr) != UASSET_OK)
            break;
        uint32_t key_node = info.first_child;
        KeyValue entry;
        uasset_value_node_info key_info{};
        if (uasset_property_value_get_node(decoded, key_node, &key_info, nullptr) == UASSET_OK) {
            entry.key = get_string(decoded, key_node);
            uint32_t value_node = key_info.next_sibling;
            uasset_value_node_info value_info{};
            if (uasset_property_value_get_node(decoded, value_node, &value_info, nullptr) ==
                    UASSET_OK &&
                value_info.kind == UASSET_VALUE_STRUCT) {
                uasset_value_node_info value_type_info{};
                uasset_value_node_info number_info{};
                if (uasset_property_value_get_node(decoded, value_info.first_child,
                                                   &value_type_info, nullptr) == UASSET_OK &&
                    uasset_property_value_get_node(decoded, value_type_info.next_sibling,
                                                   &number_info, nullptr) == UASSET_OK &&
                    number_info.kind == UASSET_VALUE_INT64) {
                    entry.value = number_info.numeric.value.i64;
                }
            }
        }
        result.push_back(entry);
        cursor = info.next_sibling;
    }
    return result;
}

std::vector<std::uint8_t> named_format_prefix(bool swapped) {
    std::vector<std::uint8_t> out;
    append_i32(out, 0, swapped);
    out.push_back(1U);
    append_base_text(out, "Fmt", swapped);
    return out;
}

void test_named_format_hook_free_decode_and_sort() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped);
        CHECK(p != nullptr);
        if (!p)
            continue;
        std::vector<std::uint8_t> wire = named_format_prefix(swapped);
        append_i32(wire, 4, swapped);
        const char* keys[] = {"b", "A", "a", "B"};
        for (std::size_t i = 0U; i < 4U; ++i) {
            append_key_ansi(wire, keys[i], swapped);
            append_int_arg(wire, static_cast<std::int64_t>(i + 1U), swapped);
        }
        uasset_property_value* decoded = nullptr;
        size_t consumed = 0U;
        uasset_error error{};
        const uasset_status status = uasset_package_decode_ftext_value(
            p.get(), wire.data(), wire.size(), nullptr, &decoded, &consumed, &error);
        if (status != UASSET_OK)
            std::fprintf(stderr, "decode: %s\n", error.message);
        CHECK(status == UASSET_OK && decoded != nullptr && consumed == wire.size());
        if (decoded != nullptr) {
            const std::vector<KeyValue> pairs = collect_named_pairs(decoded);
            CHECK(pairs.size() == 4U);
            if (pairs.size() == 4U) {
                CHECK(pairs[0].key == "A" && pairs[0].value == 2);
                CHECK(pairs[1].key == "B" && pairs[1].value == 4);
                CHECK(pairs[2].key == "a" && pairs[2].value == 3);
                CHECK(pairs[3].key == "b" && pairs[3].value == 1);
            }
            uasset_property_value_release(decoded);
        }

        /* Writer emits keys in case-sensitive sorted order. */
        Desc desc = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NAMED_FORMAT);
        CHECK(desc != nullptr);
        if (desc != nullptr) {
            std::vector<std::uint8_t> format;
            append_base_text(format, "Fmt", swapped);
            CHECK(uasset_ftext_encode_desc_set_format_text(desc.get(), format.data(), format.size(),
                                                           nullptr) == UASSET_OK);
            std::vector<std::vector<std::uint8_t>> key_wires;
            std::vector<std::vector<std::uint8_t>> value_wires;
            for (const char* key : keys) {
                std::vector<std::uint8_t> kw;
                append_key_ansi(kw, key, swapped);
                key_wires.push_back(kw);
                std::vector<std::uint8_t> vw;
                append_int_arg(vw, 0, swapped);
                value_wires.push_back(vw);
            }
            const std::uint8_t* key_ptrs[4];
            const std::uint8_t* value_ptrs[4];
            std::size_t key_sizes[4];
            std::size_t value_sizes[4];
            for (std::size_t i = 0U; i < 4U; ++i) {
                key_ptrs[i] = key_wires[i].data();
                value_ptrs[i] = value_wires[i].data();
                key_sizes[i] = key_wires[i].size();
                value_sizes[i] = value_wires[i].size();
            }
            CHECK(uasset_ftext_encode_desc_set_named_format(desc.get(), key_ptrs, key_sizes,
                                                            value_ptrs, value_sizes, 4U,
                                                            nullptr) == UASSET_OK);
            const Encoded encoded = encode(p, desc.get());
            CHECK(encoded.status == UASSET_OK);
            if (encoded.status == UASSET_OK) {
                uasset_property_value* round = nullptr;
                CHECK(uasset_package_decode_ftext_value(p.get(), encoded.bytes.data(),
                                                        encoded.bytes.size(), nullptr, &round,
                                                        &consumed, nullptr) == UASSET_OK &&
                      round != nullptr);
                if (round != nullptr) {
                    const std::vector<KeyValue> pairs = collect_named_pairs(round);
                    CHECK(pairs.size() == 4U);
                    if (pairs.size() == 4U) {
                        CHECK(pairs[0].key == "A");
                        CHECK(pairs[1].key == "B");
                        CHECK(pairs[2].key == "a");
                        CHECK(pairs[3].key == "b");
                    }
                    uasset_property_value_release(round);
                }
            }
        }
    }
}

void test_named_format_utf16_keys_and_empty() {
    Owner p = make_package(false);
    CHECK(p != nullptr);
    if (!p)
        return;
    std::vector<std::uint8_t> wire = named_format_prefix(false);
    append_i32(wire, 2, false);
    append_fstring_utf16(wire, u"\u00e9", false);
    append_int_arg(wire, 1, false);
    append_fstring_ansi(wire, "Z", false);
    append_int_arg(wire, 2, false);
    uasset_property_value* decoded = nullptr;
    size_t consumed = 0U;
    CHECK(uasset_package_decode_ftext_value(p.get(), wire.data(), wire.size(), nullptr, &decoded,
                                            &consumed, nullptr) == UASSET_OK &&
          decoded != nullptr);
    if (decoded != nullptr) {
        const std::vector<KeyValue> pairs = collect_named_pairs(decoded);
        CHECK(pairs.size() == 2U);
        if (pairs.size() == 2U) {
            CHECK(pairs[0].key == "Z" && pairs[0].value == 2);
            CHECK(pairs[1].key == "\xC3\xA9" && pairs[1].value == 1);
        }
        uasset_property_value_release(decoded);
    }

    /* Empty map round trips with no hook. */
    Desc desc = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NAMED_FORMAT);
    if (desc != nullptr) {
        std::vector<std::uint8_t> format;
        append_base_text(format, "Fmt", false);
        CHECK(uasset_ftext_encode_desc_set_format_text(desc.get(), format.data(), format.size(),
                                                       nullptr) == UASSET_OK);
        const Encoded encoded = encode(p, desc.get());
        CHECK(encoded.status == UASSET_OK);
        if (encoded.status == UASSET_OK) {
            CHECK(uasset_package_decode_ftext_value(p.get(), encoded.bytes.data(),
                                                    encoded.bytes.size(), nullptr, &decoded,
                                                    &consumed, nullptr) == UASSET_OK &&
                  decoded != nullptr);
            if (decoded != nullptr) {
                CHECK(collect_named_pairs(decoded).empty());
                uasset_property_value_release(decoded);
            }
        }
    }
}

void test_named_format_malformed_and_gates() {
    Owner p = make_package(false);
    CHECK(p != nullptr);
    if (!p)
        return;
    const std::vector<std::uint8_t> prefix = named_format_prefix(false);
    auto decode_status = [&](const std::vector<std::uint8_t>& bytes) {
        uasset_property_value* decoded = nullptr;
        size_t consumed = 0U;
        return uasset_package_decode_ftext_value(p.get(), bytes.data(), bytes.size(), nullptr,
                                                 &decoded, &consumed, nullptr);
    };
    std::vector<std::uint8_t> negative = prefix;
    append_i32(negative, -1, false);
    CHECK(decode_status(negative) == UASSET_ERROR_MALFORMED_PROPERTY);

    std::vector<std::uint8_t> truncated = prefix;
    append_i32(truncated, 1, false);
    word(truncated, 17U, false); /* key length larger than remaining bytes */
    CHECK(decode_status(truncated) == UASSET_ERROR_MALFORMED_PROPERTY);

    std::vector<std::uint8_t> missing_nul = prefix;
    append_i32(missing_nul, 1, false);
    word(missing_nul, 2U, false);
    missing_nul.push_back('A');
    missing_nul.push_back('B');
    append_int_arg(missing_nul, 5, false);
    CHECK(decode_status(missing_nul) == UASSET_ERROR_MALFORMED_PROPERTY);

    std::vector<std::uint8_t> bad_value = prefix;
    append_i32(bad_value, 1, false);
    append_key_ansi(bad_value, "k", false);
    bad_value.push_back(9U); /* unsupported FFormatArgumentValue type */
    append_i64(bad_value, 1, false);
    CHECK(decode_status(bad_value) != UASSET_OK);

    /* Pre-FTEXT_HISTORY encode is rejected. */
    Owner old = make_package(false);
    if (old != nullptr) {
        old->package.summary.versions.ue4 = 367;
        Desc desc = make_desc(0U, UASSET_FTEXT_ENCODE_HISTORY_NAMED_FORMAT);
        if (desc != nullptr) {
            std::vector<std::uint8_t> format;
            append_base_text(format, "Fmt", false);
            CHECK(uasset_ftext_encode_desc_set_format_text(desc.get(), format.data(), format.size(),
                                                           nullptr) == UASSET_OK);
            CHECK(encode(old, desc.get()).status == UASSET_ERROR_UNSUPPORTED_VERSION);
        }
    }
}

} // namespace

int main() {
    test_named_format_hook_free_decode_and_sort();
    test_named_format_utf16_keys_and_empty();
    test_named_format_malformed_and_gates();
    return GFailures == 0 ? 0 : 1;
}
