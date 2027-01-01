// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "blueprint/blueprint_format.h"
#include "blueprint/blueprint_wire.h"
#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"
#include "package/package.h"

namespace libuasset::blueprint_pin_layout {

/** Pre-EDGRAPHPINTYPE_SERIALIZATION layouts are not specified. */
inline constexpr std::int32_t GMinSupportedUe4Version = 324;
/** FBlueprintsObjectVersion where the optimized owning-node Pins array gate applies. */
inline constexpr std::int32_t GEdGraphPinOptimizedBlueprintsVersion = 4;
/** FBlueprintsObjectVersion where legacy bIsMap/bIsSet container flags are serialized. */
inline constexpr std::int32_t GAdvancedContainerBlueprintsVersion = 6;
/** FFrameworkObjectVersion where ContainerType became a one-byte enum. */
inline constexpr std::int32_t GPinContainerTypeFrameworkVersion = 26;
/** FFrameworkObjectVersion where pin names became FName. */
inline constexpr std::int32_t GPinsStoreFNameFrameworkVersion = 31;
/** VER_UE4_MEMBERREFERENCE_IN_PINTYPE. */
inline constexpr std::int32_t GMemberReferenceUe4Version = 355;
/** VER_UE4_SERIALIZE_PINTYPE_CONST. */
inline constexpr std::int32_t GPinConstUe4Version = 456;
/** FReleaseObjectVersion::PinTypeIncludesUObjectWrapperFlag. */
inline constexpr std::int32_t GUObjectWrapperReleaseVersion = 32;
/** FUE5ReleaseStreamObjectVersion single-precision flag gate. */
inline constexpr std::int32_t GSinglePrecisionUe5ReleaseVersion = 36;
/** FUE5MainStreamObjectVersion where EdGraphPinSourceIndex is serialized. */
inline constexpr std::int32_t GPinSourceIndexUe5MainVersion = 50;
/** FUE5ReleaseStreamObjectVersion::BlueprintPinsUseRealNumbers. */
inline constexpr std::int32_t GBlueprintPinsUseRealNumbersUe5ReleaseVersion = 29;
/** FileVersionUE4::ADDED_SOFT_OBJECT_PATH. */
inline constexpr std::int32_t GAddedSoftObjectPathUe4Version = 514;

/** Maximum number of entries accepted in one pin or pin-reference array. */
inline constexpr std::uint64_t GMaxPinEntries = 65536U;
inline constexpr std::uint64_t GMaxPinRefEntries = 65536U;
/** Minimum serialized bytes per pin array / pin reference array entry. */
inline constexpr std::uint64_t GMinPinEntryBytes = 4U;
inline constexpr std::uint64_t GMinPinRefEntryBytes = 4U;

/** EPinContainerType wire values. */
inline constexpr std::uint8_t GContainerNone = 0U;
inline constexpr std::uint8_t GContainerArray = 1U;
inline constexpr std::uint8_t GContainerSet = 2U;
inline constexpr std::uint8_t GContainerMap = 3U;

/** Pin reference kind wire values. */
inline constexpr std::uint32_t GPinRefKindNull = 0U;
inline constexpr std::uint32_t GPinRefKindRecord = 1U;

/** Persistent editor-only UEdGraphPin Flags bit masks. */
inline constexpr std::uint32_t GPersistentPinFlagMask = 0xFFU;
inline constexpr std::uint32_t GPinFlagHidden = 1U << 0U;
inline constexpr std::uint32_t GPinFlagNotConnectable = 1U << 1U;
inline constexpr std::uint32_t GPinFlagDefaultValueIsReadOnly = 1U << 2U;
inline constexpr std::uint32_t GPinFlagDefaultValueIgnored = 1U << 3U;
inline constexpr std::uint32_t GPinFlagAdvancedView = 1U << 4U;
inline constexpr std::uint32_t GPinFlagOrphanedPin = 1U << 5U;
inline constexpr std::uint32_t GPinFlagHasSnappedChild = 1U << 6U;
inline constexpr std::uint32_t GPinFlagHasSnappedParent = 1U << 7U;

/** Legacy pin category names mapped by load-time version fixups. */
inline constexpr const char* GCategoryDouble = "double";
inline constexpr const char* GCategoryFloat = "float";
inline constexpr const char* GCategoryReal = "real";
inline constexpr const char* GCategoryAsset = "asset";
inline constexpr const char* GCategoryAssetClass = "assetclass";
inline constexpr const char* GCategorySoftObject = "softobject";
inline constexpr const char* GCategorySoftClass = "softclass";

/** Pin container wire encoding selected by the Blueprint format gates. */
enum class PinContainerEncoding {
    /** Framework >= 26: one-byte EPinContainerType plus inline terminal for maps. */
    modern_enum,
    /** Framework < 26 and Blueprints >= 6: bIsMap/bIsSet/bIsArray flags. */
    legacy_flags,
    /** Framework < 26 and Blueprints < 6: bIsArray flag only. */
    legacy_array_only,
};

inline bool pin_uses_fname(const BlueprintFormat& format) noexcept {
    return format.framework_object_version >= GPinsStoreFNameFrameworkVersion;
}

inline bool pin_has_editor_only_data(const BlueprintFormat& format) noexcept {
    return format.has_editor_only_data;
}

inline bool pin_has_source_index(const BlueprintFormat& format) noexcept {
    return format.ue5_main_stream_version >= GPinSourceIndexUe5MainVersion;
}

inline bool pin_has_member_reference(const BlueprintFormat& format) noexcept {
    return format.file_version_ue4 >= GMemberReferenceUe4Version;
}

inline bool pin_has_const(const BlueprintFormat& format) noexcept {
    return format.file_version_ue4 >= GPinConstUe4Version;
}

inline bool pin_has_uobject_wrapper(const BlueprintFormat& format) noexcept {
    return format.release_object_version >= GUObjectWrapperReleaseVersion;
}

inline bool pin_has_single_precision(const BlueprintFormat& format) noexcept {
    return format.ue5_release_stream_version >= GSinglePrecisionUe5ReleaseVersion;
}

inline bool pin_has_optimized_pin_array(const BlueprintFormat& format) noexcept {
    return format.blueprints_object_version >= GEdGraphPinOptimizedBlueprintsVersion;
}

inline PinContainerEncoding pin_container_encoding(const BlueprintFormat& format) noexcept {
    if (format.framework_object_version >= GPinContainerTypeFrameworkVersion) {
        return PinContainerEncoding::modern_enum;
    }
    if (format.blueprints_object_version >= GAdvancedContainerBlueprintsVersion) {
        return PinContainerEncoding::legacy_flags;
    }
    return PinContainerEncoding::legacy_array_only;
}

/** Applies documented load-time pin category name fixups for older packages. */
inline std::string normalize_pin_category(const std::string& stored,
                                          const BlueprintFormat& format) {
    if (format.ue5_release_stream_version < GBlueprintPinsUseRealNumbersUe5ReleaseVersion) {
        if (stored == GCategoryDouble) {
            return GCategoryReal;
        }
        if (stored == GCategoryFloat) {
            return GCategoryDouble;
        }
    }
    if (format.file_version_ue4 < GAddedSoftObjectPathUe4Version) {
        if (stored == GCategoryAsset) {
            return GCategorySoftObject;
        }
        if (stored == GCategoryAssetClass) {
            return GCategorySoftClass;
        }
    }
    return stored;
}

/** Borrowed UTF-8 text bytes carried by the shared pin layout. */
struct TextInput {
    const char* data = nullptr;
    std::size_t size = 0U;
};

/** Shared decoded FText span and header fields. */
struct TextSpan {
    std::uint64_t offset = 0U;
    std::uint64_t size = 0U;
    std::uint32_t flags = 0U;
    std::int8_t history = 0;
    bool present = false;
};

struct TerminalTypeWire {
    NameRef category{};
    NameRef sub_category{};
    std::int32_t sub_category_object = 0;
    std::uint8_t is_const = 0U;
    std::uint8_t is_weak_pointer = 0U;
    std::uint8_t is_uobject_wrapper = 0U;
    std::uint8_t reserved = 0U;
    std::string category_text;
    std::string category_normalized;
    std::string sub_category_text;
};

struct TerminalTypeSaveRecord {
    NameRef category{};
    NameRef sub_category{};
    std::int32_t sub_category_object = 0;
    std::uint8_t is_const = 0U;
    std::uint8_t is_weak_pointer = 0U;
    std::uint8_t is_uobject_wrapper = 0U;
    std::uint8_t reserved = 0U;
};

struct PinTypeWire {
    NameRef pin_category{};
    NameRef pin_sub_category{};
    std::int32_t pin_sub_category_object = 0;
    std::uint8_t container_type = GContainerNone;
    std::uint8_t is_reference = 0U;
    std::uint8_t is_weak_pointer = 0U;
    std::uint8_t is_const = 0U;
    std::uint8_t is_uobject_wrapper = 0U;
    std::uint8_t is_single_precision = 0U;
    std::uint8_t reserved[2] = {0U, 0U};
    bool struct_size_invalid = false;
    bool has_member_reference = false;
    std::int32_t member_parent = 0;
    NameRef member_name{};
    Guid member_guid{};
    TerminalTypeWire terminal{};
    bool category_is_fname = false;
    bool has_terminal_type = false;
    std::string category_text;
    std::string category_normalized;
    std::string sub_category_text;
};

struct PinTypeSaveRecord {
    NameRef pin_category{};
    NameRef pin_sub_category{};
    TextInput legacy_pin_category_text{};
    TextInput legacy_pin_sub_category_text{};
    std::int32_t pin_sub_category_object = 0;
    std::uint8_t container_type = GContainerNone;
    std::uint8_t is_reference = 0U;
    std::uint8_t is_weak_pointer = 0U;
    std::uint8_t is_const = 0U;
    std::uint8_t is_uobject_wrapper = 0U;
    std::uint8_t is_single_precision = 0U;
    std::uint8_t reserved[2] = {0U, 0U};
    bool struct_size_invalid = false;
    std::int32_t member_parent = 0;
    NameRef member_name{};
    Guid member_guid{};
    TerminalTypeSaveRecord terminal{};
};

struct PinRefWire {
    std::uint32_t kind = GPinRefKindNull;
    std::int32_t owning_node = 0;
    Guid pin_id{};
};

struct PinWire {
    bool struct_size_invalid = false;
    std::int32_t owning_node = 0;
    Guid pin_id{};
    NameRef pin_name{};
    std::string pin_name_text;
    bool pin_name_is_fname = false;
    TextSpan friendly_name{};
    std::span<const std::uint8_t> friendly_name_bytes;
    std::int32_t source_index = 0;
    bool has_source_index = false;
    std::string pin_tool_tip_text;
    std::uint8_t direction = 0U;
    std::uint8_t reserved[3] = {0U, 0U, 0U};
    PinTypeWire pin_type{};
    std::string default_value_text;
    std::string autogenerated_default_value_text;
    std::int32_t default_object = 0;
    bool has_default_object = false;
    TextSpan default_text_value{};
    std::span<const std::uint8_t> default_text_value_bytes;
    std::vector<PinRefWire> linked_to;
    std::vector<PinRefWire> sub_pins;
    PinRefWire parent_pin{};
    PinRefWire reference_pass_through{};
    Guid persistent_guid{};
    bool has_persistent_guid = false;
    std::uint32_t flags = 0U;
    bool has_flags = false;
};

template <typename Ref> struct PinSaveRecord {
    bool struct_size_invalid = false;
    std::int32_t owning_node = 0;
    Guid pin_id{};
    NameRef pin_name{};
    TextInput legacy_pin_name_text{};
    TextSpan friendly_name{};
    std::span<const std::uint8_t> friendly_name_bytes;
    std::int32_t source_index = 0;
    TextInput pin_tool_tip{};
    std::uint8_t direction = 0U;
    std::uint8_t reserved[3] = {0U, 0U, 0U};
    PinTypeSaveRecord pin_type{};
    TextInput default_value{};
    TextInput autogenerated_default_value{};
    std::int32_t default_object = 0;
    TextSpan default_text_value{};
    std::span<const std::uint8_t> default_text_value_bytes;
    std::span<const Ref> linked_to;
    std::span<const Ref> sub_pins;
    Ref parent_pin{};
    Ref reference_pass_through{};
    Guid persistent_guid{};
    std::uint32_t flags = 0U;
};

struct PinArrayWireEntry {
    bool is_null = false;
    std::uint8_t reserved[3] = {0U, 0U, 0U};
    bool has_pin = false;
    PinWire pin{};
};

/** Reference validation state borrowed by the archive resolver callbacks. */
struct ResolverState {
    const Package* package = nullptr;
};

inline Status validate_name_ref_callback(void* context, const NameRef& reference,
                                         std::string_view field, const char* section,
                                         std::uint64_t offset) {
    (void)section;
    (void)offset;
    const Package& package = *static_cast<const ResolverState*>(context)->package;
    const Status status = package.names.validate_reference(reference, package.limits);
    if (!status) {
        Error converted = status.error();
        converted.category = ErrorCategory::malformed_property;
        converted.section = blueprint_wire::GBlueprintSection;
        converted.message = std::string(field) + ": " + converted.message;
        return std::unexpected(converted);
    }
    return {};
}

inline Status validate_package_index_callback(void* context, std::int32_t index,
                                              std::string_view field, const char* section,
                                              std::uint64_t offset) {
    (void)section;
    const Package& package = *static_cast<const ResolverState*>(context)->package;
    const std::string field_text(field);
    return blueprint_wire::validate_package_ref(package, index, field_text.c_str(), offset);
}

/** Owns the borrowed resolver and archive context for one pin codec call. */
class CodecContext {
  public:
    explicit CodecContext(const Package& package) : state_{&package} {
        resolver_.context = &state_;
        resolver_.validate_name_ref = &validate_name_ref_callback;
        resolver_.validate_package_index = &validate_package_index_callback;
        context_.set_limits(package.limits).set_references(&resolver_);
    }
    CodecContext(const CodecContext&) = delete;
    CodecContext& operator=(const CodecContext&) = delete;

