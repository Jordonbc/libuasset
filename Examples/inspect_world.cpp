// SPDX-License-Identifier: MPL-2.0

/*
 * inspect_world: read-only inspection of World, Level and WorldPartition
 * exports in a standalone uncooked .uasset/.umap package.
 */

#include <libuasset/advanced/world/world.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <iostream>
#include <memory>
#include <string_view>

namespace {

constexpr const char* kWorldClassPath = "/Script/Engine.World";
constexpr const char* kLevelClassPath = "/Script/Engine.Level";
constexpr const char* kWorldPartitionClassPath = "/Script/Engine.WorldPartition";

struct PackageDeleter {
    void operator()(uasset_package* package) const noexcept { uasset_package_release(package); }
};
using PackagePtr = std::unique_ptr<uasset_package, PackageDeleter>;

struct WorldNativeDeleter {
    void operator()(uasset_world_native* native) const noexcept {
        uasset_world_native_release(native);
    }
};
using WorldNativePtr = std::unique_ptr<uasset_world_native, WorldNativeDeleter>;

struct WpNativeDeleter {
    void operator()(uasset_wp_native_state* state) const noexcept {
        uasset_wp_native_state_release(state);
    }
};
using WpNativePtr = std::unique_ptr<uasset_wp_native_state, WpNativeDeleter>;

/** Releases an owned uasset_string; used as a scope guard for local outputs. */
struct OwnedString {
    uasset_string value{};

    OwnedString() = default;
    ~OwnedString() { uasset_string_release(&value); }
    OwnedString(const OwnedString&) = delete;
    OwnedString& operator=(const OwnedString&) = delete;

    std::string_view view() const noexcept {
        return value.data != nullptr ? std::string_view(value.data, value.length)
                                     : std::string_view{};
    }
};

/** Owns the three owned strings embedded in a uasset_object_metadata. */
struct ObjectMetadataGuard {
    uasset_object_metadata value{};

