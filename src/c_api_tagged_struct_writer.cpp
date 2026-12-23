#include "libuasset/libuasset_tagged_struct_writer.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <set>
#include <string>
#include <tuple>

#include "c_api_tagged_internal.h"
#include "modern_container_field_wire.h"
#include "numeric_types.h"
#include "parse_limits.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "tagged-struct-writer";
constexpr size_t GMaxDepth = 64;
constexpr size_t GMaxFields = 1U << 16;
constexpr size_t GMaxBytes = 16U << 20;
constexpr size_t GNameBytes = 8;
constexpr size_t GNodeBytes = 12;
constexpr size_t GTagFixedBytes = GNameBytes + sizeof(int32_t) + sizeof(uint8_t);
constexpr uint8_t GArrayIndex = 0x01;
constexpr uint8_t GPropertyGuid = 0x02;
constexpr uint8_t GBoolTrue = 0x10;

static_assert(GMaxBytes < static_cast<size_t>(std::numeric_limits<int32_t>::max()));

// Adding a typed descriptor pointer must not change existing C field layouts.
union PriorFieldStorage {
    lu_numeric_value numeric;
    uint8_t boolean;
    lu_name_ref name_value;
    lu_tagged_struct_children children;
};
using FieldStorage = decltype(lu_tagged_struct_field::value);
static_assert(sizeof(FieldStorage) == sizeof(PriorFieldStorage));
static_assert(alignof(FieldStorage) == alignof(PriorFieldStorage));

lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

NameRef internal_name(lu_name_ref name) noexcept {
    return {name.index, name.number};
}

bool existing_name(const Package& package, lu_name_ref name) noexcept {
    return package.names.get(name.index) != nullptr;
}

bool metadata_name(const Package& package, lu_name_ref name) {
    if (name.number < 0 || !existing_name(package, name) ||
        package.names.is_none(internal_name(name)))
        return false;
    const ValueResult<std::string> text = package.names.resolve_utf8({name.index, 0});
    return text && !text->empty() && text->find('\0') == std::string::npos;
}

bool matches(const Package& package, lu_name_ref name, std::string_view text) {
    if (name.number != 0 || !metadata_name(package, name))
        return false;
    const ValueResult<std::string> stored = package.names.resolve_utf8(internal_name(name));
    return stored && *stored == text;
}

bool type_guid_name(const Package& package, lu_name_ref name) {
    if (name.number != 0 || !metadata_name(package, name))
        return false;
    const ValueResult<std::string> stored = package.names.resolve_utf8(internal_name(name));
    if (!stored || stored->size() != 32)
        return false;
    bool nonzero = false;
    for (const char c : *stored) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return false;
        nonzero |= c != '0';
    }
    return nonzero;
}

char ascii_lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

using FieldIdentity = std::tuple<std::string, int32_t, int32_t>;

/** Validates caller data before each append. A single temporary byte buffer
 * holds the entire tree, so recursively nested payloads are not copied at
 * each level; each tag's known Size slot is patched in place. */
class Encoder {
  public:
    Encoder(const lu_package& handle, NameRef none, lu_error* out_error)
        : package_handle(handle), package(handle.package),
          max_depth(bounded_limit(effective_max_nesting_depth(handle.package.limits), GMaxDepth)),
          max_fields(bounded_limit(effective_max_value_nodes(handle.package.limits), GMaxFields)),
          writer(package.byte_swapped), terminator(none), error(out_error) {}

    lu_status fields(const lu_tagged_struct_field* input, size_t count, size_t depth) {
        if (depth > max_depth)
            return set_error(error, bounded_limit_error(ErrorCategory::invalid_argument,
                                                        "Tagged struct exceeds nesting limit",
                                                        GSection, "struct.depth", max_depth));
        if (count > max_fields - used_fields)
            return set_error(error, bounded_limit_error(ErrorCategory::invalid_argument,
                                                        "Tagged struct exceeds field limit",
                                                        GSection, "struct.fields", max_fields));
        if (count != 0 && input == nullptr)
            return fail(error, LU_ERROR_INVALID_ARGUMENT, "Missing tagged struct field records");

        used_fields += count;
        std::set<FieldIdentity> seen;
        for (size_t i = 0; i < count; ++i) {
            const lu_tagged_struct_field& field = input[i];
            if (!metadata_name(package, field.name) || field.array_index < 0)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Invalid field FName or array index");
            ValueResult<std::string> text = package.names.resolve_utf8({field.name.index, 0});
            if (!text || text->empty())
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Field name must not be empty");
            std::ranges::transform(*text, text->begin(), ascii_lower);
            if (!seen.emplace(std::move(*text), field.name.number, field.array_index).second)
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Duplicate field and array occurrence");
            const lu_status status = one(field, depth);
            if (status != LU_OK)
                return status;
        }
        if (!within_budget(GNameBytes))
            return fail(error, LU_ERROR_INVALID_ARGUMENT, "Tagged struct exceeds byte limit");
        writer.write_name_ref(terminator);
        return LU_OK;
    }

