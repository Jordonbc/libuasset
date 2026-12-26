#include <libuasset/advanced/property/ftext.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

#include "api/common/c_api_hook_error.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_tables.h"
#include "property/ftext_decode_internal.h"
#include "property/ftext_encode_internal.h"
#include "property/ftext_value_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::ftext_encode_detail;

namespace {

constexpr std::int32_t GEditorInvariantKeyStability =
    custom_version::kEditorCultureInvariantTextSerializationKeyStability;
constexpr std::int8_t GHistoryBase = UASSET_FTEXT_ENCODE_HISTORY_BASE;
constexpr std::int8_t GHistoryNamedFormat = UASSET_FTEXT_ENCODE_HISTORY_NAMED_FORMAT;
constexpr std::int8_t GHistoryOrderedFormat = UASSET_FTEXT_ENCODE_HISTORY_ORDERED_FORMAT;
constexpr std::int8_t GHistoryArgumentFormat = UASSET_FTEXT_ENCODE_HISTORY_ARGUMENT_FORMAT;
constexpr std::int8_t GHistoryAsNumber = UASSET_FTEXT_ENCODE_HISTORY_AS_NUMBER;
constexpr std::int8_t GHistoryAsPercent = UASSET_FTEXT_ENCODE_HISTORY_AS_PERCENT;
constexpr std::int8_t GHistoryAsCurrency = UASSET_FTEXT_ENCODE_HISTORY_AS_CURRENCY;
constexpr std::int8_t GHistoryAsDate = UASSET_FTEXT_ENCODE_HISTORY_AS_DATE;
constexpr std::int8_t GHistoryAsTime = UASSET_FTEXT_ENCODE_HISTORY_AS_TIME;
constexpr std::int8_t GHistoryAsDateTime = UASSET_FTEXT_ENCODE_HISTORY_AS_DATE_TIME;
constexpr std::int8_t GHistoryTransform = UASSET_FTEXT_ENCODE_HISTORY_TRANSFORM;
constexpr std::int8_t GHistoryStringTableEntry = UASSET_FTEXT_ENCODE_HISTORY_STRING_TABLE_ENTRY;
constexpr std::int8_t GHistoryTextGenerator = UASSET_FTEXT_ENCODE_HISTORY_TEXT_GENERATOR;
constexpr std::uint8_t GDateStyleCustom = 5U;
constexpr std::size_t GInt32MaxValue = 0x7FFFFFFFU;

using Gate = ftext_encode_detail::Gate;

/** Report one validation failure as an internal error. */
Status fail(ErrorCategory category, const char* message) {
    return std::unexpected(encode_error(category, message));
}

/** Validate and copy one nested FText wire record into the writer. */
Status write_nested_text(BinaryWriter& writer, const Package& package,
                         std::span<const std::uint8_t> wire, const Gate& gates, std::size_t depth) {
    const Status valid = validate_nested_text(package, wire, gates, depth);
    if (!valid) {
        return valid;
    }
    writer.write_bytes(wire);
    return {};
}

/** Validate and copy one FFormatArgumentValue wire record into the writer. */
Status write_argument_value(BinaryWriter& writer, const Package& package,
                            std::span<const std::uint8_t> wire, const Gate& gates,
                            std::size_t depth) {
    const Status valid = validate_argument_value(package, wire, gates, depth);
    if (!valid) {
        return valid;
    }
    writer.write_bytes(wire);
    return {};
}

/** Validate and copy one FFormatArgumentData wire record into the writer. */
Status write_argument_data(BinaryWriter& writer, const Package& package,
                           std::span<const std::uint8_t> wire, const Gate& gates,
                           std::size_t depth) {
    const Status valid = validate_argument_data(package, wire, gates, depth);
    if (!valid) {
        return valid;
    }
    writer.write_bytes(wire);
    return {};
}

/** Validate one NamedFormat argument key with the supplied U-001 hook. */
Status validate_named_key(const Gate& gates, std::span<const std::uint8_t> key) {
    if (gates.named_format_hook == nullptr || gates.named_format_hook->decode == nullptr) {
        return fail(ErrorCategory::schema_unresolved,
                    "NamedFormat argument key encoding is unresolved (U-001); supply a hook");
    }
    uasset_string key_text{};
    uasset_error hook_error{};
    size_t consumed = 0U;
    const uasset_status status =
        gates.named_format_hook->decode(gates.named_format_hook->user_data, key.data(), key.size(),
                                        &consumed, &key_text, &hook_error);
    uasset_string_release(&key_text);
    if (status != UASSET_OK) {
        return std::unexpected(hook_error_from_status(status, hook_error, GSection, 0U));
    }
    if (consumed != key.size()) {
        return fail(ErrorCategory::invalid_argument,
                    "NamedFormat key hook did not consume the supplied key bytes");
    }
    return {};
}

/** Encodes the common numeric history fields after an optional prefix. */
Status write_number_common(BinaryWriter& writer, const Package& package, const EncodeDesc& desc,
                           const Gate& gates, std::size_t depth) {
    if (!desc.has_number_source) {
        return fail(ErrorCategory::invalid_argument,
                    "Numeric FText history requires a SourceValue wire record");
    }
    const Status source =
        write_argument_value(writer, package, desc.number_source, gates, depth + 1U);
    if (!source) {
        return source;
    }
    writer.write_bool32(desc.has_options);
    if (desc.has_options) {
        bool always_sign = false;
        const Status gate = resolve_encode_gate(
            gates.options_always_sign,
            "FNumberFormattingOptions AlwaysSign gate is unresolved; supply options_always_sign",
            always_sign);
        if (!gate) {
            return gate;
        }
        const Status options = write_number_options(writer, desc.options, always_sign);
        if (!options) {
            return options;
        }
    }
    const Status culture = write_fstring_field(writer, desc.culture_name, package.limits);
    return culture;
}

/** Serializes one history payload for a non-None history type. */
Status write_history(const Package& package, BinaryWriter& writer, const EncodeDesc& desc,
                     const Gate& gates, std::size_t depth) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    switch (static_cast<std::int8_t>(desc.history)) {
    case GHistoryBase: {
        if (!desc.has_base) {
            return fail(ErrorCategory::invalid_argument, "Base history fields are missing");
        }
        Status status = write_fstring_field(writer, desc.base_name_space, package.limits);
        if (status) {
            status = write_fstring_field(writer, desc.base_key, package.limits);
        }
        if (status) {
            status = write_fstring_field(writer, desc.base_source, package.limits);
        }
        if (!status) {
            return status;
        }
        if (versions.add_dev_notes_to_ftext() && !package.summary.is_filter_editor_only()) {
            return write_fstring_field(writer, desc.base_dev_notes, package.limits);
        }
        if (desc.base_dev_notes.stored_character_units() != 0U) {
            return fail(ErrorCategory::unsupported_version,
                        "Stored versions do not serialize Base history DevNotes");
        }
        return {};
    }
    case GHistoryNamedFormat: {
        if (desc.format_text.empty()) {
            return fail(ErrorCategory::invalid_argument,
                        "NamedFormat history requires FormatText wire");
        }
        Status status = write_nested_text(writer, package, desc.format_text, gates, depth + 1U);
        if (!status) {
            return status;
        }
        const std::size_t count = desc.named_keys.size();
        if (count != desc.named_values.size() || count > GMaxFormattedArguments ||
            count > package.limits.max_container_elements || count > GInt32MaxValue) {
            return fail(ErrorCategory::invalid_argument,
                        "NamedFormat argument count is invalid or exceeds limits");
        }
        if (count != 0U &&
            (gates.named_format_hook == nullptr || gates.named_format_hook->decode == nullptr)) {
            return fail(ErrorCategory::schema_unresolved,
                        "NamedFormat argument keys are unresolved (U-001); supply a hook");
        }
        writer.write_i32(static_cast<std::int32_t>(count));
        for (std::size_t index = 0U; index < count; ++index) {
            status = validate_named_key(gates, desc.named_keys[index]);
            if (!status) {
                return status;
            }
            writer.write_bytes(desc.named_keys[index]);
            status =
                write_argument_value(writer, package, desc.named_values[index], gates, depth + 1U);
            if (!status) {
                return status;
            }
        }
        return {};
    }
    case GHistoryOrderedFormat: {
        if (desc.format_text.empty()) {
            return fail(ErrorCategory::invalid_argument,
                        "OrderedFormat history requires FormatText wire");
        }
        Status status = write_nested_text(writer, package, desc.format_text, gates, depth + 1U);
        if (!status) {
            return status;
        }
        const std::size_t count = desc.ordered_arguments.size();
        if (count > GMaxFormattedArguments || count > package.limits.max_container_elements ||
            count > GInt32MaxValue) {
            return fail(ErrorCategory::invalid_argument,
                        "OrderedFormat argument count exceeds limits");
        }
        writer.write_i32(static_cast<std::int32_t>(count));
        for (const std::vector<std::uint8_t>& argument : desc.ordered_arguments) {
            status = write_argument_value(writer, package, argument, gates, depth + 1U);
            if (!status) {
                return status;
            }
        }
        return {};
    }
    case GHistoryArgumentFormat: {
        if (desc.format_text.empty()) {
            return fail(ErrorCategory::invalid_argument,
                        "ArgumentFormat history requires FormatText wire");
        }
        Status status = write_nested_text(writer, package, desc.format_text, gates, depth + 1U);
        if (!status) {
            return status;
        }
        const std::size_t count = desc.argument_data.size();
        if (count > GMaxFormattedArguments || count > package.limits.max_container_elements ||
            count > GInt32MaxValue) {
            return fail(ErrorCategory::invalid_argument,
                        "ArgumentFormat argument count exceeds limits");
        }
        writer.write_i32(static_cast<std::int32_t>(count));
        for (const std::vector<std::uint8_t>& argument : desc.argument_data) {
            status = write_argument_data(writer, package, argument, gates, depth + 1U);
            if (!status) {
                return status;
            }
        }
        return {};
    }
    case GHistoryAsNumber:
    case GHistoryAsPercent:
        return write_number_common(writer, package, desc, gates, depth);
    case GHistoryAsCurrency: {
        bool currency_present = false;
        const Status gate = resolve_encode_gate(
            gates.currency_code_present,
            "AsCurrency CurrencyCode gate is unresolved; supply currency_code_present",
            currency_present);
        if (!gate) {
            return gate;
        }
        if (currency_present != desc.has_currency_code) {
            return fail(ErrorCategory::invalid_argument,
                        "AsCurrency CurrencyCode presence disagrees with the resolved gate");
        }
        if (currency_present) {
            const Status currency = write_fstring_field(writer, desc.currency_code, package.limits);
            if (!currency) {
                return currency;
            }
        }
        return write_number_common(writer, package, desc, gates, depth);
    }
    case GHistoryAsDate: {
        if (!desc.has_date_time) {
            return fail(ErrorCategory::invalid_argument, "AsDate requires date/time fields");
        }
        writer.write_i64(desc.ticks);
        writer.write_i8(static_cast<std::int8_t>(desc.date_style));
        const bool serialize_zone = versions.ue4_at_least(ue4_version::kTextHistoryDateTimeZone);
        if (serialize_zone) {
            if (!desc.has_time_zone) {
                return fail(ErrorCategory::invalid_argument,
                            "AsDate requires TimeZone for the stored version");
            }
            const Status zone = write_fstring_field(writer, desc.time_zone, package.limits);
            if (!zone) {
                return zone;
            }
        } else if (desc.has_time_zone) {
            return fail(ErrorCategory::unsupported_version,
                        "Stored version does not serialize AsDate TimeZone");
        }
        return write_fstring_field(writer, desc.culture_name, package.limits);
    }
    case GHistoryAsTime: {
        if (!desc.has_date_time || !desc.has_time_zone) {
            return fail(ErrorCategory::invalid_argument,
                        "AsTime requires date/time and time zone fields");
        }
        writer.write_i64(desc.ticks);
        writer.write_i8(static_cast<std::int8_t>(desc.time_style));
        Status status = write_fstring_field(writer, desc.time_zone, package.limits);
        if (!status) {
            return status;
        }
        return write_fstring_field(writer, desc.culture_name, package.limits);
    }
    case GHistoryAsDateTime: {
        if (!desc.has_date_time || !desc.has_time_zone) {
            return fail(ErrorCategory::invalid_argument,
                        "AsDateTime requires date/time and time zone fields");
        }
        writer.write_i64(desc.ticks);
        writer.write_i8(static_cast<std::int8_t>(desc.date_style));
        writer.write_i8(static_cast<std::int8_t>(desc.time_style));
        if (desc.date_style == GDateStyleCustom) {
            if (!desc.has_custom_pattern) {
                return fail(ErrorCategory::invalid_argument,
                            "Custom DateTime DateStyle requires a CustomPattern");
            }
            const Status pattern = write_fstring_field(writer, desc.custom_pattern, package.limits);
            if (!pattern) {
                return pattern;
            }
        } else if (desc.has_custom_pattern) {
            return fail(ErrorCategory::invalid_argument,
                        "CustomPattern is only serialized for custom DateStyle");
        }
        Status status = write_fstring_field(writer, desc.time_zone, package.limits);
        if (!status) {
            return status;
        }
        return write_fstring_field(writer, desc.culture_name, package.limits);
    }
    case GHistoryTransform: {
        if (!desc.has_transform) {
            return fail(ErrorCategory::invalid_argument,
                        "Transform history requires SourceText wire");
        }
        const Status source =
            write_nested_text(writer, package, desc.transform_source, gates, depth + 1U);
        if (!source) {
            return source;
        }
        writer.write_u8(desc.transform_type);
        return {};
    }
    case GHistoryStringTableEntry: {
        if (!desc.has_table) {
            return fail(ErrorCategory::invalid_argument,
                        "StringTableEntry history requires TableId and Key");
        }
        const Status table = write_name_ref_field(writer, package, desc.table_id);
        if (!table) {
            return table;
        }
        return write_fstring_field(writer, desc.table_key, package.limits);
    }
    case GHistoryTextGenerator: {
        if (!desc.has_generator) {
            return fail(ErrorCategory::invalid_argument,
                        "TextGenerator history requires GeneratorTypeID");
        }
        const Status id = write_name_ref_field(writer, package, desc.generator_id);
        if (!id) {
            return id;
        }
        const NameRef reference{desc.generator_id.index, desc.generator_id.number};
        if (!package.names.is_none(reference)) {
            const std::size_t count = desc.generator_contents.size();
            if (count > package.limits.max_string_characters || count > GInt32MaxValue) {
                return fail(ErrorCategory::invalid_argument,
                            "TextGenerator contents exceed configured limits");
            }
            writer.write_i32(static_cast<std::int32_t>(count));
            writer.write_bytes(std::span<const std::uint8_t>(desc.generator_contents));
        } else if (!desc.generator_contents.empty()) {
            return fail(ErrorCategory::invalid_argument,
                        "None GeneratorTypeID cannot carry contents");
        }
        return {};
    }
    default:
        return fail(ErrorCategory::invalid_argument, "Unsupported FText history type");
    }
}

