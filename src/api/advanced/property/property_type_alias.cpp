// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/property_types.h>

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "property-type-descriptor";
constexpr std::size_t GMaxTypeNameBytes = 256U;
constexpr std::uint32_t GMaxDescriptorDepth = 32U;
constexpr std::uint32_t GMaxDescriptorNodes = 4096U;
constexpr std::uint32_t GMaxDescriptorChildren = 8U;
constexpr std::string_view GNoneName = "None";

constexpr std::uint8_t GTypeIsTag = 1U << 0;
constexpr std::uint8_t GTypeIsDescriptor = 1U << 1;
constexpr std::uint8_t GTypeIsLegacyAlias = 1U << 2;
constexpr std::uint8_t GTypeIsSchemaOnly = 1U << 3;
constexpr std::uint8_t GTypeHasValueEncoding = 1U << 4;

struct TypeEntry {
    std::string_view name;
    uasset_property_type_encoding encoding;
    const char* canonical_tag_name;
    std::uint8_t flags;
};

constexpr TypeEntry GTypes[] = {
    {"Int8Property", UASSET_PROPERTY_TYPE_ENCODING_INT8, "Int8Property",
     GTypeIsTag | GTypeHasValueEncoding},
    {"Int16Property", UASSET_PROPERTY_TYPE_ENCODING_INT16, "Int16Property",
     GTypeIsTag | GTypeHasValueEncoding},
    {"IntProperty", UASSET_PROPERTY_TYPE_ENCODING_INT32, "IntProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"Int64Property", UASSET_PROPERTY_TYPE_ENCODING_INT64, "Int64Property",
     GTypeIsTag | GTypeHasValueEncoding},
    {"UInt16Property", UASSET_PROPERTY_TYPE_ENCODING_UINT16, "UInt16Property",
     GTypeIsTag | GTypeHasValueEncoding},
    {"UInt32Property", UASSET_PROPERTY_TYPE_ENCODING_UINT32, "UInt32Property",
     GTypeIsTag | GTypeHasValueEncoding},
    {"UInt64Property", UASSET_PROPERTY_TYPE_ENCODING_UINT64, "UInt64Property",
     GTypeIsTag | GTypeHasValueEncoding},
    {"FloatProperty", UASSET_PROPERTY_TYPE_ENCODING_FLOAT, "FloatProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"DoubleProperty", UASSET_PROPERTY_TYPE_ENCODING_DOUBLE, "DoubleProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"BoolProperty", UASSET_PROPERTY_TYPE_ENCODING_BOOL, "BoolProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"ByteProperty", UASSET_PROPERTY_TYPE_ENCODING_BYTE, "ByteProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"EnumProperty", UASSET_PROPERTY_TYPE_ENCODING_ENUM, "EnumProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"NameProperty", UASSET_PROPERTY_TYPE_ENCODING_NAME, "NameProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"StrProperty", UASSET_PROPERTY_TYPE_ENCODING_STRING, "StrProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"Utf8StrProperty", UASSET_PROPERTY_TYPE_ENCODING_UTF8_STRING, "Utf8StrProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"AnsiStrProperty", UASSET_PROPERTY_TYPE_ENCODING_ANSI_STRING, "AnsiStrProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"TextProperty", UASSET_PROPERTY_TYPE_ENCODING_TEXT, "TextProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"ObjectProperty", UASSET_PROPERTY_TYPE_ENCODING_OBJECT_REFERENCE, "ObjectProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"WeakObjectProperty", UASSET_PROPERTY_TYPE_ENCODING_WEAK_OBJECT_REFERENCE,
     "WeakObjectProperty", GTypeIsTag | GTypeHasValueEncoding},
    {"LazyObjectProperty", UASSET_PROPERTY_TYPE_ENCODING_LAZY_OBJECT_REFERENCE,
     "LazyObjectProperty", GTypeIsTag | GTypeHasValueEncoding},
    {"InterfaceProperty", UASSET_PROPERTY_TYPE_ENCODING_INTERFACE_REFERENCE, "InterfaceProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"SoftObjectProperty", UASSET_PROPERTY_TYPE_ENCODING_SOFT_OBJECT_REFERENCE,
     "SoftObjectProperty", GTypeIsTag | GTypeHasValueEncoding},
    {"DelegateProperty", UASSET_PROPERTY_TYPE_ENCODING_DELEGATE, "DelegateProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"MulticastInlineDelegateProperty", UASSET_PROPERTY_TYPE_ENCODING_MULTICAST_INLINE_DELEGATE,
     "MulticastInlineDelegateProperty", GTypeIsTag | GTypeHasValueEncoding},
    {"MulticastSparseDelegateProperty", UASSET_PROPERTY_TYPE_ENCODING_MULTICAST_SPARSE_DELEGATE,
     "MulticastSparseDelegateProperty", GTypeIsTag | GTypeHasValueEncoding},
    {"FieldPathProperty", UASSET_PROPERTY_TYPE_ENCODING_FIELD_PATH, "FieldPathProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"StructProperty", UASSET_PROPERTY_TYPE_ENCODING_STRUCT, "StructProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"ArrayProperty", UASSET_PROPERTY_TYPE_ENCODING_ARRAY, "ArrayProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"SetProperty", UASSET_PROPERTY_TYPE_ENCODING_SET, "SetProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"MapProperty", UASSET_PROPERTY_TYPE_ENCODING_MAP, "MapProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"OptionalProperty", UASSET_PROPERTY_TYPE_ENCODING_OPTIONAL, "OptionalProperty",
     GTypeIsTag | GTypeHasValueEncoding},
    {"ClassProperty", UASSET_PROPERTY_TYPE_ENCODING_CLASS_REFERENCE, "ObjectProperty",
     GTypeIsDescriptor | GTypeHasValueEncoding},
    {"SoftClassProperty", UASSET_PROPERTY_TYPE_ENCODING_SOFT_CLASS_REFERENCE, "SoftObjectProperty",
     GTypeIsDescriptor | GTypeHasValueEncoding},
    {"AssetObjectProperty", UASSET_PROPERTY_TYPE_ENCODING_SOFT_OBJECT_REFERENCE,
     "SoftObjectProperty", GTypeIsLegacyAlias | GTypeHasValueEncoding},
    {"OptionProperty", UASSET_PROPERTY_TYPE_ENCODING_OPTIONAL, "OptionalProperty",
     GTypeIsLegacyAlias | GTypeIsSchemaOnly},
    {"VerseClassProperty", UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN, nullptr,
     GTypeIsDescriptor | GTypeIsSchemaOnly},
    {"VerseStringProperty", UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN, nullptr,
     GTypeIsDescriptor | GTypeIsSchemaOnly},
    {"VerseDynamicProperty", UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN, nullptr,
     GTypeIsDescriptor | GTypeIsSchemaOnly},
    {"VCellProperty", UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN, nullptr,
     GTypeIsDescriptor | GTypeIsSchemaOnly},
    {"VValueProperty", UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN, nullptr,
     GTypeIsDescriptor | GTypeIsSchemaOnly},
    {"VRestValueProperty", UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN, nullptr,
     GTypeIsDescriptor | GTypeIsSchemaOnly}};

