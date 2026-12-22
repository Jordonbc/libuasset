#include "blueprint_decode.h"

#include <utility>

#include "binary_io.h"
#include "package_tables.h"
#include "parse_limits.h"

namespace libuasset {

namespace {

/** Pre-EDGRAPHPINTYPE_SERIALIZATION layouts are not specified. */
constexpr std::int32_t kMinSupportedUe4Version = 324;
/** bIsMap and bIsSet legacy container flags required this Blueprints version. */
constexpr std::int32_t kLegacyAdvancedContainerBlueprintsVersion = 6;
/** FFrameworkObjectVersion where ContainerType became a one-byte enum. */
constexpr std::int32_t kPinContainerTypeFrameworkVersion = 26;
/** FFrameworkObjectVersion where pin category names became FName. */
constexpr std::int32_t kPinsStoreFNameFrameworkVersion = 31;
/** VER_UE4_MEMBERREFERENCE_IN_PINTYPE. */
constexpr std::int32_t kMemberReferenceUe4Version = 355;
/** VER_UE4_SERIALIZE_PINTYPE_CONST. */
constexpr std::int32_t kSerializePinTypeConstUe4Version = 456;
/** FReleaseObjectVersion::PinTypeIncludesUObjectWrapperFlag. */
constexpr std::int32_t kPinTypeUObjectWrapperReleaseVersion = 32;
/** FUE5ReleaseStreamObjectVersion single-precision flag gate. */
constexpr std::int32_t kSinglePrecisionUe5ReleaseVersion = 36;

/** EPinContainerType wire values. */
constexpr std::uint8_t kContainerNone = 0;
constexpr std::uint8_t kContainerArray = 1;
constexpr std::uint8_t kContainerSet = 2;
constexpr std::uint8_t kContainerMap = 3;

/** Maximum entries accepted in one pin reference array. */
constexpr std::uint64_t kMaxPinRefEntries = 65536U;
/** Minimum bytes per pin reference array entry (the null marker). */
constexpr std::uint64_t kMinPinRefEntryBytes = 4U;

/** Section name shared by Blueprint decoder errors. */
constexpr const char* GBlueprintSection = "blueprint";

/**
 * Converts a BinaryReader framing error into a property decoding error.
 */
Error reader_error(const Error& source, const char* field) {
    Error converted = source;
    if (converted.category == ErrorCategory::malformed_structure) {
        converted.category = ErrorCategory::malformed_property;
    }
    converted.section = GBlueprintSection;
    if (field != nullptr && field[0] != '\0') {
        converted.message = std::string(field) + ": " + converted.message;
    }
    return converted;
}

/**
 * Reads one strict generic archive boolean (32-bit 0/1).
 */
Status read_bool_field(BinaryReader& reader, const char* field, bool& out) {
    const Status status = reader.read_bool32(out);
    if (!status) {
        return std::unexpected(reader_error(status.error(), field));
    }
    return {};
}

/**
 * Reads one strict 32-bit signed field.
 */
Status read_i32_field(BinaryReader& reader, const char* field, std::int32_t& out) {
    const Status status = reader.read_i32(out);
    if (!status) {
        return std::unexpected(reader_error(status.error(), field));
    }
    return {};
}

/**
 * Reads one FGuid field.
 */
Status read_guid_field(BinaryReader& reader, const char* field, Guid& out) {
    const Status status = reader.read_guid(out);
    if (!status) {
        return std::unexpected(reader_error(status.error(), field));
    }
    return {};
}

/**
 * Reads one one-byte enum field.
 */
Status read_u8_field(BinaryReader& reader, const char* field, std::uint8_t& out) {
    const Status status = reader.read_u8(out);
    if (!status) {
        return std::unexpected(reader_error(status.error(), field));
    }
    return {};
}

/**
 * Validates a package index reference against the package import/export tables.
 */
Status validate_package_ref(const Package& package, std::int32_t raw_index, const char* field,
                            std::uint64_t offset) {
    const PackageIndexClassification classification = classify_package_index(
        raw_index, static_cast<std::int32_t>(package.export_count()),
        static_cast<std::int32_t>(package.import_count()));
    if (classification.valid) {
        return {};
    }
    return std::unexpected(make_error(
        ErrorCategory::malformed_property,
        std::string(field) + " package index " + std::to_string(raw_index) +
            " is out of range for " + std::to_string(package.export_count()) + " exports and " +
            std::to_string(package.import_count()) + " imports",
        GBlueprintSection, offset));
}

/**
 * Decodes pin category text from FName or legacy FString form.
 */
ValueResult<std::string> decode_pin_name_text(BinaryReader& reader, const Package& package,
                                              bool use_fname, const char* field) {
    if (!use_fname) {
        const ValueResult<FString> text = reader.read_fstring(ParseLimits{});
        if (!text) {
            return std::unexpected(reader_error(text.error(), field));
        }
        return text->to_utf8();
    }
    NameRef reference;
    const Status name_status = reader.read_name_ref(reference);
    if (!name_status) {
        return std::unexpected(reader_error(name_status.error(), field));
    }
    const ValueResult<std::string> resolved = package.names.resolve_utf8(reference);
    if (!resolved) {
        Error converted = resolved.error();
        converted.category = ErrorCategory::malformed_property;
        converted.section = GBlueprintSection;
        converted.message = std::string(field) + ": " + converted.message;
        return std::unexpected(converted);
    }
    return *resolved;
}

/**
 * Decodes an FName reference and validates its name table index.
 */
ValueResult<NameRef> decode_validated_name_ref(BinaryReader& reader, const Package& package,
                                               const char* field) {
    NameRef reference;
    const Status read_status = reader.read_name_ref(reference);
    if (!read_status) {
        return std::unexpected(reader_error(read_status.error(), field));
    }
    const Status validation = package.names.validate_reference(reference, ParseLimits{});
    if (!validation) {
        Error converted = validation.error();
        converted.category = ErrorCategory::malformed_property;
        converted.section = GBlueprintSection;
        converted.message = std::string(field) + ": " + converted.message;
        return std::unexpected(converted);
    }
    return reference;
}

/**
 * Decodes one inline FEdGraphTerminalType payload.
 */
ValueResult<DecodedBlueprintTerminalType> decode_terminal_type(BinaryReader& reader,
                                                               const Package& package,
                                                               const BlueprintFormat& format) {
    DecodedBlueprintTerminalType result;
    ValueResult<std::string> category =
        decode_pin_name_text(reader, package, true, "TerminalCategory");
    if (!category) {
        return std::unexpected(category.error());
    }
    result.category = std::move(*category);

    ValueResult<std::string> sub_category =
        decode_pin_name_text(reader, package, true, "TerminalSubCategory");
    if (!sub_category) {
        return std::unexpected(sub_category.error());
    }
    result.sub_category = std::move(*sub_category);

    std::int32_t object_ref = 0;
    const std::uint64_t object_offset = reader.position();
    const Status object_status =
        read_i32_field(reader, "TerminalSubCategoryObject", object_ref);
    if (!object_status) {
        return std::unexpected(object_status.error());
    }
    const Status index_status = validate_package_ref(package, object_ref,
                                                     "TerminalSubCategoryObject", object_offset);
    if (!index_status) {
        return std::unexpected(index_status.error());
    }
    result.sub_category_object = object_ref;
    result.has_sub_category_object = object_ref != 0;

    bool flag = false;
    const Status const_status = read_bool_field(reader, "bTerminalIsConst", flag);
    if (!const_status) {
        return std::unexpected(const_status.error());
    }
    result.is_const = flag;

    const Status weak_status = read_bool_field(reader, "bTerminalIsWeakPointer", flag);
    if (!weak_status) {
        return std::unexpected(weak_status.error());
    }
    result.is_weak_pointer = flag;

    if (format.release_object_version >= kPinTypeUObjectWrapperReleaseVersion) {
        const Status wrapper_status =
            read_bool_field(reader, "bTerminalIsUObjectWrapper", flag);
        if (!wrapper_status) {
            return std::unexpected(wrapper_status.error());
        }
        result.is_uobject_wrapper = flag;
    }
    return result;
}

/**
 * Decodes one legacy (framework < 26) container flag sequence.
 */
Status decode_legacy_container(BinaryReader& reader, const Package& package,
                               const BlueprintFormat& format,
                               DecodedBlueprintPinType& result) {
    bool is_map = false;
    bool is_set = false;
    bool is_array = false;
    if (format.blueprints_object_version >= kLegacyAdvancedContainerBlueprintsVersion) {
        const Status map_status = read_bool_field(reader, "bIsMap", is_map);
        if (!map_status) {
            return map_status;
        }
        if (is_map) {
            ValueResult<DecodedBlueprintTerminalType> terminal =
                decode_terminal_type(reader, package, format);
            if (!terminal) {
                return std::unexpected(terminal.error());
            }
            result.terminal = std::move(*terminal);
            result.has_terminal_type = true;
        }
        const Status set_status = read_bool_field(reader, "bIsSet", is_set);
        if (!set_status) {
            return set_status;
        }
    }
    const Status array_status = read_bool_field(reader, "bIsArray", is_array);
    if (!array_status) {
        return array_status;
    }
    if (is_map) {
        result.container_type = kContainerMap;
    } else if (is_set) {
        result.container_type = kContainerSet;
    } else if (is_array) {
        result.container_type = kContainerArray;
    } else {
        result.container_type = kContainerNone;
    }
    return {};
}

/**
 * Decodes one pin reference entry from an existing cursor.
 */
Status decode_pin_ref_entry(BinaryReader& reader, const Package& package,
                            DecodedBlueprintPinRef& out) {
    out = DecodedBlueprintPinRef{};
    bool is_null = false;
    const Status null_status = read_bool_field(reader, "bNullPtr", is_null);
    if (!null_status) {
        return null_status;
    }
    if (is_null) {
        out.kind = LU_BLUEPRINT_PIN_REF_NULL;
        return {};
    }
    std::int32_t owning_node = 0;
    const std::uint64_t owning_offset = reader.position();
    const Status owning_status = read_i32_field(reader, "OwningNode", owning_node);
    if (!owning_status) {
        return owning_status;
    }
    const Status index_status =
        validate_package_ref(package, owning_node, "OwningNode", owning_offset);
    if (!index_status) {
        return index_status;
    }
    Guid guid;
    const Status guid_status = read_guid_field(reader, "PinGuid", guid);
    if (!guid_status) {
        return guid_status;
    }
    out.kind = LU_BLUEPRINT_PIN_REF_RECORD;
    out.owning_node = owning_node;
    out.pin_id = guid;
    return {};
}

} // namespace

ValueResult<BlueprintFormat> parse_blueprint_format(const lu_blueprint_format& format) {
    const std::uint32_t minimum_size = static_cast<std::uint32_t>(sizeof(lu_blueprint_format));
    if (format.struct_size != 0U && format.struct_size < minimum_size) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "lu_blueprint_format struct_size is smaller than the structure", GBlueprintSection));
    }
    if (format.swapped > 1U) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "lu_blueprint_format swapped must be 0 or 1", GBlueprintSection));
    }
    BlueprintFormat result;
    result.swapped = format.swapped != 0U;
    result.file_version_ue4 = format.file_version_ue4;
    result.blueprints_object_version = format.blueprints_object_version;
    result.framework_object_version = format.framework_object_version;
    result.release_object_version = format.release_object_version;
    result.ue5_main_stream_version = format.ue5_main_stream_version;
    result.ue5_release_stream_version = format.ue5_release_stream_version;
    return result;
}

