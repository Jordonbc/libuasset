// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/package/name_types.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_link_edit.h"

namespace {

using libuasset::BlueprintFormat;
using libuasset::Guid;
using libuasset::ValueResult;
using libuasset::blueprint_link_edit::IdentityMapEntry;
using libuasset::blueprint_link_edit::LinkUpdate;
using libuasset::blueprint_link_edit::PinIdentity;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "blueprint-graph-write";

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

ValueResult<PinIdentity> read_identity(const libuasset::Package& package,
                                       const std::uint8_t pin_id[16], std::int32_t owning_node,
                                       const char* field) {
    const libuasset::PackageIndexClassification classified = libuasset::classify_package_index(
        owning_node, package.export_count(), package.import_count());
    if (!classified.valid) {
        return std::unexpected(
            libuasset::make_error(libuasset::ErrorCategory::invalid_argument,
                                  std::string(field) + " package index is out of range", GSection));
    }
    const Guid id = libuasset::c_api_blueprint_detail::load_guid_bytes(pin_id);
    if (id == Guid{}) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::invalid_argument,
                                                     "Pin identity GUID must be nonzero",
                                                     GSection));
    }
    return PinIdentity{owning_node, id};
}

uasset_status publish(const std::vector<std::uint8_t>& bytes, std::uint8_t** out_data,
                      std::size_t* out_size, uasset_error* error) {
    std::uint8_t* buffer = static_cast<std::uint8_t*>(std::malloc(bytes.size()));
    if (buffer == nullptr) {
        return fail(error, UASSET_ERROR_INTERNAL, "Blueprint link edit output allocation failed");
    }
    std::memcpy(buffer, bytes.data(), bytes.size());
    *out_data = buffer;
    *out_size = bytes.size();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_blueprint_pin_array_edit_links(
    const uasset_package* package, const uasset_blueprint_format* format,
    const std::uint8_t* pins_bytes, std::size_t pins_size,
    const uasset_blueprint_pin_identity* graph_pins, std::size_t graph_pin_count,
    const uasset_blueprint_link_update* updates, std::size_t update_count,
    const uasset_blueprint_link_identity* identity_map, std::size_t identity_count,
    std::uint8_t** out_data, std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || pins_bytes == nullptr ||
                pins_size == 0U || out_data == nullptr || out_size == nullptr ||
                (update_count > 0U && updates == nullptr) ||
                (identity_count > 0U && identity_map == nullptr) ||
                (graph_pin_count > 0U && graph_pins == nullptr)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, pins bytes, update inputs and outputs are required");
            }
            const ValueResult<BlueprintFormat> parsed =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            std::vector<PinIdentity> graph;
            graph.reserve(graph_pin_count);
            for (std::size_t index = 0U; index < graph_pin_count; ++index) {
                const ValueResult<PinIdentity> identity =
                    read_identity(package->package, graph_pins[index].pin_id,
                                  graph_pins[index].owning_node, "graph_pins");
                if (!identity) {
                    return set_error(error, identity.error());
                }
                graph.push_back(*identity);
            }
            std::vector<LinkUpdate> link_updates;
            link_updates.reserve(update_count);
            for (std::size_t index = 0U; index < update_count; ++index) {
                const uasset_blueprint_link_update& update = updates[index];
                const ValueResult<PinIdentity> from = read_identity(
                    package->package, update.from_pin_id, update.from_owning_node, "updates");
                if (!from) {
                    return set_error(error, from.error());
                }
                const ValueResult<PinIdentity> to = read_identity(
                    package->package, update.to_pin_id, update.to_owning_node, "updates");
                if (!to) {
                    return set_error(error, to.error());
                }
                link_updates.push_back(LinkUpdate{*from, *to});
            }
            std::vector<IdentityMapEntry> remaps;
            remaps.reserve(identity_count);
            for (std::size_t index = 0U; index < identity_count; ++index) {
                const uasset_blueprint_link_identity& entry = identity_map[index];
                const ValueResult<PinIdentity> old_identity = read_identity(
                    package->package, entry.old_pin_id, entry.old_owning_node, "identity_map");
                if (!old_identity) {
                    return set_error(error, old_identity.error());
                }
                const ValueResult<PinIdentity> new_identity = read_identity(
                    package->package, entry.new_pin_id, entry.new_owning_node, "identity_map");
                if (!new_identity) {
                    return set_error(error, new_identity.error());
                }
                remaps.push_back(IdentityMapEntry{*old_identity, *new_identity});
            }
            const ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::blueprint_link_edit::edit_pin_links(package->package,
                                                               {pins_bytes, pins_size}, *parsed,
                                                               graph, link_updates, remaps);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected Blueprint pin link edit failure");
}
