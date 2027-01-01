// SPDX-License-Identifier: MPL-2.0

#include "property/native_struct_serializers.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "format/expression_input_wire.h"
#include "package/package_tables.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "native-struct-serializer";
constexpr std::size_t GNameWireBytes = 8U;
constexpr std::uint32_t GInstancedStructMagic = 0xABABABABU;
constexpr std::uint8_t GInstancedStructContainerInitialVersion = 0U;
constexpr std::size_t GMaxOverriddenNodeDepth = 256U;
/** Value flag marking a legacy version byte stored without the magic header. */
constexpr std::uint32_t GInstancedStructLegacyVersionFlag = 1U;
/** Soft path legacy form flags stored in NativeStructValue::flags. */
constexpr std::uint32_t GSoftPathIndexedFlag = 1U;
constexpr std::uint32_t GSoftPathLegacySubpathFlag = 2U;
constexpr std::uint32_t GSoftPathLegacyFnameFstringFlag = 4U;
constexpr std::uint32_t GSoftPathLegacyFstringOnlyFlag = 8U;
/** Native struct soft path names are only range-checked against a synthetic
 * table; the package-aware API validates against the real name table. */
constexpr std::int32_t GSoftPathSyntheticNameLimit = 65536;

Error wire_error(ErrorCategory category, const char* message) {
    return make_error(category, message, GSection);
}

Error normalize_read_error(const Error& source, const char* context) {
    return make_error(ErrorCategory::malformed_property,
                      std::string(context) + ": " + source.message, GSection, source.offset);
}

template <typename T>
ValueResult<T> read_exact(BinaryReader& reader, Status (BinaryReader::*method)(T&),
                          const char* context) {
    T value{};
    const Status status = (reader.*method)(value);
    if (!status) {
        return std::unexpected(normalize_read_error(status.error(), context));
    }
    return value;
}

/** Reads a generic 4-byte archive bool. */
ValueResult<bool> read_bool(BinaryReader& reader, const char* context) {
    bool value = false;
    const Status status = reader.read_bool32(value);
    if (!status) {
        return std::unexpected(normalize_read_error(status.error(), context));
    }
    return value;
}

/** Reads a bounded count word and rejects negative or excessive counts. */
ValueResult<std::int32_t> read_count(BinaryReader& reader, const ParseLimits& limits,
                                     const char* context) {
    ValueResult<std::int32_t> count =
        read_exact<std::int32_t>(reader, &BinaryReader::read_i32, context);
    if (!count) {
        return count;
    }
    if (*count < 0 || static_cast<std::uint64_t>(*count) > limits.max_container_elements) {
        return std::unexpected(wire_error(ErrorCategory::malformed_property, context));
    }
    return count;
}

/** Reads an exact payload span of size bytes. */
ValueResult<std::span<const std::uint8_t>> read_span(BinaryReader& reader, std::int32_t size,
                                                     const char* context) {
    if (size < 0 || static_cast<std::uint64_t>(size) > reader.remaining()) {
        return std::unexpected(wire_error(ErrorCategory::malformed_property, context));
    }
    const ValueResult<std::span<const std::uint8_t>> span =
        reader.read_span(static_cast<std::uint64_t>(size));
    if (!span) {
        return std::unexpected(normalize_read_error(span.error(), context));
    }
    return span;
}

/** Reads one FName reference without package validation. */
ValueResult<NameRef> read_name(BinaryReader& reader, const char* context) {
    return read_exact<NameRef>(reader, &BinaryReader::read_name_ref, context);
}

/** Reads one already framed FString and returns its exact wire bytes. */
ValueResult<std::span<const std::uint8_t>> read_text_wire(BinaryReader& reader,
                                                          const ParseLimits& limits,
                                                          std::span<const std::uint8_t> wire,
                                                          const char* context) {
    const std::uint64_t start = reader.position();
    const ValueResult<FString> text = reader.read_fstring(limits);
    if (!text) {
        return std::unexpected(normalize_read_error(text.error(), context));
    }
    const std::uint64_t end = reader.position();
    return wire.subspan(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start));
}

/** Validates and copies an already framed FString wire span on encode. */
Status validate_text_wire(std::span<const std::uint8_t> wire, const ParseLimits& limits,
                          bool swapped) {
    if (wire.empty()) {
        return std::unexpected(
            wire_error(ErrorCategory::invalid_argument, "Font filename wire bytes are required"));
    }
    BinaryReader reader(wire, swapped);
    const ValueResult<FString> text = reader.read_fstring(limits);
    if (!text || !reader.at_end()) {
        return std::unexpected(wire_error(ErrorCategory::invalid_argument,
                                          "Font filename wire bytes are not one FString"));
    }
    return {};
}

bool has_size_word(const NativeStructFormat& format) noexcept {
    return !format.archive.counting_or_ref_collector && !format.archive.non_seekable;
}

/** Reads an inline instanced struct value region. */
ValueResult<NativeStructValue> decode_instanced_struct(const NativeStructFormat& format,
                                                       BinaryReader& reader,
                                                       const ParseLimits& limits) {
    (void)limits;
    NativeStructValue value{};
    value.kind = NativeStructKind::instanced_struct;
    if (format.archive.instanced_struct_legacy) {
        // Pre-custom-version load: optional magic + uint8 version, then framing.
        if (reader.remaining() < sizeof(std::uint32_t)) {
            return std::unexpected(wire_error(ErrorCategory::malformed_property,
                                              "Truncated instanced struct legacy header"));
        }
        const ValueResult<std::uint32_t> first =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "instanced struct header");
        if (!first) {
            return std::unexpected(first.error());
        }
        if (*first != GInstancedStructMagic) {
            const Status rewound = reader.seek(0U);
            if (!rewound) {
                return std::unexpected(
                    normalize_read_error(rewound.error(), "instanced struct rewind"));
            }
        }
        const ValueResult<std::uint8_t> version =
            read_exact<std::uint8_t>(reader, &BinaryReader::read_u8, "instanced struct version");
        if (!version) {
            return std::unexpected(version.error());
        }
        value.legacy_version = *version;
        if (*first == GInstancedStructMagic) {
            value.legacy_header = true;
        } else {
            value.flags |= GInstancedStructLegacyVersionFlag;
        }
        const ValueResult<std::int32_t> ref =
            read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "instanced struct reference");
        if (!ref) {
            return std::unexpected(ref.error());
        }
        value.object_ref = *ref;
    } else if (reader.remaining() >= sizeof(std::uint32_t)) {
        const ValueResult<std::uint32_t> first =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "instanced struct header");
        if (!first) {
            return std::unexpected(first.error());
        }
        if (*first == GInstancedStructMagic) {
            const ValueResult<std::uint8_t> version = read_exact<std::uint8_t>(
                reader, &BinaryReader::read_u8, "instanced struct version");
            if (!version) {
                return std::unexpected(version.error());
            }
            value.legacy_header = true;
            value.legacy_version = *version;
            const ValueResult<std::int32_t> ref = read_exact<std::int32_t>(
                reader, &BinaryReader::read_i32, "instanced struct reference");
            if (!ref) {
                return std::unexpected(ref.error());
            }
            value.object_ref = *ref;
        } else {
            value.object_ref = static_cast<std::int32_t>(*first);
        }
    } else {
        return std::unexpected(
            wire_error(ErrorCategory::malformed_property, "Truncated instanced struct reference"));
    }
    if (has_size_word(format)) {
        const ValueResult<std::int32_t> size =
            read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "instanced struct size");
        if (!size) {
            return std::unexpected(size.error());
        }
        if (*size < 0) {
            return std::unexpected(wire_error(ErrorCategory::malformed_property,
                                              "Instanced struct SerialSize is negative"));
        }
        value.serial_size = *size;
        const ValueResult<std::span<const std::uint8_t>> payload =
            read_span(reader, value.serial_size, "instanced struct payload");
        if (!payload) {
            return std::unexpected(payload.error());
        }
        value.payload = *payload;
        return value;
    }
    const ValueResult<std::span<const std::uint8_t>> payload = reader.read_span(reader.remaining());
    if (!payload) {
        return std::unexpected(normalize_read_error(payload.error(), "instanced struct payload"));
    }
    value.payload = *payload;
    return value;
}

/** Decodes the instanced struct container framing; payloads are delimited by
 * per-item SerialSize words when present. */
ValueResult<NativeStructValue> decode_instanced_struct_container(const NativeStructFormat& format,
                                                                 BinaryReader& reader,
                                                                 const ParseLimits& limits) {
    NativeStructValue value{};
    value.kind = NativeStructKind::instanced_struct_container;
    const ValueResult<std::uint8_t> version = read_exact<std::uint8_t>(
        reader, &BinaryReader::read_u8, "instanced struct container version");
    if (!version) {
        return std::unexpected(version.error());
    }
    if (*version > GInstancedStructContainerInitialVersion) {
        return std::unexpected(wire_error(ErrorCategory::unsupported_version,
                                          "Unsupported instanced struct container version"));
    }
    value.byte_values[0] = *version;
    const ValueResult<std::int32_t> count =
        read_count(reader, limits, "instanced struct container count");
    if (!count) {
        return std::unexpected(count.error());
    }
    std::vector<std::int32_t> refs;
    refs.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t index = 0; index < *count; ++index) {
        const ValueResult<std::int32_t> ref =
            read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "instanced struct type ref");
        if (!ref) {
            return std::unexpected(ref.error());
        }
        refs.push_back(*ref);
    }
    if (*count > 0 && !has_size_word(format)) {
        return std::unexpected(wire_error(
            ErrorCategory::unsupported_operation,
            "Instanced struct container payloads require SerialSize words to delimit items"));
    }
    value.entries.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t index = 0; index < *count; ++index) {
        NativeStructEntry entry{};
        entry.int_key = refs[static_cast<std::size_t>(index)];
        if (has_size_word(format)) {
            const ValueResult<std::int32_t> size = read_exact<std::int32_t>(
                reader, &BinaryReader::read_i32, "instanced struct item size");
            if (!size) {
                return std::unexpected(size.error());
            }
            if (*size < 0) {
                return std::unexpected(wire_error(ErrorCategory::malformed_property,
                                                  "Instanced struct item size is negative"));
            }
            const ValueResult<std::span<const std::uint8_t>> payload =
                read_span(reader, *size, "instanced struct item payload");
            if (!payload) {
                return std::unexpected(payload.error());
            }
            entry.serial_size = *size;
            entry.payload = *payload;
        }
        value.entries.push_back(entry);
    }
    return value;
}

ValueResult<NativeStructValue> decode_per_platform(const NativeStructFormat& format,
                                                   BinaryReader& reader,
                                                   const ParseLimits& limits) {
    NativeStructValue value{};
    value.kind = format.kind;
    const ValueResult<bool> cooked = read_bool(reader, "per-platform cooked flag");
    if (!cooked) {
        return std::unexpected(cooked.error());
    }
    value.cooked = *cooked;
    if (format.kind == NativeStructKind::per_platform_float) {
        const ValueResult<std::uint32_t> default_bits =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "per-platform default");
        if (!default_bits) {
            return std::unexpected(default_bits.error());
        }
        value.default_bits = *default_bits;
    } else if (format.kind == NativeStructKind::per_platform_frame_rate) {
        const ValueResult<std::uint32_t> numerator = read_exact<std::uint32_t>(
            reader, &BinaryReader::read_u32, "per-platform frame rate numerator");
        if (!numerator) {
            return std::unexpected(numerator.error());
        }
        const ValueResult<std::uint32_t> denominator = read_exact<std::uint32_t>(
            reader, &BinaryReader::read_u32, "per-platform frame rate denominator");
        if (!denominator) {
            return std::unexpected(denominator.error());
        }
        value.default_bits = static_cast<std::uint64_t>(*numerator) |
                             (static_cast<std::uint64_t>(*denominator) << 32U);
    } else if (format.kind == NativeStructKind::per_platform_bool) {
        const ValueResult<bool> flag = read_bool(reader, "per-platform default");
        if (!flag) {
            return std::unexpected(flag.error());
        }
        value.default_bits = *flag ? 1U : 0U;
    } else {
        const ValueResult<std::uint32_t> default_bits =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "per-platform default");
        if (!default_bits) {
            return std::unexpected(default_bits.error());
        }
        value.default_bits = *default_bits;
    }
    if (!value.cooked) {
        const ValueResult<std::int32_t> count =
            read_count(reader, limits, "per-platform map count");
        if (!count) {
            return std::unexpected(count.error());
        }
        value.entries.reserve(static_cast<std::size_t>(*count));
        for (std::int32_t index = 0; index < *count; ++index) {
            NativeStructEntry entry{};
            const ValueResult<NameRef> key = read_name(reader, "per-platform map key");
            if (!key) {
                return std::unexpected(key.error());
            }
            entry.name_key = *key;
            if (format.kind == NativeStructKind::per_platform_float) {
                const ValueResult<std::uint32_t> bits = read_exact<std::uint32_t>(
                    reader, &BinaryReader::read_u32, "per-platform value");
                if (!bits) {
                    return std::unexpected(bits.error());
                }
                entry.value_bits = *bits;
            } else if (format.kind == NativeStructKind::per_platform_frame_rate) {
                const ValueResult<std::uint32_t> numerator = read_exact<std::uint32_t>(
                    reader, &BinaryReader::read_u32, "per-platform frame rate value numerator");
                if (!numerator) {
                    return std::unexpected(numerator.error());
                }
                const ValueResult<std::uint32_t> denominator = read_exact<std::uint32_t>(
                    reader, &BinaryReader::read_u32, "per-platform frame rate value denominator");
                if (!denominator) {
                    return std::unexpected(denominator.error());
                }
                entry.value_bits = static_cast<std::uint64_t>(*numerator) |
                                   (static_cast<std::uint64_t>(*denominator) << 32U);
            } else if (format.kind == NativeStructKind::per_platform_bool) {
                const ValueResult<bool> flag = read_bool(reader, "per-platform value");
                if (!flag) {
                    return std::unexpected(flag.error());
                }
                entry.value_bits = *flag ? 1U : 0U;
            } else {
                const ValueResult<std::uint32_t> bits = read_exact<std::uint32_t>(
                    reader, &BinaryReader::read_u32, "per-platform value");
                if (!bits) {
                    return std::unexpected(bits.error());
                }
                entry.value_bits = *bits;
            }
            value.entries.push_back(entry);
        }
    }
    return value;
}