    SerializationContext& context() noexcept {
        return context_;
    }

  private:
    ResolverState state_;
    ArchiveReferenceResolver resolver_{};
    SerializationContext context_{};
};

inline Error encode_error(ErrorCategory category, std::string message) {
    return make_error(category, std::move(message), blueprint_wire::GBlueprintSection);
}

inline Error argument_error(std::string message) {
    return encode_error(ErrorCategory::invalid_argument, std::move(message));
}

inline Error adjust_offset(Error error, std::uint64_t base_offset) {
    if (base_offset != 0U && error.has_offset && error.offset >= base_offset) {
        error.offset -= base_offset;
    }
    return error;
}

template <SerializationArchive Archive>
Status transfer_i32(Archive& archive, const char* field, std::int32_t& value,
                    std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        const Status status = archive.i32(value);
        if (!status) {
            return std::unexpected(
                adjust_offset(blueprint_wire::reader_error(status.error(), field), base_offset));
        }
        return {};
    } else {
        return archive.i32(value);
    }
}

template <SerializationArchive Archive>
Status transfer_u8(Archive& archive, const char* field, std::uint8_t& value,
                   std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        const Status status = archive.u8(value);
        if (!status) {
            return std::unexpected(
                adjust_offset(blueprint_wire::reader_error(status.error(), field), base_offset));
        }
        return {};
    } else {
        return archive.u8(value);
    }
}

