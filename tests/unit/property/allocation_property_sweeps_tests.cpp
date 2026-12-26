#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "property/values_internal.h"
#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"
#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"

using namespace allocation_test;

namespace {

constexpr const char* kLongPropertyText = "AllocatorFailureLongPropertyTextValue";

void sweep_property_value_creation(const std::vector<std::uint8_t>& bytes, uasset_package*& package,
                                   uasset_property_value*& value) {
    package = nullptr;
    uasset_error open_error{};
    package = uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const long baseline = live_allocations();
    sweep_allocation_failures("uasset_package_decode_export_property_value", [&](long failure_index) {
        uasset_property_value* decoded = nullptr;
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_package_decode_export_property_value(package, 0U, 0U, &decoded, &error);
        });
        if (result.status == UASSET_OK) {
            CHECK(decoded != nullptr);
            uasset_property_value_release(decoded);
        } else if (!result.escaped_exception) {
            CHECK(decoded == nullptr);
            check_structured_internal(error);
        }
        CHECK(live_allocations() == baseline);
        return result;
    });
    uasset_error decode_error{};
    CHECK(uasset_package_decode_export_property_value(package, 0U, 0U, &value, &decode_error) == UASSET_OK);
    CHECK(value != nullptr);
    if (value != nullptr) {
        const std::string long_text(kLongPropertyText);
        const std::uint32_t offset = static_cast<std::uint32_t>(value->document.text_pool.size());
        value->document.text_pool.insert(value->document.text_pool.end(), long_text.begin(),
                                         long_text.end());
        const libuasset::ValueTextSpan span{offset, static_cast<std::uint32_t>(long_text.size())};
        libuasset::DecodedValueNode& node = value->document.nodes[0];
        node.property_name_text = span;
        node.type_text = span;
        node.name_text = span;
        node.string_text = span;
    }
}