ValueResult<NativeStructValue> decode_per_quality(const NativeStructFormat& format,
                                                  BinaryReader& reader, const ParseLimits& limits) {
    NativeStructValue value{};
    value.kind = format.kind;
    const ValueResult<bool> cooked = read_bool(reader, "per-quality cooked flag");
    if (!cooked) {
        return std::unexpected(cooked.error());
    }
    value.cooked = *cooked;
    if (format.kind == NativeStructKind::per_quality_level_float) {
        const ValueResult<std::uint32_t> bits =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "per-quality default");
        if (!bits) {
            return std::unexpected(bits.error());
        }
        value.default_bits = *bits;
    } else {
        const ValueResult<std::uint32_t> bits =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "per-quality default");
        if (!bits) {
            return std::unexpected(bits.error());
        }
        value.default_bits = *bits;
    }
    const ValueResult<std::int32_t> count = read_count(reader, limits, "per-quality map count");
    if (!count) {
        return std::unexpected(count.error());
    }
    value.entries.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t index = 0; index < *count; ++index) {
        NativeStructEntry entry{};
        const ValueResult<std::int32_t> key =
            read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "per-quality map key");
        if (!key) {
            return std::unexpected(key.error());
        }
        entry.int_key = *key;
        const ValueResult<std::uint32_t> bits =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "per-quality value");
        if (!bits) {
            return std::unexpected(bits.error());
        }
        entry.value_bits = *bits;
        value.entries.push_back(entry);
    }
    return value;
}

ValueResult<NativeStructValue> decode_compressed_rich_curve(BinaryReader& reader,
                                                            const ParseLimits& limits) {
    NativeStructValue value{};
    value.kind = NativeStructKind::compressed_rich_curve;
    for (std::size_t index = 0; index < 4U; ++index) {
        const ValueResult<std::uint8_t> byte = read_exact<std::uint8_t>(
            reader, &BinaryReader::read_u8, "compressed rich curve header");
        if (!byte) {
            return std::unexpected(byte.error());
        }
        value.byte_values[index] = *byte;
    }
    const ValueResult<std::int32_t> keys = read_exact<std::int32_t>(
        reader, &BinaryReader::read_i32, "compressed rich curve key count");
    if (!keys) {
        return std::unexpected(keys.error());
    }
    const ValueResult<std::int32_t> bytes = read_exact<std::int32_t>(
        reader, &BinaryReader::read_i32, "compressed rich curve byte count");
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    if (*bytes < 0 || static_cast<std::uint64_t>(*bytes) > limits.max_container_elements) {
        return std::unexpected(wire_error(ErrorCategory::malformed_property,
                                          "Compressed rich curve byte count is invalid"));
    }
    value.int_values[0] = *keys;
    value.int_values[1] = *bytes;
    const ValueResult<std::span<const std::uint8_t>> payload =
        read_span(reader, *bytes, "compressed rich curve bytes");
    if (!payload) {
        return std::unexpected(payload.error());
    }
    value.payload = *payload;
    return value;
}

ValueResult<NativeStructValue> decode_dataflow_image(BinaryReader& reader,
                                                     const ParseLimits& limits) {
    NativeStructValue value{};
    value.kind = NativeStructKind::dataflow_image;
    for (std::size_t index = 0; index < 3U; ++index) {
        const ValueResult<std::int32_t> dimension =
            read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "dataflow image dimensions");
        if (!dimension) {
            return std::unexpected(dimension.error());
        }
        value.int_values[index] = *dimension;
    }
    for (std::size_t index = 0; index < 2U; ++index) {
        const ValueResult<std::uint8_t> byte =
            read_exact<std::uint8_t>(reader, &BinaryReader::read_u8, "dataflow image format");
        if (!byte) {
            return std::unexpected(byte.error());
        }
        value.byte_values[index] = *byte;
    }
    const ValueResult<std::int32_t> count = read_count(reader, limits, "dataflow image raw data");
    if (!count) {
        return std::unexpected(count.error());
    }
    const ValueResult<std::span<const std::uint8_t>> payload =
        read_span(reader, *count, "dataflow image raw data");
    if (!payload) {
        return std::unexpected(payload.error());
    }
    value.payload = *payload;
    return value;
}

ExpressionInputTailKind material_input_tail_kind(NativeStructKind kind) noexcept {
    switch (kind) {
    case NativeStructKind::expression_input:
    case NativeStructKind::material_attributes_input:
        return ExpressionInputTailKind::none;
    case NativeStructKind::color_material_input:
        return ExpressionInputTailKind::color;
    case NativeStructKind::scalar_material_input:
        return ExpressionInputTailKind::scalar;
    case NativeStructKind::shading_model_material_input:
        return ExpressionInputTailKind::shading_model;
    case NativeStructKind::substrate_material_input:
        return ExpressionInputTailKind::substrate;
    case NativeStructKind::vector_material_input:
        return ExpressionInputTailKind::vector;
    case NativeStructKind::vector2_material_input:
        return ExpressionInputTailKind::vector2;
    default:
        return static_cast<ExpressionInputTailKind>(0xFFU);
    }
}

ValueResult<NativeStructValue> decode_material_input(const NativeStructFormat& format,
                                                     BinaryReader& reader) {
    if (!format.core_material_input_native) {
        return std::unexpected(
            wire_error(ErrorCategory::unsupported_version,
                       "Material input native serialization requires CoreObjectVersion "
                       "MaterialInputNativeSerialize"));
    }
    const ExpressionInputTailKind tail = material_input_tail_kind(format.kind);
    if (static_cast<std::uint8_t>(tail) == 0xFFU) {
        return std::unexpected(wire_error(ErrorCategory::unsupported_operation,
                                          "Unsupported material input struct kind"));
    }
    const bool linear_color = !format.archive.legacy_color_material_input;
    std::span<const std::uint8_t> legacy_input_name;
    const ValueResult<ExpressionInputWireFields> fields =
        read_expression_input_wire(reader, format.framework_pins_store_fname, linear_color, tail,
                                   GSection, &legacy_input_name);
    if (!fields) {
        return std::unexpected(normalize_read_error(fields.error(), "material input"));
    }
    NativeStructValue value{};
    value.kind = format.kind;
    value.object_ref = fields->expression_ref;
    value.int_values[0] = fields->output_index;
    for (std::size_t index = 0U; index < 5U; ++index) {
        value.int_values[1U + index] = fields->masks[index];
    }
    value.name_value = fields->input_name;
    if (!format.framework_pins_store_fname) {
        value.payload = legacy_input_name;
        value.flags |= 2U;
    }
    // UseConstant and typed constant bytes are always present for FMaterialInput<T>;
    // the flag only changes semantic interpretation.
    if (fields->has_use_constant) {
        value.byte_values[0] = fields->use_constant ? 1U : 0U;
    }
    if (format.archive.legacy_color_material_input) {
        value.flags |= 1U;
    }
    if (expression_input_tail_is_float(tail, linear_color)) {
        const std::size_t words =
            expression_input_tail_words(tail, linear_color, fields->use_constant);
        for (std::size_t index = 0U; index < words; ++index) {
            value.float_bits[index] = std::bit_cast<std::uint32_t>(fields->float_values[index]);
        }
    } else {
        value.default_bits = fields->word_value;
    }
    return value;
}

ValueResult<NativeStructValue> decode_font_data(const NativeStructFormat& format,
                                                BinaryReader& reader, const ParseLimits& limits,
                                                std::span<const std::uint8_t> wire) {
    if (!format.font_data_native) {
        return std::unexpected(wire_error(
            ErrorCategory::unsupported_version,
            "FontData native serialization requires EditorObjectVersion AddedFontFaceAssets"));
    }
    NativeStructValue value{};
    value.kind = NativeStructKind::font_data;
    const ValueResult<bool> cooked = read_bool(reader, "font data cooked flag");
    if (!cooked) {
        return std::unexpected(cooked.error());
    }
    value.cooked = *cooked;
    if (value.cooked) {
        const ValueResult<std::int32_t> face =
            read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "font face reference");
        if (!face) {
            return std::unexpected(face.error());
        }
        value.object_ref = *face;
        if (*face == 0) {
            const ValueResult<std::span<const std::uint8_t>> text =
                read_text_wire(reader, limits, wire, "font filename");
            if (!text) {
                return std::unexpected(text.error());
            }
            value.text_wire = *text;
        }
        const ValueResult<std::uint8_t> hinting =
            read_exact<std::uint8_t>(reader, &BinaryReader::read_u8, "font hinting");
        if (!hinting) {
            return std::unexpected(hinting.error());
        }
        const ValueResult<std::uint8_t> policy =
            read_exact<std::uint8_t>(reader, &BinaryReader::read_u8, "font loading policy");
        if (!policy) {
            return std::unexpected(policy.error());
        }
        value.byte_values[1] = *hinting;
        value.byte_values[2] = *policy;
    }
    const ValueResult<std::int32_t> subface =
        read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "font subface index");
    if (!subface) {
        return std::unexpected(subface.error());
    }
    value.int_values[0] = *subface;
    return value;
}

Error encode_error(ErrorCategory category, const char* message) {
    return wire_error(category, message);
}

Status write_instanced_struct(const NativeStructFormat& format, const NativeStructValue& value,
                              const ParseLimits& limits, BinaryWriter& writer) {
    (void)limits;
    const bool legacy_version_only = (value.flags & GInstancedStructLegacyVersionFlag) != 0U;
    if (legacy_version_only && value.legacy_header) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Instanced struct legacy header form is ambiguous"));
    }
    if (legacy_version_only && !format.archive.instanced_struct_legacy) {
        return std::unexpected(encode_error(
            ErrorCategory::invalid_argument,
            "Instanced struct version-only legacy header requires the legacy format option"));
    }
    if (value.legacy_header) {
        writer.write_u32(GInstancedStructMagic);
        writer.write_u8(value.legacy_version);
    } else if (legacy_version_only) {
        writer.write_u8(value.legacy_version);
    }
    writer.write_i32(value.object_ref);
    if (has_size_word(format)) {
        if (value.payload.size() > 0x7FFFFFFFU) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Instanced struct payload exceeds int32"));
        }
        writer.write_i32(static_cast<std::int32_t>(value.payload.size()));
    }
    writer.write_bytes(value.payload);
    return {};
}

Status write_instanced_struct_container(const NativeStructFormat& format,
                                        const NativeStructValue& value, const ParseLimits& limits,
                                        BinaryWriter& writer) {
    if (value.byte_values[0] > GInstancedStructContainerInitialVersion) {
        return std::unexpected(encode_error(ErrorCategory::unsupported_version,
                                            "Unsupported instanced struct container version"));
    }
    if (value.entries.size() > limits.max_container_elements ||
        value.entries.size() > static_cast<std::size_t>(0x7FFFFFFF)) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Instanced struct container entry count is invalid"));
    }
    if (!value.entries.empty() && !has_size_word(format)) {
        return std::unexpected(encode_error(
            ErrorCategory::unsupported_operation,
            "Instanced struct container payloads require SerialSize words to delimit items"));
    }
    writer.write_u8(value.byte_values[0]);
    writer.write_i32(static_cast<std::int32_t>(value.entries.size()));
    for (const NativeStructEntry& entry : value.entries) {
        writer.write_i32(entry.int_key);
    }
    for (const NativeStructEntry& entry : value.entries) {
        if (has_size_word(format)) {
            if (entry.payload.size() > 0x7FFFFFFFU) {
                return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                    "Instanced struct item exceeds int32"));
            }
            writer.write_i32(static_cast<std::int32_t>(entry.payload.size()));
        }
        writer.write_bytes(entry.payload);
    }
    return {};
}