template <SerializationArchive Archive>
Status transfer_u32(Archive& archive, const char* field, std::uint32_t& value,
                    std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        const Status status = archive.u32(value);
        if (!status) {
            return std::unexpected(
                adjust_offset(blueprint_wire::reader_error(status.error(), field), base_offset));
        }
        return {};
    } else {
        return archive.u32(value);
    }
}

template <SerializationArchive Archive>
Status transfer_guid(Archive& archive, const char* field, Guid& value, std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        const Status status = archive.guid(value);
        if (!status) {
            return std::unexpected(
                adjust_offset(blueprint_wire::reader_error(status.error(), field), base_offset));
        }
        return {};
    } else {
        return archive.guid(value);
    }
}

template <SerializationArchive Archive>
Status transfer_bool32(Archive& archive, const char* field, bool& value,
                       std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        const Status status = archive.bool32(value);
        if (!status) {
            return std::unexpected(
                adjust_offset(blueprint_wire::reader_error(status.error(), field), base_offset));
        }
        return {};
    } else {
        return archive.bool32(value);
    }
}

template <SerializationArchive Archive>
Status transfer_bool32(Archive& archive, const char* field, std::uint8_t& value,
                       std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        bool decoded = false;
        const Status status = archive.bool32(decoded);
        if (!status) {
            return std::unexpected(
                adjust_offset(blueprint_wire::reader_error(status.error(), field), base_offset));
        }
        value = decoded ? 1U : 0U;
        return {};
    } else {
        return archive.bool32(value != 0U);
    }
}

template <SerializationArchive Archive>
Status transfer_package_ref(Archive& archive, std::int32_t& value, const char* field,
                            std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        const std::uint64_t offset = archive.position() - base_offset;
        Status status = transfer_i32(archive, field, value, base_offset);
        if (!status) {
            return status;
        }
        return archive.validate_package_index(value, field, blueprint_wire::GBlueprintSection,
                                              offset);
    } else {
        return archive.i32(value);
    }
}

template <SerializationArchive Archive>
Status transfer_name_ref(Archive& archive, const char* field, NameRef& reference,
                         std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        const Status status = archive.name_ref(reference);
        if (!status) {
            return std::unexpected(
                adjust_offset(blueprint_wire::reader_error(status.error(), field), base_offset));
        }
        return archive.validate_name_ref(reference, field, blueprint_wire::GBlueprintSection);
    } else {
        return archive.name_ref(reference);
    }
}

inline Status load_fstring(LoadArchive& archive, const char* field, std::uint64_t base_offset,
                           std::string& out) {
    FString value;
    const Status status = archive.fstring(value);
    if (!status) {
        return std::unexpected(
            adjust_offset(blueprint_wire::reader_error(status.error(), field), base_offset));
    }
    out = value.to_utf8();
    return {};
}

