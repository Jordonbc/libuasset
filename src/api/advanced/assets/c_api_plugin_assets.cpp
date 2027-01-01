// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/plugin_assets.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "assets/plugin_asset_serializers.h"

namespace {

using libuasset::PluginAssetCapability;
using libuasset::PluginAssetContext;
using libuasset::PluginAssetEntry;
using libuasset::PluginDecodedPayload;
using libuasset::c_api_detail::copy_c_string;
using libuasset::c_api_detail::guard_c_api_operation;
using libuasset::c_api_detail::publish_uasset_bytes;
using libuasset::c_api_detail::set_bounded_error;

constexpr const char* GSection = "plugin-assets";
constexpr std::size_t GMaxClassNameLength = 256U;

static_assert(static_cast<int>(PluginDecodedPayload::ScalarField::Kind::integer) ==
              UASSET_PLUGIN_FIELD_INTEGER);
static_assert(static_cast<int>(PluginDecodedPayload::ScalarField::Kind::real) ==
              UASSET_PLUGIN_FIELD_REAL);
static_assert(static_cast<int>(PluginDecodedPayload::ScalarField::Kind::text) ==
              UASSET_PLUGIN_FIELD_TEXT);
static_assert(static_cast<int>(PluginDecodedPayload::ScalarField::Kind::boolean) ==
              UASSET_PLUGIN_FIELD_BOOLEAN);

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return set_bounded_error(error, code, message, GSection);
}

/** Validates that a caller-supplied struct_size is 0 or at least expected. */
bool valid_struct_size(std::uint32_t struct_size, std::size_t expected) noexcept {
    return struct_size == 0U || static_cast<std::size_t>(struct_size) >= expected;
}

/** Translates a validated public context into the private branch and gate context. */
PluginAssetContext translate_context(const uasset_plugin_asset_context* context) noexcept {
    PluginAssetContext translated;
    if (context == nullptr) {
        return translated;
    }
    translated.swapped = context->swapped != 0U;
    translated.cooking = context->cooking != 0U;
    translated.legacy = context->legacy != 0U;
    for (std::size_t index = 0; index < 2U; ++index) {
        translated.gate_version[index] = context->gate_version[index];
        translated.has_gate_version[index] = context->has_gate_version[index] != 0U;
    }
    return translated;
}

/** Maps the capability enum to its public value. */
constexpr std::uint32_t public_capability(PluginAssetCapability capability) noexcept {
    return static_cast<std::uint32_t>(capability);
}

/** Reports a private Status through the public error channel. */
uasset_status translate_status(const libuasset::Status& status, uasset_error* error) {
    return status ? UASSET_OK : libuasset::c_api_detail::set_error(error, status.error());
}

/** Builds the public tail report from a decoded payload. */
uasset_plugin_asset_tail_info make_tail_info(const PluginDecodedPayload& payload) noexcept {
    uasset_plugin_asset_tail_info tail{};
    tail.struct_size = sizeof(tail);
    tail.offset = payload.tail_offset;
    tail.size = 0U; // filled by caller with remaining input size
    tail.opaque_required = payload.tail_opaque_required ? 1U : 0U;
    return tail;
}

std::span<const std::uint8_t> input_bytes(const std::uint8_t* data, std::size_t size) noexcept {
    return size != 0U ? std::span<const std::uint8_t>(data, size) : std::span<const std::uint8_t>{};
}

} // namespace

struct uasset_plugin_asset_payload {
    std::string class_path;
    PluginDecodedPayload decoded;
    uasset_plugin_asset_tail_info tail{};
};

