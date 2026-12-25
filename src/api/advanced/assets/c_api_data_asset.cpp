#include <libuasset/advanced/assets/data_asset.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "package/package_tables.h"

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

/** Error section for the dedicated DataAsset reader. */
constexpr const char* kSection = "data-asset";
/** Documented NameRef tag name for PrimaryDataAsset bundle metadata. */
constexpr const char* kAssetBundleDataName = "AssetBundleData";

/** One copied tag record with resolved property name. */
struct DataAssetTagRecord {
    /** Public tag metadata and export-payload-relative spans. */
    lu_tagged_property_info info{};
    /** Resolved property name text. */
    std::string property_name;
};

} // namespace

/** Owned immutable snapshot backing the dedicated DataAsset API. */
struct lu_data_asset {
    /** Source package required only by generic tagged value decoding. */
    const lu_package* source_package = nullptr;
    /** Public summary fields. */
    lu_data_asset_info info{};
    /** Validated reflected property frame. */
    lu_object_property_frame frame{};
    /** Copied export payload backing borrowed tag raw value bytes. */
    std::vector<std::uint8_t> payload_bytes;
    /** Copied top-level tag records in wire order. */
    std::vector<DataAssetTagRecord> tags;
    /** Owned resolved class path. */
    std::string class_path;
    /** Owned resolved export object name. */
    std::string object_name;
    /** Owned resolved export object path. */
    std::string object_path;
};

namespace {

/** Validates a snapshot pointer. */
lu_status require_asset(const lu_data_asset* asset, lu_error* error) {
    if (asset == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "DataAsset snapshot is required",
                            kSection);
    }
    return LU_OK;
}

/** Validates a property ordinal and required output pointers. */
lu_status require_ordinal(const lu_data_asset* asset, uint32_t ordinal, const void* output,
                          lu_error* error) {
    const lu_status required = require_asset(asset, error);
    if (required != LU_OK) {
        return required;
    }
    if (output == nullptr || static_cast<std::size_t>(ordinal) >= asset->tags.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Property tag ordinal or output is invalid", kSection);
    }
    return LU_OK;
}

/** Copies one owned snapshot string. */
lu_status copy_asset_string(const std::string& text, lu_string* out, lu_error* error) {
    return guard_tagged_operation(
        error, [&]() -> lu_status { return make_lu_string(text, out, error); }, kSection,
        "Unexpected DataAsset string copy failure");
}

/** Copies raw value bytes for a selected tag into caller outputs. */
lu_status read_tag_value_bytes(const lu_data_asset& asset, const lu_tagged_property_info& info,
                               const std::uint8_t** out_data, std::size_t* out_size,
                               lu_error* error) {
    if (!info.has_value_bytes || info.value_size == 0U) {
        *out_data = nullptr;
        *out_size = 0U;
        return LU_OK;
    }
    if (info.value_offset > asset.payload_bytes.size() ||
        info.value_size > asset.payload_bytes.size() - info.value_offset) {
        return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                            "Stored tag value span exceeds the export payload", kSection);
    }
    *out_data = asset.payload_bytes.data() + static_cast<std::size_t>(info.value_offset);
    *out_size = static_cast<std::size_t>(info.value_size);
    return LU_OK;
}

} // namespace