/** Serializes one complete FText record from the structured description. */
Status write_text_record(const Package& package, const EncodeDesc& desc, const Gate& gates,
                         BinaryWriter& writer, std::size_t depth) {
    if (depth > effective_max_value_depth(package.limits)) {
        return fail(ErrorCategory::malformed_property,
                    "FText nesting exceeds the configured depth");
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    if (!versions.ue4_at_least(ue4_version::kTextHistory)) {
        return fail(ErrorCategory::unsupported_version,
                    "Structured FText encoding requires UE4 FTEXT_HISTORY or later");
    }
    if ((desc.flags & ~GKnownFlags) != 0U) {
        return fail(ErrorCategory::invalid_argument, "FText flags contain unknown bits");
    }
    if (desc.history < GHistoryNone || desc.history > GHistoryTextGenerator) {
        return fail(ErrorCategory::invalid_argument, "FText history type is outside -1..12");
    }
    const std::uint32_t stored_flags = desc.flags & ~GSaveOnlyFlags;
    if (desc.history == GHistoryNone) {
        const bool marker_serialized = versions.editor_at_least(GEditorInvariantKeyStability);
        if (desc.has_none_invariant && !marker_serialized) {
            return fail(ErrorCategory::unsupported_version,
                        "Stored FEditorObjectVersion does not serialize the invariant string");
        }
        writer.write_u32(stored_flags);
        writer.write_i8(GHistoryNone);
        if (marker_serialized) {
            writer.write_bool32(desc.has_none_invariant);
            if (desc.has_none_invariant) {
                const Status status =
                    write_fstring_field(writer, desc.none_invariant, package.limits);
                if (!status) {
                    return status;
                }
            }
        }
        return {};
    }
    if ((stored_flags & GCultureInvariantFlag) != 0U) {
        return fail(ErrorCategory::invalid_argument,
                    "Serialized FText history cannot carry the culture-invariant flag");
    }
    writer.write_u32(stored_flags);
    writer.write_i8(static_cast<std::int8_t>(desc.history));
    return write_history(package, writer, desc, gates, depth);
}

/** Copies a writer's final bytes into malloc-owned public storage. */
uasset_status publish_bytes(BinaryWriter& writer, std::uint8_t** out_data, std::size_t* out_size,
                        uasset_error* error) {
    const std::vector<std::uint8_t> bytes = writer.take_bytes();
    return publish_uasset_bytes(bytes, out_data, out_size, "FText output allocation failed", GSection,
                            error);
}

} // namespace

