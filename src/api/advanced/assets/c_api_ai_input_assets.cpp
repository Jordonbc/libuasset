#include <libuasset/advanced/assets/ai_input_assets.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/values.h>

/** Opaque decoded UInputAction Triggers and Modifiers reference arrays. */
struct lu_input_action {
    /** Fixed counts and presence bits. */
    lu_input_action_info info{};
    /** Stored Triggers package indices in array order. */
    std::vector<std::int32_t> triggers;
    /** Stored Modifiers package indices in array order. */
    std::vector<std::int32_t> modifiers;
};

namespace {

using libuasset::BinaryReader;
using libuasset::Package;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "ai-input-assets";
constexpr const char* GBehaviorTreeClass = "/Script/AIModule.BehaviorTree";
constexpr const char* GBlackboardDataClass = "/Script/AIModule.BlackboardData";
constexpr const char* GInputActionClass = "/Script/EnhancedInput.InputAction";
constexpr const char* GInputMappingContextClass = "/Script/EnhancedInput.InputMappingContext";
constexpr const char* GRootNodeField = "RootNode";
constexpr const char* GBlackboardAssetField = "BlackboardAsset";
constexpr const char* GParentField = "Parent";
constexpr const char* GKeysField = "Keys";
constexpr const char* GSynchronizedKeysField = "bHasSynchronizedKeys";
constexpr const char* GTriggersField = "Triggers";
constexpr const char* GModifiersField = "Modifiers";
constexpr const char* GMappingsField = "Mappings";
constexpr const char* GDefaultKeyMappingsField = "DefaultKeyMappings";
constexpr const char* GObjectPropertyType = "ObjectProperty";
constexpr const char* GArrayPropertyType = "ArrayProperty";
constexpr const char* GBoolPropertyType = "BoolProperty";
constexpr const char* GStructPropertyType = "StructProperty";
constexpr std::uint64_t GArrayCountBytes = 4U;
constexpr std::uint32_t GMaxAiInputElements = 1U << 20;

using PropertyListOwner =
    std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)>;
using PropertyValueOwner = std::unique_ptr<lu_property_value, decltype(&lu_property_value_release)>;

/** Owns a tagged-property list for the duration of one export read. */
PropertyListOwner own_property_list(lu_tagged_property_list* list) noexcept {
    return PropertyListOwner(list, &lu_tagged_property_list_release);
}

/** Owns a decoded property value for the duration of one field read. */
PropertyValueOwner own_property_value(lu_property_value* value) noexcept {
    return PropertyValueOwner(value, &lu_property_value_release);
}

/** Reports one AI/input reader error through the tagged C ABI helper. */
lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/** Resolves and checks one export class path against the expected exact class. */
lu_status require_export_class(const Package& package, std::uint32_t export_index,
                               const char* expected_class, lu_error* error) {
    if (export_index >= package.exports.entries().size()) {
        return fail(error, LU_ERROR_INVALID_ARGUMENT, "Export index is out of range");
    }
    const libuasset::ExportEntry& entry = package.exports.entries()[export_index];
    const ValueResult<std::string> class_path =
        libuasset::resolve_object_path(package, entry.class_index, {});
    if (!class_path) {
        return set_error(error, class_path.error());
    }
    if (*class_path != expected_class) {
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "Export class is not the supported AI/input asset class");
    }
    return LU_OK;
}

/** Finds one unique top-level reflected field by exact resolved name. */
lu_status find_named_field(const Package& package, const lu_tagged_property_list* list,
                           const char* wanted, bool& found, std::uint32_t& ordinal,
                           lu_tagged_property_info& out, lu_error* error) {
    found = false;
    ordinal = 0U;
    std::memset(&out, 0, sizeof(out));
    const std::uint32_t count = lu_tagged_property_list_count(list);
    for (std::uint32_t index = 0U; index < count; ++index) {
        lu_tagged_property_info candidate;
        std::memset(&candidate, 0, sizeof(candidate));
        const lu_status status = lu_tagged_property_list_get(list, index, &candidate, error);
        if (status != LU_OK) {
            return status;
        }
        const ValueResult<std::string> name =
            libuasset::resolve_name_ref(package, {candidate.name.index, candidate.name.number});
        if (!name) {
            return set_error(error, name.error());
        }
        if (*name != wanted) {
            continue;
        }
        if (found) {
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "Duplicate AI/input tagged field identity");
        }
        if (candidate.has_array_index != 0U && candidate.array_index != 0) {
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "Array-indexed AI/input tagged field is unsupported");
        }
        found = true;
        ordinal = index;
        out = candidate;
    }
    return LU_OK;
}

