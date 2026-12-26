#include <libuasset/advanced/property/delegates.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "api/common/c_api_hook_error.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "package/package_tables.h"

struct uasset_delegate_list_value {
    std::vector<uasset_script_delegate_value> entries;
    ~uasset_delegate_list_value() {
        for (uasset_script_delegate_value& entry : entries)
            uasset_script_delegate_value_release(&entry);
    }
};

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "script-delegate";
constexpr std::int32_t GPayloadMarkerVersion = 262;
constexpr std::int32_t GCompactPayloadVersion = 263;
constexpr std::size_t GMinDelegateBytes = 12U;
constexpr std::size_t GPayloadMarkerBytes = 4U;
constexpr std::string_view GPayloadSuffix = "[bHasPayload]";
/** Safety bound for one caller-supplied dynamic delegate payload. */
constexpr std::size_t GMaxDelegatePayloadBytes = 16U << 20;
/** Largest multicast invocation count representable in the int32 prefix. */
constexpr std::uint32_t GMaxMulticastCount = 0x7FFFFFFFU;

uasset_status malformed(uasset_error* error, const char* message) noexcept {
    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY, message, GSection);
}

uasset_status unsupported(uasset_error* error, const char* message) noexcept {
    return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION, message, GSection);
}

bool parse_payload_hook(const uasset_delegate_payload_hook* hook, uasset_error* error) {
    if (hook == nullptr)
        return true;
    if (hook->struct_size != 0U && hook->struct_size < sizeof(uasset_delegate_payload_hook)) {
        tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                     "uasset_delegate_payload_hook.struct_size is too small", GSection);
        return false;
    }
    if (hook->decode == nullptr) {
        tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                     "uasset_delegate_payload_hook.decode callback is required", GSection);
        return false;
    }
    return true;
}

/** Invoke the payload hook and consume exactly its reported bytes. */
uasset_status decode_payload(const uasset_delegate_payload_hook* hook, BinaryReader& reader,
                         std::uint64_t record_start, uasset_script_delegate_value& result,
                         uasset_error* error) {
    if (hook == nullptr || hook->decode == nullptr)
        return tagged_error(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                            "Delegate payload bytes require the delegate signature schema",
                            GSection);
    const std::uint64_t payload_position = reader.position();
    const std::size_t available = static_cast<std::size_t>(reader.remaining());
    const std::uint8_t* wire = available == 0U ? nullptr : reader.data() + reader.position();
    uasset_delegate_payload_value payload{};
    payload.struct_size = sizeof(payload);
    size_t consumed = 0;
    uasset_error hook_error{};
    const uasset_status hook_status =
        hook->decode(hook->user_data, wire, available, &payload, &consumed, &hook_error);
    if (hook_status != UASSET_OK) {
        uasset_string_release(&payload.text);
        return set_error(
            error, hook_error_from_status(hook_status, hook_error, GSection, reader.position()));
    }
    if (consumed > available || (payload.text.length != 0U && payload.text.data == nullptr)) {
        uasset_string_release(&payload.text);
        return malformed(error, "Delegate payload decoder returned an invalid byte extent");
    }
    if (consumed != 0U) {
        const ValueResult<std::span<const std::uint8_t>> skipped = reader.read_span(consumed);
        if (!skipped) {
            uasset_string_release(&payload.text);
            return set_error(error, skipped.error());
        }
    }
    result.has_payload = 1U;
    result.reserved0 = consumed == 0U ? 1U : 0U;
    result.payload_schema_kind = payload.schema_kind;
    result.payload_scalar = payload.scalar;
    result.payload_offset = payload_position - record_start;
    result.payload_size = static_cast<std::uint64_t>(consumed);
    result.payload_text = payload.text;
    return UASSET_OK;
}