inline Status save_fstring(SaveArchive& archive, TextInput text, const char* field) {
    if (text.size > 0U && text.data == nullptr) {
        return std::unexpected(argument_error("Missing string bytes"));
    }
    const std::string_view view =
        text.data == nullptr ? std::string_view() : std::string_view(text.data, text.size);
    const ValueResult<FString> parsed = FString::from_utf8(view);
    if (!parsed) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            std::string(field) + ": " + parsed.error().message));
    }
    const Status status = archive.fstring(*parsed);
    if (!status) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            std::string(field) + ": " + status.error().message));
    }
    return {};
}

inline Status load_name(LoadArchive& archive, const Package& package, bool use_fname,
                        const char* field, std::uint64_t base_offset, NameRef& out_ref,
                        std::string& out_text) {
    if (!use_fname) {
        return load_fstring(archive, field, base_offset, out_text);
    }
    NameRef reference;
    const Status read_status = archive.name_ref(reference);
    if (!read_status) {
        return std::unexpected(
            adjust_offset(blueprint_wire::reader_error(read_status.error(), field), base_offset));
    }
    const Status validation =
        archive.validate_name_ref(reference, field, blueprint_wire::GBlueprintSection);
    if (!validation) {
        return std::unexpected(validation.error());
    }
    const ValueResult<std::string> resolved = package.names.resolve_utf8(reference);
    if (!resolved) {
        Error converted = resolved.error();
        converted.category = ErrorCategory::malformed_property;
        converted.section = blueprint_wire::GBlueprintSection;
        converted.message = std::string(field) + ": " + converted.message;
        return std::unexpected(converted);
    }
    out_ref = reference;
    out_text = *resolved;
    return {};
}

inline Status require_name(const Package& package, const NameRef& reference, const char* field) {
    const Status status = package.names.validate_reference(reference, package.limits);
    if (!status) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + ": " + status.error().message,
                                          blueprint_wire::GBlueprintSection));
    }
    return {};
}

inline Status require_package_ref(const Package& package, std::int32_t index, const char* field) {
    return blueprint_wire::validate_package_ref(package, index, field, 0U);
}

inline Status save_name_choice(SaveArchive& archive, const Package& package,
                               const NameRef& reference, TextInput legacy, bool use_fname,
                               const char* field) {
    if (use_fname) {
        const Status status = require_name(package, reference, field);
        if (!status) {
            return status;
        }
        return archive.name_ref(reference);
    }
    if (legacy.data != nullptr || legacy.size != 0U) {
        return save_fstring(archive, legacy, field);
    }
    const Status validation = require_name(package, reference, field);
    if (!validation) {
        return validation;
    }
    const ValueResult<std::string> resolved = package.names.resolve_utf8(reference);
    if (!resolved) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            std::string(field) + ": " + resolved.error().message));
    }
    const TextInput text{resolved->data(), resolved->size()};
    return save_fstring(archive, text, field);
}

/** Loads and validates one FText record span; defined in blueprint_pin_decode.cpp. */
Status load_ftext_field(LoadArchive& archive, const Package& package, const char* field,
                        std::uint64_t base_offset, TextSpan& out);

/** Validates one complete FText record; defined in blueprint_pin_encode.cpp. */
Status validate_ftext_field(const Package& package, std::span<const std::uint8_t> bytes,
                            bool swapped, const char* field);

template <SerializationArchive Archive, typename Record>
Status transfer_pin_name_field(Archive& archive, const Package& package, bool use_fname,
                               Record& record, std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        record.pin_name_is_fname = use_fname;
        return load_name(archive, package, use_fname, "PinName", base_offset, record.pin_name,
                         record.pin_name_text);
    } else {
        return save_name_choice(archive, package, record.pin_name, record.legacy_pin_name_text,
                                use_fname, "PinName");
    }
}

template <SerializationArchive Archive, typename Record>
Status transfer_pin_tool_tip(Archive& archive, Record& record, std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        return load_fstring(archive, "PinToolTip", base_offset, record.pin_tool_tip_text);
    } else {
        return save_fstring(archive, record.pin_tool_tip, "PinToolTip");
    }
}

template <SerializationArchive Archive, typename Record>
Status transfer_pin_default_value(Archive& archive, Record& record, std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        return load_fstring(archive, "DefaultValue", base_offset, record.default_value_text);
    } else {
        return save_fstring(archive, record.default_value, "DefaultValue");
    }
}

template <SerializationArchive Archive, typename Record>
Status transfer_pin_autogenerated_value(Archive& archive, Record& record,
                                        std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        return load_fstring(archive, "AutogeneratedDefaultValue", base_offset,
                            record.autogenerated_default_value_text);
    } else {
        return save_fstring(archive, record.autogenerated_default_value,
                            "AutogeneratedDefaultValue");
    }
}

template <typename Record>
Status validate_terminal(const Package& package, const BlueprintFormat& format,
                         const Record& terminal) {
    Status status;
    if (pin_uses_fname(format)) {
        status = require_name(package, terminal.category, "TerminalCategory");
        if (!status) {
            return status;
        }
        status = require_name(package, terminal.sub_category, "TerminalSubCategory");
        if (!status) {
            return status;
        }
    }
    status =
        require_package_ref(package, terminal.sub_category_object, "TerminalSubCategoryObject");
    if (!status) {
        return status;
    }
    if (terminal.is_const > 1U || terminal.is_weak_pointer > 1U ||
        terminal.is_uobject_wrapper > 1U) {
        return std::unexpected(argument_error("Terminal booleans must be 0 or 1"));
    }
    if (terminal.reserved != 0U) {
        return std::unexpected(argument_error("Terminal reserved padding must be zero"));
    }
    if (terminal.is_uobject_wrapper != 0U && !pin_has_uobject_wrapper(format)) {
        return std::unexpected(
            argument_error("bTerminalIsUObjectWrapper is outside the selected format gate"));
    }
    return {};
}