void sweep_property_value_getters(uasset_property_value* value) {
    if (value == nullptr) {
        return;
    }
    struct NodeOutputs {
        uasset_value_node_info info{};
    };
    sweep_package_case<NodeOutputs>(
        "uasset_property_value_get_node", value,
        [](const void* context, NodeOutputs& o, uasset_error* e) {
            return uasset_property_value_get_node(static_cast<const uasset_property_value*>(context), 0U,
                                              &o.info, e);
        },
        [](const NodeOutputs&, const SweepResult&) {}, [](NodeOutputs&) {});

    struct WireOutputs {
        uasset_value_wire_view view{};
    };
    sweep_package_case<WireOutputs>(
        "uasset_property_value_get_wire", value,
        [](const void* context, WireOutputs& o, uasset_error* e) {
            return uasset_property_value_get_wire(static_cast<const uasset_property_value*>(context), 0U,
                                              &o.view, e);
        },
        [](const WireOutputs&, const SweepResult&) {}, [](WireOutputs&) {});

    sweep_package_case<OneString>(
        "uasset_property_value_get_property_name", value,
        [](const void* context, OneString& o, uasset_error* e) {
            return uasset_property_value_get_property_name(
                static_cast<const uasset_property_value*>(context), 0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    sweep_package_case<OneString>(
        "uasset_property_value_get_type_name", value,
        [](const void* context, OneString& o, uasset_error* e) {
            return uasset_property_value_get_type_name(static_cast<const uasset_property_value*>(context),
                                                   0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    sweep_package_case<OneString>(
        "uasset_property_value_get_name_text", value,
        [](const void* context, OneString& o, uasset_error* e) {
            return uasset_property_value_get_name_text(static_cast<const uasset_property_value*>(context),
                                                   0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    sweep_package_case<OneString>(
        "uasset_property_value_get_string", value,
        [](const void* context, OneString& o, uasset_error* e) {
            return uasset_property_value_get_string(static_cast<const uasset_property_value*>(context), 0U,
                                                &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    const long fstring_baseline = live_allocations();
    sweep_allocation_failures("uasset_property_value_get_fstring", [&](long failure_index) {
        uasset_fstring_value* decoded = nullptr;
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_property_value_get_fstring(value, 0U, &decoded, &error);
        });
        if (result.status == UASSET_OK) {
            CHECK(decoded != nullptr);
            uasset_fstring_release(decoded);
        } else if (!result.escaped_exception) {
            CHECK(decoded == nullptr);
            check_structured_internal(error);
        }
        CHECK(live_allocations() == fstring_baseline);
        return result;
    });
}

void sweep_tagged_property_list(const std::vector<std::uint8_t>& bytes) {
    uasset_error open_error{};
    uasset_package* package = uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_object_property_frame frame{};
    uasset_tagged_property_list* list = nullptr;
    uasset_error read_error{};
    CHECK(uasset_package_read_export_properties(package, 0U, &frame, &list, &read_error) == UASSET_OK);
    CHECK(list != nullptr);
    if (list != nullptr) {
        struct InfoOutputs {
            uasset_tagged_property_info info{};
        };
        sweep_package_case<InfoOutputs>(
            "uasset_tagged_property_list_get", list,
            [](const void* context, InfoOutputs& o, uasset_error* e) {
                return uasset_tagged_property_list_get(
                    static_cast<const uasset_tagged_property_list*>(context), 0U, &o.info, e);
            },
            [](const InfoOutputs&, const SweepResult&) {}, [](InfoOutputs&) {});

        struct RootControlOutputs {
            uasset_tagged_root_control_info info{};
        };
        sweep_package_case<RootControlOutputs>(
            "uasset_tagged_property_list_get_root_control", list,
            [](const void* context, RootControlOutputs& o, uasset_error* e) {
                return uasset_tagged_property_list_get_root_control(
                    static_cast<const uasset_tagged_property_list*>(context), &o.info, e);
            },
            [](const RootControlOutputs&, const SweepResult&) {}, [](RootControlOutputs&) {});

        if (uasset_tagged_property_list_type_node_count(list, 0U) > 0U) {
            struct TypeNodeOutputs {
                uasset_tagged_type_node_info info{};
            };
            sweep_package_case<TypeNodeOutputs>(
                "uasset_tagged_property_list_get_type_node", list,
                [](const void* context, TypeNodeOutputs& o, uasset_error* e) {
                    return uasset_tagged_property_list_get_type_node(
                        static_cast<const uasset_tagged_property_list*>(context), 0U, 0U, &o.info, e);
                },
                [](const TypeNodeOutputs&, const SweepResult&) {}, [](TypeNodeOutputs&) {});
        }
        uasset_tagged_property_list_release(list);
    }
    uasset_package_release(package);
}

void sweep_object_graph(const std::vector<std::uint8_t>& bytes) {
    uasset_error open_error{};
    uasset_package* package = uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const long baseline = live_allocations();
    sweep_allocation_failures("uasset_package_build_object_graph", [&](long failure_index) {
        uasset_object_graph* graph = nullptr;
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_package_build_object_graph(package, &graph, &error);
        });
        if (result.status == UASSET_OK) {
            CHECK(graph != nullptr);
            uasset_object_graph_release(graph);
        } else if (!result.escaped_exception) {
            CHECK(graph == nullptr);
            check_structured_internal(error);
        }
        CHECK(live_allocations() == baseline);
        return result;
    });
    uasset_object_graph* graph = nullptr;
    uasset_error graph_error{};
    CHECK(uasset_package_build_object_graph(package, &graph, &graph_error) == UASSET_OK);
    CHECK(graph != nullptr);
    if (graph != nullptr) {
        struct NodeOutputs {
            uasset_object_graph_node_info info{};
        };
        sweep_package_case<NodeOutputs>(
            "uasset_object_graph_get_export_node", graph,
            [](const void* context, NodeOutputs& o, uasset_error* e) {
                return uasset_object_graph_get_export_node(static_cast<const uasset_object_graph*>(context),
                                                       0U, &o.info, e);
            },
            [](const NodeOutputs&, const SweepResult&) {}, [](NodeOutputs&) {});
        sweep_package_case<NodeOutputs>(
            "uasset_object_graph_get_import_node", graph,
            [](const void* context, NodeOutputs& o, uasset_error* e) {
                return uasset_object_graph_get_import_node(static_cast<const uasset_object_graph*>(context),
                                                       0U, &o.info, e);
            },
            [](const NodeOutputs&, const SweepResult&) {}, [](NodeOutputs&) {});

        struct BoundariesOutputs {
            uasset_object_payload_info info{};
            uint8_t found = 0U;
        };
        sweep_package_case<BoundariesOutputs>(
            "uasset_object_graph_get_export_payload_boundaries", graph,
            [](const void* context, BoundariesOutputs& o, uasset_error* e) {
                return uasset_object_graph_get_export_payload_boundaries(
                    static_cast<const uasset_object_graph*>(context), 0U, &o.info, &o.found, e);
            },
            [](const BoundariesOutputs&, const SweepResult&) {}, [](BoundariesOutputs&) {});

        struct ChainOutputs {
            int32_t link = 0;
            uint32_t count = 0U;
        };
        sweep_package_case<ChainOutputs>(
            "uasset_object_graph_get_outer_chain", graph,
            [](const void* context, ChainOutputs& o, uasset_error* e) {
                return uasset_object_graph_get_outer_chain(static_cast<const uasset_object_graph*>(context),
                                                       -1, &o.link, 1U, &o.count, e);
            },
            [](const ChainOutputs&, const SweepResult&) {}, [](ChainOutputs&) {});

        sweep_package_case<OneString>(
            "uasset_object_graph_get_object_path", graph,
            [](const void* context, OneString& o, uasset_error* e) {
                return uasset_object_graph_get_object_path(static_cast<const uasset_object_graph*>(context),
                                                       -2, &o.value, e);
            },
            [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); },
            cleanup_one);

        uasset_object_graph_release(graph);
    }
    uasset_package_release(package);
}

} // namespace

int main() {
    const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
    uasset_package* property_package = nullptr;
    uasset_property_value* value = nullptr;
    sweep_property_value_creation(f6, property_package, value);
    sweep_property_value_getters(value);
    if (value != nullptr) {
        uasset_property_value_release(value);
    }
    if (property_package != nullptr) {
        uasset_package_release(property_package);
    }
    sweep_tagged_property_list(f6);
    sweep_object_graph(test_fixtures::build_metadata_rich_package());
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_property_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation property check(s) failed\n", GFailures);
    return 1;
}
