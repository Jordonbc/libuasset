// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/fstring.h>

#include <algorithm>
#include <memory>

#include "api/advanced/property/c_api_tagged_reconstruction.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/fstring_value_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "fstring-property";

uasset_status report(uasset_error* error, uasset_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection);
}

uasset_status view_error(uasset_error* error, const char* message) noexcept {
    return report(error, UASSET_ERROR_INVALID_ARGUMENT, message);
}

/** Encodes a raw public view through the private FString codec. */
uasset_status encode_public_view(const uasset_fstring_view& view, bool byte_swapped,
                                 std::vector<std::uint8_t>& out, uasset_error* error) {
    if (view.form > UASSET_FSTRING_UTF16) {
        return view_error(error, "Invalid FString form");
    }
    if (view.form == UASSET_FSTRING_EMPTY && view.units != 0U) {
        return view_error(error, "Canonical EMPTY FString must have zero units");
    }
    if (view.units > ParseLimits{}.max_string_characters) {
        return view_error(error, "FString units exceed the supported string limit");
    }
    if (view.form != UASSET_FSTRING_EMPTY && view.units != 0U &&
        (view.form == UASSET_FSTRING_ANSI ? view.ansi == nullptr : view.utf16 == nullptr)) {
        return view_error(error, "Missing FString unit data");
    }
    FString input;
    if (view.form == UASSET_FSTRING_EMPTY) {
        input = FString::empty();
    } else {
        input.encoded_as_zero_length = false;
        if (view.form == UASSET_FSTRING_UTF16) {
            input.encoding = FString::Encoding::utf16;
            if (view.units != 0U) {
                input.utf16.assign(view.utf16, view.utf16 + view.units);
            }
        } else if (view.units != 0U) {
            input.ansi.assign(reinterpret_cast<const char*>(view.ansi), view.units);
        }
    }
    const ValueResult<std::vector<std::uint8_t>> encoded =
        fstring_detail::encode_fstring_wire(input, byte_swapped);
    if (!encoded) {
        return set_error(error, encoded.error());
    }
    out = std::move(*encoded);
    return UASSET_OK;
}

struct Field {
    std::span<const uint8_t> payload;
    size_t offset;
    size_t size;
    std::span<const uint8_t> wire() const noexcept {
        return payload.subspan(offset, size);
    }
};

/** Known plain leaf framing with no tagged native/override/external payload. */
bool is_standard_leaf(const TaggedPropertyTag& tag) {
    return tag.has_value_bytes && !tag.has_unknown_flags && !tag.has_binary_or_native_serialize &&
           !(tag.has_overridable_information && tag.experimental_overridable_logic) &&
           !(tag.has_external_objects && tag.experimental_external_objects) &&
           (tag.modern ? !tag.type_tree.empty() && tag.type_tree.front().children.empty() &&
                             tag.type_tree.front().name.number == 0
                       : tag.legacy_type.number == 0);
}

ValueResult<Field> locate(const Package& package, const uasset_tagged_stream_range& range,
                          uint32_t ordinal) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Invalid StrProperty ordinal", GSection));
    const TaggedPropertyTag& tag = tags[ordinal];
    if (tag.root_type_name != "StrProperty" || !is_standard_leaf(tag)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported standard StrProperty", GSection));
    }
    return Field{parsed->payload, static_cast<size_t>(range.offset + tag.value_offset),
                 static_cast<size_t>(tag.value_size)};
}
} // namespace