/** Validates that a selected field tag is a reflected property of one type. */
lu_status validate_field_tag(const Package& package, const lu_tagged_property_info& tag,
                             const char* expected_type, bool& skipped, lu_error* error) {
    skipped = false;
    if (tag.has_unknown_flags != 0U || tag.binary_or_native_serialize != 0U) {
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "Unsupported AI/input field tag flags or serialization");
    }
    const ValueResult<std::string> root_type =
        libuasset::resolve_name_ref(package, {tag.root_type.index, tag.root_type.number});
    if (!root_type) {
        return set_error(error, root_type.error());
    }
    if (*root_type != expected_type) {
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "AI/input field has an unexpected property type");
    }
    if (tag.skipped_serialize != 0U) {
        skipped = true;
        return LU_OK;
    }
    if (tag.has_value_bytes == 0U) {
        if (std::strcmp(expected_type, GBoolPropertyType) == 0) {
            return LU_OK;
        }
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "AI/input field has no serialized value bytes");
    }
    return LU_OK;
}

/** Finds one named field and validates its property type and framing. */
lu_status find_validated_field(const Package& package, const lu_tagged_property_list* list,
                               const char* wanted, const char* expected_type, bool& found,
                               bool& skipped, std::uint32_t& ordinal, lu_tagged_property_info& out,
                               lu_error* error) {
    found = false;
    skipped = false;
    const lu_status lookup = find_named_field(package, list, wanted, found, ordinal, out, error);
    if (lookup != LU_OK || !found) {
        return lookup;
    }
    return validate_field_tag(package, out, expected_type, skipped, error);
}

/** Checks that a stored package index is classified by the package tables. */
lu_status validate_package_reference(const lu_package* package, std::int32_t ref, lu_error* error) {
    lu_reference_kind kind = LU_REFERENCE_INVALID;
    std::int32_t resolved_index = -1;
    const lu_status status = lu_package_classify_reference(const_cast<lu_package*>(package), ref,
                                                           &kind, &resolved_index, error);
    if (status != LU_OK) {
        return status;
    }
    if (kind == LU_REFERENCE_INVALID) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "AI/input object reference package index is invalid");
    }
    return LU_OK;
}

/** Decodes one object-reference property value into its stored package index. */
lu_status decode_object_reference_value(const lu_package* package,
                                        const lu_tagged_stream_range& stream, std::uint32_t ordinal,
                                        std::int32_t& out_ref, lu_error* error) {
    lu_property_value* raw = nullptr;
    const lu_status status =
        lu_package_decode_property_value(package, &stream, ordinal, &raw, error);
    if (status != LU_OK) {
        return status;
    }
    const PropertyValueOwner value = own_property_value(raw);
    lu_value_node_info root;
    std::memset(&root, 0, sizeof(root));
    const lu_status node_status = lu_property_value_get_node(raw, 0U, &root, error);
    if (node_status != LU_OK) {
        return node_status;
    }
    if (root.kind != LU_VALUE_OBJECT_REF || root.has_package_index == 0U) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "AI/input field value is not an ordinary object reference");
    }
    const lu_status ref_status = validate_package_reference(package, root.package_index, error);
    if (ref_status != LU_OK) {
        return ref_status;
    }
    out_ref = root.package_index;
    return LU_OK;
}

