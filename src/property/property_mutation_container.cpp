// SPDX-License-Identifier: MPL-2.0

#include "property/property_mutation_internal.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/numeric_types.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "property/container_value_encode.h"
#include "property/container_value_wire.h"
#include "property/properties.h"

namespace libuasset::property_mutation_detail {

namespace {

constexpr std::uint8_t GMaxByteElement = 255U;

bool is_container_kind(container_detail::ContainerValueKind kind) noexcept {
    return kind == container_detail::ContainerValueKind::array ||
           kind == container_detail::ContainerValueKind::set ||
           kind == container_detail::ContainerValueKind::map ||
           kind == container_detail::ContainerValueKind::optional;
}

/** Compares two numeric values using only the union member selected by kind. */
bool numeric_values_equal(const NumericValue& left, const NumericValue& right) noexcept {
    if (left.kind != right.kind) {
        return false;
    }
    switch (left.kind) {
    case NumericKind::int8:
        return left.value.i8 == right.value.i8;
    case NumericKind::int16:
        return left.value.i16 == right.value.i16;
    case NumericKind::int32:
        return left.value.i32 == right.value.i32;
    case NumericKind::int64:
        return left.value.i64 == right.value.i64;
    case NumericKind::uint16:
        return left.value.u16 == right.value.u16;
    case NumericKind::uint32:
        return left.value.u32 == right.value.u32;
    case NumericKind::uint64:
        return left.value.u64 == right.value.u64;
    case NumericKind::float32:
        return left.value.f32 == right.value.f32;
    case NumericKind::float64:
        return left.value.f64 == right.value.f64;
    default:
        return false;
    }
}

/** Resolves the enum type path from a compiled container schema step. */
std::string resolved_enum_type_name(const container_detail::TypeSpec& spec) {
    return spec.enum_type_path.empty() ? spec.type_name : spec.enum_type_path;
}

/** Validates enum membership and resolves the approved entry FName. */
ValueResult<NameRef> enum_entry_name_ref(const Package& package, const MutationContext& context,
                                         std::string_view enum_type,
                                         const PropertyMutationValue& value) {
    if (value.kind != PropertyMutationValueKind::enum_name) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Enum leaf requires an enum entry name"));
    }
    const Status membership = require_enum_membership(package, context, enum_type, value.text);
    if (!membership) {
        return std::unexpected(membership.error());
    }
    const ValueResult<NameRef> name = existing_name(package, value.text);
    if (!name) {
        return std::unexpected(name.error());
    }
    return *name;
}

/** True when a type tree contains a reference that requires GUID-proof retarget. */
bool type_contains_lazy(const container_detail::TypeSpec& spec) noexcept {
    if (spec.type_name == "LazyObjectProperty") {
        return true;
    }
    for (const container_detail::TypeSpec& child : spec.children) {
        if (type_contains_lazy(child)) {
            return true;
        }
    }
    return false;
}

} // namespace

