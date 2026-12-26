#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "property/object_value_edit.h"
#include "property/object_values.h"
#include <libuasset/advanced/property/values.h>

using libuasset::DecodedPropertyValue;
using libuasset::DecodedValueNode;
using libuasset::ErrorCategory;
using libuasset::ObjectPropertyEntry;
using libuasset::ObjectPropertyLookupResult;
using libuasset::ObjectPropertySnapshot;
using libuasset::ObjectValueEdit;
using libuasset::ObjectValueEditKind;
using libuasset::ValueTextSpan;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "package-property";

/** Non-reusable identity shared by exactly one live property snapshot. */
struct PropertySnapshotIdentity final {};

/** Owned property snapshot and its originating package handle owner token. */
struct uasset_property_snapshot {
    PackageEditOwnerToken owner;
    std::shared_ptr<const PropertySnapshotIdentity> identity;
    ObjectPropertySnapshot snapshot;
    std::uint32_t export_index = 0;
};

/** Owned immutable decoded property value tree. */
struct uasset_value_tree {
    PackageEditOwnerToken owner;
    std::weak_ptr<const PropertySnapshotIdentity> snapshot_identity;
    std::uint32_t export_index = 0;
    std::uint32_t root_ordinal = 0;
    DecodedPropertyValue document;
};

namespace {

uasset_status invalid(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                             ErrorCategory::invalid_argument, message, GSection);
}

uasset_status unsupported(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                             ErrorCategory::unsupported_operation, message, GSection);
}

uasset_status preservation(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_PRESERVATION, ErrorCategory::preservation,
                             message, GSection);
}

uasset_status copy_text(const DecodedPropertyValue& document, const ValueTextSpan& span,
                        uasset_string* out, uasset_error* error) {
    if (span.offset > document.text_pool.size() ||
        span.length > document.text_pool.size() - span.offset) {
        return make_error_status(error, UASSET_ERROR_INTERNAL, ErrorCategory::internal_error,
                                 "Decoded text span is out of range", GSection);
    }
    const std::string text =
        span.length == 0U ? std::string()
                          : std::string(document.text_pool.data() + span.offset, span.length);
    return make_uasset_string(text, out, error);
}

uasset_status lookup_node(const uasset_value_tree* tree, std::uint32_t node_index,
                          const DecodedValueNode*& out, uasset_error* error) {
    if (tree == nullptr || node_index >= tree->document.nodes.size()) {
        return invalid(error, "Decoded value tree or node index is invalid");
    }
    out = &tree->document.nodes[node_index];
    return UASSET_OK;
}

uasset_status lookup_snapshot_property(const uasset_property_snapshot* snapshot,
                                       std::uint32_t ordinal, const ObjectPropertyEntry*& out,
                                       uasset_error* error) {
    if (snapshot == nullptr || ordinal >= snapshot->snapshot.entries.size()) {
        return invalid(error, "Property snapshot or ordinal is invalid");
    }
    out = &snapshot->snapshot.entries[ordinal];
    return UASSET_OK;
}