/** Read one FScriptDelegate record using the package's stored version. */
uasset_status decode_record(const Package& package, BinaryReader& reader,
                        const uasset_delegate_payload_hook* hook, uasset_script_delegate_value& out,
                        uasset_error* error) {
    const std::uint64_t record_start = reader.position();
    std::int32_t object_index = 0;
    if (!reader.read_i32(object_index))
        return malformed(error, "Truncated FScriptDelegate object package index");
    const PackageIndexClassification classified = classify_package_index(
        object_index, static_cast<std::int32_t>(package.exports.entries().size()),
        static_cast<std::int32_t>(package.imports.entries().size()));
    if (!classified.valid)
        return malformed(error, "Delegate object package index is outside the package tables");
    NameRef function{};
    if (!reader.read_name_ref(function))
        return malformed(error, "Truncated FScriptDelegate function FName");
    if (!package.names.validate_reference(function, package.limits))
        return malformed(error, "Delegate function FName is outside the name table");

    uasset_script_delegate_value result{};
    result.struct_size = sizeof(result);
    result.package_index = object_index;
    result.table_index =
        classified.resolved_index >= 0 ? static_cast<std::int32_t>(classified.resolved_index) : -1;
    switch (classified.kind) {
    case PackageIndexKind::null_reference:
        result.reference_kind = UASSET_REFERENCE_NULL;
        break;
    case PackageIndexKind::local_export:
        result.reference_kind = UASSET_REFERENCE_EXPORT;
        break;
    case PackageIndexKind::imported_reference:
        result.reference_kind = UASSET_REFERENCE_IMPORT;
        break;
    default:
        result.reference_kind = UASSET_REFERENCE_INVALID;
        result.table_index = -1;
        break;
    }
    result.function_name = {function.index, function.number};
    const bool has_function = !package.names.is_none(function);
    result.has_function_name = has_function ? 1U : 0U;
    result.is_unbound = (object_index == 0 && !has_function) ? 1U : 0U;
    result.is_compactable = (object_index == 0 || !has_function) ? 1U : 0U;

    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const std::int32_t payload_version = versions.delegate_payload_version();
    if (payload_version == GPayloadMarkerVersion) {
        bool has_payload = false;
        if (!reader.read_bool32(has_payload))
            return malformed(error, "Missing or invalid v262 delegate payload marker");
        result.has_payload_marker = 1U;
        result.payload_marker = has_payload ? 1U : 0U;
        if (has_payload) {
            const uasset_status decoded = decode_payload(hook, reader, record_start, result, error);
            if (decoded != UASSET_OK)
                return decoded;
        }
    } else if (payload_version >= GCompactPayloadVersion) {
        const NameEntry* entry = package.names.get(function.index);
        if (entry == nullptr)
            return malformed(error, "Delegate function FName entry is missing");
        const std::string base = entry->name.to_utf8();
        if (base.size() >= GPayloadSuffix.size() &&
            base.compare(base.size() - GPayloadSuffix.size(), GPayloadSuffix.size(),
                         GPayloadSuffix) == 0) {
            result.compact_payload_suffix = 1U;
            const uasset_status decoded = decode_payload(hook, reader, record_start, result, error);
            if (decoded != UASSET_OK)
                return decoded;
        }
    }
    out = result;
    out.payload_text = result.payload_text;
    return UASSET_OK;
}

uasset_status decode_single(const uasset_package* package, std::span<const std::uint8_t> bytes,
                        const uasset_delegate_payload_hook* hook, uasset_script_delegate_value& out,
                        size_t& consumed, uasset_error* error) {
    BinaryReader reader(bytes, package->package.byte_swapped);
    uasset_script_delegate_value result{};
    const uasset_status status = decode_record(package->package, reader, hook, result, error);
    if (status != UASSET_OK)
        return status;
    if (!reader.at_end()) {
        uasset_script_delegate_value_release(&result);
        return malformed(error, "Trailing bytes after FScriptDelegate record");
    }
    consumed = static_cast<size_t>(reader.position());
    result.payload_text = result.payload_text;
    out = result;
    return UASSET_OK;
}

/** Releases removed compactable records while preserving survivor order. */
void compact_multicast_entries(std::vector<uasset_script_delegate_value>& entries) {
    std::size_t kept = 0U;
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        if (entries[index].is_compactable != 0U) {
            uasset_script_delegate_value_release(&entries[index]);
            continue;
        }
        if (kept != index) {
            entries[kept] = entries[index];
        }
        ++kept;
    }
    entries.resize(kept);
}