Status build_container_semantic(const Package& package, const MutationContext& context,
                                const container_detail::TypeSpec& spec,
                                const PropertyMutationValue& value, container_detail::Value& out) {
    out = container_detail::Value{};
    out.kind = spec.kind;
    out.flags = 0U;
    out.member_flags = 0U;
    switch (spec.kind) {
    case container_detail::ContainerValueKind::numeric: {
        const NumericType* type = numeric_type(spec.numeric_kind);
        if (type == nullptr) {
            return std::unexpected(
                mutation_error(ErrorCategory::unsupported_operation, "Unknown numeric leaf kind"));
        }
        const ValueResult<NumericValue> numeric = numeric_from_mutation(value, *type);
        if (!numeric) {
            return std::unexpected(numeric.error());
        }
        out.numeric = *numeric;
        return {};
    }
    case container_detail::ContainerValueKind::boolean: {
        if (value.kind != PropertyMutationValueKind::boolean) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Replacement value is not a Boolean"));
        }
        out.boolean = value.boolean ? 1U : 0U;
        return {};
    }
    case container_detail::ContainerValueKind::byte: {
        if (container_detail::is_byte_enum(spec)) {
            const ValueResult<NameRef> name =
                enum_entry_name_ref(package, context, resolved_enum_type_name(spec), value);
            if (!name) {
                return std::unexpected(name.error());
            }
            out.name = *name;
            return {};
        }
        if (value.kind != PropertyMutationValueKind::unsigned_integer ||
            value.unsigned_integer > GMaxByteElement) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Byte leaf requires an unsigned byte"));
        }
        out.byte = static_cast<std::uint8_t>(value.unsigned_integer);
        return {};
    }
    case container_detail::ContainerValueKind::name: {
        if (value.kind != PropertyMutationValueKind::name) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "Name leaf requires a name"));
        }
        const ValueResult<NameRef> name = existing_name(package, value.text);
        if (!name) {
            return std::unexpected(name.error());
        }
        out.name = *name;
        return {};
    }
    case container_detail::ContainerValueKind::enum_value: {
        const ValueResult<NameRef> name =
            enum_entry_name_ref(package, context, resolved_enum_type_name(spec), value);
        if (!name) {
            return std::unexpected(name.error());
        }
        out.name = *name;
        return {};
    }
    case container_detail::ContainerValueKind::fstring: {
        if (value.kind != PropertyMutationValueKind::string) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "FString leaf requires a string"));
        }
        const ValueResult<FString> string = FString::from_utf8(value.text);
        if (!string) {
            return std::unexpected(string.error());
        }
        BinaryWriter writer(package.byte_swapped);
        const VersionView versions(package.summary.versions, package.summary.custom_versions);
        const SerializationContext archive_context(versions, package.limits);
        SaveArchive archive(writer, archive_context);
        const Status written = archive.fstring(*string);
        if (!written) {
            return written;
        }
        out.fstring = writer.take_bytes();
        return {};
    }
    case container_detail::ContainerValueKind::object: {
        if (value.kind != PropertyMutationValueKind::reference) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Object leaf requires a reference"));
        }
        const ValueResult<std::int32_t> index =
            reference_index_for(package, value.reference_is_null, value.text);
        if (!index) {
            return std::unexpected(index.error());
        }
        if (type_contains_lazy(spec)) {
            const Status proven = reject_unproved_reference_retarget(*index);
            if (!proven) {
                return proven;
            }
        }
        out.package_index = *index;
        return {};
    }
    case container_detail::ContainerValueKind::structure: {
        if (value.kind != PropertyMutationValueKind::raw_bytes) {
            return std::unexpected(
                mutation_error(ErrorCategory::unsupported_operation,
                               "Struct container element requires raw bytes or a nested path"));
        }
        out.has_raw = true;
        out.raw = value.bytes;
        return {};
    }
    default:
        return std::unexpected(
            mutation_error(ErrorCategory::unsupported_operation,
                           "Nested container replacement requires a nested path or raw bytes"));
    }
}

/** Refuses all semantic edits within override-mode container records. */
Status require_structural_container(const container_detail::TypeSpec& spec) {
    if ((spec.flags & container_detail::GStepFlagOverrideRecord) != 0U) {
        return std::unexpected(
            mutation_error(ErrorCategory::unsupported_operation,
                           "Override-mode container records cannot be structurally edited"));
    }
    return {};
}