uasset_status uasset_plugin_asset_classify(const char* class_path,
                                           uasset_plugin_asset_class_info* out,
                                           uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected plugin asset error", [&]() -> uasset_status {
            if (class_path == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Class path and output are required");
            }
            const std::string_view identity(class_path);
            if (identity.empty() || identity.size() > GMaxClassNameLength) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Class path is empty or too long");
            }
            const PluginAssetEntry* entry = libuasset::find_plugin_asset_entry(identity);
            uasset_plugin_asset_class_info info{};
            info.struct_size = sizeof(info);
            if (entry == nullptr) {
                *out = info;
                return UASSET_OK;
            }
            info.capability = public_capability(entry->capability);
            info.is_struct = entry->is_struct ? 1U : 0U;
            info.calls_super = entry->calls_super ? 1U : 0U;
            info.stamps_custom_version = entry->stamps_custom_version ? 1U : 0U;
            info.has_payload_layout = entry->codec != nullptr ? 1U : 0U;
            info.is_part_a = entry->is_part_a ? 1U : 0U;
            info.has_opaque_data = entry->has_opaque_data ? 1U : 0U;
            info.gate_count = entry->gate_count;
            *out = info;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_asset_decode(const char* class_path,
                                         const uasset_plugin_asset_context* context,
                                         const uint8_t* data, size_t size,
                                         uasset_plugin_asset_payload** out_payload,
                                         uasset_plugin_asset_tail_info* out_tail,
                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected plugin asset error", [&]() -> uasset_status {
            if (class_path == nullptr || out_payload == nullptr ||
                (data == nullptr && size != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Class path, input and output payload are required");
            }
            if (context != nullptr && !valid_struct_size(context->struct_size, sizeof(*context))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid context struct_size");
            }
            const PluginAssetEntry* entry =
                libuasset::find_plugin_asset_entry(std::string_view(class_path));
            if (entry == nullptr || entry->codec == nullptr) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "No typed plugin payload codec for this class");
            }
            const PluginAssetContext translated = translate_context(context);
            const libuasset::ValueResult<PluginDecodedPayload> decoded =
                libuasset::decode_plugin_asset_part_a(entry->codec, translated,
                                                      input_bytes(data, size));
            if (!decoded) {
                return translate_status(std::unexpected(decoded.error()), error);
            }
            std::unique_ptr<uasset_plugin_asset_payload> handle =
                std::make_unique<uasset_plugin_asset_payload>();
            handle->class_path = entry->bare_name;
            handle->decoded = *decoded;
            handle->tail = make_tail_info(handle->decoded);
            handle->tail.size = size - handle->decoded.tail_offset;
            if (out_tail != nullptr) {
                *out_tail = handle->tail;
            }
            *out_payload = handle.release();
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_asset_encode(const char* class_path,
                                         const uasset_plugin_asset_context* context,
                                         const uasset_plugin_asset_payload* payload,
                                         const uint8_t* opaque_tail, size_t opaque_tail_size,
                                         uint8_t** out_data, size_t* out_size,
                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected plugin asset error", [&]() -> uasset_status {
            if (class_path == nullptr || payload == nullptr || out_data == nullptr ||
                out_size == nullptr || (opaque_tail == nullptr && opaque_tail_size != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Class path, payload and outputs are required");
            }
            if (context != nullptr && !valid_struct_size(context->struct_size, sizeof(*context))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid context struct_size");
            }
            const PluginAssetEntry* entry =
                libuasset::find_plugin_asset_entry(std::string_view(class_path));
            if (entry == nullptr || entry->codec == nullptr) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "No typed plugin payload codec for this class");
            }
            if (!libuasset::plugin_asset_identity_matches(payload->class_path, entry->bare_name)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Payload class path does not match requested class");
            }
            const PluginAssetContext translated = translate_context(context);
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_plugin_asset_part_a(entry->codec, translated, payload->decoded,
                                                      input_bytes(opaque_tail, opaque_tail_size));
            if (!encoded) {
                return translate_status(std::unexpected(encoded.error()), error);
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "Allocation failed", GSection,
                                        error);
        });
}

