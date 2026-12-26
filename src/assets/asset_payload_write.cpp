#include "assets/asset_payload_write.h"

#include <array>
#include <cstring>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/versioning.h"
#include "package/package_tables.h"
#include <libuasset/advanced/objects/object_payload.h>

namespace libuasset::asset_write_detail {
namespace {

constexpr const char* GSection = "asset-write";
constexpr std::size_t GLazyGuidWordCount = 4U;

/** Reports one argument error through the public error structure. */
uasset_status invalid_argument(uasset_error* error, const char* message) {
    return c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, message, GSection);
}

} // namespace

Status require_versioned_editor_package(const Package& package) {
    if ((package.summary.package_flags & package_flags::kForbiddenMask) != 0U) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Semantic asset payload writing requires a versioned uncooked editor package",
            GSection));
    }
    return {};
}

Status find_none_reference(const Package& package, NameRef& out) {
    const std::vector<NameEntry>& entries = package.names.entries();
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        const NameRef candidate{static_cast<std::int32_t>(index), 0};
        if (package.names.is_none(candidate)) {
            out = candidate;
            return {};
        }
    }
    return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                      "Package name table has no conventional None terminator",
                                      GSection));
}

uasset_status validate_lazy_marker_fields(std::uint8_t is_class_default_object,
                                      std::uint8_t has_lazy_guid,
                                      const std::uint32_t* lazy_guid_words, uasset_error* error) {
    if (is_class_default_object > 1U || has_lazy_guid > 1U) {
        return invalid_argument(error, "Asset payload flags must be 0 or 1");
    }
    if (is_class_default_object != 0U && has_lazy_guid != 0U) {
        return invalid_argument(error, "A class-default-object body cannot carry a lazy GUID");
    }
    if (has_lazy_guid != 0U && lazy_guid_words == nullptr) {
        return invalid_argument(error, "A present lazy GUID requires four words");
    }
    if (has_lazy_guid == 0U && lazy_guid_words != nullptr) {
        for (std::size_t index = 0U; index < GLazyGuidWordCount; ++index) {
            if (lazy_guid_words[index] != 0U) {
                return invalid_argument(error,
                                        "Lazy GUID words must be zero when no GUID is present");
            }
        }
    }
    return UASSET_OK;
}

uasset_status compose_asset_object_payload(
    const uasset_package* package, const uasset_property_stream_desc* stream, bool include_lazy_marker,
    bool has_lazy_guid, const std::uint32_t lazy_guid_words[4], const std::uint8_t* prefix,
    std::size_t prefix_size, const std::uint8_t* tail, std::size_t tail_size,
    std::uint8_t** out_data, std::size_t* out_size, uasset_error* error) {
    if (package == nullptr || out_data == nullptr || out_size == nullptr) {
        return invalid_argument(error, "Package and output pointers are required");
    }
    const Status package_status = require_versioned_editor_package(package->package);
    if (!package_status) {
        return c_api_detail::set_error(error, package_status.error());
    }
    if (stream != nullptr && stream->struct_size != sizeof(uasset_property_stream_desc)) {
        return invalid_argument(error, "Invalid property stream descriptor size");
    }
    uasset_property_stream_desc local_stream{};
    if (stream == nullptr) {
        local_stream.struct_size = sizeof(local_stream);
    } else {
        local_stream = *stream;
    }
    local_stream.class_stream = 1U;
    uasset_object_payload_compose_desc compose{};
    compose.struct_size = sizeof(compose);
    compose.has_script = 1U;
    compose.include_marker = include_lazy_marker ? 1U : 0U;
    compose.has_lazy_guid = has_lazy_guid ? 1U : 0U;
    if (has_lazy_guid) {
        for (std::size_t index = 0U; index < GLazyGuidWordCount; ++index) {
            compose.lazy_guid_words[index] = lazy_guid_words[index];
        }
    }
    compose.prefix = prefix;
    compose.prefix_size = prefix_size;
    compose.stream = &local_stream;
    compose.tail = tail;
    compose.tail_size = tail_size;
    return uasset_package_encode_object_payload(package, &compose, out_data, out_size, error);
}

} // namespace libuasset::asset_write_detail