template <SerializationArchive Archive, typename Record>
Status transfer_terminal(Archive& archive, const Package& package, const BlueprintFormat& format,
                         Record& terminal, std::uint64_t base_offset) {
    if constexpr (!Archive::is_loading) {
        const Status validation = validate_terminal(package, format, terminal);
        if (!validation) {
            return validation;
        }
    }
    const bool use_fname = pin_uses_fname(format);
    Status status;
    if constexpr (Archive::is_loading) {
        status = load_name(archive, package, use_fname, "TerminalCategory", base_offset,
                           terminal.category, terminal.category_text);
        if (!status) {
            return status;
        }
        terminal.category_normalized = normalize_pin_category(terminal.category_text, format);
    } else {
        status = save_name_choice(archive, package, terminal.category, TextInput{}, use_fname,
                                  "TerminalCategory");
        if (!status) {
            return status;
        }
    }
    if constexpr (Archive::is_loading) {
        status = load_name(archive, package, use_fname, "TerminalSubCategory", base_offset,
                           terminal.sub_category, terminal.sub_category_text);
    } else {
        status = save_name_choice(archive, package, terminal.sub_category, TextInput{}, use_fname,
                                  "TerminalSubCategory");
    }
    if (!status) {
        return status;
    }
    status = transfer_package_ref(archive, terminal.sub_category_object,
                                  "TerminalSubCategoryObject", base_offset);
    if (!status) {
        return status;
    }
    status = transfer_bool32(archive, "bTerminalIsConst", terminal.is_const, base_offset);
    if (!status) {
        return status;
    }
    status =
        transfer_bool32(archive, "bTerminalIsWeakPointer", terminal.is_weak_pointer, base_offset);
    if (!status) {
        return status;
    }
    if (pin_has_uobject_wrapper(format)) {
        status = transfer_bool32(archive, "bTerminalIsUObjectWrapper", terminal.is_uobject_wrapper,
                                 base_offset);
    }
    return status;
}

template <typename Record>
Status validate_pin_type(const Package& package, const BlueprintFormat& format,
                         const Record& pin_type) {
    if (pin_type.struct_size_invalid) {
        return std::unexpected(argument_error("PinType descriptor struct_size is too small"));
    }
    if (format.file_version_ue4 < GMinSupportedUe4Version) {
        return std::unexpected(
            encode_error(ErrorCategory::unsupported_operation,
                         "FEdGraphPinType serialization before UE4 324 is unsupported"));
    }
    if (pin_type.reserved[0] != 0U || pin_type.reserved[1] != 0U) {
        return std::unexpected(argument_error("PinType reserved padding must be zero"));
    }
    if (pin_type.container_type > GContainerMap) {
        return std::unexpected(argument_error("ContainerType must be 0..3"));
    }
    if (pin_type.is_reference > 1U || pin_type.is_weak_pointer > 1U || pin_type.is_const > 1U ||
        pin_type.is_uobject_wrapper > 1U || pin_type.is_single_precision > 1U) {
        return std::unexpected(argument_error("PinType booleans must be 0 or 1"));
    }
    const bool use_fname = pin_uses_fname(format);
    if (use_fname) {
        Status status = require_name(package, pin_type.pin_category, "PinCategory");
        if (!status) {
            return status;
        }
        status = require_name(package, pin_type.pin_sub_category, "PinSubCategory");
        if (!status) {
            return status;
        }
    }
    Status status =
        require_package_ref(package, pin_type.pin_sub_category_object, "PinSubCategoryObject");
    if (!status) {
        return status;
    }
    if (pin_has_member_reference(format)) {
        status = require_package_ref(package, pin_type.member_parent, "MemberParent");
        if (!status) {
            return status;
        }
        status = require_name(package, pin_type.member_name, "MemberName");
        if (!status) {
            return status;
        }
    }
    if (!pin_has_const(format) && pin_type.is_const != 0U) {
        return std::unexpected(argument_error("bIsConst is outside the selected format gate"));
    }
    if (!pin_has_uobject_wrapper(format) && pin_type.is_uobject_wrapper != 0U) {
        return std::unexpected(
            argument_error("bIsUObjectWrapper is outside the selected format gate"));
    }
    if (!pin_has_single_precision(format) && pin_type.is_single_precision != 0U) {
        return std::unexpected(
            argument_error("bSerializeAsSinglePrecisionFloat is outside the selected format gate"));
    }
    if (pin_type.container_type == GContainerMap) {
        status = validate_terminal(package, format, pin_type.terminal);
        if (!status) {
            return status;
        }
    }
    if (pin_container_encoding(format) == PinContainerEncoding::legacy_array_only &&
        pin_type.container_type != GContainerNone && pin_type.container_type != GContainerArray) {
        return std::unexpected(argument_error(
            "Pre-AdvancedContainerSupport formats cannot encode Set/Map container types"));
    }
    return {};
}

