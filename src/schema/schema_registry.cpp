// SPDX-License-Identifier: MPL-2.0

#include "schema/schema_registry.h"

#include <cstdint>
#include <string>

#include "package/package_tables.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "schema-list";

/** Builds a malformed-property error with reader offset fallback. */
Error malformed(const BinaryReader& reader, const std::string& message, const Status& status) {
    std::uint64_t offset = reader.position();
    if (!status && status.error().has_offset) {
        offset = status.error().offset;
    }
    return make_error(ErrorCategory::malformed_property, message, GSection, offset);
}

} // namespace

const ExternalFieldSpec* SchemaRegistry::find(const std::string& type_name) const noexcept {
    for (const ExternalFieldSpec& field : fields) {
        if (field.type_name == type_name) {
            return &field;
        }
    }
    return nullptr;
}

Status parse_external_field_extras(
    BinaryReader& reader, const Package& package, const ParseLimits& limits,
    const ExternalFieldSpec& spec, ExternalFieldExtraResult& result,
    const std::function<Status(std::uint32_t role, std::uint32_t& child_index)>& parse_nested) {
    (void)limits;
    for (const ExternalExtraSpec& extra : spec.extras) {
        SchemaExtraRecord info{};
        if (extra.kind > SchemaExtraKind::nested_field) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Unsupported external extra kind", GSection,
                                              reader.position()));
        }
        info.kind = extra.kind;
        info.role = extra.role;
        info.child_node_index = GSchemaNoIndex;
        info.package_ref = 0;
        Status status;
        switch (extra.kind) {
        case SchemaExtraKind::uint8: {
            std::uint8_t value = 0U;
            status = reader.read_u8(value);
            info.unsigned_value = value;
            break;
        }
        case SchemaExtraKind::int16: {
            std::int16_t value = 0;
            status = reader.read_i16(value);
            info.signed_value = value;
            break;
        }
        case SchemaExtraKind::uint16: {
            std::uint16_t value = 0U;
            status = reader.read_u16(value);
            info.unsigned_value = value;
            break;
        }
        case SchemaExtraKind::int32: {
            std::int32_t value = 0;
            status = reader.read_i32(value);
            info.signed_value = value;
            break;
        }
        case SchemaExtraKind::uint32: {
            std::uint32_t value = 0U;
            status = reader.read_u32(value);
            info.unsigned_value = value;
            break;
        }
        case SchemaExtraKind::int64: {
            std::int64_t value = 0;
            status = reader.read_i64(value);
            info.signed_value = value;
            break;
        }
        case SchemaExtraKind::uint64: {
            std::uint64_t value = 0U;
            status = reader.read_u64(value);
            info.unsigned_value = value;
            break;
        }
        case SchemaExtraKind::float32: {
            float value = 0.0F;
            status = reader.read_f32(value);
            info.floating_value = value;
            break;
        }
        case SchemaExtraKind::float64: {
            double value = 0.0;
            status = reader.read_f64(value);
            info.floating_value = value;
            break;
        }
        case SchemaExtraKind::bool32: {
            bool value = false;
            status = reader.read_bool32(value);
            info.bool_value = value;
            info.unsigned_value = value ? 1U : 0U;
            break;
        }
        case SchemaExtraKind::fname: {
            NameRef reference;
            status = reader.read_name_ref(reference);
            if (status) {
                if (package.names.get(reference.index) == nullptr) {
                    return std::unexpected(
                        malformed(reader, "External extra FName index is out of range", Status{}));
                }
                info.name = reference;
                info.has_name = true;
            }
            break;
        }
        case SchemaExtraKind::package_ref: {
            std::int32_t reference = 0;
            status = reader.read_i32(reference);
            if (status) {
                const PackageIndexClassification classification = classify_package_index(
                    reference, static_cast<std::int32_t>(package.export_count()),
                    static_cast<std::int32_t>(package.import_count()));
                if (!classification.valid) {
                    return std::unexpected(malformed(
                        reader, "External extra package index is out of range", Status{}));
                }
                info.package_ref = reference;
                info.has_package_ref = true;
                info.signed_value = reference;
                if (extra.slot == SchemaPackageRefSlot::primary) {
                    result.object_ref = reference;
                    result.has_object_ref = 1U;
                } else if (extra.slot == SchemaPackageRefSlot::secondary) {
                    result.secondary_object_ref = reference;
                    result.has_secondary_object_ref = 1U;
                }
            }
            break;
        }
        case SchemaExtraKind::nested_field: {
            if (!parse_nested) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "Missing nested field parser", GSection,
                                                  reader.position()));
            }
            std::uint32_t child_index = GSchemaNoIndex;
            const Status nested = parse_nested(extra.role, child_index);
            if (!nested) {
                return std::unexpected(nested.error());
            }
            info.child_node_index = child_index;
            status = {};
            break;
        }
        default:
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Unsupported external extra kind", GSection,
                                              reader.position()));
        }
        if (!status) {
            return std::unexpected(malformed(reader, "External field extra is truncated", status));
        }
        result.extras.push_back(info);
    }
    return {};
}

} // namespace libuasset
