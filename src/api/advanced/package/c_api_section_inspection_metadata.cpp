// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/section_inspection.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "api/advanced/package/c_api_section_inspection_internal.h"
#include "api/common/c_api_internal.h"
#include "format/binary_types.h"
#include "package/package_metadata_resolution.h"
#include "package/package_object_view.h"
#include "package/package_section_inspection.h"

namespace {

using namespace libuasset::inspection_api;
using libuasset::MetadataIdentityState;
using libuasset::MetadataObjectKind;
using libuasset::ObjectMetadataResolution;
using libuasset::PackageObjectView;
using libuasset::SectionInspectionSnapshot;

/** Error section for a metadata query whose primary table was not loaded. */
constexpr const char* GUnavailableSection = "inspection-section-unavailable";

/** Reports one missing primary table with an unsupported-operation status. */
uasset_status section_unavailable_error(uasset_error* error, const char* table_name) {
    char message[kInspectionMessageCapacity] = {};
    if (table_name != nullptr) {
        libuasset::c_api_detail::copy_c_string(message, sizeof(message), table_name);
    }
    const std::string_view copied(message);
    constexpr const char* kSuffix = " was not loaded by this inspection";
    libuasset::c_api_detail::copy_c_string(message + copied.size(), sizeof(message) - copied.size(),
                                           kSuffix);
    return libuasset::c_api_detail::set_bounded_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                                      message, GUnavailableSection);
}

/** Validates an optional UTF-8 package path hint. */
bool valid_package_path_hint(const char* hint) {
    if (hint == nullptr || hint[0] == '\0') {
        return true;
    }
    const std::string_view view(hint);
    if (libuasset::is_pure_ansi(view)) {
        return true;
    }
    return libuasset::utf8_to_utf16(view).has_value();
}

/** Builds the non-owning object view over one inspection snapshot. */
PackageObjectView make_inspection_object_view(const SectionInspectionSnapshot& snapshot) {
    PackageObjectView view;
    view.summary = &snapshot.summary;
    view.names = &snapshot.names;
    view.imports_available = loaded(snapshot, UASSET_INSPECTION_IMPORTS);
    view.exports_available = loaded(snapshot, UASSET_INSPECTION_EXPORTS);
    if (view.imports_available) {
        view.imports = snapshot.imports;
    }
    if (view.exports_available) {
        view.exports = snapshot.exports;
    }
    view.import_count = snapshot.summary.import_count > 0
                            ? static_cast<std::size_t>(snapshot.summary.import_count)
                            : 0U;
    view.export_count = snapshot.summary.export_count > 0
                            ? static_cast<std::size_t>(snapshot.summary.export_count)
                            : 0U;
    return view;
}

/** Maps an internal identity state to its public enum value. */
std::uint32_t public_identity_state(MetadataIdentityState state) noexcept {
    switch (state) {
    case MetadataIdentityState::resolved:
        return static_cast<std::uint32_t>(UASSET_INSPECTION_IDENTITY_RESOLVED);
    case MetadataIdentityState::absent:
        return static_cast<std::uint32_t>(UASSET_INSPECTION_IDENTITY_ABSENT);
    case MetadataIdentityState::unavailable:
        return static_cast<std::uint32_t>(UASSET_INSPECTION_IDENTITY_UNAVAILABLE);
    case MetadataIdentityState::unresolved:
        return static_cast<std::uint32_t>(UASSET_INSPECTION_IDENTITY_UNRESOLVED);
    }
    return static_cast<std::uint32_t>(UASSET_INSPECTION_IDENTITY_UNRESOLVED);
}

} // namespace

extern "C" {

uasset_status uasset_package_inspection_get_object_metadata(
    const uasset_package_inspection* inspection, uasset_object_kind kind, uint32_t index,
    const char* package_path_hint_utf8, uasset_object_metadata* out_metadata,
    uasset_inspection_object_resolution* out_resolution, uasset_error* error) {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    return guarded_inspection_operation(
        error,
        [&]() -> uasset_status {
            if (inspection == nullptr || out_metadata == nullptr || out_resolution == nullptr) {
                return invalid_get_argument(
                    error, "Inspection, output metadata and resolution must be non-NULL");
            }
            const std::uint32_t kind_bits =
                static_cast<std::uint32_t>(libuasset::c_api_detail::enum_storage_bits(kind));
            MetadataObjectKind parsed_kind = MetadataObjectKind::imports;
            if (!libuasset::metadata_object_kind_from_bits(kind_bits, parsed_kind)) {
                return invalid_get_argument(error, "Object kind is invalid");
            }
            const SectionInspectionSnapshot& snapshot = inspection->snapshot;
            const PackageObjectView view = make_inspection_object_view(snapshot);
            if (const char* request_error =
                    libuasset::metadata_object_request_error(view, parsed_kind, index)) {
                return invalid_get_argument(error, request_error);
            }
            if (!valid_package_path_hint(package_path_hint_utf8)) {
                return invalid_get_argument(error, "Package path hint is not valid UTF-8");
            }
            const bool is_export = parsed_kind == MetadataObjectKind::exports;
            const uasset_inspection_section_flags section =
                is_export ? UASSET_INSPECTION_EXPORTS : UASSET_INSPECTION_IMPORTS;
            if (!loaded(snapshot, section)) {
                return section_unavailable_error(error,
                                                 is_export ? "Export table" : "Import table");
            }
            const std::string_view hint = package_path_hint_utf8 == nullptr
                                              ? std::string_view()
                                              : std::string_view(package_path_hint_utf8);
            libuasset::ValueResult<ObjectMetadataResolution> resolution =
                libuasset::resolve_object_metadata(view, parsed_kind, index, hint);
            if (!resolution) {
                return libuasset::c_api_detail::set_error(error, resolution.error());
            }

            uasset_object_metadata metadata{};
            metadata.struct_size = static_cast<std::uint32_t>(sizeof(metadata));
            metadata.kind = kind_bits;
            metadata.index = index;
            metadata.is_asset = is_export && resolution->is_asset ? 1U : 0U;
            uasset_inspection_object_resolution report{};
            report.struct_size = static_cast<std::uint32_t>(sizeof(report));
            report.object_path_state = public_identity_state(resolution->object_path_state);
            report.class_path_state = public_identity_state(resolution->class_path_state);
            const std::string class_path =
                resolution->class_path_state == MetadataIdentityState::resolved
                    ? resolution->class_path
                    : std::string();
            const uasset_status status =
                inspection_strings({{&resolution->name, &metadata.name},
                                    {&resolution->path, &metadata.path},
                                    {&class_path, &metadata.class_path},
                                    {&resolution->class_name, &report.class_name}},
                                   error, "Failed to allocate inspection object metadata");
            if (status != UASSET_OK) {
                return status;
            }
            *out_metadata = metadata;
            *out_resolution = report;
            return UASSET_OK;
        },
        "Unexpected inspection object metadata failure",
        "Failed to allocate inspection object metadata", false);
}

} // extern "C"
