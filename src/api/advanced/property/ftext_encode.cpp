#include <libuasset/advanced/property/ftext.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <vector>

#include "api/advanced/property/ftext_decode_internal.h"
#include "api/advanced/property/ftext_encode_adapter.h"
#include "api/advanced/property/ftext_encode_desc.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "property/ftext_decode_internal.h"
#include "property/ftext_encode_internal.h"
#include "property/ftext_number_codec.h"
#include "property/ftext_value_internal.h"

static_assert(libuasset::ftext_encode_detail::GKnownFlags == UASSET_FTEXT_FLAG_KNOWN_MASK);
static_assert(libuasset::ftext_encode_detail::GSaveOnlyFlags == UASSET_FTEXT_FLAG_SAVE_ONLY_MASK);
static_assert(libuasset::ftext_encode_detail::GCultureInvariantFlag ==
              UASSET_FTEXT_FLAG_CULTURE_INVARIANT);
static_assert(libuasset::ftext_encode_detail::GHistoryNone == UASSET_FTEXT_ENCODE_HISTORY_NONE);
static_assert(libuasset::ftext_encode_detail::GHistoryBase == UASSET_FTEXT_ENCODE_HISTORY_BASE);
static_assert(libuasset::ftext_encode_detail::GHistoryNamedFormat ==
              UASSET_FTEXT_ENCODE_HISTORY_NAMED_FORMAT);
static_assert(libuasset::ftext_encode_detail::GHistoryOrderedFormat ==
              UASSET_FTEXT_ENCODE_HISTORY_ORDERED_FORMAT);
static_assert(libuasset::ftext_encode_detail::GHistoryArgumentFormat ==
              UASSET_FTEXT_ENCODE_HISTORY_ARGUMENT_FORMAT);
static_assert(libuasset::ftext_encode_detail::GHistoryAsNumber ==
              UASSET_FTEXT_ENCODE_HISTORY_AS_NUMBER);
static_assert(libuasset::ftext_encode_detail::GHistoryAsPercent ==
              UASSET_FTEXT_ENCODE_HISTORY_AS_PERCENT);
static_assert(libuasset::ftext_encode_detail::GHistoryAsCurrency ==
              UASSET_FTEXT_ENCODE_HISTORY_AS_CURRENCY);
static_assert(libuasset::ftext_encode_detail::GHistoryAsDate ==
              UASSET_FTEXT_ENCODE_HISTORY_AS_DATE);
static_assert(libuasset::ftext_encode_detail::GHistoryAsTime ==
              UASSET_FTEXT_ENCODE_HISTORY_AS_TIME);
static_assert(libuasset::ftext_encode_detail::GHistoryAsDateTime ==
              UASSET_FTEXT_ENCODE_HISTORY_AS_DATE_TIME);
static_assert(libuasset::ftext_encode_detail::GHistoryTransform ==
              UASSET_FTEXT_ENCODE_HISTORY_TRANSFORM);
static_assert(libuasset::ftext_encode_detail::GHistoryStringTableEntry ==
              UASSET_FTEXT_ENCODE_HISTORY_STRING_TABLE_ENTRY);
static_assert(libuasset::ftext_encode_detail::GHistoryTextGenerator ==
              UASSET_FTEXT_ENCODE_HISTORY_TEXT_GENERATOR);
static_assert(libuasset::ftext_detail::kGateAuto == UASSET_FTEXT_GATE_AUTO);
static_assert(libuasset::ftext_detail::kGateAbsent == UASSET_FTEXT_GATE_ABSENT);
static_assert(libuasset::ftext_detail::kGatePresent == UASSET_FTEXT_GATE_PRESENT);

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::ftext_encode_detail;