namespace {

ValueResult<bool> apply_container_step(const Package& package, const MutationContext& context,
                                       const container_detail::TypeSpec& spec,
                                       container_detail::Value& value, const PropertyPath& path,
                                       std::size_t pos, const PropertyMutation& mutation) {
    if (pos >= path.size() || pos >= GMaxMutationPathDepth) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument,
                           "Path ended or exceeded the mutation depth inside a container"));
    }
    const PropertyPathSegment& segment = path[pos];
    const bool last = pos + 1U == path.size();
    const Status editable = require_structural_container(spec);
    if (!editable) {
        return std::unexpected(editable.error());
    }
    switch (spec.kind) {
    case container_detail::ContainerValueKind::array: {
        if (segment.kind != PropertyPathSegment::Kind::container_element) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Array requires a container_element step"));
        }
        if (last) {
            if (mutation.operation == PropertyEditOperation::replace) {
                if (segment.index >= value.children.size()) {
                    return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                          "Array position is out of range"));
                }
                container_detail::Value unit;
                const Status built = build_container_semantic(package, context, spec.children[0],
                                                              mutation.value, unit);
                if (!built) {
                    return std::unexpected(built.error());
                }
                value.children[segment.index] = std::move(unit);
                return true;
            }
            if (mutation.operation == PropertyEditOperation::insert) {
                if (segment.index > value.children.size()) {
                    return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                          "Array insert position is out of range"));
                }
                container_detail::Value unit;
                const Status built = build_container_semantic(package, context, spec.children[0],
                                                              mutation.value, unit);
                if (!built) {
                    return std::unexpected(built.error());
                }
                value.children.insert(value.children.begin() + segment.index, std::move(unit));
                return true;
            }
            if (mutation.operation == PropertyEditOperation::remove) {
                if (segment.index >= value.children.size()) {
                    return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                          "Array remove position is out of range"));
                }
                value.children.erase(value.children.begin() + segment.index);
                return true;
            }
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Unsupported array edit operation"));
        }
        if (segment.index >= value.children.size()) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "Array position is out of range"));
        }
        container_detail::Value& child = value.children[segment.index];
        const container_detail::TypeSpec& child_spec = spec.children[0];
        if (path[pos + 1U].kind == PropertyPathSegment::Kind::field) {
            if (child_spec.kind != container_detail::ContainerValueKind::structure) {
                return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                      "Field path step requires a struct element"));
            }
            const ValueResult<std::vector<std::uint8_t>> edited = edit_struct_body(
                package, context, TaggedPropertyTag{}, child.raw,
                PropertyPath(path.begin() + static_cast<std::ptrdiff_t>(pos + 1U), path.end()), 0U,
                mutation);
            if (!edited) {
                return std::unexpected(edited.error());
            }
            child.has_raw = true;
            child.raw = *edited;
            return true;
        }
        if (is_container_kind(child_spec.kind)) {
            return apply_container_step(package, context, child_spec, child, path, pos + 1U,
                                        mutation);
        }
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Nested container path is not supported"));
    }
    case container_detail::ContainerValueKind::set: {
        if (segment.kind != PropertyPathSegment::Kind::container_element) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Set requires a container_element step"));
        }
        std::vector<std::size_t> indices;
        for (std::size_t index = 0U; index < value.children.size(); ++index) {
            if (value.children[index].member_flags == 0U) {
                indices.push_back(index);
            }
        }
        if (last) {
            if (mutation.operation == PropertyEditOperation::replace) {
                if (segment.index >= indices.size()) {
                    return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                          "Set position is out of range"));
                }
                container_detail::Value unit;
                const Status built = build_container_semantic(package, context, spec.children[0],
                                                              mutation.value, unit);
                if (!built) {
                    return std::unexpected(built.error());
                }
                value.children[indices[segment.index]] = std::move(unit);
                value.children[indices[segment.index]].member_flags = 0U;
                return true;
            }
            if (mutation.operation == PropertyEditOperation::insert) {
                if (segment.index > indices.size()) {
                    return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                          "Set insert position is out of range"));
                }
                container_detail::Value unit;
                const Status built = build_container_semantic(package, context, spec.children[0],
                                                              mutation.value, unit);
                if (!built) {
                    return std::unexpected(built.error());
                }
                unit.member_flags = 0U;
                const std::size_t at =
                    segment.index < indices.size() ? indices[segment.index] : value.children.size();
                value.children.insert(value.children.begin() + static_cast<std::ptrdiff_t>(at),
                                      std::move(unit));
                return true;
            }
            if (mutation.operation == PropertyEditOperation::remove) {
                if (segment.index >= indices.size()) {
                    return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                          "Set remove position is out of range"));
                }
                value.children.erase(value.children.begin() +
                                     static_cast<std::ptrdiff_t>(indices[segment.index]));
                return true;
            }
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "Unsupported set edit operation"));
        }
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Nested set path is not supported"));
    }
    case container_detail::ContainerValueKind::map: {
        const bool key_step = segment.kind == PropertyPathSegment::Kind::map_key;
        const bool value_step = segment.kind == PropertyPathSegment::Kind::map_value;
        const bool entry_step = segment.kind == PropertyPathSegment::Kind::container_element;
        if (!key_step && !value_step && !entry_step) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument,
                               "Map requires a map_key, map_value or container_element step"));
        }
        std::vector<std::size_t> entries;
        for (std::size_t index = 0U; index < value.children.size(); ++index) {
            if (value.children[index].kind == container_detail::ContainerValueKind::map_pair) {
                entries.push_back(index);
            }
        }
        if (entry_step && last && mutation.operation == PropertyEditOperation::insert) {
            if (segment.index > entries.size()) {
                return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                      "Map insertion position is out of range"));
            }
            if (!mutation.value.map_key || !mutation.value.map_value) {
                return std::unexpected(mutation_error(
                    ErrorCategory::invalid_argument,
                    "Map insertion requires independent key and value mutation values"));
            }
            container_detail::Value pair;
            pair.kind = container_detail::ContainerValueKind::map_pair;
            pair.flags = 0U;
            pair.member_flags = 0U;
            pair.children.resize(2U);
            const Status key_built = build_container_semantic(
                package, context, spec.children[0], *mutation.value.map_key, pair.children[0]);
            if (!key_built) {
                return std::unexpected(key_built.error());
            }
            const Status value_built = build_container_semantic(
                package, context, spec.children[1], *mutation.value.map_value, pair.children[1]);
            if (!value_built) {
                return std::unexpected(value_built.error());
            }
            for (const std::size_t index : entries) {
                const container_detail::Value& existing = value.children[index];
                const container_detail::Value& key = pair.children[0];
                const container_detail::Value& old_key = existing.children[0];
                if (key.kind != old_key.kind) {
                    continue;
                }
                bool equal = false;
                switch (key.kind) {
                case container_detail::ContainerValueKind::numeric:
                    equal = numeric_values_equal(key.numeric, old_key.numeric);
                    break;
                case container_detail::ContainerValueKind::boolean:
                    equal = key.boolean == old_key.boolean;
                    break;
                case container_detail::ContainerValueKind::byte:
                    equal = key.byte == old_key.byte;
                    break;
                case container_detail::ContainerValueKind::name:
                case container_detail::ContainerValueKind::enum_value:
                    equal = key.name == old_key.name;
                    break;
                case container_detail::ContainerValueKind::object:
                    equal = key.package_index == old_key.package_index;
                    break;
                default:
                    equal = key.raw == old_key.raw;
                    break;
                }
                if (equal) {
                    return std::unexpected(
                        mutation_error(ErrorCategory::invalid_argument,
                                       "Map insertion key duplicates an active entry"));
                }
            }
            const std::size_t at =
                segment.index < entries.size() ? entries[segment.index] : value.children.size();
            value.children.insert(value.children.begin() + static_cast<std::ptrdiff_t>(at),
                                  std::move(pair));
            return true;
        }
        if (segment.index >= entries.size()) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Map entry position is out of range"));
        }
        container_detail::Value& pair = value.children[entries[segment.index]];
        if (last) {
            if (mutation.operation == PropertyEditOperation::remove) {
                if (!entry_step) {
                    return std::unexpected(mutation_error(
                        ErrorCategory::invalid_argument,
                        "Map entry removal requires a container_element entry step"));
                }
                value.children.erase(value.children.begin() +
                                     static_cast<std::ptrdiff_t>(entries[segment.index]));
                return true;
            }
            if (mutation.operation != PropertyEditOperation::replace) {
                return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                                      "Map entry insertion is unsupported"));
            }
            if (key_step) {
                container_detail::Value unit;
                const Status built = build_container_semantic(package, context, spec.children[0],
                                                              mutation.value, unit);
                if (!built) {
                    return std::unexpected(built.error());
                }
                pair.children[0] = std::move(unit);
                return true;
            }
            if (value_step) {
                container_detail::Value unit;
                const Status built = build_container_semantic(package, context, spec.children[1],
                                                              mutation.value, unit);
                if (!built) {
                    return std::unexpected(built.error());
                }
                pair.children[1] = std::move(unit);
                return true;
            }
            return std::unexpected(mutation_error(
                ErrorCategory::unsupported_operation,
                "Whole map pair replacement requires independently addressed key and value edits"));
        }
        const container_detail::TypeSpec& child_spec =
            key_step ? spec.children[0] : spec.children[1];
        if (entry_step) {
            return std::unexpected(mutation_error(
                ErrorCategory::invalid_argument,
                "Map entry step cannot be followed by nested path segments; address key or value"));
        }
        container_detail::Value& child = pair.children[key_step ? 0U : 1U];
        if (path[pos + 1U].kind == PropertyPathSegment::Kind::field) {
            if (child_spec.kind != container_detail::ContainerValueKind::structure) {
                return std::unexpected(
                    mutation_error(ErrorCategory::invalid_argument,
                                   "Field path step requires a struct map element"));
            }
            const ValueResult<std::vector<std::uint8_t>> edited = edit_struct_body(
                package, context, TaggedPropertyTag{}, child.raw,
                PropertyPath(path.begin() + static_cast<std::ptrdiff_t>(pos + 1U), path.end()), 0U,
                mutation);
            if (!edited) {
                return std::unexpected(edited.error());
            }
            child.has_raw = true;
            child.raw = *edited;
            return true;
        }
        if (is_container_kind(child_spec.kind)) {
            return apply_container_step(package, context, child_spec, child, path, pos + 1U,
                                        mutation);
        }
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Nested map path is not supported"));
    }
    case container_detail::ContainerValueKind::optional: {
        if (segment.kind != PropertyPathSegment::Kind::optional_value || segment.index != 0U) {
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Optional value step must select index zero"));
        }
        if (value.children.empty()) {
            return std::unexpected(
                mutation_error(ErrorCategory::invalid_argument, "Optional value is absent"));
        }
        if (last) {
            if (mutation.operation == PropertyEditOperation::replace) {
                container_detail::Value unit;
                const Status built = build_container_semantic(package, context, spec.children[0],
                                                              mutation.value, unit);
                if (!built) {
                    return std::unexpected(built.error());
                }
                value.children[0] = std::move(unit);
                return true;
            }
            return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                                  "Unsupported optional value edit operation"));
        }
        if (path[pos + 1U].kind == PropertyPathSegment::Kind::field) {
            if (spec.children[0].kind != container_detail::ContainerValueKind::structure) {
                return std::unexpected(
                    mutation_error(ErrorCategory::invalid_argument,
                                   "Field path step requires a struct optional value"));
            }
            container_detail::Value& child = value.children[0];
            const ValueResult<std::vector<std::uint8_t>> edited = edit_struct_body(
                package, context, TaggedPropertyTag{}, child.raw,
                PropertyPath(path.begin() + static_cast<std::ptrdiff_t>(pos + 1U), path.end()), 0U,
                mutation);
            if (!edited) {
                return std::unexpected(edited.error());
            }
            child.has_raw = true;
            child.raw = *edited;
            return true;
        }
        if (is_container_kind(spec.children[0].kind)) {
            container_detail::Value& child = value.children[0];
            return apply_container_step(package, context, spec.children[0], child, path, pos + 1U,
                                        mutation);
        }
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Nested optional path is not supported"));
    }
    default:
        return std::unexpected(
            mutation_error(ErrorCategory::unsupported_operation, "Container kind is not editable"));
    }
}