/** Decodes one ArrayProperty of object references in stored element order. */
lu_status decode_object_reference_array_value(const lu_package* package,
                                              const lu_tagged_stream_range& stream,
                                              std::uint32_t ordinal,
                                              std::vector<std::int32_t>& out_refs,
                                              lu_error* error) {
    out_refs.clear();
    lu_property_value* raw = nullptr;
    const lu_status status =
        lu_package_decode_property_value(package, &stream, ordinal, &raw, error);
    if (status != LU_OK) {
        return status;
    }
    const PropertyValueOwner value = own_property_value(raw);
    lu_value_node_info root;
    std::memset(&root, 0, sizeof(root));
    const lu_status root_status = lu_property_value_get_node(raw, 0U, &root, error);
    if (root_status != LU_OK) {
        return root_status;
    }
    if (root.kind != LU_VALUE_ARRAY) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "AI/input field value is not an ArrayProperty");
    }
    const std::size_t max_entries = libuasset::bounded_limit(
        libuasset::effective_max_entries(package->package.limits), GMaxAiInputElements);
    if (root.element_count > max_entries) {
        return set_error(error,
                         libuasset::bounded_limit_error(
                             libuasset::ErrorCategory::malformed_property,
                             "AI/input object-reference array count exceeds configured bounds",
                             GSection, "field.array", max_entries));
    }
    std::vector<std::int32_t> refs;
    refs.reserve(static_cast<std::size_t>(root.element_count));
    std::uint32_t child_index = root.first_child;
    std::uint64_t collected = 0U;
    const std::uint32_t node_count = lu_property_value_node_count(raw);
    while (child_index != LU_VALUE_NO_INDEX) {
        if (collected >= root.element_count || collected >= max_entries ||
            child_index >= node_count) {
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "AI/input object-reference array framing is inconsistent");
        }
        lu_value_node_info child;
        std::memset(&child, 0, sizeof(child));
        const lu_status child_status = lu_property_value_get_node(raw, child_index, &child, error);
        if (child_status != LU_OK) {
            return child_status;
        }
        if (child.role != LU_VALUE_ROLE_ELEMENT || child.kind != LU_VALUE_OBJECT_REF ||
            child.has_package_index == 0U) {
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "AI/input array element is not an ordinary object reference");
        }
        const lu_status ref_status =
            validate_package_reference(package, child.package_index, error);
        if (ref_status != LU_OK) {
            return ref_status;
        }
        refs.push_back(child.package_index);
        ++collected;
        child_index = child.next_sibling;
    }
    if (collected != root.element_count) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "AI/input object-reference array element count is inconsistent");
    }
    out_refs = std::move(refs);
    return LU_OK;
}

/** Decodes one BoolProperty value from the package snapshot API. */
lu_status decode_bool_property_value(const lu_package* package,
                                     const lu_tagged_stream_range& stream, std::uint32_t ordinal,
                                     bool& out_value, lu_error* error) {
    lu_property_value* raw = nullptr;
    const lu_status status =
        lu_package_decode_property_value(package, &stream, ordinal, &raw, error);
    if (status != LU_OK) {
        return status;
    }
    const PropertyValueOwner value = own_property_value(raw);
    lu_value_node_info root;
    std::memset(&root, 0, sizeof(root));
    const lu_status node_status = lu_property_value_get_node(raw, 0U, &root, error);
    if (node_status != LU_OK) {
        return node_status;
    }
    if (root.kind != LU_VALUE_BOOL) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "AI/input field value is not a BoolProperty");
    }
    out_value = root.boolean != 0U;
    return LU_OK;
}

/** Validates an opaque raw field span inside the export payload. */
lu_status read_raw_span(const lu_package* package, std::uint32_t export_index,
                        const lu_tagged_property_info& info, std::uint64_t& out_offset,
                        std::uint64_t& out_size, bool& present, lu_error* error) {
    present = false;
    if (info.skipped_serialize != 0U) {
        return LU_OK;
    }
    if (info.has_value_bytes == 0U) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "AI/input opaque field has no serialized value bytes");
    }
    std::span<const std::uint8_t> payload;
    if (!package->package.get_export_payload(export_index, payload)) {
        return fail(error, LU_ERROR_MALFORMED_STRUCTURE,
                    "Export payload is unavailable for AI/input field");
    }
    if (info.value_offset > payload.size() ||
        info.value_size > payload.size() - info.value_offset) {
        return fail(error, LU_ERROR_MALFORMED_STRUCTURE,
                    "AI/input opaque field value exceeds export payload");
    }
    present = true;
    out_offset = info.value_offset;
    out_size = info.value_size;
    return LU_OK;
}

