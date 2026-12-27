// SPDX-License-Identifier: MPL-2.0

#include "assets/asset_payload_write.h"

#include "objects/object_payload.h"
#include "package/package_tables.h"

namespace libuasset::asset_write_detail {
namespace {

constexpr const char* GSection = "asset-write";
constexpr std::size_t GLazyGuidWordCount = 4U;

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

Status validate_lazy_marker_fields(bool is_class_default_object, bool has_lazy_guid,
                                   std::span<const std::uint32_t> lazy_guid_words) {
    if (is_class_default_object && has_lazy_guid) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "A class-default-object body cannot carry a lazy GUID",
                                          GSection));
    }
    if (has_lazy_guid && lazy_guid_words.size() != GLazyGuidWordCount) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "A present lazy GUID requires four words", GSection));
    }
    if (!has_lazy_guid) {
        for (std::uint32_t word : lazy_guid_words) {
            if (word != 0U) {
                return std::unexpected(
                    make_error(ErrorCategory::invalid_argument,
                               "Lazy GUID words must be zero when no GUID is present", GSection));
            }
        }
    }
    return {};
}

ValueResult<std::vector<std::uint8_t>> compose_asset_object_payload(
    const Package& package, std::span<const std::uint8_t> script, bool include_lazy_marker,
    bool has_lazy_guid, const std::array<std::uint32_t, 4>& lazy_guid_words,
    std::span<const std::uint8_t> prefix, std::span<const std::uint8_t> tail) {
    const Status package_status = require_versioned_editor_package(package);
    if (!package_status) {
        return std::unexpected(package_status.error());
    }
    ObjectPayloadFrameInput input{};
    input.has_script = true;
    input.include_marker = include_lazy_marker;
    input.has_lazy_guid = has_lazy_guid;
    input.lazy_guid_words = lazy_guid_words;
    input.prefix = prefix;
    input.script = script;
    input.tail = tail;
    return compose_object_payload(package, input);
}

} // namespace libuasset::asset_write_detail