uasset_status decode_multicast(const uasset_package* package, std::span<const std::uint8_t> bytes,
                           const uasset_delegate_payload_hook* hook, uasset_delegate_list_value& out,
                           uasset_error* error) {
    const Package& source = package->package;
    BinaryReader reader(bytes, source.byte_swapped);
    std::int32_t count = 0;
    if (!reader.read_i32(count))
        return malformed(error, "Truncated multicast delegate invocation count");
    if (count < 0)
        return malformed(error, "Multicast delegate invocation count is negative");
    const VersionView versions(source.summary.versions, source.summary.custom_versions);
    const std::size_t minimum_record = versions.delegate_payload_version() == GPayloadMarkerVersion
                                           ? GMinDelegateBytes + GPayloadMarkerBytes
                                           : GMinDelegateBytes;
    if (static_cast<std::uint64_t>(count) > source.limits.max_container_elements ||
        static_cast<std::uint64_t>(count) > reader.remaining() / minimum_record)
        return malformed(error, "Multicast delegate count exceeds remaining wire bounds");
    out.entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        uasset_script_delegate_value record{};
        const uasset_status status = decode_record(source, reader, hook, record, error);
        if (status != UASSET_OK)
            return status;
        out.entries.push_back(record);
    }
    if (!reader.at_end())
        return malformed(error, "Trailing bytes after multicast delegate records");
    compact_multicast_entries(out.entries);
    return UASSET_OK;
}

/** Validate one caller delegate description before version-framed encoding. */
uasset_status validate_delegate_spec(const Package& package, const uasset_script_delegate_spec& value,
                                 uasset_error* error) {
    if (value.struct_size != 0U && value.struct_size < sizeof(uasset_script_delegate_spec)) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "uasset_script_delegate_spec.struct_size is too small", GSection);
    }
    if (value.has_function_name > 1U || value.payload_present > 1U ||
        (value.payload_size != 0U && value.payload == nullptr) ||
        (value.payload_present == 0U && value.payload_size != 0U) ||
        value.payload_size > GMaxDelegatePayloadBytes) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid delegate function or payload description", GSection);
    }
    const PackageIndexClassification classified = classify_package_index(
        value.package_index, static_cast<std::int32_t>(package.exports.entries().size()),
        static_cast<std::int32_t>(package.imports.entries().size()));
    if (!classified.valid) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Delegate object package index is outside the package tables",
                            GSection);
    }
    const NameRef function{value.function_name.index, value.function_name.number};
    if (!package.names.validate_reference(function, package.limits)) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Delegate function FName is outside the name table", GSection);
    }
    const bool is_none = package.names.is_none(function);
    if ((value.has_function_name != 0U) == is_none) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Delegate function name flag disagrees with its stored FName",
                            GSection);
    }
    if (value.payload_present != 0U && (value.package_index == 0 || is_none)) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "An unbound or None-function delegate cannot carry payload bytes",
                            GSection);
    }
    return UASSET_OK;
}

/** Append one delegate record according to the stored payload version. */
Status encode_delegate_record(const Package& package, const uasset_script_delegate_spec& value,
                              BinaryWriter& writer) {
    writer.write_i32(value.package_index);
    writer.write_name_ref(NameRef{value.function_name.index, value.function_name.number});
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const std::int32_t payload_version = versions.delegate_payload_version();
    if (payload_version == GPayloadMarkerVersion) {
        writer.write_bool32(value.payload_present != 0U);
        if (value.payload_present != 0U && value.payload_size != 0U) {
            writer.write_bytes(std::span<const std::uint8_t>(value.payload, value.payload_size));
        }
        return {};
    }
    if (payload_version >= GCompactPayloadVersion) {
        const NameEntry* entry = package.names.get(value.function_name.index);
        if (entry == nullptr) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Delegate function FName entry is missing",
                                              GSection));
        }
        const std::string base = entry->name.to_utf8();
        const bool suffix = base.size() >= GPayloadSuffix.size() &&
                            base.compare(base.size() - GPayloadSuffix.size(), GPayloadSuffix.size(),
                                         GPayloadSuffix) == 0;
        if (suffix != (value.payload_present != 0U)) {
            return std::unexpected(make_error(
                ErrorCategory::invalid_argument,
                "Compact delegate payload presence disagrees with the function name suffix",
                GSection));
        }
        if (value.payload_present != 0U && value.payload_size != 0U) {
            writer.write_bytes(std::span<const std::uint8_t>(value.payload, value.payload_size));
        }
        return {};
    }
    if (value.payload_present != 0U || value.payload_size != 0U) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_version,
            "Delegate payload bytes require FortniteMain delegate version 262 or later", GSection));
    }
    return {};
}

/** Copy exact encoded bytes into caller-owned malloc storage. */
uasset_status publish_encoded_bytes(BinaryWriter& writer, uint8_t** out_data, size_t* out_size,
                                uasset_error* error, const char* section) {
    const std::vector<std::uint8_t> bytes = writer.take_bytes();
    return publish_uasset_bytes(bytes, out_data, out_size, "Delegate output allocation failed", section,
                            error);
}