/** Reads and validates the leading element count of an opaque array field. */
lu_status read_array_count(const lu_package* package, std::uint32_t export_index,
                           const lu_tagged_property_info& info, std::uint32_t& out_count,
                           lu_error* error) {
    if (info.value_size < GArrayCountBytes) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "AI/input opaque array value is shorter than its count field");
    }
    std::span<const std::uint8_t> payload;
    if (!package->package.get_export_payload(export_index, payload) ||
        info.value_offset > payload.size() ||
        info.value_size > payload.size() - info.value_offset) {
        return fail(error, LU_ERROR_MALFORMED_STRUCTURE,
                    "AI/input opaque array value exceeds export payload");
    }
    BinaryReader reader(payload.subspan(static_cast<std::size_t>(info.value_offset),
                                        static_cast<std::size_t>(info.value_size)),
                        package->package.byte_swapped);
    std::int32_t count = 0;
    const Status read = reader.read_i32(count);
    if (!read) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY, "AI/input opaque array count is truncated");
    }
    const std::size_t max_entries = libuasset::bounded_limit(
        libuasset::effective_max_entries(package->package.limits), GMaxAiInputElements);
    if (count < 0 || static_cast<std::uint64_t>(count) > max_entries) {
        return set_error(error, libuasset::bounded_limit_error(
                                    libuasset::ErrorCategory::malformed_property,
                                    "AI/input opaque array count is outside configured bounds",
                                    GSection, "field.array", max_entries));
    }
    out_count = static_cast<std::uint32_t>(count);
    return LU_OK;
}

/** Opens reflected top-level properties for one AI/input export. */
lu_status open_export_properties(const lu_package* package, std::uint32_t export_index,
                                 lu_object_property_frame& frame, PropertyListOwner& list,
                                 lu_error* error) {
    lu_tagged_property_list* raw = nullptr;
    const lu_status status = lu_package_read_export_properties(const_cast<lu_package*>(package),
                                                               export_index, &frame, &raw, error);
    if (status != LU_OK) {
        return status;
    }
    list = own_property_list(raw);
    if (list == nullptr) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "AI/input export property list is unavailable");
    }
    return LU_OK;
}

} // namespace

lu_status lu_package_decode_behavior_tree_fields(const lu_package* package, uint32_t export_index,
                                                 lu_behavior_tree_fields_info* out,
                                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required");
            }
            const lu_status class_status =
                require_export_class(package->package, export_index, GBehaviorTreeClass, error);
            if (class_status != LU_OK) {
                return class_status;
            }
            lu_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            PropertyListOwner list = own_property_list(nullptr);
            const lu_status open_status =
                open_export_properties(package, export_index, frame, list, error);
            if (open_status != LU_OK) {
                return open_status;
            }
            lu_behavior_tree_fields_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);

            bool found = false;
            bool skipped = false;
            std::uint32_t ordinal = 0U;
            lu_tagged_property_info field;
            lu_status status =
                find_validated_field(package->package, list.get(), GRootNodeField,
                                     GObjectPropertyType, found, skipped, ordinal, field, error);
            if (status != LU_OK) {
                return status;
            }
            if (found && !skipped) {
                status = decode_object_reference_value(package, frame.stream, ordinal,
                                                       result.root_node_ref, error);
                if (status != LU_OK) {
                    return status;
                }
                result.has_root_node = 1U;
            }

            status =
                find_validated_field(package->package, list.get(), GBlackboardAssetField,
                                     GObjectPropertyType, found, skipped, ordinal, field, error);
            if (status != LU_OK) {
                return status;
            }
            if (found && !skipped) {
                status = decode_object_reference_value(package, frame.stream, ordinal,
                                                       result.blackboard_asset_ref, error);
                if (status != LU_OK) {
                    return status;
                }
                result.has_blackboard_asset = 1U;
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected behavior tree field decode failure");
}

