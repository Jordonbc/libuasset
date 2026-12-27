// SPDX-License-Identifier: MPL-2.0

#include "metadata_values.h"
#include <libuasset/advanced/package/summary_metadata.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "format.h"

namespace cli {

namespace {

constexpr int kHexBufferSize = 16;

std::string join_unique_classes(const std::vector<std::string>& class_names) {
    std::vector<std::string> unique;
    for (const std::string& class_name : class_names) {
        if (class_name.empty()) {
            continue;
        }
        if (std::find(unique.begin(), unique.end(), class_name) == unique.end()) {
            unique.push_back(class_name);
        }
    }
    std::string out;
    for (std::size_t index = 0U; index < unique.size(); ++index) {
        if (index > 0U) {
            out += ", ";
        }
        out += unique[index];
    }
    return out;
}

} // namespace

std::string format_hex32(std::uint32_t value) {
    char buffer[kHexBufferSize];
    std::snprintf(buffer, sizeof(buffer), "0x%08X", value);
    return std::string(buffer);
}

std::string format_size_compact(std::uint64_t bytes) {
    const std::string human = format_size_human(bytes);
    const std::string exact = format_uint_with_commas(bytes);
    if (bytes < 1024ULL) {
        return exact + " bytes";
    }
    return human + " (" + exact + " B)";
}

std::string format_engine_version(const EngineVersionMetadata& version) {
    if (!version.present) {
        return "absent";
    }
    if (version.major == 0U && version.minor == 0U && version.patch == 0U &&
        version.changelist == 0U && version.branch.empty()) {
        return "empty";
    }
    std::string out = std::to_string(version.major) + "." + std::to_string(version.minor) + "." +
                      std::to_string(version.patch);
    if (version.changelist_number != 0U) {
        out += "-" + std::to_string(version.changelist_number);
    }
    if (version.is_licensee_build) {
        out += " (licensee)";
    }
    if (!version.branch.empty()) {
        out += " " + version.branch;
    }
    return out;
}

std::string metadata_state_name(std::uint8_t state) {
    switch (state) {
    case static_cast<std::uint8_t>(UASSET_METADATA_ABSENT):
        return "absent";
    case static_cast<std::uint8_t>(UASSET_METADATA_PRESENT):
        return "present";
    case static_cast<std::uint8_t>(UASSET_METADATA_UNKNOWN):
        return "unknown";
    case static_cast<std::uint8_t>(UASSET_METADATA_UNSUPPORTED):
        return "unsupported";
    case static_cast<std::uint8_t>(UASSET_METADATA_UNAVAILABLE):
        return "unavailable";
    default:
        return "unknown";
    }
}

std::string format_state_value(std::uint8_t state, const std::string& value) {
    if (state == static_cast<std::uint8_t>(UASSET_METADATA_PRESENT)) {
        return value.empty() ? std::string("(null)") : value;
    }
    const std::string label = metadata_state_name(state);
    if (!value.empty()) {
        return label + " (" + value + ")";
    }
    return label;
}

std::string package_type_label(const PackageSnapshot& snapshot) {
    if (snapshot.file.extension == ".uasset") {
        return "Asset (.uasset)";
    }
    if (snapshot.file.extension == ".umap") {
        return "Map (.umap)";
    }
    if (snapshot.file.extension.empty()) {
        return "Package";
    }
    return "Package (" + snapshot.file.extension + ")";
}

std::string asset_class_summary(const PackageSnapshot& snapshot) {
    std::vector<std::string> class_names;
    for (const ExportMetadata& asset : snapshot.assets) {
        if (!asset.class_name.empty()) {
            class_names.push_back(asset.class_name);
        } else if (!asset.class_path.empty()) {
            class_names.push_back(asset.class_path);
        }
    }
    if (class_names.empty()) {
        for (const RegistryObjectMetadata& object : snapshot.registry_objects) {
            if (!object.class_name.empty()) {
                class_names.push_back(object.class_name);
            }
        }
    }
    const std::string joined = join_unique_classes(class_names);
    return joined.empty() ? std::string("not marked") : joined;
}

std::string asset_summary_text(const PackageSnapshot& snapshot) {
    if (snapshot.assets.size() == 1U) {
        const ExportMetadata& asset = snapshot.assets[0];
        const std::string name = asset.object_name.empty() ? asset.object_path : asset.object_name;
        std::string out = name;
        if (!asset.class_name.empty()) {
            out += " (" + asset.class_name + ")";
        }
        if (asset.parent_class_state == static_cast<std::uint8_t>(UASSET_METADATA_PRESENT) &&
            !asset.parent_class.empty()) {
            out += " parent " + asset.parent_class;
        }
        return out;
    }
    if (!snapshot.assets.empty()) {
        std::string out = std::to_string(snapshot.assets.size()) + " assets";
        const std::string classes = asset_class_summary(snapshot);
        if (!classes.empty() && classes != "not marked") {
            out += " (" + classes + ")";
        }
        return out;
    }
    if (snapshot.registry_objects.size() == 1U) {
        return snapshot.registry_objects[0].object_path;
    }
    if (!snapshot.registry_objects.empty()) {
        return std::to_string(snapshot.registry_objects.size()) + " registry objects";
    }
    return "not marked";
}

std::string yes_no(bool value) {
    return value ? "yes" : "no";
}

std::string severity_name(uasset_severity severity) {
    switch (severity) {
    case UASSET_SEVERITY_WARNING:
        return "warning";
    case UASSET_SEVERITY_ERROR:
        return "error";
    case UASSET_SEVERITY_INFO:
    default:
        return "info";
    }
}

std::string aligned_field(const std::string& label, const std::string& value,
                          std::size_t label_width) {
    std::string out = label;
    if (out.size() < label_width) {
        out.append(label_width - out.size(), ' ');
    }
    out += ": ";
    out += value;
    return out;
}

std::string saved_hash_hex(const uasset_package_info& info) {
    if (info.has_saved_hash == 0U) {
        return {};
    }
    return hex_encode(info.saved_hash, sizeof(info.saved_hash));
}

} // namespace cli