template <SerializationArchive Archive, typename Record>
Status transfer_pin_type(Archive& archive, const Package& package, const BlueprintFormat& format,
                         Record& pin_type, std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        if (format.file_version_ue4 < GMinSupportedUe4Version) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "FEdGraphPinType serialization before UE4 324 is unsupported",
                           blueprint_wire::GBlueprintSection));
        }
    } else {
        const Status validation = validate_pin_type(package, format, pin_type);
        if (!validation) {
            return validation;
        }
    }
    const bool use_fname = pin_uses_fname(format);
    Status status;
    if constexpr (Archive::is_loading) {
        pin_type.category_is_fname = use_fname;
        status = load_name(archive, package, use_fname, "PinCategory", base_offset,
                           pin_type.pin_category, pin_type.category_text);
        if (!status) {
            return status;
        }
        pin_type.category_normalized = normalize_pin_category(pin_type.category_text, format);
    } else {
        status = save_name_choice(archive, package, pin_type.pin_category,
                                  pin_type.legacy_pin_category_text, use_fname, "PinCategory");
        if (!status) {
            return status;
        }
    }
    if constexpr (Archive::is_loading) {
        status = load_name(archive, package, use_fname, "PinSubCategory", base_offset,
                           pin_type.pin_sub_category, pin_type.sub_category_text);
    } else {
        status =
            save_name_choice(archive, package, pin_type.pin_sub_category,
                             pin_type.legacy_pin_sub_category_text, use_fname, "PinSubCategory");
    }
    if (!status) {
        return status;
    }
    status = transfer_package_ref(archive, pin_type.pin_sub_category_object, "PinSubCategoryObject",
                                  base_offset);
    if (!status) {
        return status;
    }
    const PinContainerEncoding encoding = pin_container_encoding(format);
    if (encoding == PinContainerEncoding::modern_enum) {
        status = transfer_u8(archive, "ContainerType", pin_type.container_type, base_offset);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            if (pin_type.container_type > GContainerMap) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_property,
                    "ContainerType " + std::to_string(pin_type.container_type) + " is not 0..3",
                    blueprint_wire::GBlueprintSection, archive.position() - base_offset - 1U));
            }
        }
        if (pin_type.container_type == GContainerMap) {
            status = transfer_terminal(archive, package, format, pin_type.terminal, base_offset);
            if (!status) {
                return status;
            }
            if constexpr (Archive::is_loading) {
                pin_type.has_terminal_type = true;
            }
        }
    } else if (encoding == PinContainerEncoding::legacy_flags) {
        bool is_map = false;
        bool is_set = false;
        bool is_array = false;
        if constexpr (!Archive::is_loading) {
            is_map = pin_type.container_type == GContainerMap;
            is_set = pin_type.container_type == GContainerSet;
            is_array = pin_type.container_type == GContainerArray;
        }
        status = transfer_bool32(archive, "bIsMap", is_map, base_offset);
        if (!status) {
            return status;
        }
        if (is_map) {
            status = transfer_terminal(archive, package, format, pin_type.terminal, base_offset);
            if (!status) {
                return status;
            }
            if constexpr (Archive::is_loading) {
                pin_type.has_terminal_type = true;
            }
        }
        status = transfer_bool32(archive, "bIsSet", is_set, base_offset);
        if (!status) {
            return status;
        }
        status = transfer_bool32(archive, "bIsArray", is_array, base_offset);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            if (is_map) {
                pin_type.container_type = GContainerMap;
            } else if (is_set) {
                pin_type.container_type = GContainerSet;
            } else if (is_array) {
                pin_type.container_type = GContainerArray;
            } else {
                pin_type.container_type = GContainerNone;
            }
        }
    } else {
        bool is_array = false;
        if constexpr (!Archive::is_loading) {
            is_array = pin_type.container_type == GContainerArray;
        }
        status = transfer_bool32(archive, "bIsArray", is_array, base_offset);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            pin_type.container_type = is_array ? GContainerArray : GContainerNone;
        }
    }
    status = transfer_bool32(archive, "bIsReference", pin_type.is_reference, base_offset);
    if (!status) {
        return status;
    }
    status = transfer_bool32(archive, "bIsWeakPointer", pin_type.is_weak_pointer, base_offset);
    if (!status) {
        return status;
    }
    if (pin_has_member_reference(format)) {
        status = transfer_package_ref(archive, pin_type.member_parent, "MemberParent", base_offset);
        if (!status) {
            return status;
        }
        status = transfer_name_ref(archive, "MemberName", pin_type.member_name, base_offset);
        if (!status) {
            return status;
        }
        status = transfer_guid(archive, "MemberGuid", pin_type.member_guid, base_offset);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            pin_type.has_member_reference = true;
        }
    }
    if (pin_has_const(format)) {
        status = transfer_bool32(archive, "bIsConst", pin_type.is_const, base_offset);
        if (!status) {
            return status;
        }
    }
    if (pin_has_uobject_wrapper(format)) {
        status =
            transfer_bool32(archive, "bIsUObjectWrapper", pin_type.is_uobject_wrapper, base_offset);
        if (!status) {
            return status;
        }
    }
    if (pin_has_single_precision(format)) {
        status = transfer_bool32(archive, "bSerializeAsSinglePrecisionFloat",
                                 pin_type.is_single_precision, base_offset);
    }
    return status;
}

template <SerializationArchive Archive, typename Ref>
Status transfer_pin_ref(Archive& archive, const Package& package, Ref& reference,
                        const char* field_name, std::uint64_t base_offset) {
    if constexpr (Archive::is_loading) {
        bool is_null = false;
        Status status = transfer_bool32(archive, "bNullPtr", is_null, base_offset);
        if (!status) {
            return status;
        }
        if (is_null) {
            reference = PinRefWire{};
            return {};
        }
    } else {
        if (reference.kind == GPinRefKindNull) {
            return archive.bool32(true);
        }
        if (reference.kind != GPinRefKindRecord) {
            return std::unexpected(argument_error("Unknown pin reference kind"));
        }
        Status status = require_package_ref(package, reference.owning_node, field_name);
        if (!status) {
            return status;
        }
        status = archive.bool32(false);
        if (!status) {
            return status;
        }
    }
    Status status;
    if constexpr (Archive::is_loading) {
        const std::uint64_t owning_offset = archive.position() - base_offset;
        status = transfer_i32(archive, "OwningNode", reference.owning_node, base_offset);
        if (!status) {
            return status;
        }
        status = archive.validate_package_index(reference.owning_node, "OwningNode",
                                                blueprint_wire::GBlueprintSection, owning_offset);
        if (!status) {
            return status;
        }
    } else {
        status = archive.i32(reference.owning_node);
        if (!status) {
            return status;
        }
    }
    if constexpr (Archive::is_loading) {
        status = transfer_guid(archive, "PinGuid", reference.pin_id, base_offset);
        if (!status) {
            return status;
        }
        reference.kind = GPinRefKindRecord;
    } else {
        status = archive.guid(reference.pin_id);
        if (!status) {
            return status;
        }
    }
    return {};
}