void install_tagged_struct_codec(container_detail::TypeSpec& spec, const Package& package);

} // namespace

ValueResult<container_detail::TypeSpec> compile_container_schema(const Package& package,
                                                                 const TaggedPropertyTag& tag) {
    if (tag.modern) {
        if (tag.type_tree.size() != 1U) {
            return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                                  "Container type tree is unsupported"));
        }
        return container_detail::compile_tag_schema(tag.type_tree.front(), nullptr);
    }
    auto resolve = [&](const NameRef& ref, std::string& out) -> Status {
        const ValueResult<std::string> resolved = package.names.resolve_utf8(ref);
        if (!resolved) {
            return std::unexpected(resolved.error());
        }
        out = *resolved;
        return {};
    };
    auto make_node = [&](NameRef ref, TypeNameNode& node) -> Status {
        node.name = ref;
        return resolve(ref, node.name_text);
    };
    TypeNameNode root;
    Status status = make_node(tag.legacy_type, root);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (tag.root_type_name == "ArrayProperty" || tag.root_type_name == "SetProperty" ||
        tag.root_type_name == "OptionalProperty") {
        TypeNameNode inner;
        status = make_node(tag.legacy_inner_type, inner);
        if (!status) {
            return std::unexpected(status.error());
        }
        const ValueResult<std::string> inner_text =
            package.names.resolve_utf8(tag.legacy_inner_type);
        if (inner_text && *inner_text == "StructProperty" && tag.has_legacy_struct_name) {
            TypeNameNode struct_name;
            status = make_node(tag.legacy_struct_name, struct_name);
            if (!status) {
                return std::unexpected(status.error());
            }
            inner.children.push_back(std::move(struct_name));
        }
        root.children.push_back(std::move(inner));
    } else if (tag.root_type_name == "MapProperty") {
        TypeNameNode key;
        TypeNameNode value;
        status = make_node(tag.legacy_inner_type, key);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = make_node(tag.legacy_value_type, value);
        if (!status) {
            return std::unexpected(status.error());
        }
        root.children.push_back(std::move(key));
        root.children.push_back(std::move(value));
    } else {
        return std::unexpected(mutation_error(ErrorCategory::unsupported_operation,
                                              "Legacy container tag is unsupported"));
    }
    ValueResult<container_detail::TypeSpec> compiled =
        container_detail::compile_tag_schema(root, nullptr);
    if (!compiled) {
        return compiled;
    }
    install_tagged_struct_codec(*compiled, package);
    return compiled;
}

