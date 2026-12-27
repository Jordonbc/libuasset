// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "property/property_values.h"

namespace libuasset {

/** Private snapshot of one export's owned decoded property values. */
class LevelPropertyAccessor {
  public:
    /** Binds to one package export and decodes its tagged root stream. */
    LevelPropertyAccessor(const Package& package, std::uint32_t export_index);

    /** Reports whether the root stream was decoded successfully. */
    Status open();

    /** Finds a named property and decodes it into an owned value snapshot. */
    Status decode(const std::string& name, std::optional<DecodedPropertyValue>& out, bool& found);

    /** Decodes one named property; `found` is set only when decoding succeeds. */
    Status decode_field(const std::string& name, std::optional<DecodedPropertyValue>& out,
                        bool& found);

    /** Returns the owning package. */
    const Package& package() const noexcept {
        return package_;
    }

  private:
    const Package& package_;
    std::uint32_t export_index_ = 0U;
    std::uint64_t stream_offset_ = 0U;
    std::vector<TaggedPropertyTag> properties_;
};

/** True when the named property exists in an export's root tagged stream. */
Status has_export_property(const Package& package, std::uint32_t export_index,
                           const std::string& name, bool& found);

/** Options for exact raw property value byte lookup. */
struct RawPropertyLookup {
    bool found = false;
    bool has_value_bytes = false;
    std::span<const std::uint8_t> value_bytes;
};

/** Finds a top-level property and returns its exact stored value bytes. */
Status find_raw_property(const Package& package, std::uint32_t export_index,
                         const std::string& name, const char* section, RawPropertyLookup& out);

/** Returns owned text for a span in a decoded value's text pool. */
std::string node_text(const DecodedPropertyValue& value, ValueTextSpan span);

/** Returns node zero or a malformed_property error. */
Status value_root(const DecodedPropertyValue& value, const DecodedValueNode*& out);

/** Decodes a bool root node. */
Status value_bool(const DecodedPropertyValue& value, bool& out);

/** Decodes a numeric root node into double. */
Status value_number(const DecodedPropertyValue& value, double& out);

/** Decodes an integer root node with checked conversions. */
Status value_int(const DecodedPropertyValue& value, std::int64_t& out);

/** Extracts an FName reference from a node. */
bool value_name_ref(const DecodedValueNode& node, NameRef& out) noexcept;

/** Resolves a name reference into UTF-8 text; empty on failure. */
std::string resolved_name_text(const Package& package, NameRef name);

/** Extracts an object/class reference package index from a node. */
Status value_object_ref(const DecodedValueNode& node, std::int32_t& out);

/** Decodes a vector property from wire bytes or X/Y/Z children. */
Status value_vector(const Package& package, const DecodedPropertyValue& value, double out[3]);

/** Decodes FQuat/FVector child wire bytes for a named child field. */
bool decode_component_wire(const Package& package, const DecodedPropertyValue& value,
                           const std::string& field, double* out, std::size_t count);

/** Reads a GUID wire region as four public words. */
Status decode_guid_wire(const Package& package, std::span<const std::uint8_t> wire,
                        std::uint32_t out_words[4]);

/** Iterates child nodes of one node and invokes the callback in order. */
template <typename Callback>
Status for_each_child(const DecodedPropertyValue& value, const DecodedValueNode& node,
                      Callback callback) {
    std::uint32_t child = node.first_child;
    while (child != GValueNoIndex) {
        if (child >= value.nodes.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property value node is unavailable",
                                              "level-fields"));
        }
        const DecodedValueNode& child_info = value.nodes[child];
        const Status status = callback(child, child_info);
        if (!status) {
            return status;
        }
        child = child_info.next_sibling;
    }
    return {};
}

} // namespace libuasset