Status write_per_platform(const NativeStructFormat& format, const NativeStructValue& value,
                          BinaryWriter& writer) {
    writer.write_bool32(value.cooked);
    if (format.kind == NativeStructKind::per_platform_bool) {
        if (value.default_bits > 1U) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Per-platform bool default must be 0 or 1"));
        }
        writer.write_bool32(value.default_bits != 0U);
    } else if (format.kind == NativeStructKind::per_platform_frame_rate) {
        writer.write_u32(static_cast<std::uint32_t>(value.default_bits));
        writer.write_u32(static_cast<std::uint32_t>(value.default_bits >> 32U));
    } else {
        writer.write_u32(static_cast<std::uint32_t>(value.default_bits));
    }
    if (!value.cooked) {
        writer.write_i32(static_cast<std::int32_t>(value.entries.size()));
        for (const NativeStructEntry& entry : value.entries) {
            writer.write_name_ref(entry.name_key);
            if (format.kind == NativeStructKind::per_platform_bool) {
                if (entry.value_bits > 1U) {
                    return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                        "Per-platform bool entry must be 0 or 1"));
                }
                writer.write_bool32(entry.value_bits != 0U);
            } else if (format.kind == NativeStructKind::per_platform_frame_rate) {
                writer.write_u32(static_cast<std::uint32_t>(entry.value_bits));
                writer.write_u32(static_cast<std::uint32_t>(entry.value_bits >> 32U));
            } else {
                writer.write_u32(static_cast<std::uint32_t>(entry.value_bits));
            }
        }
    }
    return {};
}

Status write_per_quality(const NativeStructFormat& format, const NativeStructValue& value,
                         BinaryWriter& writer) {
    (void)format;
    writer.write_bool32(value.cooked);
    writer.write_u32(static_cast<std::uint32_t>(value.default_bits));
    writer.write_i32(static_cast<std::int32_t>(value.entries.size()));
    for (const NativeStructEntry& entry : value.entries) {
        writer.write_i32(entry.int_key);
        writer.write_u32(static_cast<std::uint32_t>(entry.value_bits));
    }
    return {};
}

Status write_material_input(const NativeStructFormat& format, const NativeStructValue& value,
                            const ParseLimits& limits, BinaryWriter& writer) {
    if (!format.core_material_input_native) {
        return std::unexpected(
            encode_error(ErrorCategory::unsupported_version,
                         "Material input native serialization requires CoreObjectVersion "
                         "MaterialInputNativeSerialize"));
    }
    const ExpressionInputTailKind tail = material_input_tail_kind(format.kind);
    if (static_cast<std::uint8_t>(tail) == 0xFFU) {
        return std::unexpected(encode_error(ErrorCategory::unsupported_operation,
                                            "Unsupported material input struct kind"));
    }
    if (tail != ExpressionInputTailKind::none && value.byte_values[0] > 1U) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Material input constant flag must be 0 or 1"));
    }
    const bool linear_color = !format.archive.legacy_color_material_input;
    ExpressionInputWireFields fields;
    fields.expression_ref = value.object_ref;
    fields.output_index = value.int_values[0];
    for (std::size_t index = 0U; index < 5U; ++index) {
        fields.masks[index] = value.int_values[1U + index];
    }
    fields.input_name = value.name_value;
    fields.has_use_constant = tail != ExpressionInputTailKind::none;
    fields.use_constant = value.byte_values[0] != 0U;
    const std::size_t words = expression_input_tail_words(tail, linear_color, fields.use_constant);
    for (std::size_t index = 0; index < words; ++index) {
        fields.float_values[index] = std::bit_cast<float>(value.float_bits[index]);
    }
    if (!expression_input_tail_is_float(tail, linear_color)) {
        fields.word_value = static_cast<std::uint32_t>(value.default_bits);
    }
    std::span<const std::uint8_t> legacy_input_name;
    if (!format.framework_pins_store_fname) {
        legacy_input_name = value.payload;
        if (legacy_input_name.empty()) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument,
                             "Legacy material input InputName FString wire is required"));
        }
        BinaryReader reader(legacy_input_name, format.swapped);
        const ValueResult<FString> text = reader.read_fstring(limits);
        if (!text || !reader.at_end()) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument,
                             "Legacy material input InputName must be one FString"));
        }
    }
    return write_expression_input_wire(writer, fields, format.framework_pins_store_fname,
                                       linear_color, tail, legacy_input_name, GSection);
}

Status write_font_data(const NativeStructFormat& format, const NativeStructValue& value,
                       const ParseLimits& limits, BinaryWriter& writer) {
    if (!format.font_data_native) {
        return std::unexpected(encode_error(
            ErrorCategory::unsupported_version,
            "FontData native serialization requires EditorObjectVersion AddedFontFaceAssets"));
    }
    writer.write_bool32(value.cooked);
    if (value.cooked) {
        writer.write_i32(value.object_ref);
        if (value.object_ref == 0) {
            const Status text = validate_text_wire(value.text_wire, limits, format.swapped);
            if (!text) {
                return text;
            }
            writer.write_bytes(value.text_wire);
        }
        writer.write_u8(value.byte_values[1]);
        writer.write_u8(value.byte_values[2]);
    }
    writer.write_i32(value.int_values[0]);
    return {};
}

/** Decodes one FPCGSourceDataContainer entry list (13.4 §5.5). */
ValueResult<NativeStructValue> decode_pcg_source_data_container(const NativeStructFormat& format,
                                                                BinaryReader& reader,
                                                                const ParseLimits& limits) {
    NativeStructValue value{};
    value.kind = NativeStructKind::pcg_source_data_container;
    const ValueResult<std::uint32_t> generation =
        read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "pcg source generation");
    if (!generation) {
        return std::unexpected(generation.error());
    }
    value.default_bits = *generation;
    const ValueResult<std::int32_t> count = read_count(reader, limits, "pcg source entry count");
    if (!count) {
        return std::unexpected(count.error());
    }
    value.int_values[0] = *count;
    value.entries.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t index = 0; index < *count; ++index) {
        NativeStructEntry entry{};
        const ValueResult<NameRef> label = read_name(reader, "pcg source entry label");
        if (!label) {
            return std::unexpected(label.error());
        }
        entry.name_key = *label;
        const ValueResult<std::uint64_t> hash =
            read_exact<std::uint64_t>(reader, &BinaryReader::read_u64, "pcg source entry hash");
        if (!hash) {
            return std::unexpected(hash.error());
        }
        entry.value_bits = *hash;
        ValueResult<NativeStructValue> carrier = decode_instanced_struct(format, reader, limits);
        if (!carrier) {
            return std::unexpected(carrier.error());
        }
        if (carrier->legacy_header) {
            return std::unexpected(wire_error(
                ErrorCategory::unsupported_operation,
                "Legacy instanced-struct carrier header is unsupported in PCG source entries"));
        }
        entry.int_key = carrier->object_ref;
        entry.serial_size = carrier->serial_size;
        entry.payload = carrier->payload;
        value.entries.push_back(entry);
    }
    return value;
}

/** Decodes FActorSnapshotHash current form (13.4 §9.3). */
ValueResult<NativeStructValue> decode_actor_snapshot_hash(BinaryReader& reader) {
    NativeStructValue value{};
    value.kind = NativeStructKind::actor_snapshot_hash;
    const ValueResult<std::uint64_t> crc_time =
        read_exact<std::uint64_t>(reader, &BinaryReader::read_u64, "actor snapshot crc time");
    if (!crc_time) {
        return std::unexpected(crc_time.error());
    }
    const ValueResult<std::uint64_t> md5_time =
        read_exact<std::uint64_t>(reader, &BinaryReader::read_u64, "actor snapshot md5 time");
    if (!md5_time) {
        return std::unexpected(md5_time.error());
    }
    const ValueResult<std::int32_t> crc_length =
        read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "actor snapshot crc length");
    if (!crc_length) {
        return std::unexpected(crc_length.error());
    }
    const ValueResult<std::int32_t> md5_length =
        read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "actor snapshot md5 length");
    if (!md5_length) {
        return std::unexpected(md5_length.error());
    }
    const ValueResult<std::uint32_t> crc =
        read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "actor snapshot crc32");
    if (!crc) {
        return std::unexpected(crc.error());
    }
    const ValueResult<std::span<const std::uint8_t>> digest =
        read_span(reader, 16, "actor snapshot md5 digest");
    if (!digest) {
        return std::unexpected(digest.error());
    }
    value.default_bits = *crc_time;
    value.int_values[0] = static_cast<std::int32_t>(*md5_time & 0xFFFFFFFFULL);
    value.int_values[1] = static_cast<std::int32_t>(*md5_time >> 32U);
    value.int_values[2] = *crc_length;
    value.int_values[3] = *md5_length;
    value.int_values[4] = static_cast<std::int32_t>(*crc);
    value.payload = *digest;
    return value;
}

/** Decodes FScribbleNode base fields (13.4 §21.3). */
ValueResult<NativeStructValue> decode_scribble_node(BinaryReader& reader) {
    NativeStructValue value{};
    value.kind = NativeStructKind::scribble_node;
    const ValueResult<Guid> guid =
        read_exact<Guid>(reader, &BinaryReader::read_guid, "scribble node guid");
    if (!guid) {
        return std::unexpected(guid.error());
    }
    value.int_values[0] = static_cast<std::int32_t>(guid->a);
    value.int_values[1] = static_cast<std::int32_t>(guid->b);
    value.int_values[2] = static_cast<std::int32_t>(guid->c);
    value.int_values[3] = static_cast<std::int32_t>(guid->d);
    const ValueResult<NameRef> anchor = read_name(reader, "scribble node anchor");
    if (!anchor) {
        return std::unexpected(anchor.error());
    }
    value.name_value = *anchor;
    for (std::size_t index = 0; index < 6U; ++index) {
        const ValueResult<std::uint32_t> bits =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "scribble node vector lane");
        if (!bits) {
            return std::unexpected(bits.error());
        }
        if (index < 4U) {
            value.float_bits[index] = *bits;
        } else {
            value.int_values[4U + (index - 4U)] = static_cast<std::int32_t>(*bits);
        }
    }
    return value;
}

/** Decodes one DMX optional wrapper body (13.4 §7.3). */
ValueResult<NativeStructValue> decode_dmx_optional(const NativeStructFormat& format,
                                                   BinaryReader& reader, const ParseLimits& limits,
                                                   std::span<const std::uint8_t> wire) {
    NativeStructValue value{};
    value.kind = format.kind;
    const ValueResult<bool> set = read_bool(reader, "dmx optional set flag");
    if (!set) {
        return std::unexpected(set.error());
    }
    value.byte_values[0] = *set ? 1U : 0U;
    if (!*set) {
        return value;
    }
    switch (format.kind) {
    case NativeStructKind::dmx_optional_bool: {
        const ValueResult<bool> flag = read_bool(reader, "dmx optional bool");
        if (!flag) {
            return std::unexpected(flag.error());
        }
        value.default_bits = *flag ? 1U : 0U;
        break;
    }
    case NativeStructKind::dmx_optional_int32:
    case NativeStructKind::dmx_optional_float: {
        const ValueResult<std::uint32_t> bits =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "dmx optional scalar");
        if (!bits) {
            return std::unexpected(bits.error());
        }
        value.default_bits = *bits;
        break;
    }
    case NativeStructKind::dmx_optional_guid: {
        const ValueResult<Guid> guid =
            read_exact<Guid>(reader, &BinaryReader::read_guid, "dmx optional guid");
        if (!guid) {
            return std::unexpected(guid.error());
        }
        value.int_values[0] = static_cast<std::int32_t>(guid->a);
        value.int_values[1] = static_cast<std::int32_t>(guid->b);
        value.int_values[2] = static_cast<std::int32_t>(guid->c);
        value.int_values[3] = static_cast<std::int32_t>(guid->d);
        break;
    }
    case NativeStructKind::dmx_optional_vector2d: {
        const std::size_t expected = format.ue5 >= 1004 ? 16U : 8U;
        const ValueResult<std::span<const std::uint8_t>> bytes =
            read_span(reader, static_cast<std::int32_t>(expected), "dmx optional vector2d");
        if (!bytes) {
            return std::unexpected(bytes.error());
        }
        value.payload = *bytes;
        break;
    }
    case NativeStructKind::dmx_optional_string: {
        const ValueResult<std::span<const std::uint8_t>> text =
            read_text_wire(reader, limits, wire, "dmx optional string");
        if (!text) {
            return std::unexpected(text.error());
        }
        value.text_wire = *text;
        break;
    }
    default:
        return std::unexpected(
            wire_error(ErrorCategory::unsupported_operation, "Unsupported DMX optional kind"));
    }
    return value;
}