namespace {

Status decode_tagged_container_struct(void* user, const container_detail::PackageCallbackHandle*,
                                      std::uint8_t swapped, const void*, const std::uint8_t* data,
                                      std::size_t size, std::size_t* out_consumed) {
    if (user == nullptr || data == nullptr || out_consumed == nullptr) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument, "Struct decode context is invalid"));
    }
    const Package& package = *static_cast<const Package*>(user);
    if (package.byte_swapped != (swapped != 0U)) {
        return std::unexpected(
            mutation_error(ErrorCategory::invalid_argument, "Struct element byte order disagrees"));
    }
    Diagnostics diagnostics;
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
        std::span<const std::uint8_t>(data, size), false, versions, package.names, package.limits,
        diagnostics, package.byte_swapped, false);
    if (!parsed || parsed->consumed_size == 0U) {
        return std::unexpected(mutation_error(ErrorCategory::malformed_property,
                                              "Struct element is not a tagged stream"));
    }
    *out_consumed = static_cast<std::size_t>(parsed->consumed_size);
    return {};
}

void install_tagged_struct_codec(container_detail::TypeSpec& spec, const Package& package) {
    if (spec.kind == container_detail::ContainerValueKind::structure) {
        spec.struct_codec.user = const_cast<Package*>(&package);
        spec.struct_codec.decode = &decode_tagged_container_struct;
        return;
    }
    for (container_detail::TypeSpec& child : spec.children) {
        install_tagged_struct_codec(child, package);
    }
}