    [[nodiscard]] std::span<const uint8_t> bytes() const noexcept {
        return writer.view();
    }

  private:
    bool within_budget(size_t additional) const noexcept {
        return writer.size() <= GMaxBytes && additional <= GMaxBytes - writer.size();
    }

    void type_node(lu_name_ref name, int32_t child_count) {
        writer.write_name_ref(internal_name(name));
        writer.write_i32(child_count);
    }

    /** Validates the full typed field before adding it to the enclosing stream budget. */
    lu_status prepare_container(const lu_tagged_struct_field& field, size_t depth, size_t extra,
                                ModernContainerFieldWire& wire) {
        const lu_tagged_struct_container* descriptor = field.value.container;
        const size_t remaining_types = max_depth - depth + 1U;
        const size_t remaining_nodes = max_fields - used_fields;
        if (!descriptor || !descriptor->schema || !descriptor->type_names || !descriptor->nodes ||
            descriptor->schema_count < 2U || descriptor->node_count == 0U) {
            return fail(error, LU_ERROR_INVALID_ARGUMENT,
                        "Missing typed container field descriptor");
        }
        if (descriptor->schema_count > remaining_types ||
            descriptor->node_count > remaining_nodes || !within_budget(GTagFixedBytes + extra)) {
            return set_error(error, bounded_limit_error(
                                        ErrorCategory::unsupported_operation,
                                        "Typed container field exceeds the enclosing struct budget",
                                        GSection, "container.nodes", remaining_nodes));
        }

        const lu_name_ref root = descriptor->type_names[0];
        if (root.index != field.type_name.index || root.number != field.type_name.number)
            return fail(error, LU_ERROR_INVALID_ARGUMENT,
                        "Container root type FName disagrees with field");
        const size_t remaining_wire =
            GMaxBytes - static_cast<size_t>(writer.size()) - GTagFixedBytes - extra;
        const lu_status status = prepare_modern_container_field(
            package_handle, {descriptor->schema, descriptor->schema_count},
            {descriptor->type_names, descriptor->schema_count},
            {descriptor->nodes, descriptor->node_count},
            {remaining_types, remaining_nodes, remaining_wire}, wire, error);
        if (status == LU_OK)
            used_fields += descriptor->node_count;
        return status;
    }