std::uint32_t category_of(std::uint32_t kind) noexcept {
    switch (kind) {
    case UASSET_VALUE_NONE:
        return UASSET_VALUE_CATEGORY_NONE;
    case UASSET_VALUE_BOOL:
        return UASSET_VALUE_CATEGORY_BOOL;
    case UASSET_VALUE_INT8:
    case UASSET_VALUE_INT16:
    case UASSET_VALUE_INT32:
    case UASSET_VALUE_INT64:
        return UASSET_VALUE_CATEGORY_INTEGER;
    case UASSET_VALUE_UINT8:
    case UASSET_VALUE_UINT16:
    case UASSET_VALUE_UINT32:
    case UASSET_VALUE_UINT64:
        return UASSET_VALUE_CATEGORY_UNSIGNED;
    case UASSET_VALUE_FLOAT:
    case UASSET_VALUE_DOUBLE:
        return UASSET_VALUE_CATEGORY_FLOAT;
    case UASSET_VALUE_FSTRING:
    case UASSET_VALUE_UTF8_STRING:
    case UASSET_VALUE_ANSI_STRING:
        return UASSET_VALUE_CATEGORY_STRING;
    case UASSET_VALUE_NAME:
        return UASSET_VALUE_CATEGORY_NAME;
    case UASSET_VALUE_ENUM:
        return UASSET_VALUE_CATEGORY_ENUM;
    case UASSET_VALUE_TEXT:
        return UASSET_VALUE_CATEGORY_TEXT;
    case UASSET_VALUE_OBJECT_REF:
    case UASSET_VALUE_CLASS_REF:
    case UASSET_VALUE_INTERFACE_REF:
    case UASSET_VALUE_WEAK_OBJECT_REF:
    case UASSET_VALUE_LAZY_OBJECT_REF:
    case UASSET_VALUE_SOFT_OBJECT_REF:
    case UASSET_VALUE_SOFT_CLASS_REF:
        return UASSET_VALUE_CATEGORY_REFERENCE;
    case UASSET_VALUE_DELEGATE:
    case UASSET_VALUE_MULTICAST_INLINE_DELEGATE:
    case UASSET_VALUE_MULTICAST_SPARSE_DELEGATE:
        return UASSET_VALUE_CATEGORY_DELEGATE;
    case UASSET_VALUE_FIELD_PATH:
        return UASSET_VALUE_CATEGORY_FIELD_PATH;
    case UASSET_VALUE_STRUCT:
        return UASSET_VALUE_CATEGORY_STRUCT;
    case UASSET_VALUE_ARRAY:
        return UASSET_VALUE_CATEGORY_ARRAY;
    case UASSET_VALUE_SET:
        return UASSET_VALUE_CATEGORY_SET;
    case UASSET_VALUE_MAP:
        return UASSET_VALUE_CATEGORY_MAP;
    case UASSET_VALUE_MAP_PAIR:
        return UASSET_VALUE_CATEGORY_MAP_ENTRY;
    case UASSET_VALUE_OPTIONAL:
        return UASSET_VALUE_CATEGORY_OPTIONAL;
    case UASSET_VALUE_BYTE_ARRAY:
        return UASSET_VALUE_CATEGORY_BYTE_ARRAY;
    default:
        return UASSET_VALUE_CATEGORY_UNKNOWN;
    }
}

bool is_name_category(std::uint32_t kind) noexcept {
    return kind == UASSET_VALUE_NAME || kind == UASSET_VALUE_ENUM ||
           kind == UASSET_VALUE_DELEGATE || kind == UASSET_VALUE_MULTICAST_INLINE_DELEGATE ||
           kind == UASSET_VALUE_MULTICAST_SPARSE_DELEGATE;
}

void fill_node(const DecodedValueNode& node, uasset_value_node& out) noexcept {
    out = {};
    out.struct_size = static_cast<std::uint32_t>(sizeof(out));
    out.category = category_of(node.kind);
    out.role = node.role;
    out.parent_index = node.parent_index;
    out.first_child = node.first_child;
    out.next_sibling = node.next_sibling;
    out.child_count = node.child_count;
    out.array_index = node.has_array_index ? node.array_index : 0;
    out.element_count = node.element_count;
    out.boolean = node.kind == UASSET_VALUE_BOOL && node.boolean != 0U ? 1U : 0U;
    out.has_array_index = node.has_array_index ? 1U : 0U;
    switch (node.kind) {
    case UASSET_VALUE_INT8:
        out.signed_integer = node.numeric.value.i8;
        break;
    case UASSET_VALUE_INT16:
        out.signed_integer = node.numeric.value.i16;
        break;
    case UASSET_VALUE_INT32:
        out.signed_integer = node.numeric.value.i32;
        break;
    case UASSET_VALUE_INT64:
        out.signed_integer = node.numeric.value.i64;
        break;
    case UASSET_VALUE_UINT8:
        out.unsigned_integer = node.byte_value;
        break;
    case UASSET_VALUE_UINT16:
        out.unsigned_integer = node.numeric.value.u16;
        break;
    case UASSET_VALUE_UINT32:
        out.unsigned_integer = node.numeric.value.u32;
        break;
    case UASSET_VALUE_UINT64:
        out.unsigned_integer = node.numeric.value.u64;
        break;
    case UASSET_VALUE_FLOAT:
        out.floating_point = static_cast<double>(node.numeric.value.f32);
        break;
    case UASSET_VALUE_DOUBLE:
        out.floating_point = node.numeric.value.f64;
        break;
    default:
        break;
    }
}

