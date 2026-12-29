// SPDX-License-Identifier: MPL-2.0

#include "property/delegate_codec.h"

#include <utility>

#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "package/package.h"
#include "package/package_lookup.h"

namespace libuasset::delegate_detail {
namespace {

constexpr std::int32_t GPayloadMarkerVersion = 262;
constexpr std::int32_t GCompactPayloadVersion = 263;
constexpr std::size_t GMinDelegateBytes = 12U;
constexpr std::size_t GPayloadMarkerBytes = 4U;
constexpr std::string_view GPayloadSuffix = "[bHasPayload]";
constexpr const char* GPackageIndexOutsideMessage =
    "Delegate object package index is outside the package tables";
constexpr const char* GFunctionNameOutsideMessage =
    "Delegate function FName is outside the name table";

Error context_error(const DelegateErrorContext& context, ErrorCategory category,
                    std::string message) {
    if (context.offset.has_value())
        return make_error(category, std::move(message), context.section, *context.offset);
    return make_error(category, std::move(message), context.section);
}

Error malformed(const DelegateErrorContext& context, const char* message) {
    return context_error(context, ErrorCategory::malformed_property, message);
}

SerializationContext archive_context(const Package& package) {
    return SerializationContext(package.summary.versions, package.summary.custom_versions,
                                package.limits);
}

/** Shared validated FScriptDelegate header fields and classifications. */
struct DelegateHeader {
    std::int32_t package_index = 0;
    NameRef function{};
    PackageIndexClassification classification;
    bool has_function = false;
    bool is_unbound = false;
    bool is_compactable = false;
};

/** Classifies one stored package index and function name pair. */
DelegateHeader classify_delegate_header(const Package& package, std::int32_t package_index,
                                        const NameRef& function) {
    DelegateHeader header;
    header.package_index = package_index;
    header.function = function;
    header.classification = classify_package_index_for(package, package_index);
    header.has_function = !package.names.is_none(function);
    header.is_unbound = package_index == 0 && !header.has_function;
    header.is_compactable = package_index == 0 || !header.has_function;
    return header;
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

/** Reads and validates the shared object-index/function-name record header. */
ValueResult<DelegateHeader> read_delegate_header(const Package& package, LoadArchive& archive,
                                                 const DelegateErrorContext& context) {
    std::int32_t object_index = 0;
    if (!archive.i32(object_index)) {
        return std::unexpected(
            malformed(context, "Truncated FScriptDelegate object package index"));
    }
    DelegateHeader header = classify_delegate_header(package, object_index, {});
    if (!header.classification.valid) {
        return std::unexpected(malformed(context, GPackageIndexOutsideMessage));
    }
    NameRef function{};
    if (!archive.name_ref(function)) {
        return std::unexpected(malformed(context, "Truncated FScriptDelegate function FName"));
    }
    if (!package.names.validate_reference(function, package.limits)) {
        return std::unexpected(malformed(context, GFunctionNameOutsideMessage));
    }
    return classify_delegate_header(package, object_index, function);
}

/** Writes the shared object-index/function-name record header. */
Status write_delegate_header(SaveArchive& archive, std::int32_t package_index,
                             const NameRef& function) {
    const Status index_status = archive.i32(package_index);
    if (!index_status) {
        return index_status;
    }
    return archive.name_ref(function);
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

Status decode_record_into(const Package& package, LoadArchive& archive, const VersionView& versions,
                          DelegatePayloadDecoder* payload_decoder,
                          const DelegateErrorContext& context, DecodedDelegateRecord& result) {
    const std::uint64_t record_start = archive.position();
    const ValueResult<DelegateHeader> header = read_delegate_header(package, archive, context);
    if (!header) {
        return std::unexpected(header.error());
    }
    result.package_index = header->package_index;
    result.classification = header->classification;
    result.function = header->function;
    result.has_function_name = header->has_function ? 1U : 0U;
    result.is_unbound = header->is_unbound ? 1U : 0U;
    result.is_compactable = header->is_compactable ? 1U : 0U;

    const std::int32_t payload_version = versions.delegate_payload_version();
    if (payload_version == GPayloadMarkerVersion) {
        bool has_payload = false;
        if (!archive.bool32(has_payload)) {
            return std::unexpected(
                malformed(context, "Missing or invalid v262 delegate payload marker"));
        }
        result.has_payload_marker = 1U;
        result.payload_marker = has_payload ? 1U : 0U;
        if (has_payload) {
            const Status decoded =
                decode_payload(context, payload_decoder, archive.reader(), record_start, result);
            if (!decoded)
                return std::unexpected(decoded.error());
        }
    } else if (payload_version >= GCompactPayloadVersion) {
        bool entry_missing = false;
        const bool suffix = has_payload_suffix(package, header->function, entry_missing);
        if (entry_missing) {
            return std::unexpected(malformed(context, "Delegate function FName entry is missing"));
        }
        if (suffix) {
            result.compact_payload_suffix = 1U;
            const Status decoded =
                decode_payload(context, payload_decoder, archive.reader(), record_start, result);
            if (!decoded)
                return std::unexpected(decoded.error());
        }
    }
    result.wire_size = static_cast<std::size_t>(archive.position() - record_start);
    return {};
}

} // namespace

ValueResult<DecodedDelegateRecord>
decode_delegate_record(const Package& package, BinaryReader& reader, const VersionView& versions,
                       DelegatePayloadDecoder* payload_decoder, const DelegateErrorContext& error) {
    LoadArchive archive(reader, archive_context(package));
    DecodedDelegateRecord result{};
    const Status decoded =
        decode_record_into(package, archive, versions, payload_decoder, error, result);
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
    LoadArchive archive(reader, archive_context(package));
    DecodedDelegateExtent extent;
    const Status decoded = decode_record_into(package, archive, versions, payload_decoder,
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
    LoadArchive archive(reader, archive_context(package));
    std::int32_t count = 0;
    if (!archive.i32(count)) {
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
        static_cast<std::uint64_t>(count) > archive.remaining() / minimum_record) {
        return std::unexpected(
            malformed(options.error, "Multicast delegate count exceeds remaining wire bounds"));
    }
    std::vector<DecodedMulticastEntry> entries;
    entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        DecodedMulticastEntry record;
        record.wire_offset = static_cast<std::size_t>(archive.position());
        const Status decoded = decode_record_into(package, archive, versions, payload_decoder,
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
    const DelegateHeader header =
        classify_delegate_header(package, value.package_index, value.function);
    if (!header.classification.valid) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument, GPackageIndexOutsideMessage));
    }
    if (!package.names.validate_reference(value.function, package.limits)) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument, GFunctionNameOutsideMessage));
    }
    if (value.has_function_name == !header.has_function) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument,
                          "Delegate function name flag disagrees with its stored FName"));
    }
    if (value.payload_present && header.is_compactable) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument,
                          "An unbound or None-function delegate cannot carry payload bytes"));
    }
    return {};
}

