#include <libuasset/advanced/property/fstring.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "api/advanced/property/c_api_tagged_reconstruction.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/fstring_value_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

struct uasset_fstring_value {
    uint32_t form = UASSET_FSTRING_EMPTY;
    std::vector<uint8_t> ansi;
    std::vector<uint16_t> utf16;
};

namespace {

constexpr const char* kSection = "fstring-property";

uasset_status report(uasset_error* error, uasset_status status, const char* message) noexcept {
    return tagged_error(error, status, message, kSection);
}

ValueResult<FString> read_string(std::span<const uint8_t> wire, bool swapped,
                                 const ParseLimits& limits) {
    BinaryReader reader(wire, swapped);
    ValueResult<FString> value = reader.read_fstring(limits);
    if (!value)
        return std::unexpected(value.error());
    if (reader.remaining() != 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "FString does not exactly consume the value", kSection,
                                          reader.position()));
    }
    return value;
}

std::unique_ptr<uasset_fstring_value> own(const FString& value) {
    std::unique_ptr<uasset_fstring_value> result = std::make_unique<uasset_fstring_value>();
    if (!value.encoded_as_zero_length) {
        if (value.is_wide()) {
            result->form = UASSET_FSTRING_UTF16;
            if (!value.utf16.empty())
                result->utf16.assign(value.utf16.begin(), value.utf16.end());
        } else {
            result->form = UASSET_FSTRING_ANSI;
            result->ansi.resize(value.ansi.size());
            if (!value.ansi.empty())
                std::memcpy(result->ansi.data(), value.ansi.data(), value.ansi.size());
        }
    }
    return result;
}

ValueResult<std::vector<uint8_t>> encode(const uasset_fstring_value& value, bool swapped) {
    FString input;
    input.encoded_as_zero_length = value.form == UASSET_FSTRING_EMPTY;
    if (value.form == UASSET_FSTRING_UTF16) {
        input.encoding = FString::Encoding::utf16;
        if (!value.utf16.empty())
            input.utf16.assign(value.utf16.begin(), value.utf16.end());
    } else if (!value.ansi.empty()) {
        input.ansi.assign(reinterpret_cast<const char*>(value.ansi.data()), value.ansi.size());
    }
    BinaryWriter writer(swapped);
    const auto status = writer.write_fstring(input);
    if (!status)
        return std::unexpected(status.error());
    return writer.take_bytes();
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
    const auto parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const auto& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Invalid StrProperty ordinal", kSection));
    const auto& tag = tags[ordinal];
    if (tag.root_type_name != "StrProperty" || !is_standard_leaf(tag)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported standard StrProperty", kSection));
    }
    return Field{parsed->payload, static_cast<size_t>(range.offset + tag.value_offset),
                 static_cast<size_t>(tag.value_size)};
}
} // namespace

uasset_status uasset_fstring_create(const uasset_fstring_view* view, uasset_fstring_value** out, uasset_error* error) {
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
                    return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing FString unit data");
            }
            *out = value.release();
            return UASSET_OK;
        },
        kSection);
}

uasset_status uasset_fstring_decode(uint8_t swapped, const uint8_t* data, size_t size,
                            uasset_fstring_value** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (swapped > 1 || !data || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Invalid FString byte order, input or output");
            const auto parsed = read_string({data, size}, swapped != 0, ParseLimits{});
            if (!parsed)
                return set_error(error, parsed.error());
            *out = own(*parsed).release();
            return UASSET_OK;
        },
        kSection);
}

namespace libuasset::c_api_detail {

uasset_status decode_fstring_value_with_limits(bool byte_swapped, const std::uint8_t* data,
                                           std::size_t size, const ParseLimits& limits,
                                           uasset_fstring_value** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out == nullptr)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Invalid FString byte order, input or output");
            const auto parsed =
                read_string(std::span<const uint8_t>(data, size), byte_swapped, limits);
            if (!parsed)
                return set_error(error, parsed.error());
            *out = own(*parsed).release();
            return UASSET_OK;
        },
        kSection, "Unexpected FString value decode failure");
}

} // namespace libuasset::c_api_detail

uasset_status uasset_fstring_get_view(const uasset_fstring_value* value, uasset_fstring_view* out,
                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!value || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing FString value or view");
            const bool wide = value->form == UASSET_FSTRING_UTF16;
            *out = {value->form, wide ? value->utf16.size() : value->ansi.size(),
                    value->ansi.empty() ? nullptr : value->ansi.data(),
                    value->utf16.empty() ? nullptr : value->utf16.data()};
            return UASSET_OK;
        },
        kSection);
}