uasset_status uasset_ftext_encode_number_formatting_options(const uasset_package* package,
                                                    const uasset_number_formatting_options* options,
                                                    std::uint8_t* out_data, size_t size,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || options == nullptr || out_data == nullptr) {
                return set_error(error, encode_error(ErrorCategory::invalid_argument,
                                                     "Package, options and output are required"));
            }
            const Status valid = validate_number_options(*options);
            if (!valid) {
                return set_error(error, valid.error());
            }
            BinaryWriter writer(package->package.byte_swapped);
            const Status written =
                write_number_options(writer, *options, options->always_sign_serialized != 0U);
            if (!written) {
                return set_error(error, written.error());
            }
            if (writer.size() != size) {
                return set_error(error,
                                 encode_error(ErrorCategory::invalid_argument,
                                              "FNumberFormattingOptions output size mismatch"));
            }
            std::memcpy(out_data, writer.bytes().data(), size);
            return UASSET_OK;
        },
        GSection, "Unexpected FNumberFormattingOptions encode error");
}

uasset_status uasset_ftext_encode_record(const uasset_package* package, const std::uint8_t* data, size_t size,
                                 const uasset_ftext_decode_gates* gates, std::uint8_t** out_data,
                                 size_t* out_size, size_t* consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out_data == nullptr ||
                out_size == nullptr || consumed == nullptr) {
                return set_error(error, encode_error(ErrorCategory::invalid_argument,
                                                     "Package, input and outputs are required"));
            }
            uasset_property_value* snapshot = nullptr;
            size_t used = 0U;
            const uasset_status status = ftext_detail::decode_ftext_buffer_for_blueprint(
                package->package, package->package.byte_swapped, data, size, gates, nullptr,
                &snapshot, &used, error);
            if (status != UASSET_OK) {
                return status;
            }
            std::unique_ptr<uasset_property_value, decltype(&uasset_property_value_release)> owner(
                snapshot, uasset_property_value_release);
            std::uint8_t* bytes = static_cast<std::uint8_t*>(std::malloc(used == 0U ? 1U : used));
            if (bytes == nullptr) {
                return set_error(error, encode_error(ErrorCategory::internal_error,
                                                     "FText record output allocation failed"));
            }
            if (used != 0U) {
                std::memcpy(bytes, data, used);
            }
            *out_data = bytes;
            *out_size = used;
            *consumed = used;
            return UASSET_OK;
        },
        GSection, "Unexpected FText record encode error");
}

uasset_status uasset_package_encode_ftext(const uasset_package* package, const uasset_ftext_encode_desc* desc,
                                  const uasset_ftext_decode_gates* gates_in, std::uint8_t** out_data,
                                  size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return set_error(error,
                                 encode_error(ErrorCategory::invalid_argument,
                                              "Package, description and outputs are required"));
            }
            Gate gates{};
            const Status parsed = parse_gates(gates_in, gates);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            BinaryWriter writer(package->package.byte_swapped);
            const Status written =
                write_text_record(package->package, desc_value(desc), gates, writer, 0U);
            if (!written) {
                return set_error(error, written.error());
            }
            return publish_bytes(writer, out_data, out_size, error);
        },
        GSection, "Unexpected FText encode error");
}
