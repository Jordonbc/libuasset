// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/container_semantics.h>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/versioning.h"

#include "property/container_value_wire.h"
#include "property/property_values.h"
#include "property/property_values_detail.h"

namespace {

using libuasset::ErrorCategory;
using libuasset::GValueMaxBytes;
using libuasset::Package;
using libuasset::ParseLimits;
using libuasset::PropertyTypeSpec;
using libuasset::Status;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_public_value_type_descriptor;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::value_detail::build_property_type_spec;
using libuasset::value_detail::decode_tagged_field;
using libuasset::value_detail::decode_typed_value;
using libuasset::value_detail::DecodeState;
using libuasset::value_detail::validate_decoded_value;

constexpr const char* GSection = "container-schema";
constexpr std::uint64_t GMaxStreamBytes = 16U << 20;
constexpr std::size_t GContainerTypeCount = 4U;

/** True for the documented container and optional property type names. */
bool is_container_type(std::string_view name) noexcept {
    static constexpr std::string_view GNames[GContainerTypeCount] = {
        "ArrayProperty", "SetProperty", "MapProperty", "OptionalProperty"};
    for (const std::string_view candidate : GNames) {
        if (candidate == name) {
            return true;
        }
    }
    return false;
}

/** Replaces unresolved legacy shallow placeholders with caller schema nodes. */
Status resolve_legacy_type(PropertyTypeSpec& stored, const PropertyTypeSpec& schema) {
    if (stored.name != schema.name) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::schema_unresolved,
            "Caller schema type does not match the stored container type tree", GSection));
    }
    if (stored.legacy && stored.children.empty()) {
        stored = schema;
        return {};
    }
    if (!is_container_type(stored.name)) {
        if (!stored.legacy && stored.name == "ByteProperty" &&
            stored.children.size() != schema.children.size()) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::schema_unresolved,
                "Caller ByteProperty schema contradicts the stored modern byte form", GSection));
        }
        return {};
    }
    if (stored.children.size() != schema.children.size()) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::schema_unresolved,
            "Caller schema container arity does not match the stored type tree", GSection));
    }
    for (std::size_t index = 0U; index < stored.children.size(); ++index) {
        const Status resolved = resolve_legacy_type(stored.children[index], schema.children[index]);
        if (!resolved) {
            return resolved;
        }
    }
    return {};
}

/**
 * Decodes the read-only legacy OptionProperty conversion with caller schema.
 */