/** Decodes FDMXMVRFixtureGobo or its optional wrapper (13.4 §7.4). */
ValueResult<NativeStructValue> decode_dmx_gobo(const NativeStructFormat& format,
                                               BinaryReader& reader, const ParseLimits& limits,
                                               std::span<const std::uint8_t> wire) {
    NativeStructValue value{};
    value.kind = format.kind;
    std::size_t flag_offset = 0U;
    if (format.kind == NativeStructKind::dmx_optional_mvr_fixture_gobo) {
        const ValueResult<bool> set = read_bool(reader, "dmx optional gobo set flag");
        if (!set) {
            return std::unexpected(set.error());
        }
        value.byte_values[0] = *set ? 1U : 0U;
        if (!*set) {
            return value;
        }
        flag_offset = 1U;
    }
    const ValueResult<std::span<const std::uint8_t>> text =
        read_text_wire(reader, limits, wire, "dmx gobo value");
    if (!text) {
        return std::unexpected(text.error());
    }
    value.text_wire = *text;
    const ValueResult<bool> rotation_set = read_bool(reader, "dmx gobo rotation set flag");
    if (!rotation_set) {
        return std::unexpected(rotation_set.error());
    }
    value.byte_values[flag_offset] = *rotation_set ? 1U : 0U;
    if (*rotation_set) {
        const ValueResult<std::uint32_t> bits =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "dmx gobo rotation");
        if (!bits) {
            return std::unexpected(bits.error());
        }
        value.default_bits = *bits;
    }
    return value;
}

Status write_pcg_source_data_container(const NativeStructFormat& format,
                                       const NativeStructValue& value, const ParseLimits& limits,
                                       BinaryWriter& writer) {
    if (value.entries.size() > limits.max_container_elements ||
        value.entries.size() > static_cast<std::size_t>(0x7FFFFFFF)) {
        return std::unexpected(
            encode_error(ErrorCategory::invalid_argument, "PCG source entry count is invalid"));
    }
    writer.write_u32(static_cast<std::uint32_t>(value.default_bits));
    writer.write_i32(static_cast<std::int32_t>(value.entries.size()));
    for (const NativeStructEntry& entry : value.entries) {
        writer.write_name_ref(entry.name_key);
        writer.write_u64(entry.value_bits);
        NativeStructValue carrier{};
        carrier.kind = NativeStructKind::instanced_struct;
        carrier.object_ref = entry.int_key;
        carrier.serial_size = entry.serial_size;
        carrier.payload = entry.payload;
        const Status status = write_instanced_struct(format, carrier, limits, writer);
        if (!status) {
            return status;
        }
    }
    return {};
}

Status write_dmx_optional(const NativeStructFormat& format, const NativeStructValue& value,
                          const ParseLimits& limits, BinaryWriter& writer) {
    if (value.byte_values[0] > 1U) {
        return std::unexpected(
            encode_error(ErrorCategory::invalid_argument, "DMX optional set flag must be 0 or 1"));
    }
    writer.write_bool32(value.byte_values[0] != 0U);
    if (value.byte_values[0] == 0U) {
        return {};
    }
    switch (format.kind) {
    case NativeStructKind::dmx_optional_bool:
        if (value.default_bits > 1U) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument, "DMX optional bool must be 0 or 1"));
        }
        writer.write_bool32(value.default_bits != 0U);
        return {};
    case NativeStructKind::dmx_optional_int32:
    case NativeStructKind::dmx_optional_float:
        writer.write_u32(static_cast<std::uint32_t>(value.default_bits));
        return {};
    case NativeStructKind::dmx_optional_guid:
        writer.write_u32(static_cast<std::uint32_t>(value.int_values[0]));
        writer.write_u32(static_cast<std::uint32_t>(value.int_values[1]));
        writer.write_u32(static_cast<std::uint32_t>(value.int_values[2]));
        writer.write_u32(static_cast<std::uint32_t>(value.int_values[3]));
        return {};
    case NativeStructKind::dmx_optional_vector2d: {
        const std::size_t expected = format.ue5 >= 1004 ? 16U : 8U;
        if (value.payload.size() != expected) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "DMX optional FVector2D wire length mismatch"));
        }
        writer.write_bytes(value.payload);
        return {};
    }
    case NativeStructKind::dmx_optional_string: {
        const Status text = validate_text_wire(value.text_wire, limits, format.swapped);
        if (!text) {
            return text;
        }
        writer.write_bytes(value.text_wire);
        return {};
    }
    default:
        return std::unexpected(
            encode_error(ErrorCategory::unsupported_operation, "Unsupported DMX optional kind"));
    }
}

Status write_dmx_gobo(const NativeStructFormat& format, const NativeStructValue& value,
                      const ParseLimits& limits, BinaryWriter& writer) {
    std::size_t flag_offset = 0U;
    if (format.kind == NativeStructKind::dmx_optional_mvr_fixture_gobo) {
        if (value.byte_values[0] > 1U) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "DMX optional gobo flag must be 0 or 1"));
        }
        writer.write_bool32(value.byte_values[0] != 0U);
        if (value.byte_values[0] == 0U) {
            return {};
        }
        flag_offset = 1U;
    }
    const Status text = validate_text_wire(value.text_wire, limits, format.swapped);
    if (!text) {
        return text;
    }
    writer.write_bytes(value.text_wire);
    if (value.byte_values[flag_offset] > 1U) {
        return std::unexpected(
            encode_error(ErrorCategory::invalid_argument, "DMX gobo rotation flag must be 0 or 1"));
    }
    writer.write_bool32(value.byte_values[flag_offset] != 0U);
    if (value.byte_values[flag_offset] != 0U) {
        writer.write_u32(static_cast<std::uint32_t>(value.default_bits));
    }
    return {};
}

/** Decodes FDataCacheDuplicatedObjectData (13.3 §2.11). */
ValueResult<NativeStructValue>
decode_data_cache_duplicated_object_data(const NativeStructFormat& format, BinaryReader& reader,
                                         const ParseLimits& limits,
                                         std::span<const std::uint8_t> wire) {
    NativeStructValue value{};
    value.kind = NativeStructKind::data_cache_duplicated_object_data;
    const ValueResult<std::uint8_t> version =
        read_exact<std::uint8_t>(reader, &BinaryReader::read_u8, "data cache version");
    if (!version) {
        return std::unexpected(version.error());
    }
    if (format.data_cache_latest_version < 0 ||
        static_cast<std::int32_t>(*version) > format.data_cache_latest_version) {
        return std::unexpected(wire_error(ErrorCategory::unsupported_version,
                                          "Data cache duplicated object Version exceeds Latest"));
    }
    const ValueResult<std::span<const std::uint8_t>> class_path =
        read_text_wire(reader, limits, wire, "data cache object class path");
    if (!class_path) {
        return std::unexpected(class_path.error());
    }
    const ValueResult<std::span<const std::uint8_t>> outer_path =
        read_text_wire(reader, limits, wire, "data cache object outer path");
    if (!outer_path) {
        return std::unexpected(outer_path.error());
    }
    const ValueResult<NameRef> object_name = read_name(reader, "data cache object name");
    if (!object_name) {
        return std::unexpected(object_name.error());
    }
    const ValueResult<std::uint32_t> persistent =
        read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "data cache object flags");
    if (!persistent) {
        return std::unexpected(persistent.error());
    }
    const ValueResult<std::int32_t> data_count =
        read_count(reader, limits, "data cache object data count");
    if (!data_count) {
        return std::unexpected(data_count.error());
    }
    const ValueResult<std::span<const std::uint8_t>> data =
        read_span(reader, *data_count, "data cache object data");
    if (!data) {
        return std::unexpected(data.error());
    }
    value.byte_values[0] = *version;
    value.text_wire = *class_path;
    value.name_value = *object_name;
    value.default_bits = *persistent;
    NativeStructEntry outer{};
    outer.payload = *outer_path;
    NativeStructEntry object_data{};
    object_data.payload = *data;
    value.entries.push_back(outer);
    value.entries.push_back(object_data);
    return value;
}

Status write_data_cache_duplicated_object_data(const NativeStructFormat& format,
                                               const NativeStructValue& value,
                                               const ParseLimits& limits, BinaryWriter& writer) {
    if (value.entries.size() != 2U) {
        return std::unexpected(
            encode_error(ErrorCategory::invalid_argument,
                         "Data cache value requires outer path and object data entries"));
    }
    writer.write_u8(value.byte_values[0]);
    const Status class_text = validate_text_wire(value.text_wire, limits, format.swapped);
    if (!class_text) {
        return class_text;
    }
    writer.write_bytes(value.text_wire);
    const Status outer_text = validate_text_wire(value.entries[0].payload, limits, format.swapped);
    if (!outer_text) {
        return outer_text;
    }
    writer.write_bytes(value.entries[0].payload);
    writer.write_name_ref(value.name_value);
    writer.write_u32(static_cast<std::uint32_t>(value.default_bits));
    if (value.entries[1].payload.size() > static_cast<std::size_t>(0x7FFFFFFF) ||
        value.entries[1].payload.size() > limits.max_container_elements) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Data cache object data exceeds int32 bound"));
    }
    writer.write_i32(static_cast<std::int32_t>(value.entries[1].payload.size()));
    writer.write_bytes(value.entries[1].payload);
    return {};
}

/** Decodes one recursive FOverriddenPropertyNode (13.3 §2.10). */
ValueResult<NativeStructValue> decode_overridden_property_node(const NativeStructFormat& format,
                                                               BinaryReader& reader,
                                                               const ParseLimits& limits) {
    if (format.overridden_node_id_size <= 0) {
        return std::unexpected(wire_error(
            ErrorCategory::unsupported_operation,
            "FOverriddenPropertyNode requires a caller-supplied node identifier byte size"));
    }
    NativeStructValue value{};
    value.kind = NativeStructKind::overridden_property_node;
    value.int_values[0] = format.overridden_node_id_size;
    std::vector<NativeStructEntry> entries;
    const std::int32_t id_size = format.overridden_node_id_size;
    const std::uint64_t max_nodes = limits.max_container_elements;
    auto decode_node = [&](auto&& self, std::size_t depth) -> Status {
        if (depth > limits.max_nesting_depth) {
            return std::unexpected(wire_error(ErrorCategory::malformed_property,
                                              "Overridden property node depth limit exceeded"));
        }
        if (entries.size() >= max_nodes) {
            return std::unexpected(wire_error(ErrorCategory::malformed_property,
                                              "Overridden property node count limit exceeded"));
        }
        const ValueResult<std::span<const std::uint8_t>> identifier =
            read_span(reader, id_size, "overridden node identifier");
        if (!identifier) {
            return std::unexpected(identifier.error());
        }
        const ValueResult<std::uint8_t> operation =
            read_exact<std::uint8_t>(reader, &BinaryReader::read_u8, "overridden node operation");
        if (!operation) {
            return std::unexpected(operation.error());
        }
        if (*operation > 6U) {
            return std::unexpected(wire_error(ErrorCategory::malformed_property,
                                              "OverriddenPropertyOperation is outside 0..6"));
        }
        const ValueResult<std::int32_t> child_count =
            read_count(reader, limits, "overridden node child count");
        if (!child_count) {
            return std::unexpected(child_count.error());
        }
        NativeStructEntry entry{};
        entry.payload = *identifier;
        entry.int_key = static_cast<std::int32_t>(*operation);
        entry.value_bits = static_cast<std::uint64_t>(static_cast<std::uint32_t>(*child_count));
        entries.push_back(entry);
        for (std::int32_t index = 0; index < *child_count; ++index) {
            const Status child = self(self, depth + 1U);
            if (!child) {
                return child;
            }
        }
        return {};
    };
    const Status status = decode_node(decode_node, 0U);
    if (!status) {
        return std::unexpected(status.error());
    }
    value.entries = std::move(entries);
    return value;
}

Status encode_overridden_property_node(const NativeStructFormat& format,
                                       const NativeStructValue& value, BinaryWriter& writer) {
    if (format.overridden_node_id_size <= 0) {
        return std::unexpected(wire_error(
            ErrorCategory::unsupported_operation,
            "FOverriddenPropertyNode requires a caller-supplied node identifier byte size"));
    }
    const std::size_t id_size = static_cast<std::size_t>(format.overridden_node_id_size);
    if (value.entries.empty()) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Overridden property node tree is empty"));
    }
    std::size_t cursor = 0U;
    auto write_node = [&](auto&& self, std::size_t depth) -> Status {
        if (depth > GMaxOverriddenNodeDepth) {
            return std::unexpected(wire_error(ErrorCategory::malformed_property,
                                              "Overridden property node depth limit exceeded"));
        }
        if (cursor >= value.entries.size()) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Overridden property node tree is truncated"));
        }
        const NativeStructEntry& entry = value.entries[cursor++];
        if (entry.payload.size() != id_size) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Overridden node identifier size mismatch"));
        }
        if (entry.int_key < 0 || entry.int_key > 6) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "OverriddenPropertyOperation is outside 0..6"));
        }
        writer.write_bytes(entry.payload);
        writer.write_u8(static_cast<std::uint8_t>(entry.int_key));
        if (entry.value_bits > static_cast<std::uint64_t>(0x7FFFFFFF)) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Overridden node child count exceeds int32"));
        }
        const std::int32_t child_count = static_cast<std::int32_t>(entry.value_bits);
        writer.write_i32(child_count);
        for (std::int32_t index = 0; index < child_count; ++index) {
            const Status child = self(self, depth + 1U);
            if (!child) {
                return child;
            }
        }
        return {};
    };
    const Status status = write_node(write_node, 0U);
    if (!status) {
        return status;
    }
    if (cursor != value.entries.size()) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Overridden property node tree has trailing entries"));
    }
    return {};
}

