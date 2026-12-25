#include "blueprint_encode.h"

#include <cstring>
#include <string>
#include <string_view>
#include <utility>

#include "binary_io.h"
#include "blueprint_wire.h"
#include "parse_limits.h"
#include "property_values_detail.h"

namespace libuasset::blueprint_encode {
namespace {

using blueprint_wire::GBlueprintSection;

constexpr std::int32_t GMinSupportedUe4 = 324;
constexpr std::int32_t GEdGraphPinOptimizedBlueprints = 4;
constexpr std::int32_t GAdvancedContainerBlueprints = 6;
constexpr std::int32_t GPinContainerTypeFramework = 26;
constexpr std::int32_t GPinsStoreFNameFramework = 31;
constexpr std::int32_t GMemberReferenceUe4 = 355;
constexpr std::int32_t GPinConstUe4 = 456;
constexpr std::int32_t GUObjectWrapperRelease = 32;
constexpr std::int32_t GSinglePrecisionUe5Release = 36;
constexpr std::int32_t GPinSourceIndexUe5Main = 50;
constexpr std::uint64_t GMaxPinEntries = 65536U;
constexpr std::uint64_t GMaxPinRefEntries = 65536U;
constexpr std::uint8_t GContainerNone = 0;
constexpr std::uint8_t GContainerArray = 1;
constexpr std::uint8_t GContainerSet = 2;
constexpr std::uint8_t GContainerMap = 3;
constexpr std::uint32_t GPersistentPinFlagMask = 0xFFU;
constexpr std::size_t GGuidBytes = 16U;

Error encode_error(ErrorCategory category, std::string message) {
    return make_error(category, std::move(message), GBlueprintSection);
}

Error argument_error(const char* message) {
    return encode_error(ErrorCategory::invalid_argument, message);
}

Error malformed_error(const char* message) {
    return encode_error(ErrorCategory::malformed_property, message);
}

Status require_name(const Package& package, const NameRef& ref, const char* field) {
    const Status status = package.names.validate_reference(ref, package.limits);
    if (!status) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + ": " + status.error().message,
                                          GBlueprintSection));
    }
    return {};
}

Status require_ref(const Package& package, const char* field, std::int32_t raw_index) {
    return blueprint_wire::validate_package_ref(package, raw_index, field, 0U);
}

Status write_validated_name(BinaryWriter& writer, const Package& package, const NameRef& ref,
                            const char* field) {
    const Status status = require_name(package, ref, field);
    if (!status) {
        return status;
    }
    writer.write_name_ref(ref);
    return {};
}

/** Encodes an FString from explicit UTF-8 bytes; rejects invalid UTF-8. */
Status write_utf8_fstring(BinaryWriter& writer, const char* text, std::size_t size,
                          const char* field) {
    if (size > 0U && text == nullptr) {
        return std::unexpected(argument_error("Missing string bytes"));
    }
    const std::string_view view(text == nullptr ? std::string_view()
                                                : std::string_view(text, size));
    const ValueResult<FString> parsed = FString::from_utf8(view);
    if (!parsed) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            std::string(field) + ": " + parsed.error().message));
    }
    const Status status = writer.write_fstring(*parsed);
    if (!status) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            std::string(field) + ": " + status.error().message));
    }
    return {};
}

/** Resolves a legacy category text from its FName when no explicit text is given. */
Status resolve_name_text(const Package& package, const NameRef& ref, std::string& out,
                         const char* field) {
    const Status validation = require_name(package, ref, field);
    if (!validation) {
        return validation;
    }
    const ValueResult<std::string> text = package.names.resolve_utf8(ref);
    if (!text) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            std::string(field) + ": " + text.error().message));
    }
    out = *text;
    return {};
}

Status encode_name_or_legacy_text(BinaryWriter& writer, const Package& package, const NameRef& ref,
                                  const char* text, std::size_t text_size, bool use_fname,
                                  const char* field) {
    if (use_fname) {
        return write_validated_name(writer, package, ref, field);
    }
    if (text != nullptr || text_size != 0U) {
        return write_utf8_fstring(writer, text, text_size, field);
    }
    std::string resolved;
    const Status status = resolve_name_text(package, ref, resolved, field);
    if (!status) {
        return status;
    }
    return write_utf8_fstring(writer, resolved.data(), resolved.size(), field);
}

