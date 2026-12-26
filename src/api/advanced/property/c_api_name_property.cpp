#include <libuasset/advanced/property/name_property.h>
#include <libuasset/advanced/package/name_types.h>

#include <cstring>

#include "api/common/c_api_tagged_internal.h"
#include "property/name_property_codec.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace libuasset::c_api_detail {

bool name_property_index_exists(const Package& package, std::int32_t index) noexcept {
    return package.names.get(index) != nullptr;
}

ValueResult<NameRef> read_bare_name_property(const Package& package,
                                             std::span<const uint8_t> wire) {
    if (wire.size() != GNamePropertyWireBytes)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "A NameProperty value must be exactly eight bytes",
                                          "name-property"));
    BinaryReader reader(wire, package.byte_swapped);
    NameRef value{};
    const auto status = reader.read_name_ref(value);
    if (!status)
        return std::unexpected(status.error());
    if (!name_property_index_exists(package, value.index))
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "NameProperty index is outside the package name table",
                                          "name-property"));
    return value;
}

/** The archive's NameRef writer preserves both signed fields and package order. */
void write_validated_bare_name_property(const Package& package, NameRef value,
                                        std::span<uint8_t> wire) {
    BinaryWriter writer(package.byte_swapped);
    writer.write_name_ref(value);
    std::memcpy(wire.data(), writer.bytes().data(), GNamePropertyWireBytes);
}

} // namespace libuasset::c_api_detail

namespace {

constexpr const char* kSection = "name-property";

uasset_status report(uasset_error* error, uasset_status status, const char* message) noexcept {
    return tagged_error(error, status, message, kSection);
}

struct Field {
    std::span<const uint8_t> payload;
    size_t offset;
    std::span<const uint8_t> wire() const noexcept {
        return payload.subspan(offset, GNamePropertyWireBytes);
    }
};

ValueResult<Field> locate(const Package& package, const uasset_tagged_stream_range& range,
                          uint32_t ordinal) {
    const auto parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const auto& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "NameProperty index is outside the tagged stream",
                                          kSection));
    }
    const auto& tag = tags[ordinal];
    if (tag.root_type_name != "NameProperty" || !tag.has_value_bytes || tag.has_unknown_flags ||
        tag.has_binary_or_native_serialize ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects) ||
        (tag.modern &&
         (!tag.type_tree.front().children.empty() || tag.type_tree.front().name.number != 0)) ||
        (!tag.modern && tag.legacy_type.number != 0)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported plain NameProperty", kSection));
    }
    if (tag.value_size != GNamePropertyWireBytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "A tagged NameProperty value must be exactly eight bytes",
                                          kSection, tag.value_offset));
    }
    return Field{parsed->payload, static_cast<size_t>(range.offset + tag.value_offset)};
}

} // namespace

uasset_status uasset_package_decode_name_value(uasset_package* package, const uint8_t* data, size_t size,
                                       uasset_name_ref* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !data || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing package, input or output");
            const auto value = read_bare_name_property(package->package, {data, size});
            if (!value)
                return set_error(error, value.error());
            *out = {value->index, value->number};
            return UASSET_OK;
        },
        kSection);
}

uasset_status uasset_package_encode_name_value(uasset_package* package, uasset_name_ref value, uint8_t* out,
                                       size_t size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !out || size != GNamePropertyWireBytes)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Missing package or invalid output");
            if (!name_property_index_exists(package->package, value.index))
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Replacement name index is outside the package table");
            write_validated_bare_name_property(package->package, {value.index, value.number},
                                               {out, size});
            return UASSET_OK;
        },
        kSection);
}

uasset_status uasset_package_get_name_property(uasset_package* package, const uasset_tagged_stream_range* range,
                                       uint32_t ordinal, uasset_name_ref* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing package, range or output");
            const auto field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            const auto value = read_bare_name_property(package->package, field->wire());
            if (!value)
                return set_error(error, value.error());
            *out = {value->index, value->number};
            return UASSET_OK;
        },
        kSection);
}

uasset_status uasset_package_set_name_property(uasset_package* package, const uasset_tagged_stream_range* range,
                                       uint32_t ordinal, uasset_name_ref value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing package or range");
            const auto field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            const auto current = read_bare_name_property(package->package, field->wire());
            if (!current)
                return set_error(error, current.error());
            if (!name_property_index_exists(package->package, value.index))
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Replacement name index is outside the package table");
            if (current->index == value.index && current->number == value.number)
                return UASSET_OK;
            std::vector<uint8_t> replacement(field->payload.begin(), field->payload.end());
            write_validated_bare_name_property(
                package->package, {value.index, value.number},
                std::span<uint8_t>{replacement}.subspan(field->offset, GNamePropertyWireBytes));
            const ExportEntry& entry = package->package.exports.entries()[range->export_index];
            const auto result = package->package.set_export_payload(
                range->export_index, replacement, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return result ? UASSET_OK : set_error(error, result.error());
        },
        kSection);
}