lu_status lu_package_decode_data_asset(const lu_package* package, uint32_t export_index,
                                       lu_data_asset** out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", kSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", kSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            lu_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            const lu_status classify_status =
                lu_asset_classify_class_path(class_path->c_str(), &classification, error);
            if (classify_status != LU_OK) {
                return classify_status;
            }
            if (classification.family != LU_ASSET_FAMILY_DATA_ASSET &&
                classification.family != LU_ASSET_FAMILY_PRIMARY_DATA_ASSET) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Export class is not a documented DataAsset or "
                                    "PrimaryDataAsset",
                                    kSection);
            }
            lu_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            lu_tagged_property_list* list = nullptr;
            const lu_status discovery = lu_package_read_export_properties(
                const_cast<lu_package*>(package), export_index, &frame, &list, error);
            if (discovery != LU_OK) {
                lu_tagged_property_list_release(list);
                return discovery;
            }
            std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)>
                list_owner(list, lu_tagged_property_list_release);
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", kSection);
            }
            if (frame.native_tail_offset > payload.size()) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "DataAsset native tail offset exceeds export payload",
                                    kSection);
            }
            ValueResult<std::string> object_name =
                libuasset::resolve_name_ref(source, entry.object_name);
            if (!object_name) {
                return set_error(error, object_name.error());
            }
            if (export_index >=
                static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "DataAsset export index exceeds package-index range", kSection);
            }
            ValueResult<std::string> object_path = libuasset::resolve_object_path(
                source, static_cast<std::int32_t>(export_index) + 1, {});
            if (!object_path) {
                return set_error(error, object_path.error());
            }
            std::unique_ptr<lu_data_asset> result = std::make_unique<lu_data_asset>();
            result->source_package = package;
            result->frame = frame;
            result->class_path = *class_path;
            result->object_name = std::move(*object_name);
            result->object_path = std::move(*object_path);
            result->payload_bytes.assign(payload.begin(), payload.end());
            const std::uint32_t count = lu_tagged_property_list_count(list_owner.get());
            result->tags.reserve(static_cast<std::size_t>(count));
            bool has_asset_bundle_data = false;
            std::uint32_t asset_bundle_ordinal = 0U;
            for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
                lu_tagged_property_info info;
                std::memset(&info, 0, sizeof(info));
                const lu_status info_status =
                    lu_tagged_property_list_get(list_owner.get(), ordinal, &info, error);
                if (info_status != LU_OK) {
                    return info_status;
                }
                ValueResult<std::string> name =
                    libuasset::resolve_name_ref(source, {info.name.index, info.name.number});
                if (!name) {
                    return set_error(error, name.error());
                }
                DataAssetTagRecord record;
                record.info = info;
                record.property_name = std::move(*name);
                if (!has_asset_bundle_data && record.property_name == kAssetBundleDataName) {
                    has_asset_bundle_data = true;
                    asset_bundle_ordinal = ordinal;
                }
                result->tags.push_back(std::move(record));
            }
            result->info.struct_size = static_cast<std::uint32_t>(sizeof(lu_data_asset_info));
            result->info.family = classification.family;
            result->info.export_index = export_index;
            result->info.property_count = count;
            result->info.class_index = entry.class_index;
            result->info.outer_index = entry.outer_index;
            result->info.object_name.index = entry.object_name.index;
            result->info.object_name.number = entry.object_name.number;
            result->info.has_asset_bundle_data = has_asset_bundle_data ? 1U : 0U;
            result->info.asset_bundle_data_opaque = has_asset_bundle_data ? 1U : 0U;
            result->info.has_native_payload = frame.native_tail_offset < payload.size() ? 1U : 0U;
            result->info.is_class_default_object = frame.is_class_default_object;
            result->info.has_lazy_guid_marker = frame.has_lazy_guid_marker;
            result->info.has_lazy_guid = frame.has_lazy_guid;
            for (std::size_t index = 0U; index < 4U; ++index) {
                result->info.lazy_guid_words[index] = frame.lazy_guid_words[index];
            }
            result->info.payload_size = static_cast<std::uint64_t>(payload.size());
            result->info.tagged_stream_offset = frame.stream.offset;
            result->info.tagged_stream_length = frame.stream.length;
            result->info.native_tail_offset = frame.native_tail_offset;
            result->info.native_tail_size =
                static_cast<std::uint64_t>(payload.size() - frame.native_tail_offset);
            result->info.asset_bundle_data_ordinal = asset_bundle_ordinal;
            *out = result.release();
            return LU_OK;
        },
        kSection, "Unexpected DataAsset decode failure");
}

void lu_data_asset_release(lu_data_asset* asset) {
    delete asset;
}

lu_status lu_data_asset_get_info(const lu_data_asset* asset, lu_data_asset_info* out,
                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_asset(asset, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Output info is required",
                                    kSection);
            }
            *out = asset->info;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return LU_OK;
        },
        kSection, "Unexpected DataAsset info read failure");
}

lu_status lu_data_asset_get_class_path(const lu_data_asset* asset, lu_string* out,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_asset(asset, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Class path output is required", kSection);
            }
            return copy_asset_string(asset->class_path, out, error);
        },
        kSection, "Unexpected DataAsset class path read failure");
}

lu_status lu_data_asset_get_object_name(const lu_data_asset* asset, lu_string* out,
                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_asset(asset, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Object name output is required", kSection);
            }
            return copy_asset_string(asset->object_name, out, error);
        },
        kSection, "Unexpected DataAsset object name read failure");
}

lu_status lu_data_asset_get_object_path(const lu_data_asset* asset, lu_string* out,
                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_asset(asset, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Object path output is required", kSection);
            }
            return copy_asset_string(asset->object_path, out, error);
        },
        kSection, "Unexpected DataAsset object path read failure");
}

lu_status lu_data_asset_get_property_frame(const lu_data_asset* asset,
                                           lu_object_property_frame* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_asset(asset, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Property frame output is required", kSection);
            }
            *out = asset->frame;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return LU_OK;
        },
        kSection, "Unexpected DataAsset frame read failure");
}