lu_status lu_package_decode_blackboard_data_fields(const lu_package* package, uint32_t export_index,
                                                   lu_blackboard_data_fields_info* out,
                                                   lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required");
            }
            const lu_status class_status =
                require_export_class(package->package, export_index, GBlackboardDataClass, error);
            if (class_status != LU_OK) {
                return class_status;
            }
            lu_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            PropertyListOwner list = own_property_list(nullptr);
            const lu_status open_status =
                open_export_properties(package, export_index, frame, list, error);
            if (open_status != LU_OK) {
                return open_status;
            }
            lu_blackboard_data_fields_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);

            bool found = false;
            bool skipped = false;
            std::uint32_t ordinal = 0U;
            lu_tagged_property_info field;
            lu_status status =
                find_validated_field(package->package, list.get(), GParentField,
                                     GObjectPropertyType, found, skipped, ordinal, field, error);
            if (status != LU_OK) {
                return status;
            }
            if (found && !skipped) {
                status = decode_object_reference_value(package, frame.stream, ordinal,
                                                       result.parent_ref, error);
                if (status != LU_OK) {
                    return status;
                }
                result.has_parent = 1U;
            }

            status =
                find_validated_field(package->package, list.get(), GKeysField, GArrayPropertyType,
                                     found, skipped, ordinal, field, error);
            if (status != LU_OK) {
                return status;
            }
            if (found && !skipped) {
                std::uint64_t offset = 0U;
                std::uint64_t size = 0U;
                bool present = false;
                status = read_raw_span(package, export_index, field, offset, size, present, error);
                if (status != LU_OK) {
                    return status;
                }
                if (present) {
                    std::uint32_t count = 0U;
                    status = read_array_count(package, export_index, field, count, error);
                    if (status != LU_OK) {
                        return status;
                    }
                    result.keys_offset = offset;
                    result.keys_size = size;
                    result.keys_count = count;
                    result.has_keys = 1U;
                }
            }

            status = find_validated_field(package->package, list.get(), GSynchronizedKeysField,
                                          GBoolPropertyType, found, skipped, ordinal, field, error);
            if (status != LU_OK) {
                return status;
            }
            if (found && !skipped) {
                bool synchronized_keys = false;
                status = decode_bool_property_value(package, frame.stream, ordinal,
                                                    synchronized_keys, error);
                if (status != LU_OK) {
                    return status;
                }
                result.has_synchronized_keys_field = 1U;
                result.synchronized_keys = synchronized_keys ? 1U : 0U;
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected blackboard data field decode failure");
}

lu_status lu_package_decode_input_action(const lu_package* package, uint32_t export_index,
                                         lu_input_action** out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required");
            }
            const lu_status class_status =
                require_export_class(package->package, export_index, GInputActionClass, error);
            if (class_status != LU_OK) {
                return class_status;
            }
            lu_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            PropertyListOwner list = own_property_list(nullptr);
            const lu_status open_status =
                open_export_properties(package, export_index, frame, list, error);
            if (open_status != LU_OK) {
                return open_status;
            }
            std::unique_ptr<lu_input_action> decoded = std::make_unique<lu_input_action>();
            decoded->info.struct_size = sizeof(decoded->info);

            bool found = false;
            bool skipped = false;
            std::uint32_t ordinal = 0U;
            lu_tagged_property_info field;
            lu_status status =
                find_validated_field(package->package, list.get(), GTriggersField,
                                     GArrayPropertyType, found, skipped, ordinal, field, error);
            if (status != LU_OK) {
                return status;
            }
            if (found && !skipped) {
                status = decode_object_reference_array_value(package, frame.stream, ordinal,
                                                             decoded->triggers, error);
                if (status != LU_OK) {
                    return status;
                }
                decoded->info.trigger_count = static_cast<std::uint32_t>(decoded->triggers.size());
                decoded->info.has_triggers = 1U;
            }

            status =
                find_validated_field(package->package, list.get(), GModifiersField,
                                     GArrayPropertyType, found, skipped, ordinal, field, error);
            if (status != LU_OK) {
                return status;
            }
            if (found && !skipped) {
                status = decode_object_reference_array_value(package, frame.stream, ordinal,
                                                             decoded->modifiers, error);
                if (status != LU_OK) {
                    return status;
                }
                decoded->info.modifier_count =
                    static_cast<std::uint32_t>(decoded->modifiers.size());
                decoded->info.has_modifiers = 1U;
            }
            *out = decoded.release();
            return LU_OK;
        },
        GSection, "Unexpected input action decode failure");
}

