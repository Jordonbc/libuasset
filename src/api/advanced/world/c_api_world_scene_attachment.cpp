// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_scene_components.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "world/world_scene_attachment.h"

/** Opaque owned resolved attachment chain. */
struct uasset_scene_attachment_chain {
    /** Fixed chain summary. */
    uasset_scene_attachment_chain_info info{};
    /** Resolved edges in start-to-root order. */
    std::vector<libuasset::SceneParentEdge> edges;
};

namespace {

using libuasset::SceneAttachmentResult;
using libuasset::SceneParentEdge;
using libuasset::SceneReferenceKind;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = libuasset::GWorldSceneAttachmentSection;

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

bool accept_input_size(std::uint32_t size, std::size_t expected) noexcept {
    return size == 0U || size >= expected;
}

std::uint32_t public_reference_kind(SceneReferenceKind kind) noexcept {
    switch (kind) {
    case SceneReferenceKind::null_reference:
        return UASSET_REFERENCE_NULL;
    case SceneReferenceKind::export_reference:
        return UASSET_REFERENCE_EXPORT;
    case SceneReferenceKind::import_reference:
        return UASSET_REFERENCE_IMPORT;
    case SceneReferenceKind::invalid:
        break;
    }
    return UASSET_REFERENCE_INVALID;
}

uasset_scene_attachment_edge_info to_public(const SceneParentEdge& edge) noexcept {
    uasset_scene_attachment_edge_info info;
    std::memset(&info, 0, sizeof(info));
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.state = static_cast<std::uint32_t>(edge.state);
    info.reason = static_cast<std::uint32_t>(edge.reason);
    info.parent_tag_state = static_cast<std::uint32_t>(edge.parent_tag_state);
    info.parent_ref_kind = public_reference_kind(edge.parent_ref_kind);
    info.parent_ref = edge.parent_ref;
    info.child_export_index = edge.child.export_index;
    info.parent_export_index = edge.parent.export_index;
    info.child_package_id = edge.child.package_id;
    info.parent_package_id = edge.parent.package_id;
    info.child_package = static_cast<const uasset_package*>(edge.child.handle);
    info.parent_package = static_cast<const uasset_package*>(edge.parent.handle);
    info.socket_state = static_cast<std::uint32_t>(edge.socket_state);
    info.socket_name.index = edge.socket_name.index;
    info.socket_name.number = edge.socket_name.number;
    info.socket_is_none = edge.socket_is_none ? 1U : 0U;
    info.parent_is_external = edge.parent_is_external ? 1U : 0U;
    return info;
}

} // namespace

uasset_status uasset_package_query_scene_component_attachment_chain(
    const uasset_package* package, uint32_t export_index, uasset_external_schema_context* context,
    uasset_scene_attachment_chain** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            if (export_index >= package->package.exports.entries().size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range");
            }
            SceneAttachmentResult result;
            const libuasset::Status status = libuasset::query_scene_attachment_chain(
                package->package, package, export_index, context, result);
            if (!status) {
                return set_error(error, status.error());
            }
            std::unique_ptr<uasset_scene_attachment_chain> handle(
                new uasset_scene_attachment_chain());
            handle->info.struct_size = static_cast<std::uint32_t>(sizeof(handle->info));
            handle->info.state = static_cast<std::uint32_t>(result.state);
            handle->info.reason = static_cast<std::uint32_t>(result.reason);
            handle->info.edge_count = static_cast<std::uint32_t>(result.edges.size());
            handle->info.start_export_index = result.start.export_index;
            handle->info.start_package_id = result.start.package_id;
            handle->info.start_package = static_cast<const uasset_package*>(result.start.handle);
            handle->edges = std::move(result.edges);
            *out = handle.release();
            return UASSET_OK;
        },
        GSection, "Unexpected scene attachment chain query failure");
}

uasset_status uasset_scene_attachment_chain_get_info(const uasset_scene_attachment_chain* chain,
                                                     uasset_scene_attachment_chain_info* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (chain == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Chain and output are required");
            }
            if (!accept_input_size(out->struct_size, sizeof(*out))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Scene attachment chain info struct_size is too small");
            }
            *out = chain->info;
            return UASSET_OK;
        },
        GSection, "Unexpected scene attachment chain info read failure");
}

uasset_status uasset_scene_attachment_chain_get_edge(const uasset_scene_attachment_chain* chain,
                                                     uint32_t edge_index,
                                                     uasset_scene_attachment_edge_info* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (chain == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Chain and output are required");
            }
            if (!accept_input_size(out->struct_size, sizeof(*out))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Scene attachment edge info struct_size is too small");
            }
            if (edge_index >= chain->edges.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Edge index is out of range");
            }
            *out = to_public(chain->edges[edge_index]);
            return UASSET_OK;
        },
        GSection, "Unexpected scene attachment edge read failure");
}

uasset_status
uasset_scene_attachment_chain_get_edge_socket_name(const uasset_scene_attachment_chain* chain,
                                                   uint32_t edge_index, uasset_string* out_name,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (chain == nullptr || out_name == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Chain and output are required");
            }
            if (edge_index >= chain->edges.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Edge index is out of range");
            }
            return make_uasset_string(chain->edges[edge_index].socket_name_text, out_name, error);
        },
        GSection, "Unexpected scene attachment socket name read failure");
}

uasset_status uasset_scene_attachment_chain_get_edge_parent_package_path(
    const uasset_scene_attachment_chain* chain, uint32_t edge_index, uasset_string* out_path,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (chain == nullptr || out_path == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Chain and output are required");
            }
            if (edge_index >= chain->edges.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Edge index is out of range");
            }
            return make_uasset_string(chain->edges[edge_index].parent_path, out_path, error);
        },
        GSection, "Unexpected scene attachment parent package path read failure");
}

uasset_status uasset_scene_attachment_chain_get_edge_parent_object_path(
    const uasset_scene_attachment_chain* chain, uint32_t edge_index, uasset_string* out_path,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (chain == nullptr || out_path == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Chain and output are required");
            }
            if (edge_index >= chain->edges.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Edge index is out of range");
            }
            return make_uasset_string(chain->edges[edge_index].parent_object_path, out_path, error);
        },
        GSection, "Unexpected scene attachment parent object path read failure");
}

void uasset_scene_attachment_chain_release(uasset_scene_attachment_chain* chain) {
    delete chain;
}