/** Match one plain delegate tag in either tag generation. */
uasset_status locate_delegate(const Package& package, const uasset_tagged_stream_range& range,
                          std::uint32_t ordinal, bool multicast,
                          std::span<const std::uint8_t>& value_out, uasset_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return set_error(error, parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Delegate property ordinal is out of range", GSection);
    const TaggedPropertyTag& tag = tags[ordinal];
    if (tag.has_unknown_flags || tag.has_binary_or_native_serialize || tag.skipped_serialize ||
        tag.bool_true || !tag.has_value_bytes)
        return unsupported(error, "Delegate tag has unsupported flags or no value bytes");
    if (tag.array_index < 0)
        return malformed(error, "Delegate tag array index is negative");
    if (tag.modern) {
        if (tag.type_tree.size() != 1U)
            return unsupported(error, "Modern delegate tag lacks an exact root type");
        const TypeNameNode& root = tag.type_tree.front();
        if (root.name.number != 0 || !root.children.empty())
            return unsupported(error, "Modern delegate tag has unsupported type parameters");
    }
    bool type_ok = false;
    if (multicast) {
        type_ok = tag.root_type_name == "MulticastInlineDelegateProperty" ||
                  tag.root_type_name == "MulticastSparseDelegateProperty" ||
                  tag.root_type_name == "MulticastDelegateProperty";
    } else {
        type_ok = tag.root_type_name == "DelegateProperty";
    }
    if (!type_ok)
        return unsupported(error, "Tag type does not match the requested delegate property");
    const std::uint64_t absolute = range.offset + tag.value_offset;
    if (absolute > parsed->payload.size() || tag.value_size > parsed->payload.size() - absolute)
        return malformed(error, "Delegate value exceeds the parsed payload");
    value_out = parsed->payload.subspan(static_cast<std::size_t>(absolute),
                                        static_cast<std::size_t>(tag.value_size));
    return UASSET_OK;
}
} // namespace

void uasset_script_delegate_value_release(uasset_script_delegate_value* value) {
    if (value == nullptr)
        return;
    uasset_string_release(&value->payload_text);
    *value = uasset_script_delegate_value{};
}

uasset_status uasset_package_decode_script_delegate(uasset_package* package, const uint8_t* data, size_t size,
                                            const uasset_delegate_payload_hook* payload_hook,
                                            uasset_script_delegate_value* out, size_t* consumed,
                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out == nullptr || consumed == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input and output are required", GSection);
            if (!parse_payload_hook(payload_hook, error))
                return UASSET_ERROR_INVALID_ARGUMENT;
            uasset_script_delegate_value result{};
            size_t used = 0;
            const uasset_status status =
                decode_single(package, std::span<const std::uint8_t>(data, size), payload_hook,
                              result, used, error);
            if (status == UASSET_OK) {
                *out = result;
                *consumed = used;
            }
            return status;
        },
        GSection, "Unexpected delegate decode error");
}

uasset_status uasset_package_get_delegate_property(uasset_package* package, const uasset_tagged_stream_range* range,
                                           uint32_t ordinal,
                                           const uasset_delegate_payload_hook* payload_hook,
                                           uasset_script_delegate_value* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, range and output are required", GSection);
            if (!parse_payload_hook(payload_hook, error))
                return UASSET_ERROR_INVALID_ARGUMENT;
            std::span<const std::uint8_t> value;
            const uasset_status located =
                locate_delegate(package->package, *range, ordinal, false, value, error);
            if (located != UASSET_OK)
                return located;
            uasset_script_delegate_value result{};
            size_t used = 0;
            const uasset_status status =
                decode_single(package, value, payload_hook, result, used, error);
            if (status == UASSET_OK)
                *out = result;
            return status;
        },
        GSection, "Unexpected delegate property error");
}

uasset_status uasset_package_decode_multicast_delegate(uasset_package* package, const uint8_t* data,
                                               size_t size,
                                               const uasset_delegate_payload_hook* payload_hook,
                                               uasset_delegate_list_value** out_list, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out_list == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input and output are required", GSection);
            if (!parse_payload_hook(payload_hook, error))
                return UASSET_ERROR_INVALID_ARGUMENT;
            std::unique_ptr<uasset_delegate_list_value> list =
                std::make_unique<uasset_delegate_list_value>();
            const uasset_status status = decode_multicast(
                package, std::span<const std::uint8_t>(data, size), payload_hook, *list, error);
            if (status != UASSET_OK)
                return status;
            *out_list = list.release();
            return UASSET_OK;
        },
        GSection, "Unexpected multicast delegate error");
}

