// SPDX-License-Identifier: MPL-2.0

#include "api/advanced/property/ftext_encode_desc.h"

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "api/advanced/property/ftext_encode_adapter.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/ftext_number_codec.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::ftext_encode_detail;

namespace {

constexpr std::uint8_t GDateTimeStyleMax = 5U;
constexpr std::uint8_t GTransformTypeMax = 1U;

uasset_status invalid(uasset_error* error, const char* message) {
    return set_error(error, encode_error(ErrorCategory::invalid_argument, message));
}

/** Clears all history-specific payload fields while retaining flags/history. */
void clear_history_fields(EncodeDesc& desc) {
    desc.has_none_invariant = false;
    desc.none_invariant = FString::empty();
    desc.has_base = false;
    desc.base_name_space = FString::empty();
    desc.base_key = FString::empty();
    desc.base_source = FString::empty();
    desc.base_dev_notes = FString::empty();
    desc.format_text.clear();
    desc.ordered_arguments.clear();
    desc.argument_data.clear();
    desc.named_keys.clear();
    desc.named_values.clear();
    desc.has_currency_code = false;
    desc.currency_code = FString::empty();
    desc.has_options = false;
    desc.options = {};
    desc.has_number_source = false;
    desc.number_source.clear();
    desc.culture_name = FString::empty();
    desc.has_date_time = false;
    desc.ticks = 0;
    desc.date_style = 0U;
    desc.time_style = 0U;
    desc.has_custom_pattern = false;
    desc.custom_pattern = FString::empty();
    desc.has_time_zone = false;
    desc.time_zone = FString::empty();
    desc.has_transform = false;
    desc.transform_source.clear();
    desc.transform_type = 0U;
    desc.has_table = false;
    desc.table_id = {};
    desc.table_key = FString::empty();
    desc.has_generator = false;
    desc.generator_id = {};
    desc.generator_contents.clear();
}

/** Copies one byte region, rejecting null or oversized inputs. */
bool copy_region(const std::uint8_t* data, std::size_t size, bool require_nonempty,
                 std::vector<std::uint8_t>& out) {
    if (size > GMaxEncodeBytes || (require_nonempty && size == 0U)) {
        return false;
    }
    out.clear();
    if (size == 0U) {
        return true;
    }
    if (data == nullptr) {
        return false;
    }
    out.assign(data, data + size);
    return true;
}

/** Copies an optional FString pointer; null clears the destination. */
uasset_status copy_optional_fstring(const uasset_fstring_value* source, FString& out,
                                    uasset_error* error) {
    if (source == nullptr) {
        out = FString::empty();
        return UASSET_OK;
    }
    return copy_public_fstring(source, out, GSection, error);
}

/** Copies a contiguous argument wire array into owned vectors. */
uasset_status copy_argument_list(const std::uint8_t* const* values, const std::size_t* sizes,
                                 std::uint32_t count, std::vector<std::vector<std::uint8_t>>& out,
                                 uasset_error* error) {
    if (static_cast<std::size_t>(count) > GMaxFormattedArguments) {
        return invalid(error, "FText argument count exceeds the supported limit");
    }
    if (count != 0U && (values == nullptr || sizes == nullptr)) {
        return invalid(error, "FText argument arrays are required when count is nonzero");
    }
    std::vector<std::vector<std::uint8_t>> temp;
    temp.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        if (values[index] == nullptr || sizes[index] == 0U || sizes[index] > GMaxEncodeBytes) {
            return invalid(error, "FText argument wire entry is missing or oversized");
        }
        temp.emplace_back(values[index], values[index] + sizes[index]);
    }
    out = std::move(temp);
    return UASSET_OK;
}

} // namespace