uasset_status find_name_for_edit(const libuasset::Package& package, const char* text,
                                 libuasset::NameRef& out, uasset_error* error) {
    if (text == nullptr) {
        return invalid(error, "Name edit requires non-NULL UTF-8 text");
    }
    const std::vector<libuasset::NameEntry>& entries = package.names.entries();
    std::uint32_t matches = 0U;
    std::size_t found = 0U;
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        if (entries[index].name.to_utf8() == text) {
            if (matches == 0U) {
                found = index;
            }
            ++matches;
        }
    }
    if (matches == 0U) {
        return invalid(error, "Name edit target is not in the package name table");
    }
    if (matches > 1U) {
        return invalid(error, "Name edit target is ambiguous in the package name table");
    }
    out.index = static_cast<std::int32_t>(found);
    out.number = 0;
    return UASSET_OK;
}

} // namespace

extern "C" {

uasset_status uasset_package_read_properties(uasset_package* package, uint32_t export_index,
                                             uasset_property_snapshot** out_snapshot,
                                             uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected property snapshot failure", [&]() -> uasset_status {
            if (package == nullptr || out_snapshot == nullptr) {
                return invalid(error, "Package and output snapshot must be non-NULL");
            }
            libuasset::ValueResult<ObjectPropertySnapshot> snapshot =
                libuasset::read_object_property_snapshot(package->package, export_index);
            if (!snapshot) {
                return set_error(error, snapshot.error());
            }
            std::unique_ptr<uasset_property_snapshot> result =
                std::make_unique<uasset_property_snapshot>();
result->identity = std::make_shared<const PropertySnapshotIdentity>();
            result->snapshot = std::move(*snapshot);
            result->export_index = export_index;
            result->owner = capture_package_edit_owner(*package);
            *out_snapshot = result.release();
            return UASSET_OK;
        });
}

void uasset_property_snapshot_release(uasset_property_snapshot* snapshot) {
    delete snapshot;
}

uint32_t uasset_property_snapshot_count(const uasset_property_snapshot* snapshot) {
    if (snapshot == nullptr || snapshot->snapshot.entries.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<std::uint32_t>(snapshot->snapshot.entries.size());
}

uasset_status uasset_property_snapshot_get_info(const uasset_property_snapshot* snapshot,
                                                uint32_t ordinal, uasset_property_info* out_info,
                                                uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected property info failure", [&]() -> uasset_status {
            if (out_info == nullptr) {
                return invalid(error, "Property info output must be non-NULL");
            }
            const ObjectPropertyEntry* entry = nullptr;
            const uasset_status located = lookup_snapshot_property(snapshot, ordinal, entry, error);
            if (located != UASSET_OK) {
                return located;
            }
            uasset_property_info result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.ordinal = ordinal;
            result.array_index = entry->array_index;
            result.has_array_index = entry->has_array_index ? 1U : 0U;
            const uasset_status strings = make_uasset_strings(
                {{&entry->name_text, &result.name}, {&entry->root_type_text, &result.type_name}},
                error);
            if (strings != UASSET_OK) {
                return strings;
            }
            *out_info = result;
            return UASSET_OK;
        });
}