/** Decodes FInstancedPropertyBag with caller-supplied desc/version options. */
ValueResult<NativeStructValue> decode_instanced_property_bag(const NativeStructFormat& format,
                                                             BinaryReader& reader,
                                                             const ParseLimits& limits,
                                                             std::span<const std::uint8_t> wire) {
    (void)wire;
    NativeStructValue value{};
    value.kind = NativeStructKind::instanced_property_bag;
    if (format.property_bag_inspector) {
        const ValueResult<NameRef> bag_name = read_name(reader, "property bag struct name");
        if (!bag_name) {
            return std::unexpected(bag_name.error());
        }
        value.byte_values[2] = 1U;
        value.name_value = *bag_name;
        const ValueResult<std::span<const std::uint8_t>> payload =
            reader.read_span(reader.remaining());
        if (!payload) {
            return std::unexpected(normalize_read_error(payload.error(), "property bag payload"));
        }
        value.payload = *payload;
        value.int_values[0] = static_cast<std::int32_t>(value.payload.size());
        return value;
    }
    if (format.property_bag_version < -1 || format.property_bag_version > 1) {
        return std::unexpected(wire_error(ErrorCategory::invalid_argument,
                                          "Property bag EVersion option must be -1, 0 or 1"));
    }
    std::int32_t effective_version = 1;
    if (format.property_bag_version >= 0) {
        const ValueResult<std::uint8_t> version =
            read_exact<std::uint8_t>(reader, &BinaryReader::read_u8, "property bag version");
        if (!version) {
            return std::unexpected(version.error());
        }
        if (*version != static_cast<std::uint8_t>(format.property_bag_version)) {
            return std::unexpected(
                wire_error(ErrorCategory::malformed_property,
                           "Property bag EVersion byte does not match the selected form"));
        }
        effective_version = static_cast<std::int32_t>(*version);
        value.byte_values[1] = *version;
    }
    const ValueResult<bool> has_data = read_bool(reader, "property bag has-data flag");
    if (!has_data) {
        return std::unexpected(has_data.error());
    }
    value.byte_values[0] = *has_data ? 1U : 0U;
    if (!*has_data) {
        value.int_values[2] = 0;
        return value;
    }
    if (format.property_bag_desc_size <= 0) {
        return std::unexpected(
            wire_error(ErrorCategory::unsupported_operation,
                       "FInstancedPropertyBag requires a caller-supplied descriptor byte size"));
    }
    const std::int32_t desc_size = format.property_bag_desc_size;
    const ValueResult<std::int32_t> count =
        read_count(reader, limits, "property bag descriptor count");
    if (!count) {
        return std::unexpected(count.error());
    }
    const std::uint64_t descriptor_bytes =
        static_cast<std::uint64_t>(*count) * static_cast<std::uint64_t>(desc_size);
    if (descriptor_bytes > reader.remaining() || descriptor_bytes > limits.max_container_elements) {
        return std::unexpected(wire_error(ErrorCategory::malformed_property,
                                          "Property bag descriptor bytes exceed bounds"));
    }
    value.int_values[1] = desc_size;
    value.int_values[2] = *count;
    value.entries.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t index = 0; index < *count; ++index) {
        const ValueResult<std::span<const std::uint8_t>> desc =
            read_span(reader, desc_size, "property bag descriptor");
        if (!desc) {
            return std::unexpected(desc.error());
        }
        NativeStructEntry entry{};
        entry.serial_size = desc_size;
        entry.payload = *desc;
        value.entries.push_back(entry);
    }
    if (effective_version >= 1) {
        const ValueResult<std::int32_t> serial_size =
            read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "property bag serial size");
        if (!serial_size) {
            return std::unexpected(serial_size.error());
        }
        if (*serial_size < 0 || static_cast<std::uint64_t>(*serial_size) > reader.remaining()) {
            return std::unexpected(wire_error(ErrorCategory::malformed_property,
                                              "Property bag SerialSize exceeds remaining bytes"));
        }
        value.int_values[0] = *serial_size;
        const ValueResult<std::span<const std::uint8_t>> payload =
            read_span(reader, *serial_size, "property bag payload");
        if (!payload) {
            return std::unexpected(payload.error());
        }
        value.payload = *payload;
    } else {
        const ValueResult<std::span<const std::uint8_t>> payload =
            reader.read_span(reader.remaining());
        if (!payload) {
            return std::unexpected(normalize_read_error(payload.error(), "property bag payload"));
        }
        value.payload = *payload;
        value.int_values[0] = static_cast<std::int32_t>(value.payload.size());
    }
    return value;
}

Status write_instanced_property_bag(const NativeStructFormat& format,
                                    const NativeStructValue& value, const ParseLimits& limits,
                                    BinaryWriter& writer) {
    if (format.property_bag_inspector) {
        writer.write_name_ref(value.name_value);
        writer.write_bytes(value.payload);
        return {};
    }
    if (format.property_bag_version < -1 || format.property_bag_version > 1) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Property bag EVersion option must be -1, 0 or 1"));
    }
    if (format.property_bag_version < 0 && value.byte_values[1] != 0U) {
        return std::unexpected(
            encode_error(ErrorCategory::invalid_argument,
                         "Property bag ContainerTypes form has no leading EVersion byte"));
    }
    if (format.property_bag_version >= 0 && value.byte_values[1] != 0U &&
        value.byte_values[1] != static_cast<std::uint8_t>(format.property_bag_version)) {
        return std::unexpected(
            encode_error(ErrorCategory::invalid_argument,
                         "Property bag EVersion value does not match the selected form"));
    }
    std::int32_t effective_version = 1;
    if (format.property_bag_version >= 0) {
        writer.write_u8(static_cast<std::uint8_t>(format.property_bag_version));
        effective_version = format.property_bag_version;
    }
    if (value.byte_values[0] > 1U) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Property bag has-data flag must be 0 or 1"));
    }
    writer.write_bool32(value.byte_values[0] != 0U);
    if (value.byte_values[0] == 0U) {
        return {};
    }
    if (format.property_bag_desc_size <= 0) {
        return std::unexpected(
            encode_error(ErrorCategory::unsupported_operation,
                         "FInstancedPropertyBag requires a caller-supplied descriptor byte size"));
    }
    const std::size_t desc_size = static_cast<std::size_t>(format.property_bag_desc_size);
    if (value.entries.size() > limits.max_container_elements ||
        value.entries.size() > static_cast<std::size_t>(0x7FFFFFFF)) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "Property bag descriptor count is invalid"));
    }
    for (const NativeStructEntry& entry : value.entries) {
        if (entry.payload.size() != desc_size) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Property bag descriptor size mismatch"));
        }
    }
    writer.write_i32(static_cast<std::int32_t>(value.entries.size()));
    for (const NativeStructEntry& entry : value.entries) {
        writer.write_bytes(entry.payload);
    }
    if (effective_version >= 1) {
        if (value.payload.size() > static_cast<std::size_t>(0x7FFFFFFF)) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Property bag payload exceeds int32"));
        }
        writer.write_i32(static_cast<std::int32_t>(value.payload.size()));
    }
    writer.write_bytes(value.payload);
    return {};
}

/** Decodes FStateTreeTasksCompletionStatus (13.4 §3.2). */
ValueResult<NativeStructValue>
decode_state_tree_tasks_completion_status(const NativeStructFormat& format, BinaryReader& reader,
                                          const ParseLimits& limits) {
    NativeStructValue value{};
    value.kind = NativeStructKind::state_tree_tasks_completion_status;
    const ValueResult<std::uint8_t> buffer =
        read_exact<std::uint8_t>(reader, &BinaryReader::read_u8, "state tree buffer count");
    if (!buffer) {
        return std::unexpected(buffer.error());
    }
    if (*buffer > 0x7FU) {
        return std::unexpected(
            wire_error(ErrorCategory::malformed_property, "StateTree BufferNum int8 is negative"));
    }
    const std::uint32_t mask_count = format.state_tree_tasks_inline ? 2U : 2U * *buffer;
    if (mask_count > limits.max_container_elements) {
        return std::unexpected(
            wire_error(ErrorCategory::malformed_property, "StateTree mask count exceeds bounds"));
    }
    value.byte_values[0] = *buffer;
    value.int_values[0] = static_cast<std::int32_t>(*buffer);
    value.flags = format.state_tree_tasks_inline ? 1U : 0U;
    value.entries.reserve(mask_count);
    for (std::uint32_t index = 0; index < mask_count; ++index) {
        const ValueResult<std::uint32_t> mask =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "state tree mask");
        if (!mask) {
            return std::unexpected(mask.error());
        }
        NativeStructEntry entry{};
        entry.value_bits = *mask;
        value.entries.push_back(entry);
    }
    return value;
}

Status write_state_tree_tasks_completion_status(const NativeStructFormat& format,
                                                const NativeStructValue& value,
                                                const ParseLimits& limits, BinaryWriter& writer) {
    if (value.byte_values[0] > 0x7FU) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "StateTree BufferNum int8 must be non-negative"));
    }
    const std::uint32_t mask_count =
        format.state_tree_tasks_inline ? 2U : 2U * value.byte_values[0];
    if (value.entries.size() != mask_count) {
        return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                            "StateTree mask count does not match BufferNum/mode"));
    }
    (void)limits;
    writer.write_u8(value.byte_values[0]);
    for (const NativeStructEntry& entry : value.entries) {
        writer.write_u32(static_cast<std::uint32_t>(entry.value_bits));
    }
    return {};
}

/** File and custom versions reconstructed from the native struct format. */
struct SoftPathVersions {
    PackageFileVersion file;
    CustomVersionContainer custom;

    explicit SoftPathVersions(const NativeStructFormat& format) {
        file.ue4 = format.ue4;
        file.ue5 = format.ue5;
        std::int32_t fortnite = 193;
        if (format.soft_object_path_legacy_subpath) {
            fortnite = 191;
        } else if (format.soft_object_path_unmaintained_trailing_nuls) {
            fortnite = 192;
        }
        custom.set(kFortniteMainBranchObjectVersionKey, fortnite);
    }
};

/** Reads the compact modern UTF8 subpath length at wire offset 16. */
ValueResult<std::int32_t> soft_path_utf8_count(std::span<const std::uint8_t> wire, bool swapped) {
    if (wire.size() < 20U) {
        return std::unexpected(
            wire_error(ErrorCategory::malformed_property, "Truncated soft object path subpath"));
    }
    BinaryReader count_reader(wire.subspan(16U, 4U), swapped);
    const ValueResult<std::int32_t> count =
        read_exact<std::int32_t>(count_reader, &BinaryReader::read_i32, "soft path subpath count");
    if (!count) {
        return std::unexpected(count.error());
    }
    if (*count < 0 || static_cast<std::size_t>(*count) > wire.size() - 20U) {
        return std::unexpected(
            wire_error(ErrorCategory::malformed_property,
                       "Soft object path subpath count exceeds remaining bytes"));
    }
    return count;
}

