// SPDX-License-Identifier: MPL-2.0

#include "property/delegate_codec.h"

#include <utility>

#include "format/binary_io.h"
#include "package/package.h"

namespace libuasset::delegate_detail {
namespace {

constexpr std::int32_t GPayloadMarkerVersion = 262;
constexpr std::int32_t GCompactPayloadVersion = 263;
constexpr std::size_t GMinDelegateBytes = 12U;
constexpr std::size_t GPayloadMarkerBytes = 4U;
constexpr std::string_view GPayloadSuffix = "[bHasPayload]";

Error context_error(const DelegateErrorContext& context, ErrorCategory category,
                    std::string message) {
    if (context.offset.has_value())
        return make_error(category, std::move(message), context.section, *context.offset);
    return make_error(category, std::move(message), context.section);
}

Error malformed(const DelegateErrorContext& context, const char* message) {
    return context_error(context, ErrorCategory::malformed_property, message);
}

/** True when the function FName string carries the compact payload suffix. */
bool has_payload_suffix(const Package& package, const NameRef& function, bool& entry_missing) {
    entry_missing = false;
    const NameEntry* entry = package.names.get(function.index);
    if (entry == nullptr) {
        entry_missing = true;
        return false;
    }
    const std::string base = entry->name.to_utf8();
    return base.size() >= GPayloadSuffix.size() &&
           base.compare(base.size() - GPayloadSuffix.size(), GPayloadSuffix.size(),
                        GPayloadSuffix) == 0;
}

Status decode_payload(const DelegateErrorContext& context, DelegatePayloadDecoder* payload_decoder,
                      BinaryReader& reader, std::uint64_t record_start,
                      DecodedDelegateRecord& result) {
    if (payload_decoder == nullptr) {
        return std::unexpected(
            context_error(context, ErrorCategory::schema_unresolved,
                          "Delegate payload bytes require the delegate signature schema"));
    }
    const std::uint64_t payload_position = reader.position();
    const std::uint64_t available = reader.remaining();
    std::uint32_t schema_kind = 0U;
    std::uint64_t scalar = 0U;
    std::optional<std::string> text;
    std::uint64_t consumed = 0U;
    const Status decoded =
        payload_decoder->decode(reader, record_start, schema_kind, scalar, text, consumed);
    if (!decoded)
        return std::unexpected(decoded.error());
    if (consumed > available) {
        return std::unexpected(
            malformed(context, "Delegate payload decoder returned an invalid byte extent"));
    }
    if (consumed != 0U) {
        const ValueResult<std::span<const std::uint8_t>> skipped =
            reader.read_span(static_cast<std::size_t>(consumed));
        if (!skipped)
            return std::unexpected(skipped.error());
    }
    result.has_payload = 1U;
    result.zero_length_payload = consumed == 0U ? 1U : 0U;
    result.payload_schema_kind = schema_kind;
    result.payload_scalar = scalar;
    result.payload_offset = payload_position - record_start;
    result.payload_size = consumed;
    result.payload_text = std::move(text);
    return {};
}

Status decode_record_into(const Package& package, BinaryReader& reader, const VersionView& versions,
                          DelegatePayloadDecoder* payload_decoder,
                          const DelegateErrorContext& context, DecodedDelegateRecord& result) {
    const std::uint64_t record_start = reader.position();
    std::int32_t object_index = 0;
    if (!reader.read_i32(object_index))
        return std::unexpected(
            malformed(context, "Truncated FScriptDelegate object package index"));
    const PackageIndexClassification classified = classify_package_index(
        object_index, static_cast<std::int32_t>(package.exports.entries().size()),
        static_cast<std::int32_t>(package.imports.entries().size()));
    if (!classified.valid) {
        return std::unexpected(
            malformed(context, "Delegate object package index is outside the package tables"));
    }
    NameRef function{};
    if (!reader.read_name_ref(function))
        return std::unexpected(malformed(context, "Truncated FScriptDelegate function FName"));
    if (!package.names.validate_reference(function, package.limits)) {
        return std::unexpected(
            malformed(context, "Delegate function FName is outside the name table"));
    }
    result.package_index = object_index;
    result.classification = classified;
    result.function = function;
    const bool has_function = !package.names.is_none(function);
    result.has_function_name = has_function ? 1U : 0U;
    result.is_unbound = (object_index == 0 && !has_function) ? 1U : 0U;
    result.is_compactable = (object_index == 0 || !has_function) ? 1U : 0U;

    const std::int32_t payload_version = versions.delegate_payload_version();
    if (payload_version == GPayloadMarkerVersion) {
        bool has_payload = false;
        if (!reader.read_bool32(has_payload)) {
            return std::unexpected(
                malformed(context, "Missing or invalid v262 delegate payload marker"));
        }
        result.has_payload_marker = 1U;
        result.payload_marker = has_payload ? 1U : 0U;
        if (has_payload) {
            const Status decoded =
                decode_payload(context, payload_decoder, reader, record_start, result);
            if (!decoded)
                return std::unexpected(decoded.error());
        }
    } else if (payload_version >= GCompactPayloadVersion) {
        bool entry_missing = false;
        const bool suffix = has_payload_suffix(package, function, entry_missing);
        if (entry_missing) {
            return std::unexpected(malformed(context, "Delegate function FName entry is missing"));
        }
        if (suffix) {
            result.compact_payload_suffix = 1U;
            const Status decoded =
                decode_payload(context, payload_decoder, reader, record_start, result);
            if (!decoded)
                return std::unexpected(decoded.error());
        }
    }
    result.wire_size = static_cast<std::size_t>(reader.position() - record_start);
    return {};
}

} // namespace

ValueResult<DecodedDelegateRecord>
decode_delegate_record(const Package& package, BinaryReader& reader, const VersionView& versions,
                       DelegatePayloadDecoder* payload_decoder, const DelegateErrorContext& error) {
    DecodedDelegateRecord result{};
    const Status decoded =
        decode_record_into(package, reader, versions, payload_decoder, error, result);
    if (!decoded)
        return std::unexpected(decoded.error());
    return result;
}

ValueResult<DecodedDelegateExtent> decode_delegate_single(const Package& package,
                                                          std::span<const std::uint8_t> bytes,
                                                          const VersionView& versions,
                                                          DelegatePayloadDecoder* payload_decoder,
                                                          const DelegateDecodeOptions& options) {
    BinaryReader reader(bytes, package.byte_swapped);
    DecodedDelegateExtent extent;
    const Status decoded = decode_record_into(package, reader, versions, payload_decoder,
                                              options.error, extent.record);
    if (!decoded)
        return std::unexpected(decoded.error());
    if (options.require_end && !reader.at_end()) {
        return std::unexpected(
            malformed(options.error, "Trailing bytes after FScriptDelegate record"));
    }
    extent.wire_size = static_cast<std::size_t>(reader.position());
    return extent;
}

ValueResult<std::vector<DecodedMulticastEntry>>
decode_multicast_delegate(const Package& package, std::span<const std::uint8_t> bytes,
                          const VersionView& versions, DelegatePayloadDecoder* payload_decoder,
                          const MulticastDecodeOptions& options) {
    BinaryReader reader(bytes, package.byte_swapped);
    std::int32_t count = 0;
    if (!reader.read_i32(count)) {
        return std::unexpected(
            malformed(options.error, "Truncated multicast delegate invocation count"));
    }
    if (count < 0) {
        return std::unexpected(
            malformed(options.error, "Multicast delegate invocation count is negative"));
    }
    const std::size_t minimum_record = versions.delegate_payload_version() == GPayloadMarkerVersion
                                           ? GMinDelegateBytes + GPayloadMarkerBytes
                                           : GMinDelegateBytes;
    if (static_cast<std::uint64_t>(count) > package.limits.max_container_elements ||
        static_cast<std::uint64_t>(count) > reader.remaining() / minimum_record) {
        return std::unexpected(
            malformed(options.error, "Multicast delegate count exceeds remaining wire bounds"));
    }
    std::vector<DecodedMulticastEntry> entries;
    entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        DecodedMulticastEntry record;
        record.wire_offset = static_cast<std::size_t>(reader.position());
        const Status decoded = decode_record_into(package, reader, versions, payload_decoder,
                                                  options.error, record.record);
        if (!decoded)
            return std::unexpected(decoded.error());
        entries.push_back(std::move(record));
    }
    if (options.require_end && !reader.at_end()) {
        return std::unexpected(
            malformed(options.error, "Trailing bytes after multicast delegate records"));
    }
    if (options.compact_entries) {
        std::size_t kept = 0U;
        for (std::size_t index = 0U; index < entries.size(); ++index) {
            if (entries[index].record.is_compactable != 0U)
                continue;
            if (kept != index)
                entries[kept] = std::move(entries[index]);
            ++kept;
        }
        entries.resize(kept);
    }
    return entries;
}