uasset_status uasset_property_snapshot_find(const uasset_property_snapshot* snapshot,
                                            const uasset_property_query* query,
                                            uasset_lookup_result* out_result,
                                            uint32_t* out_ordinal, uint32_t* out_match_count,
                                            uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected property lookup failure", [&]() -> uasset_status {
            if (snapshot == nullptr || query == nullptr || out_result == nullptr ||
                out_ordinal == nullptr || out_match_count == nullptr) {
                return invalid(error, "Snapshot, query and output pointers must be non-NULL");
            }
            if (query->struct_size != 0U && query->struct_size < sizeof(uasset_property_query)) {
                return invalid(error, "uasset_property_query.struct_size is too small");
            }
            if (query->reserved[0] != 0U || query->reserved[1] != 0U ||
                query->reserved[2] != 0U) {
                return invalid(error, "uasset_property_query reserved padding must be zero");
            }
            if (query->name == nullptr) {
                return invalid(error, "Property query name must be non-NULL");
            }
            std::optional<std::int32_t> array_index;
            if (query->has_array_index != 0U) {
                array_index = query->array_index;
            }
            const ObjectPropertyLookupResult lookup = libuasset::find_object_property_by_name(
                snapshot->snapshot, std::string_view(query->name), array_index);
            switch (lookup.state) {
            case libuasset::ObjectPropertyLookupState::absent:
                *out_result = UASSET_LOOKUP_ABSENT;
                break;
            case libuasset::ObjectPropertyLookupState::found:
                *out_result = UASSET_LOOKUP_FOUND;
                break;
            case libuasset::ObjectPropertyLookupState::ambiguous:
                *out_result = UASSET_LOOKUP_AMBIGUOUS;
                break;
            }
            *out_match_count = lookup.match_count;
            if (lookup.match_count > 0U) {
                *out_ordinal = lookup.ordinal;
            }
            return UASSET_OK;
        });
}

uasset_status uasset_property_snapshot_decode(uasset_package* package,
                                              const uasset_property_snapshot* snapshot,
                                              uint32_t ordinal, uasset_value_tree** out_tree,
                                              uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected property value decode failure", [&]() -> uasset_status {
            if (package == nullptr || snapshot == nullptr || out_tree == nullptr) {
                return invalid(error, "Package, snapshot and output must be non-NULL");
            }
            if (!matches_package_edit_owner(*package, snapshot->owner)) {
                return preservation(error, "Property snapshot does not belong to this package handle");
            }
            libuasset::ValueResult<DecodedPropertyValue> decoded =
                libuasset::decode_object_property_value(package->package, snapshot->snapshot,
                                                         ordinal, package->package.limits);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_value_tree> result = std::make_unique<uasset_value_tree>();
result->owner = capture_package_edit_owner(*package);
result->snapshot_identity = snapshot->identity;
result->export_index = snapshot->export_index;
result->root_ordinal = ordinal;
            result->document = std::move(*decoded);
            *out_tree = result.release();
            return UASSET_OK;
        });
}

void uasset_value_tree_release(uasset_value_tree* tree) {
    delete tree;
}

uint32_t uasset_value_tree_node_count(const uasset_value_tree* tree) {
    if (tree == nullptr || tree->document.nodes.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<std::uint32_t>(tree->document.nodes.size());
}

uasset_status uasset_value_tree_get_node(const uasset_value_tree* tree, uint32_t node_index,
                                         uasset_value_node* out_node, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected decoded node read failure", [&]() -> uasset_status {
            if (out_node == nullptr) {
                return invalid(error, "Node output must be non-NULL");
            }
            const DecodedValueNode* node = nullptr;
            const uasset_status located = lookup_node(tree, node_index, node, error);
            if (located != UASSET_OK) {
                return located;
            }
            fill_node(*node, *out_node);
            return UASSET_OK;
        });
}