ValueResult<DecodedBlueprintPinType>
decode_blueprint_pin_type(const Package& package, std::span<const std::uint8_t> data,
                          const BlueprintFormat& format, std::size_t& out_consumed) {
    if (format.file_version_ue4 < kMinSupportedUe4Version) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "FEdGraphPinType serialization before UE4 324 is unsupported", GBlueprintSection));
    }

    BinaryReader reader(data, format.swapped);
    DecodedBlueprintPinType result;
    const bool use_fname = format.framework_object_version >= kPinsStoreFNameFrameworkVersion;
    result.pin_category_is_fname = use_fname;

    ValueResult<std::string> category =
        decode_pin_name_text(reader, package, use_fname, "PinCategory");
    if (!category) {
        return std::unexpected(category.error());
    }
    result.pin_category = std::move(*category);

    ValueResult<std::string> sub_category =
        decode_pin_name_text(reader, package, use_fname, "PinSubCategory");
    if (!sub_category) {
        return std::unexpected(sub_category.error());
    }
    result.pin_sub_category = std::move(*sub_category);

    std::int32_t object_ref = 0;
    const std::uint64_t object_offset = reader.position();
    const Status object_status = read_i32_field(reader, "PinSubCategoryObject", object_ref);
    if (!object_status) {
        return std::unexpected(object_status.error());
    }
    const Status object_index_status =
        validate_package_ref(package, object_ref, "PinSubCategoryObject", object_offset);
    if (!object_index_status) {
        return std::unexpected(object_index_status.error());
    }
    result.pin_sub_category_object = object_ref;
    result.has_pin_sub_category_object = object_ref != 0;

    if (format.framework_object_version >= kPinContainerTypeFrameworkVersion) {
        std::uint8_t container_type = 0;
        const Status container_status =
            read_u8_field(reader, "ContainerType", container_type);
        if (!container_status) {
            return std::unexpected(container_status.error());
        }
        if (container_type > kContainerMap) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_property,
                "ContainerType " + std::to_string(container_type) + " is not 0..3",
                GBlueprintSection, reader.position() - 1U));
        }
        result.container_type = container_type;
        if (container_type == kContainerMap) {
            ValueResult<DecodedBlueprintTerminalType> terminal =
                decode_terminal_type(reader, package, format);
            if (!terminal) {
                return std::unexpected(terminal.error());
            }
            result.terminal = std::move(*terminal);
            result.has_terminal_type = true;
        }
    } else {
        const Status legacy_status = decode_legacy_container(reader, package, format, result);
        if (!legacy_status) {
            return std::unexpected(legacy_status.error());
        }
    }

    bool flag = false;
    const Status reference_status = read_bool_field(reader, "bIsReference", flag);
    if (!reference_status) {
        return std::unexpected(reference_status.error());
    }
    result.is_reference = flag;

    const Status weak_status = read_bool_field(reader, "bIsWeakPointer", flag);
    if (!weak_status) {
        return std::unexpected(weak_status.error());
    }
    result.is_weak_pointer = flag;

    if (format.file_version_ue4 >= kMemberReferenceUe4Version) {
        std::int32_t parent_ref = 0;
        const std::uint64_t parent_offset = reader.position();
        const Status parent_status = read_i32_field(reader, "MemberParent", parent_ref);
        if (!parent_status) {
            return std::unexpected(parent_status.error());
        }
        const Status parent_index_status =
            validate_package_ref(package, parent_ref, "MemberParent", parent_offset);
        if (!parent_index_status) {
            return std::unexpected(parent_index_status.error());
        }
        ValueResult<NameRef> member_name =
            decode_validated_name_ref(reader, package, "MemberName");
        if (!member_name) {
            return std::unexpected(member_name.error());
        }
        Guid member_guid;
        const Status guid_status = read_guid_field(reader, "MemberGuid", member_guid);
        if (!guid_status) {
            return std::unexpected(guid_status.error());
        }
        result.has_member_reference = true;
        result.member_parent_ref = parent_ref;
        result.member_name = *member_name;
        result.member_guid = member_guid;
    }

    if (format.file_version_ue4 >= kSerializePinTypeConstUe4Version) {
        const Status const_status = read_bool_field(reader, "bIsConst", flag);
        if (!const_status) {
            return std::unexpected(const_status.error());
        }
        result.is_const = flag;
    }

    if (format.release_object_version >= kPinTypeUObjectWrapperReleaseVersion) {
        const Status wrapper_status = read_bool_field(reader, "bIsUObjectWrapper", flag);
        if (!wrapper_status) {
            return std::unexpected(wrapper_status.error());
        }
        result.is_uobject_wrapper = flag;
    }

    if (format.ue5_release_stream_version >= kSinglePrecisionUe5ReleaseVersion) {
        const Status precision_status =
            read_bool_field(reader, "bSerializeAsSinglePrecisionFloat", flag);
        if (!precision_status) {
            return std::unexpected(precision_status.error());
        }
        result.is_single_precision = flag;
    }

    out_consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<DecodedBlueprintPinRef>