Status validate_delegate_spec(const Package& package, const DelegateEncodeSpec& value,
                              const DelegateErrorContext& error) {
    if ((!value.payload.empty() && value.payload.data() == nullptr) ||
        value.payload.size() > GDelegateMaxPayloadBytes ||
        (!value.payload_present && !value.payload.empty())) {
        return std::unexpected(context_error(error, ErrorCategory::invalid_argument,
                                             "Invalid delegate function or payload description"));
    }
    const PackageIndexClassification classified = classify_package_index(
        value.package_index, static_cast<std::int32_t>(package.exports.entries().size()),
        static_cast<std::int32_t>(package.imports.entries().size()));
    if (!classified.valid) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument,
                          "Delegate object package index is outside the package tables"));
    }
    if (!package.names.validate_reference(value.function, package.limits)) {
        return std::unexpected(context_error(error, ErrorCategory::invalid_argument,
                                             "Delegate function FName is outside the name table"));
    }
    const bool is_none = package.names.is_none(value.function);
    if (value.has_function_name == is_none) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument,
                          "Delegate function name flag disagrees with its stored FName"));
    }
    if (value.payload_present && (value.package_index == 0 || is_none)) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument,
                          "An unbound or None-function delegate cannot carry payload bytes"));
    }
    return {};
}