uasset_status uasset_value_tree_get_text(const uasset_value_tree* tree, uint32_t node_index,
                                         uasset_value_text_field field, uasset_string* out_text,
                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected decoded text query failure", [&]() -> uasset_status {
            if (out_text == nullptr) {
                return invalid(error, "Text output must be non-NULL");
            }
            const DecodedValueNode* node = nullptr;
            const uasset_status located = lookup_node(tree, node_index, node, error);
            if (located != UASSET_OK) {
                return located;
            }
            const std::uint32_t field_bits = static_cast<std::uint32_t>(enum_storage_bits(field));
            switch (field_bits) {
            case UASSET_VALUE_TEXT_STRING:
                if (category_of(node->kind) != UASSET_VALUE_CATEGORY_STRING) {
                    return unsupported(error, "Decoded node is not a string node");
                }
                return copy_text(tree->document, node->string_text, out_text, error);
            case UASSET_VALUE_TEXT_NAME:
                if (!is_name_category(node->kind)) {
                    return unsupported(error, "Decoded node has no name text");
                }
                return copy_text(tree->document, node->name_text, out_text, error);
            case UASSET_VALUE_TEXT_REFERENCE:
                if (category_of(node->kind) != UASSET_VALUE_CATEGORY_REFERENCE) {
                    return unsupported(error, "Decoded node is not a reference node");
                }
                return copy_text(tree->document, node->reference_path, out_text, error);
            case UASSET_VALUE_TEXT_FIELD_NAME:
                return copy_text(tree->document, node->property_name_text, out_text, error);
            default:
                return invalid(error, "Decoded text field selector is invalid");
            }
        });
}

uasset_status uasset_property_snapshot_apply_edit(uasset_package* package,
                                                  const uasset_property_snapshot* snapshot,
                                                  uint32_t ordinal,
                                                  const uasset_property_edit* edit,
                                                  uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected property edit failure", [&]() -> uasset_status {
            if (package == nullptr || snapshot == nullptr || edit == nullptr) {
                return invalid(error, "Package, snapshot and edit must be non-NULL");
            }
            if (edit->struct_size != 0U && edit->struct_size < sizeof(uasset_property_edit)) {
                return invalid(error, "uasset_property_edit.struct_size is too small");
            }
            for (std::size_t index = 0U; index < sizeof(edit->reserved); ++index) {
                if (edit->reserved[index] != 0U) {
                    return invalid(error, "uasset_property_edit reserved padding must be zero");
                }
            }
            if (!matches_package_edit_owner(*package, snapshot->owner)) {
                return preservation(error, "Property snapshot does not belong to this package handle");
            }
            ObjectValueEdit internal;
            internal.ordinal = ordinal;
            switch (edit->kind) {
            case UASSET_PROPERTY_EDIT_BOOL:
                if (edit->boolean > 1U) {
                    return invalid(error, "Boolean property edit must be 0 or 1");
                }
                internal.kind = ObjectValueEditKind::boolean;
                internal.value.boolean = edit->boolean != 0U;
                break;
            case UASSET_PROPERTY_EDIT_INT64:
                internal.kind = ObjectValueEditKind::signed_integer;
                internal.value.signed_integer = edit->integer;
                break;
            case UASSET_PROPERTY_EDIT_UINT64:
                internal.kind = ObjectValueEditKind::unsigned_integer;
                internal.value.unsigned_integer = edit->unsigned_integer;
                break;
            case UASSET_PROPERTY_EDIT_FLOAT64:
                internal.kind = ObjectValueEditKind::floating_point;
                internal.value.floating_point = edit->floating_point;
                internal.value.float_bits = static_cast<float>(edit->floating_point);
                break;
            case UASSET_PROPERTY_EDIT_STRING: {
                if (edit->text == nullptr) {
                    return invalid(error, "String property edit requires UTF-8 text");
                }
                libuasset::ValueResult<libuasset::FString> parsed =
                    libuasset::FString::from_utf8(edit->text);
                if (!parsed) {
                    return set_error(error, parsed.error());
                }
                internal.kind = ObjectValueEditKind::string;
                internal.value.string = std::move(*parsed);
                break;
            }
            case UASSET_PROPERTY_EDIT_NAME: {
                libuasset::NameRef name{};
                const uasset_status found =
                    find_name_for_edit(package->package, edit->text, name, error);
                if (found != UASSET_OK) {
                    return found;
                }
                internal.kind = ObjectValueEditKind::name;
                internal.value.name = name;
                break;
            }
            default:
                return invalid(error, "Property edit kind is invalid");
            }
            const libuasset::Status applied =
                libuasset::apply_object_value_edit(package->package, snapshot->snapshot, internal);
            if (!applied) {
                return set_error(error, applied.error());
            }
            return UASSET_OK;
        });
}