template <SerializationArchive Archive, typename Entries>
Status transfer_pin_ref_list(Archive& archive, const Package& package, Entries&& entries,
                             const char* field_name, std::uint64_t base_offset) {
    std::int32_t count = 0;
    Status status;
    if constexpr (Archive::is_loading) {
        status = transfer_i32(archive, "PinRefCount", count, base_offset);
        if (!status) {
            return status;
        }
        if (count < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Pin reference array count is negative",
                                              blueprint_wire::GBlueprintSection));
        }
        const std::uint64_t count64 = static_cast<std::uint64_t>(count);
        const std::size_t max_entries = bounded_limit(effective_max_entries(package.limits),
                                                      static_cast<std::size_t>(GMaxPinRefEntries));
        if (count64 > max_entries) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::unsupported_operation,
                "Pin reference array count " + std::to_string(count) +
                    " exceeds the configured entry cap",
                blueprint_wire::GBlueprintSection, archive.position() - base_offset,
                "pin_ref_array", max_entries));
        }
        if (count64 > archive.remaining() / GMinPinRefEntryBytes) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Pin reference array count " + std::to_string(count) +
                                                  " exceeds remaining input for minimum entries",
                                              blueprint_wire::GBlueprintSection));
        }
        entries.clear();
        entries.reserve(static_cast<std::size_t>(count64));
    } else {
        if (static_cast<std::uint64_t>(entries.size()) > GMaxPinRefEntries) {
            return std::unexpected(encode_error(
                ErrorCategory::unsupported_operation,
                std::string(field_name) + ": pin reference array exceeds the 65536-entry cap"));
        }
        count = static_cast<std::int32_t>(entries.size());
        status = archive.i32(count);
        if (!status) {
            return status;
        }
    }
    for (std::int32_t index = 0; index < count; ++index) {
        if constexpr (Archive::is_loading) {
            PinRefWire entry;
            status = transfer_pin_ref(archive, package, entry, field_name, base_offset);
            if (!status) {
                return status;
            }
            entries.push_back(entry);
        } else {
            status = transfer_pin_ref(archive, package, entries[static_cast<std::size_t>(index)],
                                      field_name, base_offset);
            if (!status) {
                return status;
            }
        }
    }
    return {};
}

template <typename Record>
Status validate_pin(const Package& package, const BlueprintFormat& format, const Record& pin) {
    if (pin.struct_size_invalid) {
        return std::unexpected(argument_error("Pin descriptor struct_size is too small"));
    }
    if (format.file_version_ue4 < GMinSupportedUe4Version) {
        return std::unexpected(
            encode_error(ErrorCategory::unsupported_operation,
                         "UEdGraphPin serialization before UE4 324 is unsupported"));
    }
    if (pin.reserved[0] != 0U || pin.reserved[1] != 0U || pin.reserved[2] != 0U) {
        return std::unexpected(argument_error("Pin reserved padding must be zero"));
    }
    Status status = require_package_ref(package, pin.owning_node, "OwningNode");
    if (!status) {
        return status;
    }
    if (pin_uses_fname(format)) {
        status = require_name(package, pin.pin_name, "PinName");
        if (!status) {
            return status;
        }
    }
    const bool editor_only = pin_has_editor_only_data(format);
    if (editor_only) {
        if (pin.friendly_name_bytes.empty() || pin.friendly_name_bytes.data() == nullptr) {
            return std::unexpected(argument_error("Missing PinFriendlyName FText record"));
        }
        if (pin.flags != (pin.flags & GPersistentPinFlagMask)) {
            return std::unexpected(
                argument_error("Pin Flags contain transacting-only or unknown bits"));
        }
        status = validate_ftext_field(package, pin.friendly_name_bytes, format.swapped,
                                      "PinFriendlyName");
        if (!status) {
            return status;
        }
    } else if (pin.flags != 0U) {
        return std::unexpected(
            argument_error("Pin Flags require the format editor-only data gate"));
    }
    if (pin.default_text_value_bytes.empty() || pin.default_text_value_bytes.data() == nullptr) {
        return std::unexpected(argument_error("Missing DefaultTextValue FText record"));
    }
    status = validate_ftext_field(package, pin.default_text_value_bytes, format.swapped,
                                  "DefaultTextValue");
    if (!status) {
        return status;
    }
    status = require_package_ref(package, pin.default_object, "DefaultObject");
    return status;
}

template <SerializationArchive Archive, typename Record>
Status transfer_pin(Archive& archive, const Package& package, const BlueprintFormat& format,
                    Record& pin, std::uint64_t base_offset) {
    const bool use_fname = pin_uses_fname(format);
    if constexpr (Archive::is_loading) {
        if (format.file_version_ue4 < GMinSupportedUe4Version) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "UEdGraphPin serialization before UE4 324 is unsupported",
                           blueprint_wire::GBlueprintSection));
        }
    } else {
        const Status validation = validate_pin(package, format, pin);
        if (!validation) {
            return validation;
        }
    }
    Status status = transfer_package_ref(archive, pin.owning_node, "OwningNode", base_offset);
    if (!status) {
        return status;
    }
    status = transfer_guid(archive, "PinId", pin.pin_id, base_offset);
    if (!status) {
        return status;
    }
    status = transfer_pin_name_field(archive, package, use_fname, pin, base_offset);
    if (!status) {
        return status;
    }
    if (pin_has_editor_only_data(format)) {
        if constexpr (Archive::is_loading) {
            status = load_ftext_field(archive, package, "PinFriendlyName", base_offset,
                                      pin.friendly_name);
        } else {
            (void)package;
            status = archive.bytes(pin.friendly_name_bytes);
        }
        if (!status) {
            return status;
        }
    }
    if (pin_has_source_index(format)) {
        status = transfer_i32(archive, "SourceIndex", pin.source_index, base_offset);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            pin.has_source_index = true;
        }
    }
    status = transfer_pin_tool_tip(archive, pin, base_offset);
    if (!status) {
        return status;
    }
    status = transfer_u8(archive, "Direction", pin.direction, base_offset);
    if (!status) {
        return status;
    }
    status = transfer_pin_type(archive, package, format, pin.pin_type, base_offset);
    if (!status) {
        return status;
    }
    status = transfer_pin_default_value(archive, pin, base_offset);
    if (!status) {
        return status;
    }
    status = transfer_pin_autogenerated_value(archive, pin, base_offset);
    if (!status) {
        return status;
    }
    status = transfer_package_ref(archive, pin.default_object, "DefaultObject", base_offset);
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        pin.has_default_object = pin.default_object != 0;
    }
    if constexpr (Archive::is_loading) {
        status = load_ftext_field(archive, package, "DefaultTextValue", base_offset,
                                  pin.default_text_value);
    } else {
        (void)package;
        status = archive.bytes(pin.default_text_value_bytes);
    }
    if (!status) {
        return status;
    }
    status = transfer_pin_ref_list(archive, package, pin.linked_to, "LinkedTo", base_offset);
    if (!status) {
        return status;
    }
    status = transfer_pin_ref_list(archive, package, pin.sub_pins, "SubPins", base_offset);
    if (!status) {
        return status;
    }
    status = transfer_pin_ref(archive, package, pin.parent_pin, "ParentPin", base_offset);
    if (!status) {
        return status;
    }
    status = transfer_pin_ref(archive, package, pin.reference_pass_through,
                              "ReferencePassThroughConnection", base_offset);
    if (!status) {
        return status;
    }
    if (pin_has_editor_only_data(format)) {
        status = transfer_guid(archive, "PersistentGuid", pin.persistent_guid, base_offset);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            pin.has_persistent_guid = true;
        }
        status = transfer_u32(archive, "Flags", pin.flags, base_offset);
        if (!status) {
            return status;
        }
        if constexpr (Archive::is_loading) {
            pin.has_flags = true;
        }
    }
    return {};
}