Status capture_legacy_inner_metadata(const Package& package, const TaggedPropertyTag& tag,
                                     std::span<const std::uint8_t> value_bytes,
                                     container_detail::TypeSpec& schema) {
    if (tag.root_type_name == "MapProperty" || tag.root_type_name == "SetProperty") {
        return std::unexpected(mutation_error(
            ErrorCategory::unsupported_operation,
            "Legacy map/set inner-tag metadata cannot be derived from stored bytes"));
    }
    if (tag.root_type_name == "ArrayProperty" &&
        schema.children.front().kind != container_detail::ContainerValueKind::structure) {
        schema.legacy_tag_present = false;
        schema.flags &= ~container_detail::GStepFlagLegacyInnerTag;
        return {};
    }
    BinaryReader reader(value_bytes, package.byte_swapped);
    if (tag.root_type_name == "ArrayProperty") {
        std::int32_t count = 0;
        if (!reader.read_i32(count) || count < 0) {
            return std::unexpected(
                mutation_error(ErrorCategory::malformed_property, "Legacy array count is invalid"));
        }
    } else {
        bool present = false;
        if (!reader.read_bool32(present)) {
            return std::unexpected(mutation_error(ErrorCategory::malformed_property,
                                                  "Legacy optional presence is invalid"));
        }
        if (!present) {
            schema.legacy_tag_present = true;
            schema.flags |= container_detail::GStepFlagLegacyInnerTag;
            return {};
        }
    }
    Diagnostics diagnostics;
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    ValueResult<TaggedPropertyTag> inner = parse_single_legacy_property_tag(
        reader, versions, package.names, package.limits, diagnostics);
    if (!inner) {
        return std::unexpected(inner.error());
    }
    if (inner->root_type_name == "StructProperty" && !inner->has_legacy_struct_name) {
        return std::unexpected(
            mutation_error(ErrorCategory::unsupported_operation,
                           "Legacy struct inner tag lacks authoritative stored struct name"));
    }
    schema.flags |= container_detail::GStepFlagLegacyInnerTag;
    schema.legacy_tag_present = true;
    schema.legacy_property_name = inner->name;
    schema.legacy_type_name = inner->legacy_type;
    schema.legacy_inner_type_name = inner->legacy_inner_type;
    schema.legacy_value_type_name = inner->legacy_value_type;
    schema.legacy_struct_name = inner->legacy_struct_name;
    schema.legacy_enum_name = inner->legacy_enum_name;
    schema.legacy_has_struct_guid = inner->has_legacy_struct_guid;
    schema.legacy_struct_guid = inner->legacy_struct_guid;
    schema.legacy_has_property_guid = inner->has_property_guid;
    schema.legacy_property_guid = inner->property_guid;
    return {};
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
edit_container_path(const Package& package, const MutationContext& context,
                    const TaggedPropertyTag& tag, std::span<const std::uint8_t> value_bytes,
                    const PropertyPath& path, std::size_t pos, const PropertyMutation& mutation) {
    ValueResult<container_detail::TypeSpec> schema = compile_container_schema(package, tag);
    if (!schema) {
        return std::unexpected(schema.error());
    }
    if (!tag.modern) {
        const Status captured = capture_legacy_inner_metadata(package, tag, value_bytes, *schema);
        if (!captured) {
            return std::unexpected(captured.error());
        }
    }
    if (tag.has_overridable_information && tag.experimental_overridable_logic &&
        (schema->kind == container_detail::ContainerValueKind::array ||
         schema->kind == container_detail::ContainerValueKind::map)) {
        schema->flags |= container_detail::GStepFlagOverrideRecord;
    }
    const container_detail::Context wire_context =
        container_detail::make_context(&package, package.byte_swapped);
    ValueResult<container_detail::Value> decoded =
        container_detail::decode_value(*schema, value_bytes, wire_context);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    if (path[pos].kind == PropertyPathSegment::Kind::field) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Field path step does not address a container"));
    }
    const ValueResult<bool> stepped =
        apply_container_step(package, context, *schema, *decoded, path, pos, mutation);
    if (!stepped) {
        return std::unexpected(stepped.error());
    }
    return container_detail::encode_value(*schema, *decoded, wire_context);
}