uint32_t lu_data_asset_property_count(const lu_data_asset* asset) {
    if (asset == nullptr || asset->tags.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<std::uint32_t>(asset->tags.size());
}

lu_status lu_data_asset_get_property_info(const lu_data_asset* asset, uint32_t ordinal,
                                          lu_tagged_property_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status valid = require_ordinal(asset, ordinal, out, error);
            if (valid != LU_OK) {
                return valid;
            }
            *out = asset->tags[ordinal].info;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return LU_OK;
        },
        kSection, "Unexpected DataAsset property info read failure");
}

lu_status lu_data_asset_get_property_name(const lu_data_asset* asset, uint32_t ordinal,
                                          lu_string* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status valid = require_ordinal(asset, ordinal, out, error);
            if (valid != LU_OK) {
                return valid;
            }
            return copy_asset_string(asset->tags[ordinal].property_name, out, error);
        },
        kSection, "Unexpected DataAsset property name read failure");
}

lu_status lu_data_asset_find_property(const lu_data_asset* asset, const char* name_utf8,
                                      uint8_t* out_present, uint32_t* out_ordinal,
                                      lu_tagged_property_info* out_info, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_asset(asset, error);
            if (required != LU_OK) {
                return required;
            }
            if (name_utf8 == nullptr || name_utf8[0] == '\0' || out_present == nullptr ||
                out_ordinal == nullptr || out_info == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Asset, property name and outputs are required", kSection);
            }
            const std::string wanted(name_utf8);
            for (std::size_t index = 0U; index < asset->tags.size(); ++index) {
                if (asset->tags[index].property_name == wanted) {
                    *out_present = 1U;
                    *out_ordinal = static_cast<std::uint32_t>(index);
                    *out_info = asset->tags[index].info;
                    out_info->struct_size = static_cast<std::uint32_t>(sizeof(*out_info));
                    return LU_OK;
                }
            }
            *out_present = 0U;
            return LU_OK;
        },
        kSection, "Unexpected DataAsset property lookup failure");
}

lu_status lu_data_asset_get_property_value_bytes(const lu_data_asset* asset, uint32_t ordinal,
                                                 const std::uint8_t** out_data,
                                                 std::size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status valid = require_asset(asset, error);
            if (valid != LU_OK) {
                return valid;
            }
            if (out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Value-span outputs are required", kSection);
            }
            if (static_cast<std::size_t>(ordinal) >= asset->tags.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Property tag ordinal is out of range", kSection);
            }
            const std::uint8_t* data = nullptr;
            std::size_t size = 0U;
            const lu_status status =
                read_tag_value_bytes(*asset, asset->tags[ordinal].info, &data, &size, error);
            if (status != LU_OK) {
                return status;
            }
            *out_data = data;
            *out_size = size;
            return LU_OK;
        },
        kSection, "Unexpected DataAsset value-span read failure");
}

lu_status lu_data_asset_decode_property_value(const lu_data_asset* asset, uint32_t ordinal,
                                              lu_property_value** out_value, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status valid = require_ordinal(asset, ordinal, out_value, error);
            if (valid != LU_OK) {
                return valid;
            }
            return lu_package_decode_property_value(asset->source_package, &asset->frame.stream,
                                                    ordinal, out_value, error);
        },
        kSection, "Unexpected DataAsset property value decode failure");
}

lu_status lu_data_asset_get_asset_bundle_data(const lu_data_asset* asset, uint8_t* out_present,
                                              uint32_t* out_ordinal,
                                              lu_tagged_property_info* out_info,
                                              const std::uint8_t** out_data, std::size_t* out_size,
                                              lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_asset(asset, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_present == nullptr || out_ordinal == nullptr || out_info == nullptr ||
                out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "AssetBundleData outputs are required", kSection);
            }
            if (!asset->info.has_asset_bundle_data) {
                *out_present = 0U;
                return LU_OK;
            }
            const std::uint32_t ordinal = asset->info.asset_bundle_data_ordinal;
            if (static_cast<std::size_t>(ordinal) >= asset->tags.size()) {
                return tagged_error(error, LU_ERROR_INTERNAL,
                                    "Stored AssetBundleData ordinal is invalid", kSection);
            }
            const std::uint8_t* data = nullptr;
            std::size_t size = 0U;
            const lu_status status =
                read_tag_value_bytes(*asset, asset->tags[ordinal].info, &data, &size, error);
            if (status != LU_OK) {
                return status;
            }
            *out_present = 1U;
            *out_ordinal = ordinal;
            *out_info = asset->tags[ordinal].info;
            out_info->struct_size = static_cast<std::uint32_t>(sizeof(*out_info));
            *out_data = data;
            *out_size = size;
            return LU_OK;
        },
        kSection, "Unexpected DataAsset AssetBundleData read failure");
}
