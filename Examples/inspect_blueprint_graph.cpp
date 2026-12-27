// SPDX-License-Identifier: MPL-2.0

/*
 * inspect_blueprint_graph: scan a package's exports for Blueprint graph exports
 * (class /Script/Engine.EdGraph), decode each graph into a semantic node/pin/link
 * network, and print a bounded summary.
 *
 * Absent graph exports are reported as empty (exit 0). Unsupported or unresolved
 * graph decoding is reported distinctly from absence. Exit status is nonzero only
 * for usage/package/malformed errors.
 */

#include <libuasset/advanced/blueprint/blueprint_graph_semantic.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <iostream>
#include <memory>
#include <string_view>

namespace {

constexpr std::uint32_t kMaxPrintNodes = 32U;
constexpr std::uint32_t kMaxPrintPinsPerNode = 16U;
constexpr std::uint32_t kMaxPrintLinksPerPin = 8U;
constexpr const char* kGraphClassPath = "/Script/Engine.EdGraph";

struct PackageDeleter {
    void operator()(uasset_package* package) const noexcept { uasset_package_release(package); }
};
using PackagePtr = std::unique_ptr<uasset_package, PackageDeleter>;

struct GraphNetworkDeleter {
    void operator()(uasset_blueprint_graph_network* network) const noexcept {
        uasset_blueprint_graph_network_release(network);
    }
};
using GraphNetworkPtr = std::unique_ptr<uasset_blueprint_graph_network, GraphNetworkDeleter>;

/** Owns the string fields of a uasset_object_metadata for its whole lifetime. */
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

/** Owns a uasset_blueprint_graph_pin_info snapshot and releases its strings. */
struct PinInfoGuard {
    uasset_blueprint_graph_pin_info value{};

    PinInfoGuard() = default;
    ~PinInfoGuard() { uasset_blueprint_graph_pin_info_release(&value); }
    PinInfoGuard(const PinInfoGuard&) = delete;
    PinInfoGuard& operator=(const PinInfoGuard&) = delete;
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
    if (error.limit[0] != '\0') {
        std::cerr << "  limit: " << error.limit << '\n';
    }
    if (error.has_offset != 0U) {
        std::cerr << "  offset: " << error.offset << '\n';
    }
}

void usage(const char* program) {
    std::cerr << "Usage: " << program << " <package.uasset|package.umap>\n";
}

const char* node_state_name(std::uint32_t state) {
    switch (state) {
    case UASSET_BLUEPRINT_NODE_DECODED:
        return "decoded";
    case UASSET_BLUEPRINT_NODE_PINS_UNAVAILABLE:
        return "pins-unavailable";
    case UASSET_BLUEPRINT_NODE_UNSUPPORTED_CLASS:
        return "unsupported-class";
    case UASSET_BLUEPRINT_NODE_MALFORMED:
        return "malformed";
    default:
        return "unknown";
    }
}

const char* graph_state_name(std::uint32_t state) {
    switch (state) {
    case UASSET_BLUEPRINT_GRAPH_SEMANTIC_NODES:
        return "nodes";
    case UASSET_BLUEPRINT_GRAPH_SEMANTIC_EMPTY:
        return "empty";
    default:
        return "unknown";
    }
}

std::string_view non_empty_or(std::string_view value, std::string_view fallback) {
    return value.empty() ? fallback : value;
}

/** Decodes and prints one EdGraph export. Returns true on a fatal failure. */
bool inspect_graph(uasset_package* package, std::uint32_t export_index, uasset_error& error) {
    uasset_error_clear(&error);

    uasset_blueprint_graph_network* raw_network = nullptr;
    const uasset_status status = uasset_blueprint_decode_graph_network(
        package, export_index, nullptr, &raw_network, &error);
    const GraphNetworkPtr network(raw_network);

    if (status == UASSET_ERROR_SCHEMA_UNRESOLVED ||
        status == UASSET_ERROR_UNSUPPORTED_OPERATION) {
        // Unresolved/unsupported is not absence; report it and keep going.
        std::cout << "  decode: unsupported/unresolved (" << uasset_status_name(status) << ")\n";
        if (error.message[0] != '\0') {
            std::cout << "    message: " << error.message << '\n';
        }
        if (error.path[0] != '\0') {
            std::cout << "    path: " << error.path << '\n';
        }
        return false;
    }
    if (status != UASSET_OK || !network) {
        print_error("Failed to decode graph network", status, error);
        return true;
    }

    uasset_blueprint_graph_network_info info{};
    uasset_error_clear(&error);
    if (uasset_blueprint_graph_network_get_info(network.get(), &info, &error) != UASSET_OK) {
        print_error("Failed to read graph network info", error.code, error);
        return true;
    }

    std::cout << "  state: " << graph_state_name(info.state)
              << ", has_nodes_property: " << (info.has_nodes_property != 0U ? "yes" : "no")
              << '\n';
    std::cout << "  nodes: " << info.node_count << " (decoded " << info.decoded_node_count
              << ", pins-unavailable " << info.pins_unavailable_node_count << ", unsupported "
              << info.unsupported_node_count << ", malformed " << info.malformed_node_count
              << ")\n";
    std::cout << "  pins: " << info.pin_count << ", unresolved links: "
              << info.unresolved_link_count << '\n';

    if (info.state == UASSET_BLUEPRINT_GRAPH_SEMANTIC_EMPTY || info.node_count == 0U) {
        std::cout << "  graph has no nodes\n";
        return false;
    }

    for (std::uint32_t node_index = 0U; node_index < info.node_count; ++node_index) {
        if (node_index >= kMaxPrintNodes) {
            std::cout << "  ... (" << (info.node_count - kMaxPrintNodes)
                      << " more node(s) not shown)\n";
            break;
        }

        uasset_blueprint_graph_node_info node{};
        uasset_error_clear(&error);
        if (uasset_blueprint_graph_network_get_node(network.get(), node_index, &node, &error) !=
            UASSET_OK) {
            print_error("Failed to read graph node", error.code, error);
            return true;
        }

        std::cout << "  node[" << node_index << "]: " << node_state_name(node.state)
                  << ", export_index: " << node.export_index << ", pins: " << node.pin_count
                  << (node.has_node_guid != 0U ? ", has_node_guid" : "") << '\n';

        const std::uint32_t pin_limit =
            node.pin_count < kMaxPrintPinsPerNode ? node.pin_count : kMaxPrintPinsPerNode;
        for (std::uint32_t pin_index = 0U; pin_index < pin_limit; ++pin_index) {
            PinInfoGuard pin;
            uasset_error_clear(&error);
            if (uasset_blueprint_graph_network_get_pin(network.get(), node_index, pin_index,
                                                       &pin.value, &error) != UASSET_OK) {
                print_error("Failed to read graph pin", error.code, error);
                return true;
            }

            if (pin.value.is_null != 0U) {
                std::cout << "    pin[" << pin_index << "]: (null pin)\n";
            } else {
                const std::string_view name(
                    pin.value.pin_name.data != nullptr ? pin.value.pin_name.data : "");
                const std::string_view category(
                    pin.value.pin_category.data != nullptr ? pin.value.pin_category.data : "");
                std::cout << "    pin[" << pin_index << "]: " << name
                          << ", category: " << category << ", direction: "
                          << static_cast<unsigned>(pin.value.direction)
                          << ", links: " << pin.value.linked_to_count
                          << (pin.value.pin_is_reference != 0U ? ", by-reference" : "") << '\n';
            }

            const std::uint32_t link_limit = pin.value.linked_to_count < kMaxPrintLinksPerPin
                                                 ? pin.value.linked_to_count
                                                 : kMaxPrintLinksPerPin;
            for (std::uint32_t link_index = 0U; link_index < link_limit; ++link_index) {
                uasset_blueprint_graph_link_info link{};
                uasset_error_clear(&error);
                if (uasset_blueprint_graph_network_get_pin_link(network.get(), node_index,
                                                                pin_index, link_index, &link,
                                                                &error) != UASSET_OK) {
                    print_error("Failed to read graph pin link", error.code, error);
                    return true;
                }
                if (link.is_null != 0U) {
                    std::cout << "      link[" << link_index << "]: null\n";
                } else if (link.resolved != 0U) {
                    std::cout << "      link[" << link_index << "]: -> node[" << link.node_index
                              << "].pin[" << link.pin_index << "]\n";
                } else {
                    std::cout << "      link[" << link_index << "]: unresolved (owning_node "
                              << link.owning_node << ")\n";
                }
            }
            if (pin.value.linked_to_count > kMaxPrintLinksPerPin) {
                std::cout << "      ... ("
                          << (pin.value.linked_to_count - kMaxPrintLinksPerPin)
                          << " more link(s) not shown)\n";
            }
        }
        if (node.pin_count > kMaxPrintPinsPerNode) {
            std::cout << "    ... (" << (node.pin_count - kMaxPrintPinsPerNode)
                      << " more pin(s) not shown)\n";
        }
    }
    return false;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        usage(argc > 0 ? argv[0] : "inspect_blueprint_graph");
        return 2;
    }

