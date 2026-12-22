#include "libuasset/libuasset_enum_property.h"

#include <algorithm>
#include <array>

#include "c_api_tagged_internal.h"
#include "numeric_types.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {
constexpr const char* kSection = "stored-enum";
constexpr size_t kEnumNameWidth = sizeof(int32_t) * 2;
constexpr uint32_t kPlainByte = 0;

lu_status report(lu_error* error, lu_status status, const char* message) noexcept {
    return tagged_error(error, status, message, kSection);
}

bool integral_leaf(const TypeNameNode& type) {
    if (type.name.number != 0 || !type.children.empty())
        return false;
    if (type.name_text == "ByteProperty")
        return true;
    const NumericType* numeric = numeric_type(type.name_text);
    return numeric && numeric->kind != LU_NUMERIC_FLOAT && numeric->kind != LU_NUMERIC_DOUBLE;
}

ValueResult<uint32_t> classify(const Package& package, const TaggedPropertyTag& tag) {
    const auto unsupported = [] {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag does not identify an unambiguous byte or enum value",
                                          kSection));
    };
    const bool is_byte = tag.root_type_name == "ByteProperty";
    if ((!is_byte && tag.root_type_name != "EnumProperty") || !tag.has_value_bytes ||
        tag.has_binary_or_native_serialize || tag.has_unknown_flags ||
        (tag.has_overridable_information && tag.experimental_overridable_logic) ||
        (tag.has_external_objects && tag.experimental_external_objects)) {
        return unsupported();
    }
    if (tag.modern) {
        const auto& root = tag.type_tree.front();
        if (root.name.number != 0)
            return unsupported();
        if (is_byte && root.children.empty())
            return kPlainByte;
        const size_t expected = is_byte ? 1 : 2;
        if (root.children.size() != expected || package.names.is_none(root.children.front().name))
            return unsupported();
        if (!is_byte && !integral_leaf(root.children[1]))
            return unsupported();
    } else {
        if (tag.legacy_type.number != 0 || !tag.has_legacy_enum_name)
            return unsupported();
        if (package.names.is_none(tag.legacy_enum_name)) {
            if (is_byte)
                return kPlainByte;
            return unsupported();
        }
    }
    return is_byte ? LU_ENUM_BYTE_BACKED : LU_ENUM_STRONG;
}

struct Field {
    std::span<const uint8_t> payload;
    size_t offset;
    size_t size;
    uint32_t kind;
    std::span<const uint8_t> raw() const {
        return payload.subspan(offset, size);
    }
};

ValueResult<Field> locate(const Package& package, const lu_tagged_stream_range& range,
                          uint32_t ordinal, bool enum_only) {
    const auto parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const auto& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property index is outside the tagged stream", kSection));
    }
    const auto& tag = tags[ordinal];
    const auto kind = classify(package, tag);
    if (!kind)
        return std::unexpected(kind.error());
    const bool is_enum = *kind != kPlainByte;
    if (is_enum != enum_only) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Use the accessor for this stored byte or enum form",
                                          kSection));
    }
    const size_t width = *kind == kPlainByte ? 1 : kEnumNameWidth;
    if (tag.value_size != width) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Stored byte or enum width does not match its descriptor",
                                          kSection, tag.value_offset));
    }
    return Field{parsed->payload, static_cast<size_t>(range.offset + tag.value_offset), width,
                 *kind};
}

lu_status patch(Package& package, uint32_t export_index, const Field& field,
                std::span<const uint8_t> bytes, lu_error* error) {
    if (std::equal(bytes.begin(), bytes.end(), field.raw().begin()))
        return LU_OK;
    std::vector<uint8_t> replacement(field.payload.begin(), field.payload.end());
    std::copy(bytes.begin(), bytes.end(),
              replacement.begin() + static_cast<ptrdiff_t>(field.offset));
    const auto& e = package.exports.entries()[export_index];
    const auto status =
        package.set_export_payload(export_index, replacement, e.script_serialization_start_offset,
                                   e.script_serialization_end_offset);
    return status ? LU_OK : set_error(error, status.error());
}
} // namespace

lu_status lu_package_get_byte_property(lu_package* package, const lu_tagged_stream_range* range,
                                       uint32_t ordinal, uint8_t* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, range or output");
            const auto field = locate(package->package, *range, ordinal, false);
            if (!field)
                return set_error(error, field.error());
            *out = field->raw().front();
            return LU_OK;
        },
        kSection);
}

lu_status lu_package_set_byte_property(lu_package* package, const lu_tagged_stream_range* range,
                                       uint32_t ordinal, uint8_t value, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package or range");
            const auto field = locate(package->package, *range, ordinal, false);
            if (!field)
                return set_error(error, field.error());
            return patch(package->package, range->export_index, *field, {&value, 1}, error);
        },
        kSection);
}

lu_status lu_package_get_enum_property(lu_package* package, const lu_tagged_stream_range* range,
                                       uint32_t ordinal, lu_stored_enum_value* out,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, range or output");
            const auto field = locate(package->package, *range, ordinal, true);
            if (!field)
                return set_error(error, field.error());
            lu_name_ref name{};
            const auto status = lu_package_decode_name_value(package, field->raw().data(),
                                                             field->size, &name, error);
            if (status != LU_OK)
                return status;
            *out = {field->kind, name};
            return LU_OK;
        },
        kSection);
}

lu_status lu_package_set_enum_property(lu_package* package, const lu_tagged_stream_range* range,
                                       uint32_t ordinal, lu_stored_enum_value value,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package or range");
            const auto field = locate(package->package, *range, ordinal, true);
            if (!field)
                return set_error(error, field.error());
            if (field->kind != value.kind)
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Replacement enum descriptor does not match");
            lu_name_ref stored{};
            const auto decoded = lu_package_decode_name_value(package, field->raw().data(),
                                                              field->size, &stored, error);
            if (decoded != LU_OK)
                return decoded;
            std::array<uint8_t, kEnumNameWidth> bytes{};
            const auto encoded = lu_package_encode_name_value(package, value.entry, bytes.data(),
                                                              bytes.size(), error);
            if (encoded != LU_OK)
                return encoded;
            return patch(package->package, range->export_index, *field, bytes, error);
        },
        kSection);
}