const TypeEntry* find_type(std::string_view name) noexcept {
    for (const TypeEntry& entry : GTypes) {
        if (entry.name == name) {
            return &entry;
        }
    }
    return nullptr;
}

bool bounded_name(const char* text, std::string_view& out) noexcept {
    if (text == nullptr) {
        return false;
    }
    for (std::size_t index = 0U; index <= GMaxTypeNameBytes; ++index) {
        if (text[index] == '\0') {
            if (index == 0U) {
                return false;
            }
            out = std::string_view(text, index);
            return true;
        }
    }
    return false;
}

struct ValidationState {
    std::uint32_t node_count = 0U;
    std::uint32_t max_depth = 0U;
    bool uses_alias = false;
    bool uses_schema_only = false;
    bool all_value_encodings_documented = true;
};

Status invalid_descriptor(const char* message) {
    return std::unexpected(make_error(ErrorCategory::invalid_argument, message, GSection));
}

Status validate_base(const uasset_value_type_desc* descriptor, std::uint32_t depth,
                     ValidationState& state, std::string_view& name_out) {
    if (descriptor == nullptr) {
        return invalid_descriptor("Property type descriptor is NULL");
    }
    if (descriptor->struct_size != 0U && descriptor->struct_size < sizeof(uasset_value_type_desc)) {
        return invalid_descriptor("uasset_value_type_desc.struct_size is too small");
    }
    if (depth > GMaxDescriptorDepth) {
        return invalid_descriptor("Property type descriptor is too deep");
    }
    if (state.node_count >= GMaxDescriptorNodes) {
        return invalid_descriptor("Property type descriptor has too many nodes");
    }
    if (!bounded_name(descriptor->type_name, name_out)) {
        return invalid_descriptor("Property type name is invalid or too long");
    }
    if (descriptor->child_count > GMaxDescriptorChildren) {
        return invalid_descriptor("Property type descriptor has too many children");
    }
    if (descriptor->child_count != 0U && descriptor->children == nullptr) {
        return invalid_descriptor("Property type descriptor children are NULL");
    }
    ++state.node_count;
    if (depth > state.max_depth) {
        state.max_depth = depth;
    }
    return {};
}

