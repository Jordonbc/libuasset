#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <libuasset/advanced/property/container_semantics.h>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

struct TypeNameNode;

namespace container_detail {

/** Shared default limits for container value operations. */
inline constexpr std::size_t GDefaultMaxContainerDepth = 32U;
inline constexpr std::size_t GDefaultMaxContainerNodes = 65536U;
inline constexpr std::uint64_t GDefaultMaxContainerElements = 1U << 20;
inline constexpr std::uint64_t GDefaultMaxContainerBytes = 8U << 20;
inline constexpr std::size_t GDefaultMaxContainerStrings = 8192U;
inline constexpr std::uint64_t GDefaultMaxContainerStringWire = 4U << 20;

/** Shared limits for one container decode/encode operation. */
struct Limits {
    std::size_t max_depth = GDefaultMaxContainerDepth;
    std::size_t max_nodes = GDefaultMaxContainerNodes;
    std::uint64_t max_container_elements = GDefaultMaxContainerElements;
    std::uint64_t max_value_bytes = GDefaultMaxContainerBytes;
    std::size_t max_strings = GDefaultMaxContainerStrings;
    std::uint64_t max_string_wire = GDefaultMaxContainerStringWire;
};

/** Shared container-codec error constructor. */
inline Error container_error(ErrorCategory category, const char* message, std::uint64_t offset = 0U,
                             bool has_offset = false) {
    Error error = make_error(category, message, "container-semantics");
    error.offset = offset;
    error.has_offset = has_offset;
    return error;
}

/** Resolved container schema node with recursive children and explicit hooks. */
struct TypeSpec {
    std::uint32_t kind = 0U;
    std::uint32_t numeric_kind = 0U;
    std::uint32_t flags = 0U;
    std::string type_name;
    const uasset_typed_container_struct_codec* struct_codec = nullptr;
    const uasset_typed_container_legacy_tag* legacy_tag = nullptr;
    std::vector<TypeSpec> children;
};

/** Decoded or caller-supplied value tree node, with optional exact leaf bytes. */
struct Value {
    std::uint32_t kind = 0U;
    std::uint32_t flags = 0U;
    std::uint32_t member_flags = 0U;
    bool has_raw = false;
    std::vector<std::uint8_t> raw;
    uasset_numeric_value numeric{};
    std::uint8_t boolean = 0U;
    std::uint8_t byte = 0U;
    NameRef name{};
    const uasset_fstring_value* fstring = nullptr;
    std::int32_t package_index = 0;
    const uasset_typed_container_struct_value* structure = nullptr;
    const uasset_typed_container_soft_path_value* soft_path = nullptr;
    std::vector<Value> children;
};

/** Borrowed package context and effective bounds for one operation. */
struct Context {
    const Package* package = nullptr;
    const uasset_package* handle = nullptr;
    bool swapped = false;
    Limits limits;
};

/** Builds the effective context from an optional package and byte order. */
Context make_context(const Package* package, bool swapped, const Limits* override_limits = nullptr);

/** Returns true when any schema step needs a package for validation or gating. */
bool schema_needs_package(const TypeSpec& type) noexcept;

/** Compiles the public flat pre-order schema, resolving explicit type names. */
ValueResult<TypeSpec> compile_public_schema(std::span<const uasset_typed_container_schema_step> steps);

/** Builds a TypeSpec from a modern tag type tree; StructProperty uses codec. */
ValueResult<TypeSpec> compile_tag_schema(const TypeNameNode& root,
                                         const uasset_typed_container_struct_codec* struct_codec);

/** Builds one value tree from flat pre-order public nodes, consuming all nodes. */
Status build_value_from_nodes(const TypeSpec& type, std::span<const uasset_typed_container_node> nodes,
                              Value& out);

/** Builds one value tree prefix and returns exactly how many nodes it consumed. */
Status build_value_prefix(const TypeSpec& type, std::span<const uasset_typed_container_node> nodes,
                          Value& out, std::size_t& consumed);

/** Encodes a complete value tree; output is local and only returned on success. */
ValueResult<std::vector<std::uint8_t>> encode_value(const TypeSpec& type, const Value& value,
                                                    const Context& context);

/** Decodes a complete value tree, validating all framing and leaves. */
ValueResult<Value> decode_value(const TypeSpec& type, std::span<const std::uint8_t> bytes,
                                const Context& context);

/** Builds one legacy inner property tag around generated element bytes. */
ValueResult<std::vector<std::uint8_t>>
build_legacy_tag(const TypeSpec& inner_type, const Value* inner_value,
                 const uasset_typed_container_legacy_tag* tag_desc, const Context& context,
                 std::size_t value_size);

/** Applies one structural mutation to an existing decoded value tree. */
Status apply_edit_operation(const TypeSpec& type, Value& root, std::uint32_t operation,
                            std::uint32_t target_node_index, std::uint32_t position,
                            std::uint32_t edit_flags,
                            std::span<const uasset_typed_container_node> new_nodes,
                            const Context& context);

} // namespace container_detail
} // namespace libuasset