uasset_status
uasset_plugin_asset_inspect(const char* class_path, const uasset_plugin_asset_context* context,
                            const uint8_t* data, size_t size, uasset_plugin_asset_inspection* out,
                            uasset_plugin_asset_tail_info* out_tail, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected plugin asset error", [&]() -> uasset_status {
            if (class_path == nullptr || out == nullptr || (data == nullptr && size != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Class path, input and output are required");
            }
            if (context != nullptr && !valid_struct_size(context->struct_size, sizeof(*context))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid context struct_size");
            }
            const PluginAssetEntry* entry =
                libuasset::find_plugin_asset_entry(std::string_view(class_path));
            uasset_plugin_asset_inspection inspection{};
            inspection.struct_size = sizeof(inspection);
            if (entry == nullptr) {
                if (out_tail != nullptr) {
                    uasset_plugin_asset_tail_info tail{};
                    tail.struct_size = sizeof(tail);
                    tail.size = size;
                    *out_tail = tail;
                }
                *out = inspection;
                return UASSET_OK;
            }
            inspection.capability = public_capability(entry->capability);
            uasset_plugin_asset_tail_info tail{};
            tail.struct_size = sizeof(tail);
            if (entry->codec != nullptr) {
                const libuasset::ValueResult<PluginDecodedPayload> decoded =
                    libuasset::decode_plugin_asset_part_a(entry->codec, translate_context(context),
                                                          input_bytes(data, size));
                if (!decoded) {
                    return translate_status(std::unexpected(decoded.error()), error);
                }
                inspection.field_count = static_cast<uint32_t>(decoded->fields.size());
                inspection.has_typed_payload = 1U;
                tail.offset = decoded->tail_offset;
                tail.size = size - decoded->tail_offset;
                tail.opaque_required = decoded->tail_opaque_required ? 1U : 0U;
            } else {
                tail.size = size;
            }
            if (out_tail != nullptr) {
                *out_tail = tail;
            }
            *out = inspection;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_asset_validate(const char* class_path,
                                           const uasset_plugin_asset_context* context,
                                           const uint8_t* data, size_t size,
                                           uasset_plugin_asset_tail_info* out_tail,
                                           uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected plugin asset error", [&]() -> uasset_status {
            if (class_path == nullptr || (data == nullptr && size != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Class path and input are required");
            }
            if (context != nullptr && !valid_struct_size(context->struct_size, sizeof(*context))) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid context struct_size");
            }
            const PluginAssetEntry* entry =
                libuasset::find_plugin_asset_entry(std::string_view(class_path));
            if (entry == nullptr || entry->codec == nullptr) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "No typed plugin payload codec for this class");
            }
            const libuasset::ValueResult<PluginDecodedPayload> decoded =
                libuasset::decode_plugin_asset_part_a(entry->codec, translate_context(context),
                                                      input_bytes(data, size));
            if (!decoded) {
                return translate_status(std::unexpected(decoded.error()), error);
            }
            if (out_tail != nullptr) {
                *out_tail = make_tail_info(*decoded);
                out_tail->size = size - decoded->tail_offset;
            }
            return UASSET_OK;
        });
}

void uasset_plugin_asset_payload_release(uasset_plugin_asset_payload* payload) {
    delete payload;
}

uasset_status uasset_plugin_asset_payload_get_class_path(const uasset_plugin_asset_payload* payload,
                                                         char* out_path, size_t out_path_size,
                                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected plugin asset error", [&]() -> uasset_status {
            if (payload == nullptr || out_path == nullptr || out_path_size == 0U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Payload, output path and capacity are "
                            "required");
            }
            copy_c_string(out_path, out_path_size, payload->class_path);
            return UASSET_OK;
        });
}

uint32_t uasset_plugin_asset_payload_field_count(const uasset_plugin_asset_payload* payload) {
    if (payload == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(payload->decoded.fields.size());
}

uasset_status uasset_plugin_asset_payload_get_field(const uasset_plugin_asset_payload* payload,
                                                    uint32_t index,
                                                    uasset_plugin_asset_field_info* out,
                                                    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected plugin asset error", [&]() -> uasset_status {
            if (payload == nullptr || out == nullptr || index >= payload->decoded.fields.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Payload, index or output is invalid");
            }
            const PluginDecodedPayload::ScalarField& field = payload->decoded.fields[index];
            uasset_plugin_asset_field_info info{};
            info.struct_size = sizeof(info);
            info.kind = static_cast<uint32_t>(field.kind);
            info.integer = field.integer;
            info.real = field.real;
            copy_c_string(info.name, sizeof(info.name), field.name);
            copy_c_string(info.text, sizeof(info.text), field.text);
            *out = info;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_asset_payload_set_integer_field(uasset_plugin_asset_payload* payload,
                                                            const char* name, int64_t value,
                                                            uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected plugin asset error", [&]() -> uasset_status {
            if (payload == nullptr || name == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Payload and field name are required");
            }
            for (PluginDecodedPayload::ScalarField& field : payload->decoded.fields) {
                if (field.name == name) {
                    field.kind = PluginDecodedPayload::ScalarField::Kind::integer;
                    field.integer = value;
                    return UASSET_OK;
                }
            }
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                        "Plugin payload field does not exist");
        });
}

uasset_status uasset_plugin_asset_payload_set_text_field(uasset_plugin_asset_payload* payload,
                                                         const char* name, const char* value,
                                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected plugin asset error", [&]() -> uasset_status {
            if (payload == nullptr || name == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Payload and field name are required");
            }
            for (PluginDecodedPayload::ScalarField& field : payload->decoded.fields) {
                if (field.name == name) {
                    field.kind = PluginDecodedPayload::ScalarField::Kind::text;
                    field.text = value != nullptr ? value : "";
                    return UASSET_OK;
                }
            }
            return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                        "Plugin payload field does not exist");
        });
}