Guid guid_from_bytes(const std::uint8_t bytes[GGuidBytes]) {
    std::uint32_t words[4] = {0U, 0U, 0U, 0U};
    for (std::size_t word = 0U; word < 4U; ++word) {
        std::uint32_t value = 0U;
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            value |= static_cast<std::uint32_t>(bytes[word * 4U + byte])
                     << static_cast<std::uint32_t>(8U * byte);
        }
        words[word] = value;
    }
    return Guid{words[0], words[1], words[2], words[3]};
}

/** Writes one single pin reference into an existing writer. */
Status write_pin_ref(BinaryWriter& writer, const Package& package,
                     const lu_blueprint_pin_ref& reference, const char* field) {
    if (reference.kind == LU_BLUEPRINT_PIN_REF_NULL) {
        writer.write_bool32(true);
        return {};
    }
    if (reference.kind != LU_BLUEPRINT_PIN_REF_RECORD) {
        return std::unexpected(argument_error("Unknown pin reference kind"));
    }
    const Status name_status = require_ref(package, field, reference.owning_node);
    if (!name_status) {
        return name_status;
    }
    writer.write_bool32(false);
    writer.write_i32(reference.owning_node);
    writer.write_guid(guid_from_bytes(reference.pin_id));
    return {};
}

Status write_pin_ref_array(BinaryWriter& writer, const Package& package,
                           std::span<const lu_blueprint_pin_ref> entries, const char* field) {
    if (static_cast<std::uint64_t>(entries.size()) > GMaxPinRefEntries) {
        return std::unexpected(
            encode_error(ErrorCategory::unsupported_operation,
                         std::string(field) + ": pin reference array exceeds the 65536-entry cap"));
    }
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (const lu_blueprint_pin_ref& entry : entries) {
        const Status status = write_pin_ref(writer, package, entry, field);
        if (!status) {
            return status;
        }
    }
    return {};
}

Status validate_terminal(const Package& package, const lu_blueprint_terminal_type_desc& terminal,
                         const BlueprintFormat& format) {
    const Status category = require_name(
        package, {terminal.category.index, terminal.category.number}, "TerminalCategory");
    if (!category)
        return category;
    const Status sub =
        require_name(package, {terminal.sub_category.index, terminal.sub_category.number},
                     "TerminalSubCategory");
    if (!sub)
        return sub;
    const Status object =
        require_ref(package, "TerminalSubCategoryObject", terminal.sub_category_object);
    if (!object)
        return object;
    if (terminal.is_const > 1U || terminal.is_weak_pointer > 1U ||
        terminal.is_uobject_wrapper > 1U) {
        return std::unexpected(argument_error("Terminal booleans must be 0 or 1"));
    }
    if (terminal.reserved != 0U) {
        return std::unexpected(argument_error("Terminal reserved padding must be zero"));
    }
    if (terminal.is_uobject_wrapper != 0U &&
        format.release_object_version < GUObjectWrapperRelease) {
        return std::unexpected(
            argument_error("bTerminalIsUObjectWrapper is outside the selected format gate"));
    }
    return {};
}

void write_terminal(BinaryWriter& writer, const lu_blueprint_terminal_type_desc& terminal,
                    const BlueprintFormat& format) {
    writer.write_name_ref({terminal.category.index, terminal.category.number});
    writer.write_name_ref({terminal.sub_category.index, terminal.sub_category.number});
    writer.write_i32(terminal.sub_category_object);
    writer.write_bool32(terminal.is_const != 0U);
    writer.write_bool32(terminal.is_weak_pointer != 0U);
    if (format.release_object_version >= GUObjectWrapperRelease) {
        writer.write_bool32(terminal.is_uobject_wrapper != 0U);
    }
}

