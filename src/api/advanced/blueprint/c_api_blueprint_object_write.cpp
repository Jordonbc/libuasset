// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_object_write.h>
#include <libuasset/advanced/objects/object_payload.h>

#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "blueprint-object-write";
constexpr const char* GKismetBlocker =
    "Kismet/Blueprint bytecode opcode stream and compiler semantics are unspecified (U-010); "
    "preserve opaque bytecode bytes instead of interpreting or regenerating them";
constexpr const char* GSparseBlocker =
    "BlueprintGeneratedClass sparse-class-data record layout and version gates are unspecified "
    "(U-008); preserve opaque boundary bytes instead of interpreting or encoding them";

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return libuasset::c_api_detail::tagged_error(error, code, message, GSection);
}

bool validate_export_index(const uasset_package* package, std::uint32_t export_index) {
    return package != nullptr && export_index < package->package.export_count();
}

} // namespace

uasset_status uasset_blueprint_encode_native_object_payload(
    const uasset_package* package, const uasset_native_object* native_object,
    const uasset_property_stream_desc* reflected_stream,
    const uasset_reflected_property_rule* rules, std::size_t rule_count, std::uint8_t** out_data,
    std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || native_object == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, native object snapshot and outputs are required");
            }
            if ((reflected_stream == nullptr && (rules != nullptr || rule_count != 0U)) ||
                (reflected_stream != nullptr && reflected_stream->class_stream == 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Reflected property rules require a class_stream descriptor");
            }
            std::uint8_t* script = nullptr;
            std::size_t script_size = 0U;
            if (reflected_stream != nullptr) {
                const uasset_status encoded = uasset_package_encode_reflected_property_stream(
                    package, reflected_stream, rules, rule_count, &script, &script_size, error);
                if (encoded != UASSET_OK) {
                    return encoded;
                }
            }
            const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> script_owner(
                script, uasset_buffer_release);
            std::uint8_t* payload = nullptr;
            std::size_t payload_size = 0U;
            const uasset_status status = uasset_package_encode_native_object_payload(
                package, native_object, script, script_size, &payload, &payload_size, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_data = payload;
            *out_size = payload_size;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint native object payload encode failure");
}

uasset_status uasset_blueprint_decode_kismet_opcodes(const std::uint8_t* bytecode,
                                                     std::size_t bytecode_size,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (bytecode == nullptr && bytecode_size != 0U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing bytecode bytes");
            }
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION, GKismetBlocker);
        },
        GSection, "Unexpected Kismet opcode decode failure");
}

uasset_status uasset_blueprint_regenerate_kismet_bytecode(const uasset_package* package,
                                                          std::uint32_t export_index,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "A package is required to regenerate bytecode");
            }
            if (!validate_export_index(package, export_index)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Export index is outside the package export table");
            }
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION, GKismetBlocker);
        },
        GSection, "Unexpected Kismet bytecode regeneration failure");
}

uasset_status uasset_blueprint_decode_bgc_sparse_class_data(const uasset_package* package,
                                                            std::uint32_t export_index,
                                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "A package is required for sparse class data decoding");
            }
            if (!validate_export_index(package, export_index)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Export index is outside the package export table");
            }
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION, GSparseBlocker);
        },
        GSection, "Unexpected BGC sparse class data decode failure");
}

uasset_status uasset_blueprint_encode_bgc_sparse_class_data(const uasset_package* package,
                                                            std::uint32_t export_index,
                                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "A package is required for sparse class data encoding");
            }
            if (!validate_export_index(package, export_index)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Export index is outside the package export table");
            }
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION, GSparseBlocker);
        },
        GSection, "Unexpected BGC sparse class data encode failure");
}