uasset_status uasset_package_get_multicast_delegate_property(uasset_package* package,
                                                     const uasset_tagged_stream_range* range,
                                                     uint32_t ordinal,
                                                     const uasset_delegate_payload_hook* payload_hook,
                                                     uasset_delegate_list_value** out_list,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out_list == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, range and output are required", GSection);
            if (!parse_payload_hook(payload_hook, error))
                return UASSET_ERROR_INVALID_ARGUMENT;
            std::span<const std::uint8_t> value;
            const uasset_status located =
                locate_delegate(package->package, *range, ordinal, true, value, error);
            if (located != UASSET_OK)
                return located;
            std::unique_ptr<uasset_delegate_list_value> list =
                std::make_unique<uasset_delegate_list_value>();
            const uasset_status status = decode_multicast(package, value, payload_hook, *list, error);
            if (status != UASSET_OK)
                return status;
            *out_list = list.release();
            return UASSET_OK;
        },
        GSection, "Unexpected multicast delegate property error");
}

uint32_t uasset_delegate_list_count(const uasset_delegate_list_value* list) {
    return list == nullptr ? 0U : static_cast<uint32_t>(list->entries.size());
}

uasset_status uasset_delegate_list_get(const uasset_delegate_list_value* list, uint32_t index,
                               const uasset_script_delegate_value** out, uasset_error* error) {
    if (list == nullptr || out == nullptr || index >= list->entries.size())
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid delegate list index or output", GSection);
    if (error != nullptr)
        uasset_error_clear(error);
    *out = &list->entries[index];
    return UASSET_OK;
}

void uasset_delegate_list_release(uasset_delegate_list_value* list) {
    delete list;
}

uasset_status uasset_package_encode_script_delegate(const uasset_package* package,
                                            const uasset_script_delegate_spec* value,
                                            uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || value == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, delegate description and outputs are required",
                                    GSection);
            }
            const uasset_status valid = validate_delegate_spec(package->package, *value, error);
            if (valid != UASSET_OK)
                return valid;
            BinaryWriter writer(package->package.byte_swapped);
            const Status encoded = encode_delegate_record(package->package, *value, writer);
            if (!encoded)
                return set_error(error, encoded.error());
            return publish_encoded_bytes(writer, out_data, out_size, error, GSection);
        },
        GSection, "Unexpected script delegate encode error");
}

uasset_status uasset_package_encode_multicast_delegate(const uasset_package* package,
                                               const uasset_multicast_delegate_spec* value,
                                               uint8_t** out_data, size_t* out_size,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || value == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, multicast description and outputs are required",
                                    GSection);
            }
            if (value->struct_size != 0U &&
                value->struct_size < sizeof(uasset_multicast_delegate_spec)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "uasset_multicast_delegate_spec.struct_size is too small",
                                    GSection);
            }
            if ((value->entry_count != 0U && value->entries == nullptr) ||
                static_cast<std::uint64_t>(value->entry_count) >
                    package->package.limits.max_container_elements ||
                value->entry_count > GMaxMulticastCount) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Multicast invocation list is invalid or exceeds limits",
                                    GSection);
            }
            BinaryWriter writer(package->package.byte_swapped);
            std::int32_t emitted = 0;
            std::vector<const uasset_script_delegate_spec*> kept;
            kept.reserve(value->entry_count);
            for (std::uint32_t index = 0U; index < value->entry_count; ++index) {
                const uasset_script_delegate_spec& entry = value->entries[index];
                const uasset_status valid = validate_delegate_spec(package->package, entry, error);
                if (valid != UASSET_OK)
                    return valid;
                const NameRef function{entry.function_name.index, entry.function_name.number};
                const bool has_function = !package->package.names.is_none(function);
                const bool compactable = entry.package_index == 0 || !has_function;
                if (compactable)
                    continue;
                kept.push_back(&entry);
                ++emitted;
            }
            writer.write_i32(emitted);
            for (const uasset_script_delegate_spec* entry : kept) {
                const Status encoded = encode_delegate_record(package->package, *entry, writer);
                if (!encoded)
                    return set_error(error, encoded.error());
            }
            return publish_encoded_bytes(writer, out_data, out_size, error, GSection);
        },
        GSection, "Unexpected multicast delegate encode error");
}
