// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/tagged_struct_writer.h>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "api/advanced/property/c_api_container_write_internal.h"
#include "api/common/c_api_numeric_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/tagged_struct_value_encode.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::tagged_struct_detail;

namespace {

constexpr const char* GSection = "tagged-struct-writer";
constexpr std::size_t GMaxTranslationDepth = GMaxTaggedStructDepth;
constexpr std::size_t GMaxTranslationFields = GMaxTaggedStructFields;

union PriorFieldStorage {
    uasset_numeric_value numeric;
    uint8_t boolean;
    uasset_name_ref name_value;
    uasset_tagged_struct_children children;
};
using FieldStorage = decltype(uasset_tagged_struct_field::value);
static_assert(sizeof(FieldStorage) == sizeof(PriorFieldStorage));
static_assert(alignof(FieldStorage) == alignof(PriorFieldStorage));

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

NameRef internal_name(uasset_name_ref name) noexcept {
    return {name.index, name.number};
}

std::vector<NameRef> translate_names(const uasset_name_ref* names, std::size_t count) {
    std::vector<NameRef> result;
    if (names == nullptr)
        return result;
    result.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        result.push_back(internal_name(names[i]));
    return result;
}

struct TranslationBudget {
    std::size_t fields = 0U;
};

Status translate_fields(const uasset_tagged_struct_field* input, std::size_t count,
                        std::size_t depth, bool swapped, TranslationBudget& budget,
                        std::vector<ValueField>& out);

Status translate_payload(const uasset_tagged_struct_field& source, std::size_t depth, bool swapped,
                         TranslationBudget& budget, ValueField& field);

Status translate_field(const uasset_tagged_struct_field& source, std::size_t depth, bool swapped,
                       TranslationBudget& budget, ValueField& field) {
    if (source.kind != UASSET_TAGGED_STRUCT_FIELD_STATIC_ARRAY) {
        if (budget.fields >= GMaxTranslationFields)
            return std::unexpected(bounded_limit_error(
                ErrorCategory::invalid_argument, "Tagged struct exceeds field limit", GSection,
                "struct.fields", GMaxTranslationFields));
        ++budget.fields;
    }
    field.name = internal_name(source.name);
    field.type_name = internal_name(source.type_name);
    field.array_index = source.array_index;
    field.property_guid_words = source.property_guid_words;
    field.identity = &source;
    return translate_payload(source, depth, swapped, budget, field);
}

Status translate_fields(const uasset_tagged_struct_field* input, std::size_t count,
                        std::size_t depth, bool swapped, TranslationBudget& budget,
                        std::vector<ValueField>& out) {
    if (depth > GMaxTranslationDepth)
        return std::unexpected(bounded_limit_error(ErrorCategory::invalid_argument,
                                                   "Tagged struct exceeds nesting limit", GSection,
                                                   "struct.depth", GMaxTranslationDepth));
    if (count > GMaxTranslationFields - budget.fields)
        return std::unexpected(bounded_limit_error(ErrorCategory::invalid_argument,
                                                   "Tagged struct exceeds field limit", GSection,
                                                   "struct.fields", GMaxTranslationFields));
    if (count != 0U && input == nullptr)
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Missing tagged struct field records", GSection));
    out.reserve(out.size() + count);
    for (std::size_t i = 0; i < count; ++i) {
        ValueField field;
        const Status status = translate_field(input[i], depth, swapped, budget, field);
        if (!status)
            return status;
        out.push_back(std::move(field));
    }
    return {};
}

Status translate_payload(const uasset_tagged_struct_field& source, std::size_t depth, bool swapped,
                         TranslationBudget& budget, ValueField& field) {
    switch (source.kind) {
    case UASSET_TAGGED_STRUCT_FIELD_NUMERIC:
        field.kind = FieldKind::numeric;
        field.numeric = numeric_value_from_public(source.value.numeric);
        return {};
    case UASSET_TAGGED_STRUCT_FIELD_BOOL:
        field.kind = FieldKind::boolean;
        field.boolean = source.value.boolean;
        return {};
    case UASSET_TAGGED_STRUCT_FIELD_NAME:
        field.kind = FieldKind::name;
        field.name_value = internal_name(source.value.name_value);
        return {};
    case UASSET_TAGGED_STRUCT_FIELD_STRUCT: {
        field.kind = FieldKind::structure;
        const uasset_tagged_struct_children& children = source.value.children;
        field.children.struct_name = internal_name(children.struct_name);
        field.children.outers = translate_names(children.outers, children.outer_count);
        if (children.type_guid != nullptr)
            field.children.type_guid = internal_name(*children.type_guid);
        return translate_fields(children.fields, children.field_count, depth + 1U, swapped, budget,
                                field.children.fields);
    }
    case UASSET_TAGGED_STRUCT_FIELD_CONTAINER: {
        field.kind = FieldKind::container;
        const uasset_tagged_struct_container* descriptor = source.value.container;
        if (descriptor != nullptr && descriptor->schema != nullptr &&
            descriptor->type_names != nullptr && descriptor->nodes != nullptr) {
            ValueContainer container;
            container.schema =
                translate_unary_schema({descriptor->schema, descriptor->schema_count});
            container.type_names =
                translate_name_refs({descriptor->type_names, descriptor->schema_count});
            const ValueResult<std::vector<libuasset::container_detail::UnaryContainerValueNode>>
                nodes = translate_unary_nodes({descriptor->nodes, descriptor->node_count}, swapped);
            if (!nodes)
                return std::unexpected(nodes.error());
            container.nodes = std::move(*nodes);
            field.container = std::move(container);
        }
        return {};
    }
    case UASSET_TAGGED_STRUCT_FIELD_BYTE:
        field.kind = FieldKind::byte;
        field.boolean = source.value.boolean;
        return {};
    case UASSET_TAGGED_STRUCT_FIELD_ENUM_NAME: {
        field.kind = FieldKind::enum_name;
        if (const uasset_tagged_struct_enum* descriptor = source.value.enum_value) {
            field.enum_value = ValueEnum{internal_name(descriptor->entry_value),
                                         internal_name(descriptor->enum_path),
                                         internal_name(descriptor->underlying_type)};
        }
        return {};
    }
    case UASSET_TAGGED_STRUCT_FIELD_OBJECT_REF:
        field.kind = FieldKind::object_ref;
        if (source.value.bytes != nullptr)
            field.bytes = {source.value.bytes->data, source.value.bytes->size,
                           source.value.bytes->wide};
        return {};
    case UASSET_TAGGED_STRUCT_FIELD_STRING:
        field.kind = FieldKind::string;
        if (source.value.bytes != nullptr)
            field.bytes = {source.value.bytes->data, source.value.bytes->size,
                           source.value.bytes->wide};
        return {};
    case UASSET_TAGGED_STRUCT_FIELD_COMPACT_STRING:
        field.kind = FieldKind::compact_string;
        if (source.value.bytes != nullptr)
            field.bytes = {source.value.bytes->data, source.value.bytes->size,
                           source.value.bytes->wide};
        return {};
    case UASSET_TAGGED_STRUCT_FIELD_SOFT_PATH:
        field.kind = FieldKind::soft_path;
        if (source.value.bytes != nullptr)
            field.bytes = {source.value.bytes->data, source.value.bytes->size,
                           source.value.bytes->wide};
        return {};
    case UASSET_TAGGED_STRUCT_FIELD_TEXT:
        field.kind = FieldKind::text;
        if (source.value.bytes != nullptr)
            field.bytes = {source.value.bytes->data, source.value.bytes->size,
                           source.value.bytes->wide};
        return {};
    case UASSET_TAGGED_STRUCT_FIELD_DELEGATE:
        field.kind = FieldKind::delegate;
        if (source.value.bytes != nullptr)
            field.bytes = {source.value.bytes->data, source.value.bytes->size,
                           source.value.bytes->wide};
        return {};
    case UASSET_TAGGED_STRUCT_FIELD_FIELD_PATH:
        field.kind = FieldKind::field_path;
        if (source.value.bytes != nullptr)
            field.bytes = {source.value.bytes->data, source.value.bytes->size,
                           source.value.bytes->wide};
        return {};
    case UASSET_TAGGED_STRUCT_FIELD_STATIC_ARRAY: {
        field.kind = FieldKind::static_array;
        const uasset_tagged_struct_static_array* descriptor = source.value.static_array;
        if (descriptor == nullptr)
            return {};
        field.static_array.first_array_index = descriptor->first_array_index;
        if (descriptor->elements == nullptr || descriptor->element_count == 0U ||
            descriptor->first_array_index < 0)
            return {};
        if (descriptor->element_count > GMaxTranslationFields - budget.fields)
            return std::unexpected(bounded_limit_error(
                ErrorCategory::invalid_argument, "Tagged struct exceeds field limit", GSection,
                "struct.fields", GMaxTranslationFields));
        budget.fields += descriptor->element_count;
        field.static_array.valid = true;
        field.static_array.elements.reserve(descriptor->element_count);
        for (std::size_t i = 0; i < descriptor->element_count; ++i) {
            const uasset_tagged_struct_field& element = descriptor->elements[i];
            ValueField translated;
            translated.name = internal_name(element.name);
            translated.type_name = internal_name(element.type_name);
            translated.array_index = element.array_index;
            translated.property_guid_words = element.property_guid_words;
            translated.identity = &element;
            const Status status = translate_payload(element, depth, swapped, budget, translated);
            if (!status)
                return status;
            field.static_array.elements.push_back(std::move(translated));
        }
        return {};
    }
    default:
        field.kind = FieldKind::unsupported;
        return {};
    }
}

} // namespace