decode_blueprint_pin_ref(const Package& package, std::span<const std::uint8_t> data,
                         const BlueprintFormat& format, std::size_t& out_consumed) {
    BinaryReader reader(data, format.swapped);
    DecodedBlueprintPinRef result;
    const Status status = decode_pin_ref_entry(reader, package, result);
    if (!status) {
        return std::unexpected(status.error());
    }
    out_consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<DecodedBlueprintPinRefList>
decode_blueprint_pin_ref_array(const Package& package, std::span<const std::uint8_t> data,
                               const BlueprintFormat& format, std::size_t& out_consumed) {
    BinaryReader reader(data, format.swapped);
    std::int32_t count = 0;
    const Status count_status = read_i32_field(reader, "PinRefCount", count);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Pin reference array count is negative",
                                          GBlueprintSection));
    }
    const std::uint64_t count64 = static_cast<std::uint64_t>(count);
    if (count64 > kMaxPinRefEntries) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Pin reference array count " + std::to_string(count) + " exceeds the 65536-entry cap",
            GBlueprintSection));
    }
    if (count64 > reader.remaining() / kMinPinRefEntryBytes) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_property,
            "Pin reference array count " + std::to_string(count) +
                " exceeds remaining input for minimum entries",
            GBlueprintSection));
    }

    DecodedBlueprintPinRefList result;
    result.entries.reserve(static_cast<std::size_t>(count64));
    for (std::int32_t index = 0; index < count; ++index) {
        DecodedBlueprintPinRef entry;
        const Status entry_status = decode_pin_ref_entry(reader, package, entry);
        if (!entry_status) {
            return std::unexpected(entry_status.error());
        }
        result.entries.push_back(entry);
    }
    out_consumed = static_cast<std::size_t>(reader.position());
    return result;
}

} // namespace libuasset