uasset_status uasset_ftext_encode_desc_create(std::uint32_t flags, uasset_ftext_encode_desc** out,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || (flags & ~GKnownFlags) != 0U) {
                return invalid(error, "Invalid flags or output for FText description");
            }
            std::unique_ptr<uasset_ftext_encode_desc> desc =
                std::make_unique<uasset_ftext_encode_desc>();
            desc->value.flags = flags;
            desc->value.history = GHistoryNone;
            *out = desc.release();
            return UASSET_OK;
        },
        GSection, "Unexpected FText description create error");
}

void uasset_ftext_encode_desc_release(uasset_ftext_encode_desc* desc) {
    delete desc;
}

uasset_status uasset_ftext_encode_desc_set_history(uasset_ftext_encode_desc* desc,
                                                   std::int32_t history, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr || history < GHistoryNone || history > GHistoryMax) {
                return invalid(error, "Invalid FText description or history type");
            }
            desc->value.history = history;
            clear_history_fields(desc->value);
            return UASSET_OK;
        },
        GSection, "Unexpected FText description history error");
}

uasset_status uasset_ftext_encode_desc_set_none_invariant(uasset_ftext_encode_desc* desc,
                                                          std::uint8_t has_string,
                                                          const uasset_fstring_value* string,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr || has_string > 1U) {
                return invalid(error, "Invalid FText description or invariant flag");
            }
            FString converted = FString::empty();
            if (has_string != 0U) {
                if (string == nullptr) {
                    return invalid(error, "FString value is required");
                }
                const uasset_status copied =
                    copy_public_fstring(string, converted, GSection, error);
                if (copied != UASSET_OK) {
                    return copied;
                }
            } else if (string != nullptr) {
                return invalid(error, "Invariant string must be null when has_string is zero");
            }
            desc->value.has_none_invariant = has_string != 0U;
            desc->value.none_invariant = std::move(converted);
            return UASSET_OK;
        },
        GSection, "Unexpected FText invariant description error");
}

uasset_status uasset_ftext_encode_desc_set_base(uasset_ftext_encode_desc* desc,
                                                const uasset_fstring_value* name_space,
                                                const uasset_fstring_value* key,
                                                const uasset_fstring_value* source,
                                                const uasset_fstring_value* dev_notes,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr || name_space == nullptr || key == nullptr || source == nullptr) {
                return invalid(error, "Base history requires namespace, key and source strings");
            }
            FString converted_namespace;
            FString converted_key;
            FString converted_source;
            FString converted_notes = FString::empty();
            uasset_status copied =
                copy_public_fstring(name_space, converted_namespace, GSection, error);
            if (copied == UASSET_OK) {
                copied = copy_public_fstring(key, converted_key, GSection, error);
            }
            if (copied == UASSET_OK) {
                copied = copy_public_fstring(source, converted_source, GSection, error);
            }
            if (copied == UASSET_OK) {
                copied = copy_optional_fstring(dev_notes, converted_notes, error);
            }
            if (copied != UASSET_OK) {
                return copied;
            }
            desc->value.has_base = true;
            desc->value.base_name_space = std::move(converted_namespace);
            desc->value.base_key = std::move(converted_key);
            desc->value.base_source = std::move(converted_source);
            desc->value.base_dev_notes = std::move(converted_notes);
            return UASSET_OK;
        },
        GSection, "Unexpected FText base description error");
}

uasset_status uasset_ftext_encode_desc_set_format_text(uasset_ftext_encode_desc* desc,
                                                       const std::uint8_t* format_wire,
                                                       std::size_t format_size,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr) {
                return invalid(error, "FText description is required");
            }
            std::vector<std::uint8_t> temp;
            if (!copy_region(format_wire, format_size, true, temp)) {
                return invalid(error, "FormatText wire is missing or oversized");
            }
            desc->value.format_text = std::move(temp);
            return UASSET_OK;
        },
        GSection, "Unexpected FText format description error");
}