uasset_status decode_legacy_option_property(const uasset_package* package,
                                            const TaggedPropertyTag& tag,
                                            std::span<const std::uint8_t> value_bytes,
                                            const PropertyTypeSpec& schema,
                                            uasset_property_value** out_value,
                                            uasset_error* error) {
    if (schema.children.size() != 1U) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "OptionProperty schema must carry one inner value type", GSection);
    }
    const std::int32_t version =
        libuasset::container_detail::legacy_option_property_version(package->package);
    if (version < libuasset::custom_version::kLegacyFOptionPropertyBeforeCustomVersionWasAdded ||
        version > libuasset::custom_version::kLegacyFOptionPropertyLatest) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "OptionProperty custom version is outside the documented 0..3 range",
                            GSection);
    }
    const PropertyTypeSpec& inner = schema.children[0];
    PropertyTypeSpec display;
    display.name = "OptionProperty";
    display.legacy = true;
    display.children.push_back(inner);
    DecodeState state(package->package, package->package.limits);
    state.doc.byte_swapped = package->package.byte_swapped;
    state.doc.value_bytes.assign(value_bytes.begin(), value_bytes.end());
    const ValueResult<std::uint32_t> root_result = state.create_node(
        libuasset::GValueNoIndex, libuasset::GValueKindOptional, libuasset::GValueRoleRoot, 0U);
    if (!root_result) {
        return set_error(error, root_result.error());
    }
    const std::uint32_t root = *root_result;
    libuasset::BinaryReader reader(value_bytes, package->package.byte_swapped);
    // For version < 3 the documented heuristic classifies ObjectProperty as
    // non-nullable and ClassProperty as nullable; only version < 2 uses the
    // presence-free direct object-reference path.
    const bool non_nullable =
        version <
            libuasset::custom_version::kLegacyFOptionPropertyAlwaysSavingIsSetForFObjectProperty &&
        inner.name == "ObjectProperty";
    bool present = false;
    const std::size_t node_mark = state.doc.nodes.size();
    const std::size_t text_mark = state.doc.text_pool.size();
    const auto decode_inner = [&]() -> ValueResult<std::uint32_t> {
        return decode_typed_value(state, reader, 0U, inner, root,
                                  libuasset::GValueRoleOptionalValue, 1U, true, nullptr);
    };
    if (non_nullable) {
        const ValueResult<std::uint32_t> child = decode_inner();
        if (!child) {
            return set_error(error, child.error());
        }
        present = true;
        state.attach_child(root, *child);
    } else {
        if (!reader.read_bool32(present)) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "OptionProperty presence must be the archive boolean 0 or 1",
                                GSection);
        }
        if (version < libuasset::custom_version::kLegacyFOptionPropertyConditionalSerializeValue) {
            const ValueResult<std::uint32_t> child = decode_inner();
            if (!child) {
                return set_error(error, child.error());
            }
            if (present) {
                state.attach_child(root, *child);
            } else {
                state.doc.nodes.resize(node_mark);
                state.doc.text_pool.resize(text_mark);
            }
        } else if (present) {
            const ValueResult<std::uint32_t> child = decode_inner();
            if (!child) {
                return set_error(error, child.error());
            }
            state.attach_child(root, *child);
        }
    }
    if (!reader.at_end()) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "OptionProperty value did not consume its exact serialized Size",
                            GSection);
    }
    if (present) {
        state.doc.nodes[root].flags |= libuasset::GValueFlagOptionalPresent;
    }
    const Status metadata = state.apply_tag_metadata(root, tag, display, true);
    if (!metadata) {
        return set_error(error, metadata.error());
    }
    state.finish_value(root, 0U, value_bytes.size());
    validate_decoded_value(state, root);
    state.doc.diagnostics = state.diagnostics.items();
    std::unique_ptr<uasset_property_value> result = std::make_unique<uasset_property_value>();
    result->document = std::move(state.doc);
    *out_value = result.release();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_decode_container_value_with_schema(
    const uasset_package* package, const uasset_tagged_stream_range* range,
    uint32_t property_ordinal, const uasset_value_type_desc* stored_schema,
    uasset_property_value** out_value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || stored_schema == nullptr ||
                out_value == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, tagged range, stored schema and output are required",
                                    GSection);
            }
            if (range->length > GMaxStreamBytes) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Tagged stream exceeds the bounded decode stream size",
                                    GSection);
            }
            const ValueResult<PropertyTypeSpec> schema =
                parse_public_value_type_descriptor(stored_schema, package->package.limits);
            if (!schema) {
                return set_error(error, schema.error());
            }
            const ValueResult<ParsedTaggedExport> parsed =
                parse_tagged_export(package->package, *range);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
            if (property_ordinal >= tags.size() || tags[property_ordinal].terminator) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Property ordinal is outside the tagged stream", GSection);
            }
            const TaggedPropertyTag& tag = tags[property_ordinal];
            std::span<const std::uint8_t> value_bytes;
            if (tag.has_value_bytes) {
                const std::uint64_t value_offset =
                    static_cast<std::uint64_t>(range->offset) + tag.value_offset;
                if (value_offset > parsed->payload.size() ||
                    tag.value_size > parsed->payload.size() - value_offset) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                        "Selected property value exceeds its export payload",
                                        GSection);
                }
                value_bytes = parsed->payload.subspan(static_cast<std::size_t>(value_offset),
                                                      static_cast<std::size_t>(tag.value_size));
            }
            ValueResult<PropertyTypeSpec> stored = build_property_type_spec(package->package, tag);
            if (!stored) {
                return set_error(error, stored.error());
            }
            if (stored->name == "OptionProperty" && tag.root_type_name == "OptionProperty") {
                if (schema->name != "OptionProperty" && schema->name != "OptionalProperty") {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "OptionProperty schema root must be optional", GSection);
                }
                return decode_legacy_option_property(package, tag, value_bytes, *schema, out_value,
                                                     error);
            }
            if (!is_container_type(stored->name)) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Selected property is not a container or optional", GSection);
            }
            const Status resolved = resolve_legacy_type(*stored, *schema);
            if (!resolved) {
                return set_error(error, resolved.error());
            }
            if (value_bytes.size() > GValueMaxBytes) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Property value exceeds the decoded byte budget", GSection);
            }
            DecodeState state(package->package, package->package.limits);
            state.doc.byte_swapped = package->package.byte_swapped;
            state.doc.value_bytes.assign(value_bytes.begin(), value_bytes.end());
            const ValueResult<std::uint32_t> root =
                decode_tagged_field(state, tag, *stored, 0U, state.doc.value_bytes.size(),
                                    libuasset::GValueNoIndex, libuasset::GValueRoleRoot, true, 0U);
            if (!root) {
                return set_error(error, root.error());
            }
            validate_decoded_value(state, *root);
            state.doc.diagnostics = state.diagnostics.items();
            std::unique_ptr<uasset_property_value> result =
                std::make_unique<uasset_property_value>();
            result->document = std::move(state.doc);
            *out_value = result.release();
            return UASSET_OK;
        },
        GSection, "Unexpected container schema decoding failure");
}