/** Validates one complete native FText record using the canonical decoder. */
Status validate_text_record(const Package& package, const std::uint8_t* data, std::size_t size,
                            bool swapped, const char* field) {
    if (data == nullptr || size == 0U) {
        return std::unexpected(argument_error("Missing FText record bytes"));
    }
    BinaryReader reader(std::span<const std::uint8_t>(data, size), swapped);
    value_detail::DecodeState state(package, package.limits);
    PropertyTypeSpec type;
    type.name = "TextProperty";
    const ValueResult<std::uint32_t> root = value_detail::decode_text_value(
        state, reader, 0U, type, LU_VALUE_NO_INDEX, LU_VALUE_ROLE_ROOT, 0U);
    if (!root) {
        return std::unexpected(encode_error(ErrorCategory::malformed_property,
                                            std::string(field) + ": " + root.error().message));
    }
    if (reader.position() != size) {
        return std::unexpected(
            encode_error(ErrorCategory::malformed_property,
                         std::string(field) + ": FText record has trailing bytes"));
    }
    return {};
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
encode_terminal_type(const Package& package, const lu_blueprint_terminal_type_desc& terminal,
                     const BlueprintFormat& format) {
    const Status status = validate_terminal(package, terminal, format);
    if (!status) {
        return std::unexpected(status.error());
    }
    BinaryWriter writer(format.swapped);
    write_terminal(writer, terminal, format);
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>> encode_pin_type(const Package& package,
                                                       const lu_blueprint_pin_type_desc& pin_type,
                                                       const BlueprintFormat& format) {
    if (pin_type.struct_size != 0U && pin_type.struct_size < sizeof(lu_blueprint_pin_type_desc)) {
        return std::unexpected(argument_error("PinType descriptor struct_size is too small"));
    }
    if (format.file_version_ue4 < GMinSupportedUe4) {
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
    const bool use_fname = format.framework_object_version >= GPinsStoreFNameFramework;
    if (use_fname) {
        const Status cat = require_name(
            package, {pin_type.pin_category.index, pin_type.pin_category.number}, "PinCategory");
        if (!cat)
            return std::unexpected(cat.error());
        const Status sub = require_name(
            package, {pin_type.pin_sub_category.index, pin_type.pin_sub_category.number},
            "PinSubCategory");
        if (!sub)
            return std::unexpected(sub.error());
    }
    const Status object_ref =
        require_ref(package, "PinSubCategoryObject", pin_type.pin_sub_category_object);
    if (!object_ref)
        return std::unexpected(object_ref.error());
    const bool has_legacy_member = format.file_version_ue4 >= GMemberReferenceUe4;
    if (has_legacy_member) {
        const Status member_ref = require_ref(package, "MemberParent", pin_type.member_parent);
        if (!member_ref)
            return std::unexpected(member_ref.error());
        const Status member_name = require_name(
            package, {pin_type.member_name.index, pin_type.member_name.number}, "MemberName");
        if (!member_name)
            return std::unexpected(member_name.error());
    }
    const bool has_const = format.file_version_ue4 >= GPinConstUe4;
    const bool has_wrapper = format.release_object_version >= GUObjectWrapperRelease;
    const bool has_precision = format.ue5_release_stream_version >= GSinglePrecisionUe5Release;
    if (!has_const && pin_type.is_const != 0U) {
        return std::unexpected(argument_error("bIsConst is outside the selected format gate"));
    }
    if (!has_wrapper && pin_type.is_uobject_wrapper != 0U) {
        return std::unexpected(
            argument_error("bIsUObjectWrapper is outside the selected format gate"));
    }
    if (!has_precision && pin_type.is_single_precision != 0U) {
        return std::unexpected(
            argument_error("bSerializeAsSinglePrecisionFloat is outside the selected format gate"));
    }
    const bool has_terminal = pin_type.container_type == GContainerMap;
    if (has_terminal) {
        const Status terminal_status = validate_terminal(package, pin_type.terminal, format);
        if (!terminal_status)
            return std::unexpected(terminal_status.error());
    }
    if (format.framework_object_version < GPinContainerTypeFramework &&
        format.blueprints_object_version < GAdvancedContainerBlueprints &&
        pin_type.container_type != GContainerNone && pin_type.container_type != GContainerArray) {
        return std::unexpected(argument_error(
            "Pre-AdvancedContainerSupport formats cannot encode Set/Map container types"));
    }

    BinaryWriter writer(format.swapped);
    const Status cat_status = encode_name_or_legacy_text(
        writer, package, {pin_type.pin_category.index, pin_type.pin_category.number},
        pin_type.pin_category_text, pin_type.pin_category_text_size, use_fname, "PinCategory");
    if (!cat_status)
        return std::unexpected(cat_status.error());
    const Status sub_status = encode_name_or_legacy_text(
        writer, package, {pin_type.pin_sub_category.index, pin_type.pin_sub_category.number},
        pin_type.pin_sub_category_text, pin_type.pin_sub_category_text_size, use_fname,
        "PinSubCategory");
    if (!sub_status)
        return std::unexpected(sub_status.error());
    writer.write_i32(pin_type.pin_sub_category_object);
    if (format.framework_object_version >= GPinContainerTypeFramework) {
        writer.write_u8(pin_type.container_type);
        if (has_terminal) {
            write_terminal(writer, pin_type.terminal, format);
        }
    } else {
        if (format.blueprints_object_version >= GAdvancedContainerBlueprints) {
            const bool is_map = pin_type.container_type == GContainerMap;
            const bool is_set = pin_type.container_type == GContainerSet;
            writer.write_bool32(is_map);
            if (is_map) {
                write_terminal(writer, pin_type.terminal, format);
            }
            writer.write_bool32(is_set);
        }
        writer.write_bool32(pin_type.container_type == GContainerArray);
    }
    writer.write_bool32(pin_type.is_reference != 0U);
    writer.write_bool32(pin_type.is_weak_pointer != 0U);
    if (has_legacy_member) {
        writer.write_i32(pin_type.member_parent);
        writer.write_name_ref({pin_type.member_name.index, pin_type.member_name.number});
        writer.write_guid(guid_from_bytes(pin_type.member_guid));
    }
    if (has_const) {
        writer.write_bool32(pin_type.is_const != 0U);
    }
    if (has_wrapper) {
        writer.write_bool32(pin_type.is_uobject_wrapper != 0U);
    }
    if (has_precision) {
        writer.write_bool32(pin_type.is_single_precision != 0U);
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>> encode_pin_ref(const Package& package,
                                                      const lu_blueprint_pin_ref& reference,
                                                      const BlueprintFormat& format) {
    BinaryWriter writer(format.swapped);
    const Status status = write_pin_ref(writer, package, reference, "PinRef");
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_pin_ref_array(const Package& package, std::span<const lu_blueprint_pin_ref> entries,
                     const BlueprintFormat& format) {
    BinaryWriter writer(format.swapped);
    const Status status = write_pin_ref_array(writer, package, entries, "PinRefArray");
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>> encode_pin(const Package& package,
                                                  const lu_blueprint_pin_desc& pin,
                                                  const BlueprintFormat& format) {
    if (pin.struct_size != 0U && pin.struct_size < sizeof(lu_blueprint_pin_desc)) {
        return std::unexpected(argument_error("Pin descriptor struct_size is too small"));
    }
    if (format.file_version_ue4 < GMinSupportedUe4) {
        return std::unexpected(
            encode_error(ErrorCategory::unsupported_operation,
                         "UEdGraphPin serialization before UE4 324 is unsupported"));
    }
    if (pin.reserved[0] != 0U || pin.reserved[1] != 0U || pin.reserved[2] != 0U) {
        return std::unexpected(argument_error("Pin reserved padding must be zero"));
    }
    const Status owning = require_ref(package, "OwningNode", pin.owning_node);
    if (!owning)
        return std::unexpected(owning.error());
    if (pin.linked_to_count > 0U && pin.linked_to == nullptr) {
        return std::unexpected(argument_error("Missing LinkedTo entries"));
    }
    if (pin.sub_pins_count > 0U && pin.sub_pins == nullptr) {
        return std::unexpected(argument_error("Missing SubPins entries"));
    }
    const bool use_fname = format.framework_object_version >= GPinsStoreFNameFramework;
    if (use_fname) {
        const Status name_status =
            require_name(package, {pin.pin_name.index, pin.pin_name.number}, "PinName");
        if (!name_status)
            return std::unexpected(name_status.error());
    }
    if (format.has_editor_only_data) {
        if (pin.friendly_name == nullptr || pin.friendly_name_size == 0U) {
            return std::unexpected(argument_error("Missing PinFriendlyName FText record"));
        }
        if (pin.flags != (pin.flags & GPersistentPinFlagMask)) {
            return std::unexpected(
                argument_error("Pin Flags contain transacting-only or unknown bits"));
        }
        const Status friendly = validate_text_record(
            package, pin.friendly_name, pin.friendly_name_size, format.swapped, "PinFriendlyName");
        if (!friendly)
            return std::unexpected(friendly.error());
    } else if (pin.flags != 0U) {
        return std::unexpected(
            argument_error("Pin Flags require the format editor-only data gate"));
    }
    if (pin.default_text_value == nullptr || pin.default_text_value_size == 0U) {
        return std::unexpected(argument_error("Missing DefaultTextValue FText record"));
    }
    const Status default_text =
        validate_text_record(package, pin.default_text_value, pin.default_text_value_size,
                             format.swapped, "DefaultTextValue");
    if (!default_text)
        return std::unexpected(default_text.error());
    const Status default_object = require_ref(package, "DefaultObject", pin.default_object);
    if (!default_object)
        return std::unexpected(default_object.error());
    const bool has_source_index = format.ue5_main_stream_version >= GPinSourceIndexUe5Main;

    BinaryWriter writer(format.swapped);
    writer.write_i32(pin.owning_node);
    writer.write_guid(guid_from_bytes(pin.pin_id));
    const Status name_status =
        encode_name_or_legacy_text(writer, package, {pin.pin_name.index, pin.pin_name.number},
                                   pin.pin_name_text, pin.pin_name_text_size, use_fname, "PinName");
    if (!name_status)
        return std::unexpected(name_status.error());
    if (format.has_editor_only_data) {
        writer.write_bytes({pin.friendly_name, pin.friendly_name_size});
    }
    if (has_source_index) {
        writer.write_i32(pin.source_index);
    }
    const Status tooltip =
        write_utf8_fstring(writer, pin.pin_tool_tip, pin.pin_tool_tip_size, "PinToolTip");
    if (!tooltip)
        return std::unexpected(tooltip.error());
    writer.write_u8(pin.direction);
    const ValueResult<std::vector<std::uint8_t>> pin_type =
        encode_pin_type(package, pin.pin_type, format);
    if (!pin_type)
        return std::unexpected(pin_type.error());
    writer.write_bytes(*pin_type);
    const Status default_value =
        write_utf8_fstring(writer, pin.default_value, pin.default_value_size, "DefaultValue");
    if (!default_value)
        return std::unexpected(default_value.error());
    const Status auto_value =
        write_utf8_fstring(writer, pin.autogenerated_default_value,
                           pin.autogenerated_default_value_size, "AutogeneratedDefaultValue");
    if (!auto_value)
        return std::unexpected(auto_value.error());
    writer.write_i32(pin.default_object);
    writer.write_bytes({pin.default_text_value, pin.default_text_value_size});
    const Status linked =
        write_pin_ref_array(writer, package, {pin.linked_to, pin.linked_to_count}, "LinkedTo");
    if (!linked)
        return std::unexpected(linked.error());
    const Status sub =
        write_pin_ref_array(writer, package, {pin.sub_pins, pin.sub_pins_count}, "SubPins");
    if (!sub)
        return std::unexpected(sub.error());
    const Status parent = write_pin_ref(writer, package, pin.parent_pin, "ParentPin");
    if (!parent)
        return std::unexpected(parent.error());
    const Status pass = write_pin_ref(writer, package, pin.reference_pass_through_connection,
                                      "ReferencePassThroughConnection");
    if (!pass)
        return std::unexpected(pass.error());
    if (format.has_editor_only_data) {
        writer.write_guid(guid_from_bytes(pin.persistent_guid));
        writer.write_u32(pin.flags);
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_pin_array(const Package& package, std::span<const lu_blueprint_pin_array_entry> entries,
                 const BlueprintFormat& format) {
    if (format.blueprints_object_version < GEdGraphPinOptimizedBlueprints) {
        return std::unexpected(
            encode_error(ErrorCategory::unsupported_operation,
                         "UEdGraphNode Pins array before EdGraphPinOptimized is unsupported"));
    }
    if (static_cast<std::uint64_t>(entries.size()) > GMaxPinEntries) {
        return std::unexpected(encode_error(ErrorCategory::unsupported_operation,
                                            "Pin array exceeds the 65536-entry cap"));
    }
    BinaryWriter writer(format.swapped);
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (const lu_blueprint_pin_array_entry& entry : entries) {
        if (entry.reserved[0] != 0U || entry.reserved[1] != 0U || entry.reserved[2] != 0U) {
            return std::unexpected(argument_error("Pin array entry reserved padding must be zero"));
        }
        if (entry.is_null != 0U) {
            writer.write_bool32(true);
            continue;
        }
        if (entry.pin == nullptr) {
            return std::unexpected(argument_error("Non-null pin array entry is missing its pin"));
        }
        const lu_blueprint_pin_desc& pin = *entry.pin;
        const Status owning = require_ref(package, "OwningNode", pin.owning_node);
        if (!owning)
            return std::unexpected(owning.error());
        writer.write_bool32(false);
        writer.write_i32(pin.owning_node);
        writer.write_guid(guid_from_bytes(pin.pin_id));
        const ValueResult<std::vector<std::uint8_t>> body = encode_pin(package, pin, format);
        if (!body)
            return std::unexpected(body.error());
        writer.write_bytes(*body);
    }
    return writer.take_bytes();
}

} // namespace libuasset::blueprint_encode