Status validate_opaque_node(const uasset_value_type_desc* descriptor, std::uint32_t depth,
                            ValidationState& state) {
    std::string_view name;
    const Status base = validate_base(descriptor, depth, state, name);
    if (!base) {
        return base;
    }
    for (std::uint32_t index = 0U; index < descriptor->child_count; ++index) {
        const Status child = validate_opaque_node(&descriptor->children[index], depth + 1U, state);
        if (!child) {
            return child;
        }
    }
    return {};
}

Status validate_enum_path_node(const uasset_value_type_desc* descriptor, std::uint32_t depth,
                               ValidationState& state) {
    std::string_view name;
    const Status base = validate_base(descriptor, depth, state, name);
    if (!base) {
        return base;
    }
    if (name == GNoneName) {
        return invalid_descriptor("Enum type path must not be None");
    }
    for (std::uint32_t index = 0U; index < descriptor->child_count; ++index) {
        const Status child = validate_opaque_node(&descriptor->children[index], depth + 1U, state);
        if (!child) {
            return child;
        }
    }
    return {};
}

bool is_integral_encoding(uasset_property_type_encoding encoding) noexcept {
    return encoding == UASSET_PROPERTY_TYPE_ENCODING_INT8 ||
           encoding == UASSET_PROPERTY_TYPE_ENCODING_INT16 ||
           encoding == UASSET_PROPERTY_TYPE_ENCODING_INT32 ||
           encoding == UASSET_PROPERTY_TYPE_ENCODING_INT64 ||
           encoding == UASSET_PROPERTY_TYPE_ENCODING_UINT16 ||
           encoding == UASSET_PROPERTY_TYPE_ENCODING_UINT32 ||
           encoding == UASSET_PROPERTY_TYPE_ENCODING_UINT64 ||
           encoding == UASSET_PROPERTY_TYPE_ENCODING_BYTE;
}