uasset_status uasset_ftext_encode_desc_set_ordered_arguments(uasset_ftext_encode_desc* desc,
                                                             const std::uint8_t* const* values,
                                                             const std::size_t* sizes,
                                                             std::uint32_t count,
                                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr) {
                return invalid(error, "FText description is required");
            }
            std::vector<std::vector<std::uint8_t>> temp;
            const uasset_status copied = copy_argument_list(values, sizes, count, temp, error);
            if (copied != UASSET_OK) {
                return copied;
            }
            desc->value.ordered_arguments = std::move(temp);
            return UASSET_OK;
        },
        GSection, "Unexpected FText ordered argument description error");
}

uasset_status uasset_ftext_encode_desc_set_argument_data(uasset_ftext_encode_desc* desc,
                                                         const std::uint8_t* const* values,
                                                         const std::size_t* sizes,
                                                         std::uint32_t count, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr) {
                return invalid(error, "FText description is required");
            }
            std::vector<std::vector<std::uint8_t>> temp;
            const uasset_status copied = copy_argument_list(values, sizes, count, temp, error);
            if (copied != UASSET_OK) {
                return copied;
            }
            desc->value.argument_data = std::move(temp);
            return UASSET_OK;
        },
        GSection, "Unexpected FText argument data description error");
}

uasset_status uasset_ftext_encode_desc_set_named_format(uasset_ftext_encode_desc* desc,
                                                        const std::uint8_t* const* key_wires,
                                                        const std::size_t* key_sizes,
                                                        const std::uint8_t* const* value_wires,
                                                        const std::size_t* value_sizes,
                                                        std::uint32_t count, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr) {
                return invalid(error, "FText description is required");
            }
            std::vector<std::vector<std::uint8_t>> keys;
            std::vector<std::vector<std::uint8_t>> values;
            uasset_status copied = copy_argument_list(key_wires, key_sizes, count, keys, error);
            if (copied == UASSET_OK) {
                copied = copy_argument_list(value_wires, value_sizes, count, values, error);
            }
            if (copied != UASSET_OK) {
                return copied;
            }
            desc->value.named_keys = std::move(keys);
            desc->value.named_values = std::move(values);
            return UASSET_OK;
        },
        GSection, "Unexpected FText named format description error");
}

uasset_status uasset_ftext_encode_desc_set_currency_code(uasset_ftext_encode_desc* desc,
                                                         const uasset_fstring_value* currency,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr || currency == nullptr) {
                return invalid(error, "FText description and currency string are required");
            }
            FString converted;
            const uasset_status copied = copy_public_fstring(currency, converted, GSection, error);
            if (copied != UASSET_OK) {
                return copied;
            }
            desc->value.has_currency_code = true;
            desc->value.currency_code = std::move(converted);
            return UASSET_OK;
        },
        GSection, "Unexpected FText currency description error");
}

uasset_status uasset_ftext_encode_desc_set_date_time(uasset_ftext_encode_desc* desc,
                                                     std::int64_t ticks, std::uint8_t date_style,
                                                     std::uint8_t time_style,
                                                     const uasset_fstring_value* custom_pattern,
                                                     const uasset_fstring_value* time_zone,
                                                     const uasset_fstring_value* culture_name,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr || date_style > GDateTimeStyleMax ||
                time_style > GDateTimeStyleMax) {
                return invalid(error, "Invalid FText date/time styles or description");
            }
            FString pattern;
            FString zone;
            FString culture;
            uasset_status copied = copy_optional_fstring(custom_pattern, pattern, error);
            if (copied == UASSET_OK) {
                copied = copy_optional_fstring(time_zone, zone, error);
            }
            if (copied == UASSET_OK) {
                copied = copy_optional_fstring(culture_name, culture, error);
            }
            if (copied != UASSET_OK) {
                return copied;
            }
            desc->value.has_date_time = true;
            desc->value.ticks = ticks;
            desc->value.date_style = date_style;
            desc->value.time_style = time_style;
            desc->value.has_custom_pattern = custom_pattern != nullptr;
            desc->value.custom_pattern = std::move(pattern);
            desc->value.has_time_zone = time_zone != nullptr;
            desc->value.time_zone = std::move(zone);
            desc->value.culture_name = std::move(culture);
            return UASSET_OK;
        },
        GSection, "Unexpected FText date/time description error");
}

