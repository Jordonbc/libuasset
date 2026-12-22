#include "libuasset/libuasset_ftext.h"

#include <memory>
#include <span>

#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "c_api_values_internal.h"
#include "ftext_value_internal.h"
#include "versioning.h"

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;
using libuasset::value_detail::DecodeState;

constexpr const char* GSection = "ftext-decode";

bool parse_gates(const lu_ftext_decode_gates* source, ftext_detail::DecodeGates& gates,
                 lu_error* error) {
    if (source == nullptr)
        return true;
    if (source->struct_size != 0U && source->struct_size < sizeof(lu_ftext_decode_gates)) {
        tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                     "lu_ftext_decode_gates.struct_size is too small", GSection);
        return false;
    }
    if (source->reserved[0] != 0U || source->reserved[1] != 0U) {
        tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                     "lu_ftext_decode_gates.reserved bytes must be zero", GSection);
        return false;
    }
    const std::uint8_t values[] = {
        source->legacy_namespace_key,      source->argument_name_is_fstring,
        source->argument_data_has_variant_type, source->argument_data_int64_support,
        source->options_always_sign,       source->currency_code_present};
    for (const std::uint8_t value : values) {
        if (value > ftext_detail::kGatePresent) {
            tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                         "lu_ftext_decode_gates values must be 0, 1 or 2", GSection);
            return false;
        }
    }
    gates.legacy_namespace_key = source->legacy_namespace_key;
    gates.argument_name_is_fstring = source->argument_name_is_fstring;
    gates.argument_data_has_variant_type = source->argument_data_has_variant_type;
    gates.argument_data_int64_support = source->argument_data_int64_support;
    gates.options_always_sign = source->options_always_sign;
    gates.currency_code_present = source->currency_code_present;
    return true;
}

void publish_document(DecodeState& state, const std::uint8_t* data, size_t consumed,
                      lu_property_value** out_value) {
    state.doc.diagnostics = state.diagnostics.items();
    state.doc.value_bytes.assign(data, data + consumed);
    std::unique_ptr<lu_property_value> snapshot = std::make_unique<lu_property_value>();
    snapshot->document = std::move(state.doc);
    *out_value = snapshot.release();
}
} // namespace

lu_status lu_package_decode_ftext_value(const lu_package* package, const uint8_t* data,
                                        size_t size, const lu_ftext_decode_gates* gates_in,
                                        lu_property_value** out_value, size_t* consumed,
                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || data == nullptr || out_value == nullptr ||
                consumed == nullptr)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, input, snapshot and consumed outputs are required",
                                    GSection);
            ftext_detail::DecodeGates gates{};
            if (!parse_gates(gates_in, gates, error))
                return LU_ERROR_INVALID_ARGUMENT;
            const Package& source = package->package;
            const bool legacy = !source.summary.versions.ue4_at_least(ue4_version::kTextHistory);
            if (legacy && gates.legacy_namespace_key == ftext_detail::kGateAuto)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Pre-history FText requires an explicit legacy_namespace_key "
                                    "gate value 1 or 2",
                                    GSection);
            BinaryReader reader(std::span<const std::uint8_t>(data, size), source.byte_swapped);
            value_detail::DecodeState state(source, ParseLimits{});
            state.doc.byte_swapped = source.byte_swapped;
            const ValueResult<std::uint32_t> root = ftext_detail::decode_text_value_with_gates(
                state, reader, 0U, ftext_detail::leaf_type("TextProperty"), LU_VALUE_NO_INDEX,
                LU_VALUE_ROLE_ROOT, 0U, gates);
            if (!root)
                return set_error(error, root.error());
            const size_t used = static_cast<size_t>(reader.position());
            if (used == 0U)
                return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                    "FText record consumed no bytes", GSection);
            state.doc.nodes[*root].value_offset = 0U;
            state.doc.nodes[*root].value_size = used;
            publish_document(state, data, used, out_value);
            *consumed = used;
            return LU_OK;
        },
        GSection, "Unexpected FText value decode error");
}

lu_status lu_package_decode_ftext_argument_value(const lu_package* package, const uint8_t* data,
                                                 size_t size,
                                                 const lu_ftext_decode_gates* gates_in,
                                                 lu_property_value** out_value, size_t* consumed,
                                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || data == nullptr || out_value == nullptr ||
                consumed == nullptr)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, input, snapshot and consumed outputs are required",
                                    GSection);
            ftext_detail::DecodeGates gates{};
            if (!parse_gates(gates_in, gates, error))
                return LU_ERROR_INVALID_ARGUMENT;
            const Package& source = package->package;
            BinaryReader reader(std::span<const std::uint8_t>(data, size), source.byte_swapped);
            value_detail::DecodeState state(source, ParseLimits{});
            state.doc.byte_swapped = source.byte_swapped;
            const ValueResult<std::uint32_t> root = ftext_detail::decode_format_argument_value(
                state, reader, 0U, LU_VALUE_NO_INDEX, LU_VALUE_ROLE_ROOT, 0U, gates);
            if (!root)
                return set_error(error, root.error());
            const size_t used = static_cast<size_t>(reader.position());
            publish_document(state, data, used, out_value);
            *consumed = used;
            return LU_OK;
        },
        GSection, "Unexpected FFormatArgumentValue decode error");
}

lu_status lu_package_decode_ftext_argument_data(const lu_package* package, const uint8_t* data,
                                                size_t size,
                                                const lu_ftext_decode_gates* gates_in,
                                                lu_property_value** out_value, size_t* consumed,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || data == nullptr || out_value == nullptr ||
                consumed == nullptr)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, input, snapshot and consumed outputs are required",
                                    GSection);
            ftext_detail::DecodeGates gates{};
            if (!parse_gates(gates_in, gates, error))
                return LU_ERROR_INVALID_ARGUMENT;
            const Package& source = package->package;
            BinaryReader reader(std::span<const std::uint8_t>(data, size), source.byte_swapped);
            value_detail::DecodeState state(source, ParseLimits{});
            state.doc.byte_swapped = source.byte_swapped;
            const ValueResult<std::uint32_t> root = ftext_detail::decode_format_argument_data(
                state, reader, 0U, LU_VALUE_NO_INDEX, LU_VALUE_ROLE_ROOT, 0U, gates);
            if (!root)
                return set_error(error, root.error());
            const size_t used = static_cast<size_t>(reader.position());
            publish_document(state, data, used, out_value);
            *consumed = used;
            return LU_OK;
        },
        GSection, "Unexpected FFormatArgumentData decode error");
}