    lu_status one(const lu_tagged_struct_field& field, size_t depth) {
        std::array<uint8_t, sizeof(uint64_t)> scalar{};
        size_t value_bytes = 0;
        const lu_tagged_struct_children* nested = nullptr;
        size_t type_nodes = 1;
        ModernContainerFieldWire container;
        uint8_t flags = 0;
        const size_t extra = (field.array_index != 0 ? sizeof(int32_t) : 0U) +
                             (field.property_guid_words ? 4U * sizeof(uint32_t) : 0U);
        switch (field.kind) {
        case LU_TAGGED_STRUCT_FIELD_NUMERIC: {
            const NumericType* type = numeric_type(field.value.numeric.kind);
            if (!type || !matches(package, field.type_name, type->name))
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Numeric field does not match its type FName");
            value_bytes = type->width;
            const lu_status status =
                lu_numeric_encode(&field.value.numeric, static_cast<uint8_t>(package.byte_swapped),
                                  scalar.data(), value_bytes, error);
            if (status != LU_OK)
                return status;
            break;
        }
        case LU_TAGGED_STRUCT_FIELD_BOOL:
            if (!matches(package, field.type_name, "BoolProperty") || field.value.boolean > 1)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Invalid plain BoolProperty");
            flags |= field.value.boolean != 0 ? GBoolTrue : 0;
            break;
        case LU_TAGGED_STRUCT_FIELD_NAME:
            if (!matches(package, field.type_name, "NameProperty") ||
                !existing_name(package, field.value.name_value))
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Invalid plain NameProperty");
            value_bytes = GNameBytes;
            break;
        case LU_TAGGED_STRUCT_FIELD_STRUCT: {
            if (!matches(package, field.type_name, "StructProperty"))
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Nested field requires StructProperty");
            nested = &field.value.children;
            if (!metadata_name(package, nested->struct_name) || nested->outer_count == 0 ||
                nested->outer_count > max_depth || nested->outers == nullptr ||
                (nested->type_guid && !type_guid_name(package, *nested->type_guid)))
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Invalid explicit struct identity or type GUID");
            for (size_t i = 0; i < nested->outer_count; ++i)
                if (!metadata_name(package, nested->outers[i]))
                    return fail(error, LU_ERROR_INVALID_ARGUMENT,
                                "Invalid explicit struct outer path");
            type_nodes = 2 + nested->outer_count + (nested->type_guid ? 1 : 0);
            if (depth == max_depth ||
                std::find(active.begin(), active.begin() + static_cast<ptrdiff_t>(depth), &field) !=
                    active.begin() + static_cast<ptrdiff_t>(depth))
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Recursive struct cycle or nesting limit");
            break;
        }
        case LU_TAGGED_STRUCT_FIELD_CONTAINER: {
            const lu_status status = prepare_container(field, depth, extra, container);
            if (status != LU_OK)
                return status;
            value_bytes = container.size;
            type_nodes = container.type.size();
            break;
        }
        default:
            return fail(error, LU_ERROR_UNSUPPORTED_OPERATION, "Unsupported tagged field encoding");
        }
        if (field.array_index != 0)
            flags |= GArrayIndex;
        Guid property_guid;
        if (const uint32_t* words = field.property_guid_words) {
            property_guid = {words[0], words[1], words[2], words[3]};
            if (property_guid.is_zero())
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Property GUID must be nonzero");
            flags |= GPropertyGuid;
        }
        if (!within_budget(GTagFixedBytes + GNodeBytes * type_nodes + extra + value_bytes))
            return fail(error, LU_ERROR_INVALID_ARGUMENT, "Tagged struct exceeds byte limit");

        writer.write_name_ref(internal_name(field.name));
        if (nested) {
            type_node(field.type_name, nested->type_guid ? 2 : 1);
            type_node(nested->struct_name, static_cast<int32_t>(nested->outer_count));
            for (size_t i = 0; i < nested->outer_count; ++i)
                type_node(nested->outers[i], 0);
            if (nested->type_guid)
                type_node(*nested->type_guid, 0);
        } else if (!container.type.empty()) {
            for (const ModernContainerTypeNode& type : container.type) {
                writer.write_name_ref(type.name);
                writer.write_i32(type.inner_count);
            }
        } else {
            type_node(field.type_name, 0);
        }

        const uint64_t size_position = writer.size();
        writer.write_i32(static_cast<int32_t>(value_bytes));
        writer.write_u8(flags);
        if (field.array_index != 0)
            writer.write_i32(field.array_index);
        if (field.property_guid_words)
            writer.write_guid(property_guid);

        if (nested) {
            const uint64_t begin = writer.size();
            active[depth] = &field;
            const lu_status status = fields(nested->fields, nested->field_count, depth + 1);
            active[depth] = nullptr;
            if (status != LU_OK)
                return status;
            const Status sized =
                writer.patch_i32(size_position, static_cast<int32_t>(writer.size() - begin));
            if (!sized)
                return set_error(error, sized.error());
        } else if (field.kind == LU_TAGGED_STRUCT_FIELD_NAME) {
            writer.write_name_ref(internal_name(field.value.name_value));
        } else if (!container.type.empty()) {
            writer.write_bytes(container.value());
        } else if (value_bytes != 0) {
            writer.write_bytes(std::span<const uint8_t>(scalar).first(value_bytes));
        }
        return LU_OK;
    }

    const lu_package& package_handle;
    const Package& package;
    const size_t max_depth;
    const size_t max_fields;
    BinaryWriter writer;
    const NameRef terminator;
    lu_error* const error;
    size_t used_fields = 0;
    std::array<const lu_tagged_struct_field*, GMaxDepth + 1> active{};
};

} // namespace

lu_status lu_package_encode_tagged_struct_value(const lu_package* package, lu_name_ref term_none,
                                                const lu_tagged_struct_field* fields,
                                                size_t field_count, uint8_t** out_data,
                                                size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !out_data || !out_size)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Missing package or output");
            if (!package->package.summary.versions.ue5_at_least(
                    ue5_version::kPropertyTagCompleteTypeName))
                return fail(error, LU_ERROR_UNSUPPORTED_VERSION,
                            "Tagged struct writer requires complete-type property tags");
            if ((package->package.summary.package_flags & package_flags::kForbiddenMask) != 0)
                return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Tagged struct writer requires a versioned editor package");
            if (!package->package.names.is_none(internal_name(term_none)))
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Terminator must be an exact None FName");

            Encoder encoder(*package, internal_name(term_none), error);
            const lu_status status = encoder.fields(fields, field_count, 0);
            if (status != LU_OK)
                return status;
            const std::span<const uint8_t> bytes = encoder.bytes();
            uint8_t* output = static_cast<uint8_t*>(std::malloc(bytes.size()));
            if (!output)
                return fail(error, LU_ERROR_INTERNAL, "Failed to allocate tagged struct bytes");
            std::memcpy(output, bytes.data(), bytes.size());
            *out_data = output;
            *out_size = bytes.size();
            return LU_OK;
        },
        GSection, "Unexpected tagged struct encoding failure");
}