Status validate_property_node(const uasset_value_type_desc* descriptor, std::uint32_t depth,
                              ValidationState& state, uasset_property_type_encoding& encoding_out,
                              bool& byte_backed_enum_out) {
    std::string_view name;
    const Status base = validate_base(descriptor, depth, state, name);
    if (!base) {
        return base;
    }
    byte_backed_enum_out = false;
    const TypeEntry* entry = find_type(name);
    if (entry == nullptr) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Property type name is not documented", GSection));
    }
    if ((entry->flags & GTypeIsDescriptor) != 0U || (entry->flags & GTypeIsLegacyAlias) != 0U) {
        state.uses_alias = true;
    }
    if ((entry->flags & GTypeIsSchemaOnly) != 0U) {
        state.uses_schema_only = true;
        state.all_value_encodings_documented = false;
    }
    if (entry->name == "OptionProperty") {
        for (std::uint32_t index = 0U; index < descriptor->child_count; ++index) {
            const Status child =
                validate_opaque_node(&descriptor->children[index], depth + 1U, state);
            if (!child) {
                return child;
            }
        }
        encoding_out = entry->encoding;
        return {};
    }
    if (entry->encoding == UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN) {
        if (entry->name == "VerseStringProperty") {
            if (descriptor->child_count > 1U) {
                return invalid_descriptor("VerseStringProperty has too many children");
            }
            for (std::uint32_t index = 0U; index < descriptor->child_count; ++index) {
                uasset_property_type_encoding child_encoding =
                    UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN;
                bool child_byte_enum = false;
                const Status child =
                    validate_property_node(&descriptor->children[index], depth + 1U, state,
                                           child_encoding, child_byte_enum);
                if (!child) {
                    return child;
                }
            }
        } else if (descriptor->child_count != 0U) {
            return invalid_descriptor("Schema-only property descriptor has children");
        }
        encoding_out = UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN;
        return {};
    }
    if (entry->name == "ByteProperty") {
        if (descriptor->child_count > 1U) {
            return invalid_descriptor("ByteProperty has too many children");
        }
        if (descriptor->child_count == 1U) {
            const Status child =
                validate_enum_path_node(&descriptor->children[0], depth + 1U, state);
            if (!child) {
                return child;
            }
            byte_backed_enum_out = true;
            encoding_out = UASSET_PROPERTY_TYPE_ENCODING_BYTE_ENUM;
        } else {
            encoding_out = UASSET_PROPERTY_TYPE_ENCODING_BYTE;
        }
        return {};
    }
    if (entry->name == "EnumProperty") {
        if (descriptor->legacy != 0U) {
            if (descriptor->child_count > 2U) {
                return invalid_descriptor("Legacy EnumProperty has too many children");
            }
            if (descriptor->child_count >= 1U) {
                const Status path =
                    validate_opaque_node(&descriptor->children[0], depth + 1U, state);
                if (!path) {
                    return path;
                }
            }
            if (descriptor->child_count == 2U) {
                uasset_property_type_encoding underlying = UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN;
                bool underlying_byte_enum = false;
                const Status child = validate_property_node(
                    &descriptor->children[1], depth + 1U, state, underlying, underlying_byte_enum);
                if (!child) {
                    return child;
                }
                if (!is_integral_encoding(underlying) ||
                    underlying == UASSET_PROPERTY_TYPE_ENCODING_BYTE_ENUM) {
                    return invalid_descriptor(
                        "EnumProperty underlying type is not an integral property type");
                }
            }
        } else {
            if (descriptor->child_count != 2U) {
                return invalid_descriptor(
                    "EnumProperty must have enum path and underlying children");
            }
            const Status path =
                validate_enum_path_node(&descriptor->children[0], depth + 1U, state);
            if (!path) {
                return path;
            }
            uasset_property_type_encoding underlying = UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN;
            bool underlying_byte_enum = false;
            const Status child = validate_property_node(&descriptor->children[1], depth + 1U, state,
                                                        underlying, underlying_byte_enum);
            if (!child) {
                return child;
            }
            if (!is_integral_encoding(underlying) ||
                underlying == UASSET_PROPERTY_TYPE_ENCODING_BYTE_ENUM) {
                return invalid_descriptor(
                    "EnumProperty underlying type is not an integral property type");
            }
        }
        encoding_out = UASSET_PROPERTY_TYPE_ENCODING_ENUM;
        return {};
    }
    if (entry->name == "ArrayProperty" || entry->name == "SetProperty" ||
        entry->name == "OptionalProperty") {
        if (descriptor->child_count != 1U) {
            return invalid_descriptor("Container property type must have one child type");
        }
        uasset_property_type_encoding child_encoding = UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN;
        bool child_byte_enum = false;
        const Status child = validate_property_node(&descriptor->children[0], depth + 1U, state,
                                                    child_encoding, child_byte_enum);
        if (!child) {
            return child;
        }
        encoding_out = entry->encoding;
        return {};
    }
    if (entry->name == "MapProperty") {
        if (descriptor->child_count != 2U) {
            return invalid_descriptor("MapProperty must have key and value child types");
        }
        for (std::uint32_t index = 0U; index < 2U; ++index) {
            uasset_property_type_encoding child_encoding = UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN;
            bool child_byte_enum = false;
            const Status child = validate_property_node(&descriptor->children[index], depth + 1U,
                                                        state, child_encoding, child_byte_enum);
            if (!child) {
                return child;
            }
        }
        encoding_out = UASSET_PROPERTY_TYPE_ENCODING_MAP;
        return {};
    }
    if (entry->name == "StructProperty") {
        if (descriptor->child_count == 0U || descriptor->child_count > 2U) {
            return invalid_descriptor("StructProperty must have one or two identity children");
        }
        const Status struct_child =
            validate_opaque_node(&descriptor->children[0], depth + 1U, state);
        if (!struct_child) {
            return struct_child;
        }
        if (descriptor->child_count == 2U) {
            const Status guid_child =
                validate_opaque_node(&descriptor->children[1], depth + 1U, state);
            if (!guid_child) {
                return guid_child;
            }
        }
        encoding_out = UASSET_PROPERTY_TYPE_ENCODING_STRUCT;
        return {};
    }
    if (descriptor->child_count != 0U) {
        return invalid_descriptor("Leaf property type must not have child types");
    }
    encoding_out = entry->encoding;
    return {};
}
} // namespace