uasset_status uasset_fstring_encode_view(const uasset_fstring_view* view, uint8_t swapped, uint8_t** out_data,
                                 size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (view == nullptr || swapped > 1U || out_data == nullptr || out_size == nullptr ||
                view->form > UASSET_FSTRING_UTF16) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Invalid FString view, byte order or output");
            }
            if (view->form != UASSET_FSTRING_EMPTY && view->units != 0U &&
                (view->form == UASSET_FSTRING_ANSI ? view->ansi == nullptr : view->utf16 == nullptr)) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing FString unit data");
            }
            if (view->form == UASSET_FSTRING_EMPTY && view->units != 0U) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Canonical EMPTY FString must have zero units");
            }
            const std::size_t limit = ParseLimits{}.max_string_characters;
            if (view->units > limit) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "FString units exceed the supported string limit");
            }
            FString input;
            if (view->form == UASSET_FSTRING_EMPTY) {
                input = FString::empty();
            } else {
                input.encoded_as_zero_length = false;
                if (view->form == UASSET_FSTRING_UTF16) {
                    input.encoding = FString::Encoding::utf16;
                    if (view->units != 0U) {
                        input.utf16.assign(view->utf16, view->utf16 + view->units);
                    }
                } else if (view->units != 0U) {
                    input.ansi.assign(reinterpret_cast<const char*>(view->ansi), view->units);
                }
            }
            BinaryWriter writer(swapped != 0U);
            const Status status = writer.write_fstring(input);
            if (!status) {
                return set_error(error, status.error());
            }
            std::vector<uint8_t> bytes = writer.take_bytes();
            std::uint8_t* data = static_cast<std::uint8_t*>(std::malloc(bytes.size()));
            if (data == nullptr) {
                return report(error, UASSET_ERROR_INTERNAL, "FString output allocation failed");
            }
            std::memcpy(data, bytes.data(), bytes.size());
            *out_data = data;
            *out_size = bytes.size();
            return UASSET_OK;
        },
        kSection, "Unexpected FString view encode failure");
}

uasset_status uasset_fstring_encode(const uasset_fstring_value* value, uint8_t swapped, uint8_t** out_data,
                            size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!value || swapped > 1 || !out_data || !out_size)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Invalid FString byte order, value or output");
            const auto bytes = encode(*value, swapped != 0);
            if (!bytes)
                return set_error(error, bytes.error());
            auto* data = static_cast<uint8_t*>(std::malloc(bytes->size()));
            if (!data)
                return report(error, UASSET_ERROR_INTERNAL, "FString output allocation failed");
            std::memcpy(data, bytes->data(), bytes->size());
            *out_data = data;
            *out_size = bytes->size();
            return UASSET_OK;
        },
        kSection);
}

void uasset_fstring_release(uasset_fstring_value* value) {
    delete value;
}

uasset_status uasset_package_get_fstring_property(uasset_package* package, const uasset_tagged_stream_range* range,
                                          uint32_t ordinal, uasset_fstring_value** out,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing package, range or output");
            const auto field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            const auto value =
                read_string(field->wire(), package->package.byte_swapped, package->package.limits);
            if (!value)
                return set_error(error, value.error());
            *out = own(*value).release();
            return UASSET_OK;
        },
        kSection);
}

uasset_status uasset_package_set_fstring_property(uasset_package* package, const uasset_tagged_stream_range* range,
                                          uint32_t ordinal, const uasset_fstring_value* value,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !value)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing package, range or value");
            const auto field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            const auto existing =
                read_string(field->wire(), package->package.byte_swapped, package->package.limits);
            if (!existing)
                return set_error(error, existing.error());
            const auto bytes = encode(*value, package->package.byte_swapped);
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
            const ExportEntry& entry = package->package.exports.entries()[range->export_index];
            const auto result = package->package.set_export_payload(
                range->export_index, replacement, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return result ? UASSET_OK : set_error(error, result.error());
        },
        kSection);
}

uasset_status uasset_package_resize_fstring_property(uasset_package* package, std::uint32_t export_index,
                                             std::uint32_t ordinal, const uasset_fstring_value* value,
                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || value == nullptr) {
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing package or FString value");
            }
            const ValueResult<std::vector<std::uint8_t>> encoded =
                encode(*value, package->package.byte_swapped);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return resize_fstring_wire(*package, export_index, ordinal, *encoded, error);
        },
        kSection);
}