Status encode_delegate_record(const Package& package, const DelegateEncodeSpec& value,
                              const VersionView& versions, BinaryWriter& writer,
                              const DelegateErrorContext& error) {
    SaveArchive archive(writer, archive_context(package));
    const Status header = write_delegate_header(archive, value.package_index, value.function);
    if (!header) {
        return header;
    }
    const std::int32_t payload_version = versions.delegate_payload_version();
    if (payload_version == GPayloadMarkerVersion) {
        const Status marker = archive.bool32(value.payload_present);
        if (!marker) {
            return marker;
        }
        if (value.payload_present && !value.payload.empty()) {
            const Status payload = archive.bytes(value.payload);
            if (!payload) {
                return payload;
            }
        }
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
        if (value.payload_present && !value.payload.empty()) {
            const Status payload = archive.bytes(value.payload);
            if (!payload) {
                return payload;
            }
        }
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
        const DelegateHeader header =
            classify_delegate_header(package, entry.package_index, entry.function);
        if (header.is_compactable)
            continue;
        kept.push_back(&entry);
        ++emitted;
    }
    {
        SaveArchive archive(writer, archive_context(package));
        const Status count = archive.i32(emitted);
        if (!count) {
            return count;
        }
    }
    for (const DelegateEncodeSpec* entry : kept) {
        const Status encoded = encode_delegate_record(package, *entry, versions, writer, error);
        if (!encoded)
            return std::unexpected(encoded.error());
    }
    return {};
}

} // namespace libuasset::delegate_detail