Status encode_delegate_record(const Package& package, const DelegateEncodeSpec& value,
                              const VersionView& versions, BinaryWriter& writer,
                              const DelegateErrorContext& error) {
    writer.write_i32(value.package_index);
    writer.write_name_ref(value.function);
    const std::int32_t payload_version = versions.delegate_payload_version();
    if (payload_version == GPayloadMarkerVersion) {
        writer.write_bool32(value.payload_present);
        if (value.payload_present && !value.payload.empty())
            writer.write_bytes(value.payload);
        return {};
    }
    if (payload_version >= GCompactPayloadVersion) {
        bool entry_missing = false;
        const bool suffix = has_payload_suffix(package, value.function, entry_missing);
        if (entry_missing) {
            return std::unexpected(context_error(error, ErrorCategory::malformed_property,
                                                 "Delegate function FName entry is missing"));
        }
        if (suffix != value.payload_present) {
            return std::unexpected(context_error(
                error, ErrorCategory::invalid_argument,
                "Compact delegate payload presence disagrees with the function name suffix"));
        }
        if (value.payload_present && !value.payload.empty())
            writer.write_bytes(value.payload);
        return {};
    }
    if (value.payload_present || !value.payload.empty()) {
        return std::unexpected(context_error(
            error, ErrorCategory::unsupported_version,
            "Delegate payload bytes require FortniteMain delegate version 262 or later"));
    }
    return {};
}

Status encode_multicast_delegate(const Package& package,
                                 std::span<const DelegateEncodeSpec> entries,
                                 const VersionView& versions, BinaryWriter& writer,
                                 const DelegateErrorContext& error) {
    std::int32_t emitted = 0;
    std::vector<const DelegateEncodeSpec*> kept;
    kept.reserve(entries.size());
    for (const DelegateEncodeSpec& entry : entries) {
        const Status valid = validate_delegate_spec(package, entry, error);
        if (!valid)
            return std::unexpected(valid.error());
        const bool has_function = !package.names.is_none(entry.function);
        if (entry.package_index == 0 || !has_function)
            continue;
        kept.push_back(&entry);
        ++emitted;
    }
    writer.write_i32(emitted);
    for (const DelegateEncodeSpec* entry : kept) {
        const Status encoded = encode_delegate_record(package, *entry, versions, writer, error);
        if (!encoded)
            return std::unexpected(encoded.error());
    }
    return {};
}

} // namespace libuasset::delegate_detail