    ObjectMetadataGuard() = default;
    ~ObjectMetadataGuard() {
        uasset_string_release(&value.name);
        uasset_string_release(&value.path);
        uasset_string_release(&value.class_path);
    }
    ObjectMetadataGuard(const ObjectMetadataGuard&) = delete;
    ObjectMetadataGuard& operator=(const ObjectMetadataGuard&) = delete;
};

void print_error(const char* context, uasset_status status, const uasset_error& error) {
    std::cerr << context << ": " << uasset_status_name(status) << " (status "
              << static_cast<int>(status) << ")\n";
    if (error.category[0] != '\0') {
        std::cerr << "  category: " << error.category << '\n';
    }
    if (error.message[0] != '\0') {
        std::cerr << "  message: " << error.message << '\n';
    }
    if (error.section[0] != '\0') {
        std::cerr << "  section: " << error.section << '\n';
    }
    if (error.path[0] != '\0') {
        std::cerr << "  path: " << error.path << '\n';
    }
    if (error.has_offset != 0U) {
        std::cerr << "  offset: " << error.offset << '\n';
    }
}

/** Returns 1 only for fatal failures; UNSUPPORTED_OPERATION is reported as a known gate. */
int handle_status(const char* context, uasset_status status, const uasset_error& error) {
    if (status == UASSET_OK) {
        return 0;
    }
    if (status == UASSET_ERROR_UNSUPPORTED_OPERATION) {
        std::cerr << context << ": unsupported layout/operation: " << uasset_status_name(status)
                  << " (status " << static_cast<int>(status) << ")\n";
        if (error.category[0] != '\0') {
            std::cerr << "  category: " << error.category << '\n';
        }
        if (error.message[0] != '\0') {
            std::cerr << "  message: " << error.message << '\n';
        }
        return 0;
    }
    print_error(context, status, error);
    return 1;
}

int class_path_is(const uasset_object_metadata& metadata, const char* expected,
                  uasset_error& error, bool& failed) {
    if (metadata.class_path.data == nullptr || metadata.class_path.length == 0U) {
        return 0;
    }
    std::uint8_t equal = 0U;
    uasset_error_clear(&error);
    const uasset_status status =
        uasset_object_paths_equal(metadata.class_path.data, expected, &equal, &error);
    if (status != UASSET_OK) {
        print_error("Failed to compare class path", status, error);
        failed = true;
        return 0;
    }
    return equal != 0 ? 1 : 0;
}

int process_world(uasset_package* package, std::uint32_t export_index, std::string_view path,
                  std::int32_t& persistent_export_index, uasset_error& error) {
    std::cout << "World export [" << export_index << "] " << path << '\n';

    uasset_world_prefix_info prefix{};
    uasset_error_clear(&error);
    uasset_status status =
        uasset_package_decode_world_prefix(package, export_index, &prefix, &error);
    if (handle_status("  world prefix", status, error) != 0) {
        return 1;
    }
    if (status == UASSET_OK) {
        std::cout << "  prefix: PersistentLevel=" << prefix.persistent_level << " script=["
                  << prefix.script_start_offset << ", " << prefix.script_end_offset << ")\n";
        if (prefix.persistent_level > 0) {
            persistent_export_index = prefix.persistent_level - 1;
        }
    }

    uasset_world_native* raw_native = nullptr;
    uasset_error_clear(&error);
    status = uasset_package_decode_world_native(package, export_index,
                                                UASSET_WORLD_ARCHIVE_LOADING_SAVING, &raw_native,
                                                &error);
    const WorldNativePtr native(raw_native);
    if (status == UASSET_OK && native) {
        const std::int32_t persistent = uasset_world_native_persistent_level(native.get());
        std::cout << "  native (loading/saving): PersistentLevel=" << persistent << " levels="
                  << uasset_world_native_level_count(native.get()) << " current_level="
                  << uasset_world_native_current_level(native.get()) << " native_end="
                  << uasset_world_native_native_end_offset(native.get()) << '\n';
        if (persistent > 0 && persistent_export_index < 0) {
            persistent_export_index = persistent - 1;
        }
        OwnedString url;
        uasset_error_clear(&error);
        const uasset_status url_status =
            uasset_world_native_get_url(native.get(), &url.value, &error);
        if (handle_status("  world native URL", url_status, error) != 0) {
            return 1;
        }
        if (url_status == UASSET_OK) {
            std::cout << "  native URL: \"" << url.view() << "\"\n";
        }
    } else if (handle_status("  world native", status, error) != 0) {
        return 1;
    }
    return 0;
}

int process_level(uasset_package* package, std::uint32_t export_index, std::string_view path,
                  uasset_error& error) {
    std::cout << "Level export [" << export_index << "] " << path << '\n';

    uasset_level_reflected_info info{};
    info.struct_size = sizeof(info);
    uasset_error_clear(&error);
    uasset_status status =
        uasset_package_decode_level_reflected(package, export_index, &info, &error);
    if (handle_status("  level reflected properties", status, error) != 0) {
        return 1;
    }
    if (status == UASSET_OK) {
        std::cout << "  reflected presence: LevelScriptActor="
                  << (info.has_level_script_actor ? "yes" : "absent") << " WorldSettings="
                  << (info.has_world_settings ? "yes" : "absent") << " WorldDataLayers="
                  << (info.has_world_data_layers ? "yes" : "absent") << " LevelBuildDataId="
                  << (info.has_level_build_data_id ? "yes" : "absent") << " MapBuildData="
                  << (info.has_map_build_data ? "yes" : "absent") << " NavDataChunks="
                  << (info.has_nav_data_chunks ? "yes" : "absent") << " RuntimeCell="
                  << (info.has_world_partition_runtime_cell ? "yes" : "absent") << '\n';
        if (info.has_static_navigable_geometry) {
            std::cout << "  StaticNavigableGeometry: " << info.static_navigable_geometry_size
                      << " bytes ("
                      << (info.static_navigable_geometry_decoded ? "decoded" : "opaque") << ")\n";
        }
    }

    std::uint8_t has_settings = 0U;
    std::int32_t settings_ref = 0;
    std::uint8_t is_local_settings = 0U;
    std::uint32_t settings_export = 0U;
    std::uint8_t has_partition = 0U;
    std::int32_t partition_ref = 0;
    uasset_error_clear(&error);
    status = uasset_package_discover_world_partition(
        package, export_index, &has_settings, &settings_ref, &is_local_settings, &settings_export,
        &has_partition, &partition_ref, &error);
    if (handle_status("  world partition discovery", status, error) != 0) {
        return 1;
    }
    if (status == UASSET_OK) {
        if (!has_settings) {
            std::cout << "  WorldSettings: absent\n";
        } else if (!is_local_settings) {
            std::cout << "  WorldSettings: present (ref=" << settings_ref
                      << "), non-local (cannot resolve in this package)\n";
        } else {
            std::cout << "  WorldSettings: local export [" << settings_export
                      << "] (ref=" << settings_ref << ")\n";
            if (has_partition) {
                std::cout << "  WorldPartition: present (ref=" << partition_ref << ")\n";
            } else {
                std::cout << "  WorldPartition: absent on local WorldSettings\n";
            }
        }
    }
    return 0;
}

int process_world_partition(uasset_package* package, std::uint32_t export_index,
                            std::string_view path, uasset_error& error) {
    std::cout << "WorldPartition export [" << export_index << "] " << path << '\n';

    uasset_world_partition_reflected_info info{};
    info.struct_size = sizeof(info);
    uasset_error_clear(&error);
    uasset_status status =
        uasset_package_decode_world_partition_reflected(package, export_index, &info, &error);
    if (handle_status("  WorldPartition reflected properties", status, error) != 0) {
        return 1;
    }
    if (status == UASSET_OK) {
        std::cout << "  reflected: RuntimeHash=" << (info.has_runtime_hash ? "present" : "absent")
                  << " bEnableStreaming="
                  << (info.has_enable_streaming ? (info.enable_streaming ? "true" : "false")
                                                : "absent")
                  << " UnknownProps=" << info.unknown_property_count
                  << " OpaqueProps=" << info.opaque_property_count << '\n';
        if (info.has_runtime_hash) {
            std::cout << "    RuntimeHash ref=" << info.runtime_hash_ref << '\n';
        }
        if (info.has_data_layers_logic_operator_numeric) {
            std::cout << "    DataLayersLogicOperator (numeric)="
                      << info.data_layers_logic_operator_numeric << '\n';
        } else if (info.has_data_layers_logic_operator_name) {
            std::cout << "    DataLayersLogicOperator (name index="
                      << info.data_layers_logic_operator_name.index << ", number="
                      << info.data_layers_logic_operator_name.number << ")\n";
        }
    }

    // Normal (save/load) archive branch. The StreamingPolicy-on-cook gate is a caller-supplied
    // engine-version gate; assume off and leave any trailing bytes reported as opaque.
    uasset_wp_native_state* raw_state = nullptr;
    uasset_wp_native_export_info native_export{};
    uasset_error_clear(&error);
    status = uasset_package_decode_world_partition_native_export(
        package, export_index, UASSET_WP_NATIVE_ARCHIVE_NORMAL, 0U, &raw_state, &native_export,
        &error);
    const WpNativePtr state(raw_state);
    if (handle_status("  WorldPartition native", status, error) != 0) {
        return 1;
    }
    if (status == UASSET_OK && state) {
        uasset_wp_native_info native_info{};
        native_info.struct_size = sizeof(native_info);
        uasset_error_clear(&error);
        const uasset_status info_status =
            uasset_wp_native_state_get_info(state.get(), &native_info, &error);
        if (handle_status("  WorldPartition native info", info_status, error) != 0) {
            return 1;
        }
        if (info_status == UASSET_OK) {
            std::cout << "  native (normal, cook-gate assumed off): bCooked="
                      << (native_info.has_cooked ? (native_info.is_cooked ? "true" : "false")
                                                 : "absent")
                      << " consumed=" << native_export.consumed_size
                      << " opaque_tail=" << native_export.opaque_tail_size << '\n';
        }
    }
    return 0;
}

void usage(const char* program) {
    std::cerr << "Usage: " << program << " <package.uasset|package.umap>\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        usage(argc > 0 ? argv[0] : "inspect_world");
        return 2;
    }

