#pragma once

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/property/ftext.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "core/versioning.h"

namespace ftext_encode_test {

using Owner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using Str = std::unique_ptr<lu_fstring_value, decltype(&lu_fstring_release)>;
using Desc = std::unique_ptr<lu_ftext_encode_desc, decltype(&lu_ftext_encode_desc_release)>;
using Buffer = std::unique_ptr<uint8_t, decltype(&lu_buffer_release)>;

enum NameIndex : std::uint32_t { N_NONE = 0, N_TABLE = 1, N_GENERATOR = 2, N_SEGMENT = 3 };

constexpr std::uint32_t GEditorInvariantKeyStability = 32U;

inline Owner make_package(bool swapped) {
    Owner p(lu_package_create(nullptr), lu_package_release);
    if (p == nullptr)
        return p;
    p->package.summary.versions.ue4 = 522;
    p->package.summary.versions.ue5 = 1018;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    const char* names[]{"None", "TableId", "GeneratorId", "Segment"};
    std::uint32_t index = 0;
    for (const char* text : names) {
        if (lu_package_add_name(p.get(), text, &index, nullptr) != LU_OK)
            p.reset();
    }
    return p;
}

inline void set_editor(Owner& p, std::int32_t version) {
    p->package.summary.custom_versions.set(libuasset::kEditorObjectVersionKey, version);
}

inline void set_fortnite(Owner& p, std::int32_t version) {
    p->package.summary.custom_versions.set(libuasset::kFortniteMainBranchObjectVersionKey, version);
}

inline void word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::size_t i = 0; i < sizeof(value); ++i)
        out.push_back(
            static_cast<std::uint8_t>(value >> ((swapped ? sizeof(value) - 1 - i : i) * 8)));
}

inline void append_i8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

inline void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    word(out, static_cast<std::uint32_t>(value), swapped);
}

inline void append_i64(std::vector<std::uint8_t>& out, std::int64_t value, bool swapped) {
    const std::uint64_t bits = static_cast<std::uint64_t>(value);
    for (std::size_t i = 0; i < 8U; ++i)
        out.push_back(static_cast<std::uint8_t>(bits >> ((swapped ? 7U - i : i) * 8U)));
}

inline void append_name(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number,
                        bool swapped) {
    word(out, index, swapped);
    word(out, number, swapped);
}

inline void append_fstring_ansi(std::vector<std::uint8_t>& out, const std::string& text,
                                bool swapped) {
    word(out, static_cast<std::uint32_t>(text.size() + 1U), swapped);
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0U);
}

inline void append_fstring_utf16(std::vector<std::uint8_t>& out, const std::u16string& text,
                                 bool swapped) {
    word(out, static_cast<std::uint32_t>(-static_cast<std::int32_t>(text.size() + 1U)), swapped);
    for (char16_t unit : text) {
        const std::uint16_t value = static_cast<std::uint16_t>(unit);
        out.push_back(static_cast<std::uint8_t>(swapped ? value >> 8U : value & 0xffU));
        out.push_back(static_cast<std::uint8_t>(swapped ? value & 0xffU : value >> 8U));
    }
    out.push_back(0U);
    out.push_back(0U);
}

inline void append_fstring_empty(std::vector<std::uint8_t>& out, bool swapped) {
    word(out, 0U, swapped);
}

inline Str make_ansi(const char* text) {
    lu_fstring_view view{};
    view.form = LU_FSTRING_ANSI;
    view.units = std::strlen(text);
    view.ansi = reinterpret_cast<const std::uint8_t*>(text);
    lu_fstring_value* value = nullptr;
    if (lu_fstring_create(&view, &value, nullptr) != LU_OK)
        return Str(nullptr, lu_fstring_release);
    return Str(value, lu_fstring_release);
}

inline Str make_empty() {
    lu_fstring_view view{};
    view.form = LU_FSTRING_EMPTY;
    lu_fstring_value* value = nullptr;
    if (lu_fstring_create(&view, &value, nullptr) != LU_OK)
        return Str(nullptr, lu_fstring_release);
    return Str(value, lu_fstring_release);
}

inline Str make_utf16(const char16_t* text, std::size_t units) {
    lu_fstring_view view{};
    view.form = LU_FSTRING_UTF16;
    view.units = units;
    view.utf16 = reinterpret_cast<const std::uint16_t*>(text);
    lu_fstring_value* value = nullptr;
    if (lu_fstring_create(&view, &value, nullptr) != LU_OK)
        return Str(nullptr, lu_fstring_release);
    return Str(value, lu_fstring_release);
}

inline Desc make_desc(std::uint32_t flags, std::int32_t history) {
    lu_ftext_encode_desc* desc = nullptr;
    if (lu_ftext_encode_desc_create(flags, &desc, nullptr) != LU_OK)
        return Desc(nullptr, lu_ftext_encode_desc_release);
    if (lu_ftext_encode_desc_set_history(desc, history, nullptr) != LU_OK) {
        lu_ftext_encode_desc_release(desc);
        return Desc(nullptr, lu_ftext_encode_desc_release);
    }
    return Desc(desc, lu_ftext_encode_desc_release);
}

inline lu_ftext_decode_gates make_gates() {
    lu_ftext_decode_gates gates{};
    gates.struct_size = sizeof(gates);
    return gates;
}

struct Encoded {
    lu_status status = LU_ERROR_INTERNAL;
    std::vector<std::uint8_t> bytes;
};

inline Encoded encode(const Owner& package, const lu_ftext_encode_desc* desc,
                      const lu_ftext_decode_gates* gates = nullptr) {
    Encoded result;
    std::uint8_t* raw = nullptr;
    std::size_t size = 0;
    lu_error error{};
    result.status = lu_package_encode_ftext(package.get(), desc, gates, &raw, &size, &error);
    if (result.status == LU_OK) {
        Buffer owner(raw, lu_buffer_release);
        result.bytes.assign(raw, raw + size);
    }
    return result;
}

inline std::vector<std::uint8_t> arg_int_wire(std::int64_t value, bool swapped) {
    std::vector<std::uint8_t> wire;
    append_i8(wire, 0U);
    append_i64(wire, value, swapped);
    return wire;
}

inline std::vector<std::uint8_t> arg_float_wire(std::uint32_t bits, bool swapped) {
    std::vector<std::uint8_t> wire;
    append_i8(wire, 2U);
    word(wire, bits, swapped);
    return wire;
}

struct KeyHookState {
    std::size_t calls = 0;
    bool fail = false;
    bool bad_consumed = false;
};

inline lu_status key_hook(void* user_data, const std::uint8_t* data, std::size_t available,
                          std::size_t* consumed, lu_string* out_text, lu_error* error) {
    KeyHookState* state = static_cast<KeyHookState*>(user_data);
    (void)data;
    (void)error;
    ++state->calls;
    if (out_text != nullptr) {
        out_text->data = nullptr;
        out_text->length = 0;
    }
    if (state->fail)
        return LU_ERROR_INVALID_ARGUMENT;
    *consumed = state->bad_consumed ? available + 1U : available;
    return LU_OK;
}

} // namespace ftext_encode_test