    uasset_open_options open_options{};
    uasset_open_options_init(&open_options);
    uasset_error error{};
    uasset_error_clear(&error);

    const PackagePtr package(uasset_package_open_file(argv[1], &open_options, &error));
    if (!package) {
        print_error("Failed to open package",
                    error.code != UASSET_OK ? error.code : UASSET_ERROR_IO, error);
        return 1;
    }

    bool failed = false;
    std::uint32_t graph_count = 0U;
    const std::uint32_t export_count = uasset_package_export_count(package.get());

    for (std::uint32_t export_index = 0U; export_index < export_count; ++export_index) {
        ObjectMetadataGuard object;
        uasset_error_clear(&error);
        if (uasset_package_get_object_metadata(package.get(), UASSET_OBJECT_EXPORT, export_index,
                                               &object.value, &error) != UASSET_OK) {
            print_error("Failed to read export metadata", error.code, error);
            return 1;
        }

        const bool is_graph = object.value.class_path.data != nullptr &&
                              std::string_view(object.value.class_path.data) == kGraphClassPath;
        if (!is_graph) {
            continue;
        }

        ++graph_count;
        const std::string_view name =
            object.value.name.data != nullptr
                ? std::string_view(object.value.name.data, object.value.name.length)
                : std::string_view{};
        std::cout << "Graph export[" << export_index << "] "
                  << non_empty_or(name, "(unnamed)") << '\n';

        if (inspect_graph(package.get(), export_index, error)) {
            failed = true;
        }
    }

    if (graph_count == 0U) {
        std::cout << "No Blueprint graph exports (/Script/Engine.EdGraph) are present in this "
                     "package.\n";
    } else {
        std::cout << "Blueprint graph exports found: " << graph_count << '\n';
    }
    return failed ? 1 : 0;
}