lu_status lu_input_action_get_info(const lu_input_action* action, lu_input_action_info* out,
                                   lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (action == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Action handle and output are required");
            }
            *out = action->info;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected input action info read failure");
}

lu_status lu_input_action_get_trigger(const lu_input_action* action, uint32_t index,
                                      int32_t* out_ref, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (action == nullptr || out_ref == nullptr || index >= action->triggers.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Action handle, trigger index and output are required");
            }
            *out_ref = action->triggers[index];
            return LU_OK;
        },
        GSection, "Unexpected input action trigger read failure");
}

lu_status lu_input_action_get_modifier(const lu_input_action* action, uint32_t index,
                                       int32_t* out_ref, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (action == nullptr || out_ref == nullptr || index >= action->modifiers.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Action handle, modifier index and output are required");
            }
            *out_ref = action->modifiers[index];
            return LU_OK;
        },
        GSection, "Unexpected input action modifier read failure");
}

void lu_input_action_release(lu_input_action* action) {
    delete action;
}

lu_status lu_package_decode_input_mapping_context(const lu_package* package, uint32_t export_index,
                                                  lu_input_mapping_context_info* out,
                                                  lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required");
            }
            const lu_status class_status = require_export_class(package->package, export_index,
                                                                GInputMappingContextClass, error);
            if (class_status != LU_OK) {
                return class_status;
            }
            lu_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            PropertyListOwner list = own_property_list(nullptr);
            const lu_status open_status =
                open_export_properties(package, export_index, frame, list, error);
            if (open_status != LU_OK) {
                return open_status;
            }
            lu_input_mapping_context_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);

            bool found = false;
            bool skipped = false;
            std::uint32_t ordinal = 0U;
            lu_tagged_property_info field;
            lu_status status =
                find_validated_field(package->package, list.get(), GMappingsField,
                                     GArrayPropertyType, found, skipped, ordinal, field, error);
            if (status != LU_OK) {
                return status;
            }
            if (found && !skipped) {
                std::uint64_t offset = 0U;
                std::uint64_t size = 0U;
                bool present = false;
                status = read_raw_span(package, export_index, field, offset, size, present, error);
                if (status != LU_OK) {
                    return status;
                }
                if (present) {
                    std::uint32_t count = 0U;
                    status = read_array_count(package, export_index, field, count, error);
                    if (status != LU_OK) {
                        return status;
                    }
                    result.mappings_offset = offset;
                    result.mappings_size = size;
                    result.mappings_count = count;
                    result.has_mappings = 1U;
                }
            }

            status =
                find_validated_field(package->package, list.get(), GDefaultKeyMappingsField,
                                     GStructPropertyType, found, skipped, ordinal, field, error);
            if (status != LU_OK) {
                return status;
            }
            if (found && !skipped) {
                std::uint64_t offset = 0U;
                std::uint64_t size = 0U;
                bool present = false;
                status = read_raw_span(package, export_index, field, offset, size, present, error);
                if (status != LU_OK) {
                    return status;
                }
                if (present) {
                    result.default_key_mappings_offset = offset;
                    result.default_key_mappings_size = size;
                    result.has_default_key_mappings = 1U;
                }
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected input mapping context decode failure");
}