    uasset_open_options options{};
    uasset_open_options_init(&options);

    uasset_error error{};
    uasset_error_clear(&error);
    const PackagePtr package(uasset_package_open_file(argv[1], &options, &error));
    if (!package) {
        print_error("Failed to open package",
                    error.code != UASSET_OK ? error.code : UASSET_ERROR_IO, error);
        return 1;
    }

    uasset_package_metadata metadata{};
    uasset_error_clear(&error);
    if (uasset_package_get_metadata(package.get(), &metadata, &error) != UASSET_OK) {
        print_error("Failed to read package metadata", error.code, error);
        return 1;
    }
    const std::uint32_t export_count = metadata.export_count;
    OwnedString package_name;
    package_name.value = metadata.package_name;
    metadata.package_name = {nullptr, 0U};
    std::cout << "Package: "
              << (package_name.view().empty() ? std::string_view("(none)") : package_name.view())
              << " (" << export_count << " exports)\n";

    bool failed = false;
    bool found_world = false;
    bool found_level = false;
    bool found_world_partition = false;
    std::int32_t persistent_export_index = -1;

    for (std::uint32_t i = 0U; i < export_count && !failed; ++i) {
        ObjectMetadataGuard object;
        uasset_error_clear(&error);
        if (uasset_package_get_object_metadata(package.get(), UASSET_OBJECT_EXPORT, i,
                                               &object.value, &error) != UASSET_OK) {
            print_error("Failed to read export metadata", error.code, error);
            return 1;
        }
        if (class_path_is(object.value, kWorldClassPath, error, failed) != 0) {
            found_world = true;
            const std::string_view path =
                object.value.path.data != nullptr ? std::string_view(object.value.path.data) : "";
            if (process_world(package.get(), i, path, persistent_export_index, error) != 0) {
                failed = true;
            }
        }
    }