uasset_status uasset_package_encode_tagged_struct_value(const uasset_package* package,
                                                        uasset_name_ref term_none,
                                                        const uasset_tagged_struct_field* fields,
                                                        size_t field_count, uint8_t** out_data,
                                                        size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !out_data || !out_size)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing package or output");
            if (!package->package.summary.versions.ue5_at_least(
                    ue5_version::kPropertyTagCompleteTypeName))
                return fail(error, UASSET_ERROR_UNSUPPORTED_VERSION,
                            "Tagged struct writer requires complete-type property tags");
            if ((package->package.summary.package_flags & package_flags::kForbiddenMask) != 0)
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Tagged struct writer requires a versioned editor package");
            if (!package->package.names.is_none(internal_name(term_none)))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Terminator must be an exact None FName");

            TranslationBudget budget;
            std::vector<ValueField> translated;
            const Status converted = translate_fields(fields, field_count, 0U,
                                                      package->package.byte_swapped, budget,
                                                      translated);
            if (!converted)
                return set_error(error, converted.error());
            const ValueResult<std::vector<uint8_t>> encoded =
                encode_tagged_struct_value(package->package, internal_name(term_none), translated);
            if (!encoded)
                return set_error(error, encoded.error());
            uint8_t* output = static_cast<uint8_t*>(std::malloc(encoded->size()));
            if (!output)
                return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate tagged struct bytes");
            std::memcpy(output, encoded->data(), encoded->size());
            *out_data = output;
            *out_size = encoded->size();
            return UASSET_OK;
        },
        GSection, "Unexpected tagged struct encoding failure");
}