ValueResult<std::vector<std::uint8_t>> edit_optional_root(const Package& package,
                                                          const MutationContext& context,
                                                          const TaggedPropertyTag& tag,
                                                          std::span<const std::uint8_t> value_bytes,
                                                          const PropertyMutation& mutation) {
    ValueResult<container_detail::TypeSpec> schema = compile_container_schema(package, tag);
    if (!schema) {
        return std::unexpected(schema.error());
    }
    if (!tag.modern) {
        const Status captured = capture_legacy_inner_metadata(package, tag, value_bytes, *schema);
        if (!captured) {
            return std::unexpected(captured.error());
        }
    }
    if (schema->kind != container_detail::ContainerValueKind::optional) {
        return std::unexpected(mutation_error(ErrorCategory::invalid_argument,
                                              "Optional operation requires an optional value"));
    }
    const container_detail::Context wire_context =
        container_detail::make_context(&package, package.byte_swapped);
    ValueResult<container_detail::Value> decoded =
        container_detail::decode_value(*schema, value_bytes, wire_context);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    if (mutation.operation == PropertyEditOperation::optional_unset) {
        decoded->children.clear();
        decoded->flags = 0U;
    } else {
        container_detail::Value child;
        const Status built =
            build_container_semantic(package, context, schema->children[0], mutation.value, child);
        if (!built) {
            return std::unexpected(built.error());
        }
        decoded->children.clear();
        decoded->children.push_back(std::move(child));
        decoded->flags = 0U;
    }
    return container_detail::encode_value(*schema, *decoded, wire_context);
}

} // namespace libuasset::property_mutation_detail