    if (persistent_export_index >= 0 &&
        static_cast<std::uint32_t>(persistent_export_index) >= export_count) {
        persistent_export_index = -1;
    }

    for (std::uint32_t i = 0U; i < export_count && !failed; ++i) {
        ObjectMetadataGuard object;
        uasset_error_clear(&error);
        if (uasset_package_get_object_metadata(package.get(), UASSET_OBJECT_EXPORT, i,
                                               &object.value, &error) != UASSET_OK) {
            print_error("Failed to read export metadata", error.code, error);
            return 1;
        }
        const std::string_view path =
            object.value.path.data != nullptr ? std::string_view(object.value.path.data) : "";
        if (class_path_is(object.value, kLevelClassPath, error, failed) != 0 ||
            (persistent_export_index >= 0 &&
             i == static_cast<std::uint32_t>(persistent_export_index))) {
            found_level = true;
            if (!failed && process_level(package.get(), i, path, error) != 0) {
                failed = true;
            }
        }
        if (!failed &&
            class_path_is(object.value, kWorldPartitionClassPath, error, failed) != 0) {
            found_world_partition = true;
            if (!failed && process_world_partition(package.get(), i, path, error) != 0) {
                failed = true;
            }
        }
    }

    if (failed) {
        return 1;
    }
    if (!found_world && !found_level && !found_world_partition) {
        std::cout << "No World, Level, or WorldPartition exports are present in this package.\n";
    }
    return 0;
}