/** Decodes FSoftObjectPath/FSoftClassPath using the shared soft-path codec. */
ValueResult<NativeStructValue> decode_soft_path(const NativeStructFormat& format,
                                                BinaryReader& reader, const ParseLimits& limits,
                                                std::span<const std::uint8_t> wire) {
    if (format.soft_object_path_indexed) {
        const ValueResult<std::int32_t> index =
            read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "soft path table index");
        if (!index) {
            return std::unexpected(index.error());
        }
        if (*index < 0) {
            return std::unexpected(wire_error(ErrorCategory::malformed_property,
                                              "Soft object path table index is negative"));
        }
        NativeStructValue value{};
        value.kind = format.kind;
        value.int_values[0] = *index;
        value.flags = GSoftPathIndexedFlag;
        return value;
    }
    const bool modern = format.ue5 >= 1007;
    const bool legacy_fname = !modern && format.ue4 >= 514;
    const std::size_t prefix = modern ? 16U : (legacy_fname ? 8U : 0U);
    if (wire.size() < prefix) {
        return std::unexpected(
            wire_error(ErrorCategory::malformed_property, "Truncated soft object path value"));
    }
    NameTable synthetic_names;
    if (prefix > 0U) {
        BinaryReader peek(wire, format.swapped);
        NameRef first{};
        const Status first_status = peek.read_name_ref(first);
        if (!first_status) {
            return std::unexpected(
                normalize_read_error(first_status.error(), "soft path name ref"));
        }
        std::int32_t max_index = first.index;
        if (modern) {
            NameRef second{};
            const Status second_status = peek.read_name_ref(second);
            if (!second_status) {
                return std::unexpected(
                    normalize_read_error(second_status.error(), "soft path name ref"));
            }
            max_index = std::max(max_index, second.index);
        }
        if (max_index < 0 || max_index >= GSoftPathSyntheticNameLimit) {
            return std::unexpected(
                wire_error(ErrorCategory::malformed_property,
                           "Soft object path name index is outside the native codec range"));
        }
        synthetic_names.resize(static_cast<std::size_t>(max_index) + 1U);
    }
    SoftPathVersions versions(format);
    const VersionView view(versions.file, versions.custom);
    Diagnostics diagnostics;
    const ValueResult<SoftObjectPath> path =
        read_soft_object_path(reader, view, synthetic_names, limits, diagnostics);
    if (!path) {
        return std::unexpected(normalize_read_error(path.error(), "soft object path"));
    }
    NativeStructValue value{};
    value.kind = format.kind;
    value.int_values[0] = -1;
    if (modern) {
        NativeStructEntry package_entry{};
        package_entry.name_key = path->package_name;
        NativeStructEntry asset_entry{};
        asset_entry.name_key = path->asset_name;
        value.entries.push_back(package_entry);
        value.entries.push_back(asset_entry);
        if (!path->legacy_raw_sub_path_wire.empty()) {
            const std::size_t available = wire.size() - prefix;
            value.payload = wire.subspan(prefix, available);
            value.flags |= GSoftPathLegacySubpathFlag;
        } else {
            const ValueResult<std::int32_t> count = soft_path_utf8_count(wire, format.swapped);
            if (!count) {
                return std::unexpected(count.error());
            }
            value.payload = wire.subspan(prefix + 4U, static_cast<std::size_t>(*count));
        }
    } else if (legacy_fname) {
        NativeStructEntry asset_entry{};
        asset_entry.name_key = path->legacy_asset_path;
        value.entries.push_back(asset_entry);
        value.text_wire =
            wire.subspan(prefix, static_cast<std::size_t>(reader.position()) - prefix);
        value.flags |= GSoftPathLegacyFnameFstringFlag;
    } else {
        value.text_wire = wire.subspan(0U, static_cast<std::size_t>(reader.position()));
        value.flags |= GSoftPathLegacyFstringOnlyFlag;
    }
    return value;
}

/** Encodes FSoftObjectPath/FSoftClassPath using the shared soft-path codec. */
Status write_soft_path(const NativeStructFormat& format, const NativeStructValue& value,
                       const ParseLimits& limits, BinaryWriter& writer) {
    if (format.soft_object_path_indexed) {
        if (value.int_values[0] < 0) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Soft object path table index is negative"));
        }
        writer.write_i32(value.int_values[0]);
        return {};
    }
    const bool modern = format.ue5 >= 1007;
    const bool legacy_fname = !modern && format.ue4 >= 514;
    SoftPathVersions versions(format);
    const VersionView view(versions.file, versions.custom);
    SoftObjectPath path;
    if (modern) {
        if ((value.flags & (GSoftPathLegacyFnameFstringFlag | GSoftPathLegacyFstringOnlyFlag)) !=
                0U ||
            value.entries.size() != 2U) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument,
                             "Modern soft object path requires package and asset names"));
        }
        path.variant = SoftObjectPath::Variant::modern_direct;
        path.package_name = value.entries[0].name_key;
        path.asset_name = value.entries[1].name_key;
        if ((value.flags & GSoftPathLegacySubpathFlag) != 0U) {
            path.legacy_raw_sub_path_wire.assign(value.payload.begin(), value.payload.end());
        } else {
            path.sub_path.bytes.assign(value.payload.begin(), value.payload.end());
        }
    } else if (legacy_fname) {
        if (value.entries.size() != 1U) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Legacy soft object path requires an asset FName"));
        }
        if (value.text_wire.empty()) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument,
                             "Legacy soft object path requires a subpath FString"));
        }
        BinaryReader text_reader(value.text_wire, format.swapped);
        const ValueResult<FString> sub_path = text_reader.read_fstring(limits);
        if (!sub_path || !text_reader.at_end()) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument,
                             "Legacy soft object path subpath is not one FString"));
        }
        path.variant = SoftObjectPath::Variant::legacy_fname_fstring;
        path.legacy_asset_path = value.entries[0].name_key;
        path.legacy_sub_path = *sub_path;
    } else {
        if (value.text_wire.empty()) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument,
                             "Legacy soft object path requires a full path FString"));
        }
        BinaryReader text_reader(value.text_wire, format.swapped);
        const ValueResult<FString> full_path = text_reader.read_fstring(limits);
        if (!full_path || !text_reader.at_end()) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument,
                             "Legacy soft object path full path is not one FString"));
        }
        path.variant = SoftObjectPath::Variant::legacy_fstring_only;
        path.legacy_full_path = *full_path;
    }
    const Status written = write_soft_object_path(writer, path, view);
    if (!written) {
        return std::unexpected(
            wire_error(ErrorCategory::invalid_argument, "Soft object path encode failed"));
    }
    return {};
}

} // namespace

NativeStructSelectionInfo native_struct_selection(std::string_view name) noexcept {
    struct Entry {
        std::string_view name;
        NativeStructKind kind;
        NativeStructSelection selection;
    };
    static constexpr std::string_view GPrefix = "F";
    static constexpr Entry GEntries[] = {
        {"InstancedStruct", NativeStructKind::instanced_struct,
         NativeStructSelection::archive_serializer},
        {"InstancedStructContainer", NativeStructKind::instanced_struct_container,
         NativeStructSelection::archive_serializer},
        {"PerPlatformInt", NativeStructKind::per_platform_int,
         NativeStructSelection::archive_serializer},
        {"PerPlatformFloat", NativeStructKind::per_platform_float,
         NativeStructSelection::archive_serializer},
        {"PerPlatformBool", NativeStructKind::per_platform_bool,
         NativeStructSelection::archive_serializer},
        {"PerPlatformFrameRate", NativeStructKind::per_platform_frame_rate,
         NativeStructSelection::archive_serializer},

        {"PerQualityLevelInt", NativeStructKind::per_quality_level_int,
         NativeStructSelection::archive_serializer},
        {"PerQualityLevelFloat", NativeStructKind::per_quality_level_float,
         NativeStructSelection::archive_serializer},
        {"CompressedRichCurve", NativeStructKind::compressed_rich_curve,
         NativeStructSelection::archive_serializer},
        {"NavAgentSelector", NativeStructKind::nav_agent_selector,
         NativeStructSelection::archive_serializer},
        {"DataflowImage", NativeStructKind::dataflow_image,
         NativeStructSelection::archive_serializer},
        {"ExpressionInput", NativeStructKind::expression_input,
         NativeStructSelection::archive_serializer},
        {"ColorMaterialInput", NativeStructKind::color_material_input,
         NativeStructSelection::archive_serializer},
        {"ScalarMaterialInput", NativeStructKind::scalar_material_input,
         NativeStructSelection::archive_serializer},
        {"ShadingModelMaterialInput", NativeStructKind::shading_model_material_input,
         NativeStructSelection::archive_serializer},
        {"SubstrateMaterialInput", NativeStructKind::substrate_material_input,
         NativeStructSelection::archive_serializer},
        {"VectorMaterialInput", NativeStructKind::vector_material_input,
         NativeStructSelection::archive_serializer},
        {"Vector2MaterialInput", NativeStructKind::vector2_material_input,
         NativeStructSelection::archive_serializer},
        {"MaterialAttributesInput", NativeStructKind::material_attributes_input,
         NativeStructSelection::archive_serializer},
        {"FontData", NativeStructKind::font_data, NativeStructSelection::archive_serializer},
        {"MovieSceneSegmentIdentifier", NativeStructKind::movie_scene_segment_identifier,
         NativeStructSelection::archive_serializer},
        {"MovieSceneSequenceID", NativeStructKind::movie_scene_sequence_id,
         NativeStructSelection::archive_serializer},
        {"MovieSceneNumericVariant", NativeStructKind::movie_scene_numeric_variant,
         NativeStructSelection::archive_serializer},
        {"SoftObjectPath", NativeStructKind::soft_object_path,
         NativeStructSelection::structured_serializer},
        {"SoftClassPath", NativeStructKind::soft_class_path,
         NativeStructSelection::archive_serializer},
        {"TopLevelAssetPath", NativeStructKind::none, NativeStructSelection::tagged_only},
        {"SharedStruct", NativeStructKind::none, NativeStructSelection::tagged_only},
        {"ConstSharedStruct", NativeStructKind::none, NativeStructSelection::tagged_only},
        {"AlphaBlendArgs", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"AlphaBlend", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"InputAlphaBoolBlend", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"AnimCurveBase", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"AnimNotifyEvent", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"PoseDataContainer", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"Timeline", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"AnimNode_TwistCorrectiveNode", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"MaterialCachedExpressionData", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"LensBloomSettings", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"PostProcessSettings", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"ConstraintInstance", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"MovieSceneMarkedFrame", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"GeometryCollectionSizeSpecificData", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"HierarchicalSimplification", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"AnimSyncMarker", NativeStructKind::none, NativeStructSelection::tagged_only},
        {"SubstrateMaterialInfo", NativeStructKind::none, NativeStructSelection::tagged_only},
        {"FontCharacter", NativeStructKind::none, NativeStructSelection::tagged_only},
        {"AnimationAttributeIdentifier", NativeStructKind::none,
         NativeStructSelection::tagged_only},
        // 13.4 plugin native serializer contracts.
        {"PCGDataPtrWrapper", NativeStructKind::pcg_data_ptr_wrapper,
         NativeStructSelection::archive_serializer},
        {"PCGSourceDataContainer", NativeStructKind::pcg_source_data_container,
         NativeStructSelection::archive_serializer},
        {"ActorSnapshotHash", NativeStructKind::actor_snapshot_hash,
         NativeStructSelection::archive_serializer},
        {"ToolsetJsonSchemaProperty", NativeStructKind::toolset_json_schema_property,
         NativeStructSelection::archive_serializer},
        {"ScribbleNode", NativeStructKind::scribble_node,
         NativeStructSelection::archive_serializer},
        {"NodeID", NativeStructKind::uaf_node_id, NativeStructSelection::archive_serializer},
        {"LatentPropertyMetadata", NativeStructKind::uaf_latent_property_metadata,
         NativeStructSelection::archive_serializer},
        {"LatentPropertyHandle", NativeStructKind::uaf_latent_property_handle,
         NativeStructSelection::archive_serializer},
        {"AnimNextTraitHandle", NativeStructKind::uaf_anim_next_trait_handle,
         NativeStructSelection::archive_serializer},
        {"NiagaraVariableCommonReference", NativeStructKind::niagara_variable_common_reference,
         NativeStructSelection::archive_serializer},
        {"DMXOptionalBool", NativeStructKind::dmx_optional_bool,
         NativeStructSelection::archive_serializer},
        {"DMXOptionalInt32", NativeStructKind::dmx_optional_int32,
         NativeStructSelection::archive_serializer},
        {"DMXOptionalFloat", NativeStructKind::dmx_optional_float,
         NativeStructSelection::archive_serializer},
        {"DMXOptionalGuid", NativeStructKind::dmx_optional_guid,
         NativeStructSelection::archive_serializer},
        {"DMXOptionalVector2D", NativeStructKind::dmx_optional_vector2d,
         NativeStructSelection::archive_serializer},
        {"DMXOptionalString", NativeStructKind::dmx_optional_string,
         NativeStructSelection::archive_serializer},
        {"DMXMVRFixtureGobo", NativeStructKind::dmx_mvr_fixture_gobo,
         NativeStructSelection::archive_serializer},
        {"DMXOptionalMVRFixtureGobo", NativeStructKind::dmx_optional_mvr_fixture_gobo,
         NativeStructSelection::archive_serializer},
        {"PerPlatformERigLogicCalculationType", NativeStructKind::per_platform_int,
         NativeStructSelection::archive_serializer},
        {"PerPlatformERigLogicFloatingPointType", NativeStructKind::per_platform_int,
         NativeStructSelection::archive_serializer},
        // shortcut: schema/compression/gate-unspecified plugin serializers are
        // classified but fail closed until exact wire framing is specified.
        // Part A/B marker-only and schema/compression-dependent plugin serializers.
        {"ControlRigOverrideValue", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"ControlRigOverrideContainer", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"RigBaseComponent", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"SampleTrackHost", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"ControlRigReplayTracks", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"SampleTrackContainer", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"RigVMMemoryStorageStruct", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"RigVMPropertyBag", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"StateTreeInstanceData", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"StateTreeTasksCompletionStatus", NativeStructKind::state_tree_tasks_completion_status,
         NativeStructSelection::archive_serializer},
        {"InstancedPropertyBag", NativeStructKind::instanced_property_bag,
         NativeStructSelection::archive_serializer},
        {"OverriddenPropertyNode", NativeStructKind::overridden_property_node,
         NativeStructSelection::archive_serializer},
        {"DataCacheDuplicatedObjectData", NativeStructKind::data_cache_duplicated_object_data,
         NativeStructSelection::archive_serializer},
        {"FieldPath", NativeStructKind::field_path, NativeStructSelection::archive_serializer},
        {"StateTreeReference", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"StateTreeStateLink", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"GameplayEffectModifierMagnitude", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"GameplayEffectVersion", NativeStructKind::none,
         NativeStructSelection::structured_serializer},
        {"WorldConditionQueryDefinition", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"PCGPoint", NativeStructKind::none, NativeStructSelection::structured_serializer},
        {"PCGPointArray", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"PCGAttributePropertySelector", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"ChaosClothSimulationLodModel", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"ChaosClothAssetLodTransitionDataCache", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"ChaosOutfitPiece", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"ChaosClothAssetUsdClothData", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"ChaosClothAssetOrArrayType", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"DMXAttributeName", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"DMXByteArray64", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"DMXOptionalTransform", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"DMXOptionalColorCIE1931", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"RemoteControlProperty", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"RemoteControlFunction", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"RemoteControlProtocolBinding", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"RCEntityWrapper", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"RemoteControlDMXProtocolEntity", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"AvaSequenceTime", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"AvaPlayableRemoteControlValue", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"WorldSnapshotData", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"DisplayClusterConfigurationOCIOConfiguration", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"DisplayClusterConfigurationOCIOProfile", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"OpenColorIODisplayConfiguration", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"CommonInputActionDataBase", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"SoftDataRegistryOrTable", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"GroomDataflowSettings", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"MidiMsg", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"MidiEvent", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"PannerDetails", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"TypedParameter", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"ShaderValueTypeHandle", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"SubsonicParameterStore", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"CacheEventTrack", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"NNERuntimeRDGDataModelFormat", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"IREECompilerRDGBuildTargetResult", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"AnimDatabaseFrames", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"AnimDatabaseFrameRanges", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"AnimDatabaseFrameAttribute", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"AnimGenControlSchema", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"AnimGenControlObject", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"AnimNode_RemapCurves", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"AnimNode_RemapCurvesFromMesh", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"ScribbleGraph", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"ScribbleGraphData", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"LiveLinkSubSectionData", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"MovieSceneLiveLinkSectionTemplate", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"MotionMatchingBlueprintBlendSettings", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"ChooserPlayerSettings", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"PoseSearchDatabaseAnimationAsset", NativeStructKind::none,
         NativeStructSelection::structured_serializer},
        {"RetargetDefinition", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"AnimNode_RetargetPoseFromMesh", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"InstancedOverridablePropertyBag", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"DataflowVertexSkinWeightData", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"TG_Variant", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"TG_Material", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"TG_GraphEvaluation", NativeStructKind::none, NativeStructSelection::tagged_only},
        {"MediaFrameworkCaptureCameraViewportCameraOutputInfo", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"EditorOnlyAssetReference", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"AnimNextVariableReference", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"UAFInputVariableReference", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"UAFOutputVariableReference", NativeStructKind::none, NativeStructSelection::tagged_only},
        {"UAFBindableType", NativeStructKind::none, NativeStructSelection::tagged_only},
        {"AnimNextInjectionSite", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"AnimNextGraphInstanceTaskInstanceData", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"AnimNextStateTreeRigVMConditionBase", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"AnimNextStateTreeRigVMTaskBase", NativeStructKind::none,
         NativeStructSelection::archive_fallthrough},
        {"UAFGraphChooser", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"UAFLabel", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"VMExternalFunctionBindingInfo", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"NiagaraDataChannelVariable", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"NiagaraVariableBase", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"NiagaraVariable", NativeStructKind::none, NativeStructSelection::archive_serializer},
        {"NiagaraVariableWithOffset", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"NiagaraTypeDefinition", NativeStructKind::none, NativeStructSelection::tagged_only},
        {"NiagaraDataInterfaceGeneratedFunction", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"NiagaraDataInterfaceGPUParamInfo", NativeStructKind::none,
         NativeStructSelection::archive_serializer},
        {"ActorHandle", NativeStructKind::none, NativeStructSelection::archive_fallthrough},
        {"MTFObjectHandle", NativeStructKind::none, NativeStructSelection::archive_fallthrough}};
    std::string_view short_name = name;
    if (short_name.size() > 1U && short_name.front() == GPrefix.front()) {
        short_name.remove_prefix(1U);
    }
    for (const Entry& entry : GEntries) {
        if (entry.name == short_name) {
            NativeStructSelectionInfo info{};
            info.kind = entry.kind;
            info.selection = entry.selection;
            info.has_post_serialize = entry.selection == NativeStructSelection::archive_fallthrough;
            info.supported = entry.kind != NativeStructKind::none;
            return info;
        }
    }
    return {};
}