template <SerializationArchive Archive, typename Entries, typename MakeSaveRecord,
          typename OnLoadEntry>
Status transfer_pin_array(Archive& archive, const Package& package, const BlueprintFormat& format,
                          Entries&& entries, std::uint64_t base_offset,
                          MakeSaveRecord&& make_save_record, OnLoadEntry&& on_load_entry) {
    if (!pin_has_optimized_pin_array(format)) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "UEdGraphNode Pins array before EdGraphPinOptimized is unsupported",
                       blueprint_wire::GBlueprintSection));
    }
    std::int32_t count = 0;
    Status status;
    if constexpr (Archive::is_loading) {
        status = transfer_i32(archive, "PinCount", count, base_offset);
        if (!status) {
            return status;
        }
        if (count < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Pin array count is negative",
                                              blueprint_wire::GBlueprintSection));
        }
        const std::uint64_t count64 = static_cast<std::uint64_t>(count);
        const std::size_t max_entries = bounded_limit(effective_max_entries(package.limits),
                                                      static_cast<std::size_t>(GMaxPinEntries));
        if (count64 > max_entries) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::unsupported_operation,
                "Pin array count " + std::to_string(count) + " exceeds the configured entry cap",
                blueprint_wire::GBlueprintSection, archive.position() - base_offset, "pin_array",
                max_entries));
        }
        if (count64 > archive.remaining() / GMinPinEntryBytes) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Pin array count " + std::to_string(count) +
                                                  " exceeds remaining input for minimum entries",
                                              blueprint_wire::GBlueprintSection));
        }
    } else {
        if (static_cast<std::uint64_t>(entries.size()) > GMaxPinEntries) {
            return std::unexpected(encode_error(ErrorCategory::unsupported_operation,
                                                "Pin array exceeds the 65536-entry cap"));
        }
        count = static_cast<std::int32_t>(entries.size());
        status = archive.i32(count);
        if (!status) {
            return status;
        }
    }
    for (std::int32_t index = 0; index < count; ++index) {
        if constexpr (Archive::is_loading) {
            PinArrayWireEntry entry;
            bool is_null = false;
            status = transfer_bool32(archive, "bNullPtr", is_null, base_offset);
            if (!status) {
                return status;
            }
            if (is_null) {
                entry.is_null = true;
                on_load_entry(std::move(entry));
                continue;
            }
            const std::uint64_t owning_offset = archive.position() - base_offset;
            std::int32_t owning_node = 0;
            status = transfer_i32(archive, "OwningNode", owning_node, base_offset);
            if (!status) {
                return status;
            }
            status = archive.validate_package_index(
                owning_node, "OwningNode", blueprint_wire::GBlueprintSection, owning_offset);
            if (!status) {
                return status;
            }
            Guid pin_id{};
            status = transfer_guid(archive, "PinId", pin_id, base_offset);
            if (!status) {
                return status;
            }
            const std::uint64_t body_offset = archive.position();
            PinWire body;
            status = transfer_pin(archive, package, format, body, body_offset);
            if (!status) {
                return status;
            }
            if (body.owning_node != owning_node || !(body.pin_id == pin_id)) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_property,
                               "Pin array reference header does not match its pin body",
                               blueprint_wire::GBlueprintSection, owning_offset));
            }
            entry.has_pin = true;
            entry.pin = std::move(body);
            on_load_entry(std::move(entry));
        } else {
            (void)on_load_entry;
            using SaveEntry = decltype(entries[static_cast<std::size_t>(index)]);
            SaveEntry source = entries[static_cast<std::size_t>(index)];
            if (source.reserved[0] != 0U || source.reserved[1] != 0U || source.reserved[2] != 0U) {
                return std::unexpected(
                    argument_error("Pin array entry reserved padding must be zero"));
            }
            if (source.is_null) {
                status = archive.bool32(true);
                if (!status) {
                    return status;
                }
                continue;
            }
            if (source.pin == nullptr) {
                return std::unexpected(
                    argument_error("Non-null pin array entry is missing its pin"));
            }
            status = require_package_ref(package, source.pin->owning_node, "OwningNode");
            if (!status) {
                return status;
            }
            status = archive.bool32(false);
            if (!status) {
                return status;
            }
            status = archive.i32(source.pin->owning_node);
            if (!status) {
                return status;
            }
            status = archive.guid(source.pin->pin_id);
            if (!status) {
                return status;
            }
            decltype(make_save_record(source.pin)) view = make_save_record(source.pin);
            status = transfer_pin(archive, package, format, view, base_offset);
            if (!status) {
                return status;
            }
        }
    }
    return {};
}

} // namespace libuasset::blueprint_pin_layout