uasset_status uasset_property_type_classify_name(const char* type_name,
                                                 uasset_property_type_name_info* out,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Output is required",
                                    GSection);
            }
            std::string_view name;
            if (!bounded_name(type_name, name)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Property type name is invalid or too long", GSection);
            }
            uasset_property_type_name_info result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            const TypeEntry* entry = find_type(name);
            if (entry != nullptr) {
                result.encoding = static_cast<std::uint32_t>(entry->encoding);
                result.canonical_tag_name = entry->canonical_tag_name;
                result.is_tag_type_name = (entry->flags & GTypeIsTag) != 0U ? 1U : 0U;
                result.is_descriptor_name = (entry->flags & GTypeIsDescriptor) != 0U ? 1U : 0U;
                result.is_legacy_alias = (entry->flags & GTypeIsLegacyAlias) != 0U ? 1U : 0U;
                result.has_documented_value_encoding =
                    (entry->flags & GTypeHasValueEncoding) != 0U ? 1U : 0U;
                result.is_schema_only = (entry->flags & GTypeIsSchemaOnly) != 0U ? 1U : 0U;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected property type classification failure");
}

uasset_status uasset_property_type_validate_descriptor(const uasset_value_type_desc* descriptor,
                                                       uasset_property_type_descriptor_info* out,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (descriptor == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Descriptor and output are required", GSection);
            }
            ValidationState state;
            uasset_property_type_encoding root_encoding = UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN;
            bool root_byte_enum = false;
            const Status validated =
                validate_property_node(descriptor, 0U, state, root_encoding, root_byte_enum);
            if (!validated) {
                return set_error(error, validated.error());
            }
            uasset_property_type_descriptor_info result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.encoding = static_cast<std::uint32_t>(root_encoding);
            result.node_count = state.node_count;
            result.max_depth = state.max_depth;
            result.uses_alias = state.uses_alias ? 1U : 0U;
            result.uses_schema_only = state.uses_schema_only ? 1U : 0U;
            result.all_value_encodings_documented = state.all_value_encodings_documented ? 1U : 0U;
            result.root_is_byte_backed_enum = root_byte_enum ? 1U : 0U;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected property type descriptor validation failure");
}