uasset_status uasset_fstring_create(const uasset_fstring_view* view, uasset_fstring_value** out,
                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!view || !out || view->form > UASSET_FSTRING_UTF16 ||
                view->units > ParseLimits{}.max_string_characters ||
                (view->form == UASSET_FSTRING_EMPTY && view->units != 0))
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Invalid FString form, count or output");
            std::unique_ptr<uasset_fstring_value> value = std::make_unique<uasset_fstring_value>();
            if (view->units != 0) {
                value->form = view->form;
                if (view->form == UASSET_FSTRING_ANSI && view->ansi)
                    value->ansi.assign(view->ansi, view->ansi + view->units);
                else if (view->form == UASSET_FSTRING_UTF16 && view->utf16)
                    value->utf16.assign(view->utf16, view->utf16 + view->units);
                else
                    return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                                  "Missing FString unit data");
            }
            *out = value.release();
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_fstring_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                    uasset_fstring_value** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (swapped > 1 || !data || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Invalid FString byte order, input or output");
            const ValueResult<FString> parsed = fstring_detail::decode_fstring_wire(
                swapped != 0, std::span<const uint8_t>(data, size), ParseLimits{});
            if (!parsed)
                return set_error(error, parsed.error());
            *out = make_public_fstring(*parsed).release();
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_fstring_get_view(const uasset_fstring_value* value, uasset_fstring_view* out,
                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!value || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing FString value or view");
            const bool wide = value->form == UASSET_FSTRING_UTF16;
            *out = {value->form, wide ? value->utf16.size() : value->ansi.size(),
                    value->ansi.empty() ? nullptr : value->ansi.data(),
                    value->utf16.empty() ? nullptr : value->utf16.data()};
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_fstring_encode_view(const uasset_fstring_view* view, uint8_t swapped,
                                         uint8_t** out_data, size_t* out_size,
                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (view == nullptr || swapped > 1U || out_data == nullptr || out_size == nullptr) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Invalid FString view, byte order or output");
            }
            std::vector<uint8_t> bytes;
            const uasset_status encoded = encode_public_view(*view, swapped != 0U, bytes, error);
            if (encoded != UASSET_OK) {
                return encoded;
            }
            return publish_uasset_bytes(bytes, out_data, out_size,
                                        "FString output allocation failed", GSection, error);
        },
        GSection, "Unexpected FString view encode failure");
}

uasset_status uasset_fstring_encode(const uasset_fstring_value* value, uint8_t swapped,
                                    uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!value || swapped > 1 || !out_data || !out_size)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Invalid FString byte order, value or output");
            const ValueResult<std::vector<std::uint8_t>> bytes =
                encode_public_fstring_wire(*value, swapped != 0);
            if (!bytes)
                return set_error(error, bytes.error());
            return publish_uasset_bytes(*bytes, out_data, out_size,
                                        "FString output allocation failed", GSection, error);
        },
        GSection);
}

void uasset_fstring_release(uasset_fstring_value* value) {
    delete value;
}

uasset_status uasset_package_get_fstring_property(uasset_package* package,
                                                  const uasset_tagged_stream_range* range,
                                                  uint32_t ordinal, uasset_fstring_value** out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing package, range or output");
            const ValueResult<Field> field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            const ValueResult<FString> value = fstring_detail::decode_fstring_wire(
                package->package.byte_swapped, field->wire(), package->package.limits);
            if (!value)
                return set_error(error, value.error());
            *out = make_public_fstring(*value).release();
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_package_set_fstring_property(uasset_package* package,
                                                  const uasset_tagged_stream_range* range,
                                                  uint32_t ordinal,
                                                  const uasset_fstring_value* value,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !value)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing package, range or value");
            const ValueResult<Field> field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            const ValueResult<FString> existing = fstring_detail::decode_fstring_wire(
                package->package.byte_swapped, field->wire(), package->package.limits);
            if (!existing)
                return set_error(error, existing.error());
            const ValueResult<std::vector<std::uint8_t>> bytes =
                encode_public_fstring_wire(*value, package->package.byte_swapped);
            if (!bytes)
                return set_error(error, bytes.error());
            if (bytes->size() != field->size)
                return report(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                              "FString replacement would change the value length");
            if (std::equal(bytes->begin(), bytes->end(), field->wire().begin()))
                return UASSET_OK;
            std::vector<uint8_t> replacement(field->payload.begin(), field->payload.end());
            std::copy(bytes->begin(), bytes->end(),
                      replacement.begin() + static_cast<ptrdiff_t>(field->offset));
            const ExportEntry& entry = package->package.exports[range->export_index];
            const Status result = package->package.set_export_payload(
                range->export_index, replacement, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return result ? UASSET_OK : set_error(error, result.error());
        },
        GSection);
}

uasset_status uasset_package_resize_fstring_property(uasset_package* package,
                                                     std::uint32_t export_index,
                                                     std::uint32_t ordinal,
                                                     const uasset_fstring_value* value,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || value == nullptr) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing package or FString value");
            }
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode_public_fstring_wire(*value, package->package.byte_swapped);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return resize_fstring_wire(*package, export_index, ordinal, *encoded, error);
        },
        GSection);
}