std::optional<NativeStructKind> native_struct_kind(std::string_view name) noexcept {
    const NativeStructSelectionInfo info = native_struct_selection(name);
    if (info.kind == NativeStructKind::none) {
        return std::nullopt;
    }
    return info.kind;
}

ValueResult<NativeStructValue> decode_native_struct(const NativeStructFormat& format,
                                                    std::span<const std::uint8_t> wire,
                                                    const ParseLimits& limits) {
    BinaryReader reader(wire, format.swapped);
    NativeStructValue value{};
    switch (format.kind) {
    case NativeStructKind::instanced_struct: {
        ValueResult<NativeStructValue> decoded = decode_instanced_struct(format, reader, limits);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::instanced_struct_container: {
        ValueResult<NativeStructValue> decoded =
            decode_instanced_struct_container(format, reader, limits);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::per_platform_int:
    case NativeStructKind::per_platform_float:
    case NativeStructKind::per_platform_bool:
    case NativeStructKind::per_platform_frame_rate: {
        ValueResult<NativeStructValue> decoded = decode_per_platform(format, reader, limits);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::per_quality_level_int:
    case NativeStructKind::per_quality_level_float: {
        ValueResult<NativeStructValue> decoded = decode_per_quality(format, reader, limits);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::compressed_rich_curve: {
        ValueResult<NativeStructValue> decoded = decode_compressed_rich_curve(reader, limits);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::soft_object_path:
    case NativeStructKind::soft_class_path: {
        ValueResult<NativeStructValue> decoded = decode_soft_path(format, reader, limits, wire);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::nav_agent_selector: {
        ValueResult<std::uint32_t> bits =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "nav agent selector bits");
        if (!bits) {
            return std::unexpected(bits.error());
        }
        value.kind = format.kind;
        value.default_bits = *bits;
        break;
    }
    case NativeStructKind::dataflow_image: {
        ValueResult<NativeStructValue> decoded = decode_dataflow_image(reader, limits);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::expression_input:
    case NativeStructKind::color_material_input:
    case NativeStructKind::scalar_material_input:
    case NativeStructKind::shading_model_material_input:
    case NativeStructKind::substrate_material_input:
    case NativeStructKind::vector_material_input:
    case NativeStructKind::vector2_material_input:
    case NativeStructKind::material_attributes_input: {
        ValueResult<NativeStructValue> decoded = decode_material_input(format, reader);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::font_data: {
        ValueResult<NativeStructValue> decoded = decode_font_data(format, reader, limits, wire);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::movie_scene_segment_identifier: {
        ValueResult<std::int32_t> index = read_exact<std::int32_t>(
            reader, &BinaryReader::read_i32, "movie scene segment identifier");
        if (!index) {
            return std::unexpected(index.error());
        }
        value.kind = format.kind;
        value.int_values[0] = *index;
        break;
    }
    case NativeStructKind::movie_scene_sequence_id: {
        ValueResult<std::uint32_t> id =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "movie scene sequence id");
        if (!id) {
            return std::unexpected(id.error());
        }
        value.kind = format.kind;
        value.default_bits = *id;
        break;
    }
    case NativeStructKind::movie_scene_numeric_variant: {
        ValueResult<std::uint8_t> type = read_exact<std::uint8_t>(
            reader, &BinaryReader::read_u8, "movie scene numeric variant type");
        if (!type) {
            return std::unexpected(type.error());
        }
        value.kind = format.kind;
        value.byte_values[0] = *type;
        if (*type == 0U) {
            ValueResult<std::int32_t> getter = read_exact<std::int32_t>(
                reader, &BinaryReader::read_i32, "movie scene numeric variant getter");
            if (!getter) {
                return std::unexpected(getter.error());
            }
            value.object_ref = *getter;
        } else {
            const ValueResult<std::span<const std::uint8_t>> bytes =
                read_span(reader, 6, "movie scene numeric variant payload");
            if (!bytes) {
                return std::unexpected(bytes.error());
            }
            value.payload = *bytes;
            for (std::size_t index = 0; index < 6U; ++index) {
                value.byte_values[1U + index] = (*bytes)[index];
            }
        }
        break;
    }
    case NativeStructKind::pcg_data_ptr_wrapper: {
        const ValueResult<std::int32_t> data =
            read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "pcg data pointer");
        if (!data) {
            return std::unexpected(data.error());
        }
        value.kind = format.kind;
        value.object_ref = *data;
        break;
    }
    case NativeStructKind::pcg_source_data_container: {
        ValueResult<NativeStructValue> decoded =
            decode_pcg_source_data_container(format, reader, limits);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::actor_snapshot_hash: {
        ValueResult<NativeStructValue> decoded = decode_actor_snapshot_hash(reader);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::toolset_json_schema_property: {
        const ValueResult<std::span<const std::uint8_t>> text =
            read_text_wire(reader, limits, wire, "toolset json schema string");
        if (!text) {
            return std::unexpected(text.error());
        }
        value.kind = format.kind;
        value.text_wire = *text;
        break;
    }
    case NativeStructKind::scribble_node: {
        ValueResult<NativeStructValue> decoded = decode_scribble_node(reader);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::uaf_node_id: {
        const ValueResult<std::uint16_t> id =
            read_exact<std::uint16_t>(reader, &BinaryReader::read_u16, "uaf node id");
        if (!id) {
            return std::unexpected(id.error());
        }
        value.kind = format.kind;
        value.int_values[0] = static_cast<std::int32_t>(*id);
        break;
    }
    case NativeStructKind::uaf_latent_property_metadata: {
        const ValueResult<NameRef> name = read_name(reader, "latent property metadata name");
        if (!name) {
            return std::unexpected(name.error());
        }
        const ValueResult<std::uint16_t> index = read_exact<std::uint16_t>(
            reader, &BinaryReader::read_u16, "latent property rigvm index");
        if (!index) {
            return std::unexpected(index.error());
        }
        value.kind = format.kind;
        value.name_value = *name;
        value.int_values[0] = static_cast<std::int32_t>(*index);
        for (std::size_t flag_index = 0; flag_index < 3U; ++flag_index) {
            const ValueResult<bool> flag = read_bool(reader, "latent property metadata flag");
            if (!flag) {
                return std::unexpected(flag.error());
            }
            value.byte_values[flag_index] = *flag ? 1U : 0U;
        }
        break;
    }
    case NativeStructKind::uaf_latent_property_handle: {
        const ValueResult<std::uint16_t> packed = read_exact<std::uint16_t>(
            reader, &BinaryReader::read_u16, "latent property packed index");
        if (!packed) {
            return std::unexpected(packed.error());
        }
        const ValueResult<std::uint16_t> offset =
            read_exact<std::uint16_t>(reader, &BinaryReader::read_u16, "latent property offset");
        if (!offset) {
            return std::unexpected(offset.error());
        }
        value.kind = format.kind;
        value.int_values[0] = static_cast<std::int32_t>(*packed);
        value.int_values[1] = static_cast<std::int32_t>(*offset);
        break;
    }
    case NativeStructKind::uaf_anim_next_trait_handle: {
        const ValueResult<std::uint32_t> packed =
            read_exact<std::uint32_t>(reader, &BinaryReader::read_u32, "anim next trait handle");
        if (!packed) {
            return std::unexpected(packed.error());
        }
        value.kind = format.kind;
        value.default_bits = *packed;
        break;
    }
    case NativeStructKind::niagara_variable_common_reference: {
        const ValueResult<NameRef> name = read_name(reader, "niagara variable reference name");
        if (!name) {
            return std::unexpected(name.error());
        }
        const ValueResult<std::int32_t> type = read_exact<std::int32_t>(
            reader, &BinaryReader::read_i32, "niagara variable underlying type");
        if (!type) {
            return std::unexpected(type.error());
        }
        value.kind = format.kind;
        value.name_value = *name;
        value.object_ref = *type;
        break;
    }
    case NativeStructKind::dmx_optional_bool:
    case NativeStructKind::dmx_optional_int32:
    case NativeStructKind::dmx_optional_float:
    case NativeStructKind::dmx_optional_guid:
    case NativeStructKind::dmx_optional_vector2d:
    case NativeStructKind::dmx_optional_string: {
        ValueResult<NativeStructValue> decoded = decode_dmx_optional(format, reader, limits, wire);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::dmx_mvr_fixture_gobo:
    case NativeStructKind::dmx_optional_mvr_fixture_gobo: {
        ValueResult<NativeStructValue> decoded = decode_dmx_gobo(format, reader, limits, wire);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::data_cache_duplicated_object_data: {
        ValueResult<NativeStructValue> decoded =
            decode_data_cache_duplicated_object_data(format, reader, limits, wire);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::overridden_property_node: {
        ValueResult<NativeStructValue> decoded =
            decode_overridden_property_node(format, reader, limits);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::instanced_property_bag: {
        ValueResult<NativeStructValue> decoded =
            decode_instanced_property_bag(format, reader, limits, wire);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::state_tree_tasks_completion_status: {
        ValueResult<NativeStructValue> decoded =
            decode_state_tree_tasks_completion_status(format, reader, limits);
        if (!decoded) {
            return decoded;
        }
        value = std::move(*decoded);
        break;
    }
    case NativeStructKind::field_path: {
        if (format.field_path_owner && format.field_path_historical_ownerless) {
            return std::unexpected(wire_error(
                ErrorCategory::invalid_argument,
                "FieldPath owner-present and historical-ownerless forms are mutually exclusive"));
        }
        const ValueResult<std::int32_t> count =
            read_count(reader, limits, "field path segment count");
        if (!count) {
            return std::unexpected(count.error());
        }
        value.kind = format.kind;
        value.int_values[0] = 0;
        value.entries.reserve(static_cast<std::size_t>(*count));
        for (std::int32_t index = 0; index < *count; ++index) {
            const ValueResult<NameRef> segment = read_name(reader, "field path segment name");
            if (!segment) {
                return std::unexpected(segment.error());
            }
            NativeStructEntry entry{};
            entry.name_key = *segment;
            value.entries.push_back(entry);
        }
        if (!format.field_path_historical_ownerless) {
            const ValueResult<std::int32_t> owner =
                read_exact<std::int32_t>(reader, &BinaryReader::read_i32, "field path owner");
            if (!owner) {
                return std::unexpected(owner.error());
            }
            value.int_values[0] = *owner;
            value.flags = 1U;
            if (*owner == 0) {
                // A null owner resolves to an empty Path on load.
                value.entries.clear();
            }
        }
        break;
    }
    case NativeStructKind::none:
        return std::unexpected(
            wire_error(ErrorCategory::invalid_argument, "Native struct kind is required"));
    }
    value.consumed = static_cast<std::size_t>(reader.position());
    return value;
}

ValueResult<std::size_t> native_struct_wire_size(const NativeStructFormat& format,
                                                 const NativeStructValue& value,
                                                 const ParseLimits& limits) {
    ValueResult<std::vector<std::uint8_t>> encoded = encode_native_struct(format, value, limits);
    if (!encoded) {
        return std::unexpected(encoded.error());
    }
    return encoded->size();
}

ValueResult<std::vector<std::uint8_t>> encode_native_struct(const NativeStructFormat& format,
                                                            const NativeStructValue& value,
                                                            const ParseLimits& limits) {
    if (format.kind == NativeStructKind::none) {
        return std::unexpected(
            wire_error(ErrorCategory::invalid_argument, "Native struct kind is required"));
    }
    BinaryWriter writer(format.swapped);
    Status status;
    switch (format.kind) {
    case NativeStructKind::instanced_struct:
        status = write_instanced_struct(format, value, limits, writer);
        break;
    case NativeStructKind::instanced_struct_container:
        status = write_instanced_struct_container(format, value, limits, writer);
        break;
    case NativeStructKind::per_platform_int:
    case NativeStructKind::per_platform_float:
    case NativeStructKind::per_platform_bool:
    case NativeStructKind::per_platform_frame_rate:
        status = write_per_platform(format, value, writer);
        break;
    case NativeStructKind::per_quality_level_int:
    case NativeStructKind::per_quality_level_float:
        status = write_per_quality(format, value, writer);
        break;
    case NativeStructKind::compressed_rich_curve:
        writer.write_u8(value.byte_values[0]);
        writer.write_u8(value.byte_values[1]);
        writer.write_u8(value.byte_values[2]);
        writer.write_u8(value.byte_values[3]);
        writer.write_i32(value.int_values[0]);
        writer.write_i32(static_cast<std::int32_t>(value.payload.size()));
        writer.write_bytes(value.payload);
        break;
    case NativeStructKind::nav_agent_selector:
        writer.write_u32(static_cast<std::uint32_t>(value.default_bits));
        break;
    case NativeStructKind::soft_object_path:
    case NativeStructKind::soft_class_path:
        status = write_soft_path(format, value, limits, writer);
        break;
    case NativeStructKind::dataflow_image:
        writer.write_i32(value.int_values[0]);
        writer.write_i32(value.int_values[1]);
        writer.write_i32(value.int_values[2]);
        writer.write_u8(value.byte_values[0]);
        writer.write_u8(value.byte_values[1]);
        writer.write_i32(static_cast<std::int32_t>(value.payload.size()));
        writer.write_bytes(value.payload);
        break;
    case NativeStructKind::expression_input:
    case NativeStructKind::color_material_input:
    case NativeStructKind::scalar_material_input:
    case NativeStructKind::shading_model_material_input:
    case NativeStructKind::substrate_material_input:
    case NativeStructKind::vector_material_input:
    case NativeStructKind::vector2_material_input:
    case NativeStructKind::material_attributes_input:
        status = write_material_input(format, value, limits, writer);
        break;
    case NativeStructKind::font_data:
        status = write_font_data(format, value, limits, writer);
        break;
    case NativeStructKind::movie_scene_segment_identifier:
        writer.write_i32(value.int_values[0]);
        break;
    case NativeStructKind::movie_scene_sequence_id:
        writer.write_u32(static_cast<std::uint32_t>(value.default_bits));
        break;
    case NativeStructKind::movie_scene_numeric_variant:
        writer.write_u8(value.byte_values[0]);
        if (value.byte_values[0] == 0U) {
            writer.write_i32(value.object_ref);
        } else {
            if (value.payload.size() == 6U) {
                writer.write_bytes(value.payload);
            } else {
                for (std::size_t index = 0; index < 6U; ++index) {
                    writer.write_u8(value.byte_values[1U + index]);
                }
            }
        }
        break;
    case NativeStructKind::pcg_data_ptr_wrapper:
        writer.write_i32(value.object_ref);
        break;
    case NativeStructKind::pcg_source_data_container:
        status = write_pcg_source_data_container(format, value, limits, writer);
        break;
    case NativeStructKind::actor_snapshot_hash: {
        if (value.payload.size() != 16U) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument,
                             "Actor snapshot hash requires a 16-byte MD5 digest"));
        }
        writer.write_u64(value.default_bits);
        const std::uint64_t md5_time =
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(value.int_values[0])) |
            (static_cast<std::uint64_t>(static_cast<std::uint32_t>(value.int_values[1])) << 32U);
        writer.write_u64(md5_time);
        writer.write_i32(value.int_values[2]);
        writer.write_i32(value.int_values[3]);
        writer.write_u32(static_cast<std::uint32_t>(value.int_values[4]));
        writer.write_bytes(value.payload);
        break;
    }
    case NativeStructKind::toolset_json_schema_property: {
        const Status text = validate_text_wire(value.text_wire, limits, format.swapped);
        if (!text) {
            return std::unexpected(text.error());
        }
        writer.write_bytes(value.text_wire);
        break;
    }
    case NativeStructKind::scribble_node:
        writer.write_u32(static_cast<std::uint32_t>(value.int_values[0]));
        writer.write_u32(static_cast<std::uint32_t>(value.int_values[1]));
        writer.write_u32(static_cast<std::uint32_t>(value.int_values[2]));
        writer.write_u32(static_cast<std::uint32_t>(value.int_values[3]));
        writer.write_name_ref(value.name_value);
        for (std::size_t index = 0; index < 4U; ++index) {
            writer.write_u32(value.float_bits[index]);
        }
        writer.write_u32(static_cast<std::uint32_t>(value.int_values[4]));
        writer.write_u32(static_cast<std::uint32_t>(value.int_values[5]));
        break;
    case NativeStructKind::uaf_node_id:
        if (value.int_values[0] < 0 || value.int_values[0] > 0xFFFF) {
            return std::unexpected(
                encode_error(ErrorCategory::invalid_argument, "UAF node id exceeds uint16"));
        }
        writer.write_u16(static_cast<std::uint16_t>(value.int_values[0]));
        break;
    case NativeStructKind::uaf_latent_property_metadata:
        if (value.int_values[0] < 0 || value.int_values[0] > 0xFFFF) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Latent property index exceeds uint16"));
        }
        writer.write_name_ref(value.name_value);
        writer.write_u16(static_cast<std::uint16_t>(value.int_values[0]));
        for (std::size_t flag_index = 0; flag_index < 3U; ++flag_index) {
            if (value.byte_values[flag_index] > 1U) {
                return std::unexpected(
                    encode_error(ErrorCategory::invalid_argument,
                                 "Latent property metadata flag must be 0 or 1"));
            }
            writer.write_bool32(value.byte_values[flag_index] != 0U);
        }
        break;
    case NativeStructKind::uaf_latent_property_handle:
        if (value.int_values[0] < 0 || value.int_values[0] > 0xFFFF || value.int_values[1] < 0 ||
            value.int_values[1] > 0xFFFF) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "Latent property handle lane exceeds uint16"));
        }
        writer.write_u16(static_cast<std::uint16_t>(value.int_values[0]));
        writer.write_u16(static_cast<std::uint16_t>(value.int_values[1]));
        break;
    case NativeStructKind::uaf_anim_next_trait_handle:
        writer.write_u32(static_cast<std::uint32_t>(value.default_bits));
        break;
    case NativeStructKind::niagara_variable_common_reference:
        writer.write_name_ref(value.name_value);
        writer.write_i32(value.object_ref);
        break;
    case NativeStructKind::dmx_optional_bool:
    case NativeStructKind::dmx_optional_int32:
    case NativeStructKind::dmx_optional_float:
    case NativeStructKind::dmx_optional_guid:
    case NativeStructKind::dmx_optional_vector2d:
    case NativeStructKind::dmx_optional_string:
        status = write_dmx_optional(format, value, limits, writer);
        break;
    case NativeStructKind::dmx_mvr_fixture_gobo:
    case NativeStructKind::dmx_optional_mvr_fixture_gobo:
        status = write_dmx_gobo(format, value, limits, writer);
        break;
    case NativeStructKind::data_cache_duplicated_object_data:
        status = write_data_cache_duplicated_object_data(format, value, limits, writer);
        break;
    case NativeStructKind::overridden_property_node:
        status = encode_overridden_property_node(format, value, writer);
        break;
    case NativeStructKind::instanced_property_bag:
        status = write_instanced_property_bag(format, value, limits, writer);
        break;
    case NativeStructKind::state_tree_tasks_completion_status:
        status = write_state_tree_tasks_completion_status(format, value, limits, writer);
        break;
    case NativeStructKind::field_path: {
        if (format.field_path_owner && format.field_path_historical_ownerless) {
            return std::unexpected(encode_error(
                ErrorCategory::invalid_argument,
                "FieldPath owner-present and historical-ownerless forms are mutually exclusive"));
        }
        if (value.entries.size() > limits.max_container_elements ||
            value.entries.size() > static_cast<std::size_t>(0x7FFFFFFF)) {
            return std::unexpected(encode_error(ErrorCategory::invalid_argument,
                                                "FieldPath segment count is invalid"));
        }
        if (format.field_path_historical_ownerless) {
            writer.write_i32(static_cast<std::int32_t>(value.entries.size()));
            for (const NativeStructEntry& entry : value.entries) {
                writer.write_name_ref(entry.name_key);
            }
            break;
        }
        // Current save always emits the owner word; no owner normalizes to
        // empty Path + null owner on save.
        if (value.int_values[0] == 0) {
            writer.write_i32(0);
            writer.write_i32(0);
            break;
        }
        writer.write_i32(static_cast<std::int32_t>(value.entries.size()));
        for (const NativeStructEntry& entry : value.entries) {
            writer.write_name_ref(entry.name_key);
        }
        writer.write_i32(value.int_values[0]);
        break;
    }
    case NativeStructKind::none:
        break;
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

} // namespace libuasset