namespace {

constexpr std::uint8_t GReservedCount = 7U;

/** Report one validation failure as an internal error. */
Status fail(ErrorCategory category, const char* message) {
    return std::unexpected(encode_error(category, message));
}

bool valid_gate(std::uint8_t value) noexcept {
    return value == ftext_detail::kGateAuto || value == ftext_detail::kGateAbsent ||
           value == ftext_detail::kGatePresent;
}

Status parse_gates(const uasset_ftext_decode_gates* source, Gate& gates) {
    gates = Gate{};
    if (source == nullptr) {
        return {};
    }
    if (source->struct_size != 0U && source->struct_size < sizeof(uasset_ftext_decode_gates)) {
        return fail(ErrorCategory::invalid_argument,
                    "uasset_ftext_decode_gates.struct_size is too small");
    }
    for (std::uint8_t index = 0U; index < GReservedCount; ++index) {
        if (source->reserved[index] != 0U) {
            return fail(ErrorCategory::invalid_argument,
                        "uasset_ftext_decode_gates.reserved bytes must be zero");
        }
    }
    const std::uint8_t values[] = {source->legacy_namespace_key,
                                   source->argument_name_is_fstring,
                                   source->argument_data_has_variant_type,
                                   source->argument_data_int64_support,
                                   source->options_always_sign,
                                   source->currency_code_present,
                                   source->argument_data_uint64_support};
    for (const std::uint8_t value : values) {
        if (!valid_gate(value)) {
            return fail(ErrorCategory::invalid_argument,
                        "uasset_ftext_decode_gates values must be 0, 1 or 2");
        }
    }
    if (source->named_format_hook != nullptr) {
        const uasset_ftext_named_format_hook* hook = source->named_format_hook;
        if (hook->struct_size != 0U && hook->struct_size < sizeof(uasset_ftext_named_format_hook)) {
            return fail(ErrorCategory::invalid_argument,
                        "uasset_ftext_named_format_hook.struct_size is too small");
        }
        if (hook->decode == nullptr) {
            return fail(ErrorCategory::invalid_argument,
                        "uasset_ftext_named_format_hook.decode is required");
        }
    }
    gates.legacy_namespace_key = source->legacy_namespace_key;
    gates.argument_name_is_fstring = source->argument_name_is_fstring;
    gates.argument_data_has_variant_type = source->argument_data_has_variant_type;
    gates.argument_data_int64_support = source->argument_data_int64_support;
    gates.options_always_sign = source->options_always_sign;
    gates.currency_code_present = source->currency_code_present;
    gates.argument_data_uint64_support = source->argument_data_uint64_support;
    gates.named_format_key_decoder = bind_named_format_key_decoder(source->named_format_hook);
    return {};
}

/** Copies a writer's final bytes into malloc-owned public storage. */
uasset_status publish_bytes(BinaryWriter& writer, std::uint8_t** out_data, std::size_t* out_size,
                            uasset_error* error) {
    const std::vector<std::uint8_t> bytes = writer.take_bytes();
    return publish_uasset_bytes(bytes, out_data, out_size, "FText output allocation failed",
                                GSection, error);
}

} // namespace

uasset_status uasset_ftext_encode_number_formatting_options(
    const uasset_package* package, const uasset_number_formatting_options* options,
    std::uint8_t* out_data, size_t size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || options == nullptr || out_data == nullptr) {
                return set_error(error, encode_error(ErrorCategory::invalid_argument,
                                                     "Package, options and output are required"));
            }
            ftext_detail::NumberFormattingOptions converted;
            const Status valid = parse_number_formatting_options(*options, converted);
            if (!valid) {
                return set_error(error, valid.error());
            }
            BinaryWriter writer(package->package.byte_swapped);
            const Status written = ftext_detail::write_number_formatting_options(
                writer, converted, options->always_sign_serialized != 0U);
            if (!written) {
                return set_error(error, written.error());
            }
            if (writer.size() != size) {
                return set_error(error, encode_error(ErrorCategory::invalid_argument,
                                                     "FNumberFormattingOptions output size "
                                                     "mismatch"));
            }
            std::memcpy(out_data, writer.bytes().data(), size);
            return UASSET_OK;
        },
        GSection, "Unexpected FNumberFormattingOptions encode error");
}

uasset_status uasset_ftext_encode_record(const uasset_package* package, const std::uint8_t* data,
                                         size_t size, const uasset_ftext_decode_gates* gates,
                                         std::uint8_t** out_data, size_t* out_size,
                                         size_t* consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out_data == nullptr ||
                out_size == nullptr || consumed == nullptr) {
                return set_error(error, encode_error(ErrorCategory::invalid_argument,
                                                     "Package, input and outputs are required"));
            }
            ftext_detail::DecodeGates decode_gates{};
            const Status parsed_gates = parse_gates(gates, decode_gates);
            if (!parsed_gates) {
                return set_error(error, parsed_gates.error());
            }
            size_t used = 0U;
            const ValueResult<DecodedPropertyValue> decoded = ftext_detail::decode_ftext_buffer(
                package->package, package->package.byte_swapped,
                std::span<const std::uint8_t>(data, size), decode_gates, {}, used);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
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

uasset_status uasset_package_encode_ftext(const uasset_package* package,
                                          const uasset_ftext_encode_desc* desc,
                                          const uasset_ftext_decode_gates* gates_in,
                                          std::uint8_t** out_data, size_t* out_size,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return set_error(error, encode_error(ErrorCategory::invalid_argument,
                                                     "Package, description and outputs are "
                                                     "required"));
            }
            Gate gates{};
            const Status parsed = parse_gates(gates_in, gates);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            BinaryWriter writer(package->package.byte_swapped);
            const Status written =
                write_text_record(package->package, desc->value, gates, writer, 0U);
            if (!written) {
                return set_error(error, written.error());
            }
            return publish_bytes(writer, out_data, out_size, error);
        },
        GSection, "Unexpected FText encode error");
}