uasset_status uasset_property_snapshot_apply_nested_numeric_edit(
uasset_package* package, const uasset_property_snapshot* snapshot,
const uasset_value_tree* tree, uint32_t node_index, const uasset_property_edit* edit,
uasset_error* error) {
return guard_c_api_operation(
error, GSection, "Unexpected nested property edit failure", [&]() -> uasset_status {
if (package == nullptr || snapshot == nullptr || tree == nullptr || edit == nullptr) {
return invalid(error, "Package, snapshot, tree and edit must be non-NULL");
}
if (edit->struct_size != 0U && edit->struct_size < sizeof(uasset_property_edit)) {
return invalid(error, "uasset_property_edit.struct_size is too small");
}
for (std::size_t index = 0U; index < sizeof(edit->reserved); ++index) {
if (edit->reserved[index] != 0U) {
return invalid(error, "uasset_property_edit reserved padding must be zero");
}
}
if (!matches_package_edit_owner(*package, snapshot->owner) ||
!matches_package_edit_owner(*package, tree->owner)) {
return preservation(error,
"Property snapshot or value tree does not belong to this handle");
}
const std::shared_ptr<const PropertySnapshotIdentity> identity =
tree->snapshot_identity.lock();
if (!identity || identity != snapshot->identity) {
return preservation(error,
"Decoded value tree belongs to a different property snapshot");
}
if (tree->export_index != snapshot->export_index ||
tree->root_ordinal >= uasset_property_snapshot_count(snapshot)) {
return preservation(error, "Decoded value tree does not belong to this snapshot");
}
ObjectValueEdit internal;
internal.ordinal = tree->root_ordinal;
switch (edit->kind) {
case UASSET_PROPERTY_EDIT_INT64:
internal.kind = ObjectValueEditKind::signed_integer;
internal.value.signed_integer = edit->integer;
break;
case UASSET_PROPERTY_EDIT_UINT64:
internal.kind = ObjectValueEditKind::unsigned_integer;
internal.value.unsigned_integer = edit->unsigned_integer;
break;
case UASSET_PROPERTY_EDIT_FLOAT64:
internal.kind = ObjectValueEditKind::floating_point;
internal.value.floating_point = edit->floating_point;
internal.value.float_bits = static_cast<float>(edit->floating_point);
break;
case UASSET_PROPERTY_EDIT_BOOL:
case UASSET_PROPERTY_EDIT_STRING:
case UASSET_PROPERTY_EDIT_NAME:
return unsupported(error, "Nested edit accepts only fixed-width numeric leaves");
default:
return invalid(error, "Property edit kind is invalid");
}
const libuasset::Status applied = libuasset::apply_object_nested_numeric_edit(
package->package, snapshot->snapshot, tree->document, node_index, internal);
if (!applied) {
return set_error(error, applied.error());
}
return UASSET_OK;
});
}

} // extern "C"
