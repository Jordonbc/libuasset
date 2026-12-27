#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/numeric_types.h"
#include "package/package.h"
#include <libuasset/libuasset.h>

namespace libuasset {

struct TypeNameNode;

namespace container_detail {

/** Private container value kind aligned with the public typed-container vocabulary. */
enum class ContainerValueKind : std::uint32_t {
    unset = 0U,
    numeric = 1U,
    array = 2U,
    set = 3U,
    map = 4U,
    optional = 5U,
    map_pair = 6U,
    boolean = 7U,
    name = 8U,
    fstring = 9U,
    byte = 10U,
    enum_value = 11U,
    object = 12U,
    soft_path = 13U,
    structure = 14U,
};

/** Private schema-step flags selecting version-gated encodings and enum-backed bytes. */
inline constexpr std::uint32_t GStepFlagByteEnum = 1U << 0;
inline constexpr std::uint32_t GStepFlagOverrideRecord = 1U << 1;
inline constexpr std::uint32_t GStepFlagOverrideOmitShadowed = 1U << 2;
inline constexpr std::uint32_t GStepFlagLegacyInnerTag = 1U << 3;
inline constexpr std::uint32_t GStepAllFlags = GStepFlagByteEnum | GStepFlagOverrideRecord |
                                               GStepFlagOverrideOmitShadowed |
                                               GStepFlagLegacyInnerTag;

/** Private node flags for record membership and replacement forms. */
inline constexpr std::uint32_t GValueFlagSetRemoval = 1U << 0;
inline constexpr std::uint32_t GValueFlagMapRemoval = 1U << 1;
inline constexpr std::uint32_t GValueFlagMapReplaceSentinel = 1U << 2;
inline constexpr std::uint32_t GValueFlagOverrideDelta = 1U << 3;
inline constexpr std::uint32_t GValueFlagOverrideRemoved = 1U << 4;
inline constexpr std::uint32_t GValueFlagOverrideModified = 1U << 5;
inline constexpr std::uint32_t GValueFlagOverrideShadowed = 1U << 6;
inline constexpr std::uint32_t GValueFlagOverrideAdded = 1U << 7;
inline constexpr std::uint32_t GValueAllOverrideSections =
    GValueFlagOverrideRemoved | GValueFlagOverrideModified | GValueFlagOverrideShadowed |
    GValueFlagOverrideAdded;

/** Private edit operations and flags for one transactional container mutation. */
enum class ContainerEditOperation : std::uint32_t {
    replace_root = 1U,
    insert = 2U,
    remove = 3U,
    replace = 4U,
    resize = 5U,
    clear = 6U,
    optional_set = 7U,
    optional_unset = 8U,
};

enum class ContainerEditFlag : std::uint32_t { none = 0U, removal_list = 1U << 0 };

/** Private struct-element callback contract (canonical public signatures). */
using ContainerStructDecodeCallback = uasset_status (*)(void* user, const uasset_package* package,
                                                        std::uint8_t swapped, const void* schema,
                                                        const std::uint8_t* data, std::size_t size,
                                                        std::size_t* out_consumed,
                                                        uasset_error* error);
using ContainerStructEncodeCallback = uasset_status (*)(void* user, const uasset_package* package,
                                                        std::uint8_t swapped, const void* schema,
                                                        const void* context,
                                                        const std::uint8_t** out_data,
                                                        std::size_t* out_size, uasset_error* error);

struct ContainerStructCodec {
    void* user = nullptr;
    const void* schema = nullptr;
    ContainerStructDecodeCallback decode = nullptr;
    ContainerStructEncodeCallback encode = nullptr;
};

/** Private opaque package handle used only to forward struct callbacks. */
struct PackageCallbackHandle;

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
    ContainerValueKind kind = ContainerValueKind::numeric;
    NumericKind numeric_kind = NumericKind::none;
    std::uint32_t flags = 0U;
    std::string type_name;
    ContainerStructCodec struct_codec{};
    bool legacy_tag_present = false;
    NameRef legacy_property_name{};
    NameRef legacy_type_name{};
    NameRef legacy_inner_type_name{};
    NameRef legacy_value_type_name{};
    NameRef legacy_struct_name{};
    NameRef legacy_enum_name{};
    bool legacy_has_property_guid = false;
    Guid legacy_property_guid{};
    bool legacy_has_struct_guid = false;
    Guid legacy_struct_guid{};
    std::vector<TypeSpec> children;
};

/** Decoded or caller-supplied value tree node, with optional exact leaf bytes. */
struct Value {
    ContainerValueKind kind = ContainerValueKind::numeric;
    std::uint32_t flags = 0U;
    std::uint32_t member_flags = 0U;
    bool has_raw = false;
    std::vector<std::uint8_t> raw;
    NumericValue numeric{};
    std::uint8_t boolean = 0U;
    std::uint8_t byte = 0U;
    NameRef name{};
    /** Pre-encoded FString wire bytes translated at the adapter boundary. */
    std::vector<std::uint8_t> fstring;
    std::int32_t package_index = 0;
    std::span<const std::uint8_t> struct_data;
    const void* struct_context = nullptr;
    std::int32_t soft_path_table_index = -1;
    NameRef soft_path_package_name{};
    NameRef soft_path_asset_name{};
    std::span<const std::uint8_t> soft_path_sub_path;
    std::vector<Value> children;
};

/** One unary container write schema step, in outermost-first order. */
struct UnaryContainerSchemaStep {
    ContainerValueKind kind = ContainerValueKind::numeric;
    NumericKind numeric_kind = NumericKind::none;
};

/** One flat pre-order unary container value node. */
struct UnaryContainerValueNode {
    ContainerValueKind kind = ContainerValueKind::numeric;
    std::uint32_t child_count = 0U;
    NumericValue numeric{};
    std::uint8_t boolean = 0U;
    NameRef name{};
    /** Pre-encoded FString wire bytes translated at the adapter boundary. */
    std::vector<std::uint8_t> fstring;
};

/** Borrowed package context and effective bounds for one operation. */
struct Context {
    const Package* package = nullptr;
    const PackageCallbackHandle* handle = nullptr;
    bool swapped = false;
    Limits limits;
};

/** Builds the effective context from an optional package and byte order. */
Context make_context(const Package* package, bool swapped, const Limits* override_limits = nullptr);

/** Returns true when any schema step needs a package for validation or gating. */
bool schema_needs_package(const TypeSpec& type) noexcept;

/** Private schema step in flat pre-order. */
struct ContainerSchemaStep {
    ContainerValueKind kind = ContainerValueKind::numeric;
    NumericKind numeric_kind = NumericKind::none;
    std::uint32_t flags = 0U;
    const char* type_name = nullptr;
    ContainerStructCodec struct_codec{};
    bool legacy_tag_present = false;
    NameRef legacy_property_name{};
    NameRef legacy_type_name{};
    NameRef legacy_inner_type_name{};
    NameRef legacy_value_type_name{};
    NameRef legacy_struct_name{};
    NameRef legacy_enum_name{};
    bool legacy_has_property_guid = false;
    Guid legacy_property_guid{};
    bool legacy_has_struct_guid = false;
    Guid legacy_struct_guid{};
};

/** Private value node in depth-first pre-order. */
struct ContainerNodeValue {
    ContainerValueKind kind = ContainerValueKind::numeric;
    std::uint32_t flags = 0U;
    std::uint32_t member_flags = 0U;
    std::uint32_t child_count = 0U;
    NumericValue numeric{};
    std::uint8_t boolean = 0U;
    std::uint8_t byte = 0U;
    NameRef name{};
    /** Pre-encoded FString wire bytes translated at the adapter boundary. */
    std::vector<std::uint8_t> fstring;
    std::int32_t package_index = 0;
    std::span<const std::uint8_t> struct_data;
    const void* struct_context = nullptr;
    std::int32_t soft_path_table_index = -1;
    NameRef soft_path_package_name{};
    NameRef soft_path_asset_name{};
    std::span<const std::uint8_t> soft_path_sub_path;
};

/** Compiles the private flat pre-order schema, resolving explicit type names. */
ValueResult<TypeSpec> compile_public_schema(std::span<const ContainerSchemaStep> steps);

/** Builds a TypeSpec from a modern tag type tree; StructProperty uses codec. */
ValueResult<TypeSpec> compile_tag_schema(const TypeNameNode& root,
                                         const ContainerStructCodec* struct_codec);

/** Builds one value tree from flat pre-order public nodes, consuming all nodes. */
Status build_value_from_nodes(const TypeSpec& type, std::span<const ContainerNodeValue> nodes,
                              Value& out);

/** Builds one value tree prefix and returns exactly how many nodes it consumed. */
Status build_value_prefix(const TypeSpec& type, std::span<const ContainerNodeValue> nodes,
                          Value& out, std::size_t& consumed);

/** Encodes a complete value tree; output is local and only returned on success. */
ValueResult<std::vector<std::uint8_t>> encode_value(const TypeSpec& type, const Value& value,
                                                    const Context& context);

/** Decodes a complete value tree, validating all framing and leaves. */
ValueResult<Value> decode_value(const TypeSpec& type, std::span<const std::uint8_t> bytes,
                                const Context& context);

/** Builds one legacy inner property tag around generated element bytes. */
ValueResult<std::vector<std::uint8_t>>
build_legacy_tag(const TypeSpec& inner_type, const Value* inner_value, const TypeSpec& tag_owner,
                 const Context& context, std::size_t value_size);

/** Applies one structural mutation to an existing decoded value tree. */
Status apply_edit_operation(const TypeSpec& type, Value& root, ContainerEditOperation operation,
                            std::uint32_t target_node_index, std::uint32_t position,
                            ContainerEditFlag edit_flags,
                            std::span<const ContainerNodeValue> new_nodes, const Context& context);

/** Encodes a validated unary container write schema and node sequence. */
ValueResult<std::vector<std::uint8_t>>
encode_unary_container(std::span<const UnaryContainerSchemaStep> schema,
                       std::span<const UnaryContainerValueNode> nodes, bool byte_swapped,
                       const Package* name_package);

} // namespace container_detail
} // namespace libuasset