uasset_status uasset_ftext_encode_desc_set_number_common(
    uasset_ftext_encode_desc* desc, const std::uint8_t* source_value, std::size_t source_size,
    std::uint8_t has_options, const uasset_number_formatting_options* options,
    const uasset_fstring_value* culture_name, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr || has_options > 1U || culture_name == nullptr) {
                return invalid(error, "Invalid numeric FText description");
            }
            std::vector<std::uint8_t> source;
            if (!copy_region(source_value, source_size, true, source)) {
                return invalid(error, "Numeric history SourceValue wire is missing or oversized");
            }
            ftext_detail::NumberFormattingOptions parsed_options{};
            if (has_options != 0U) {
                if (options == nullptr) {
                    return invalid(error, "Numeric history options flag requires options");
                }
                const Status parsed = parse_number_formatting_options(*options, parsed_options);
                if (!parsed) {
                    return set_error(error, parsed.error());
                }
            }
            FString culture;
            const uasset_status copied =
                copy_public_fstring(culture_name, culture, GSection, error);
            if (copied != UASSET_OK) {
                return copied;
            }
            desc->value.has_number_source = true;
            desc->value.number_source = std::move(source);
            desc->value.has_options = has_options != 0U;
            desc->value.options = parsed_options;
            desc->value.culture_name = std::move(culture);
            return UASSET_OK;
        },
        GSection, "Unexpected FText number description error");
}

uasset_status uasset_ftext_encode_desc_set_transform(uasset_ftext_encode_desc* desc,
                                                     const std::uint8_t* source_wire,
                                                     std::size_t source_size,
                                                     std::uint8_t transform_type,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr || transform_type > GTransformTypeMax) {
                return invalid(error, "Invalid FText transform description");
            }
            std::vector<std::uint8_t> source;
            if (!copy_region(source_wire, source_size, true, source)) {
                return invalid(error, "Transform SourceText wire is missing or oversized");
            }
            desc->value.has_transform = true;
            desc->value.transform_source = std::move(source);
            desc->value.transform_type = transform_type;
            return UASSET_OK;
        },
        GSection, "Unexpected FText transform description error");
}

uasset_status uasset_ftext_encode_desc_set_string_table(uasset_ftext_encode_desc* desc,
                                                        uasset_name_ref table_id,
                                                        const uasset_fstring_value* key,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr || key == nullptr) {
                return invalid(error, "String table history requires a key string");
            }
            FString converted;
            const uasset_status copied = copy_public_fstring(key, converted, GSection, error);
            if (copied != UASSET_OK) {
                return copied;
            }
            desc->value.has_table = true;
            desc->value.table_id = NameRef{table_id.index, table_id.number};
            desc->value.table_key = std::move(converted);
            return UASSET_OK;
        },
        GSection, "Unexpected FText string table description error");
}

uasset_status uasset_ftext_encode_desc_set_text_generator(uasset_ftext_encode_desc* desc,
                                                          uasset_name_ref generator_id,
                                                          const std::uint8_t* contents,
                                                          std::size_t contents_size,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (desc == nullptr) {
                return invalid(error, "FText description is required");
            }
            std::vector<std::uint8_t> copied_contents;
            if (!copy_region(contents, contents_size, false, copied_contents)) {
                return invalid(error, "TextGenerator contents are null or oversized");
            }
            desc->value.has_generator = true;
            desc->value.generator_id = NameRef{generator_id.index, generator_id.number};
            desc->value.generator_contents = std::move(copied_contents);
            return UASSET_OK;
        },
        GSection, "Unexpected FText generator description error");
}
