#include <libuasset/libuasset.h>
#include <libuasset/libuasset_fstring.h>
#include <libuasset/libuasset_object_graph.h>
#include <libuasset/libuasset_object_properties.h>
#include <libuasset/libuasset_tagged.h>
#include <libuasset/libuasset_values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "c_api_values_internal.h"
#include "support/allocation_failure_support.h"
#include "support/allocation_sweep_case.h"
#include "support/golden_packages.h"
#include "support/metadata_fixture.h"

using namespace allocation_test;

namespace {

constexpr const char* kLongPropertyText = "AllocatorFailureLongPropertyTextValue";

void sweep_property_value_creation(const std::vector<std::uint8_t>& bytes, lu_package*& package,
                                   lu_property_value*& value) {
    package = nullptr;
    lu_error open_error{};
    package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const long baseline = live_allocations();
    sweep_allocation_failures("lu_package_decode_export_property_value", [&](long failure_index) {
        lu_property_value* decoded = nullptr;
        lu_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> lu_status {
            return lu_package_decode_export_property_value(package, 0U, 0U, &decoded, &error);
        });
        if (result.status == LU_OK) {
            CHECK(decoded != nullptr);
            lu_property_value_release(decoded);
        } else if (!result.escaped_exception) {
            CHECK(decoded == nullptr);
            check_structured_internal(error);
        }
        CHECK(live_allocations() == baseline);
        return result;
    });
    lu_error decode_error{};
    CHECK(lu_package_decode_export_property_value(package, 0U, 0U, &value, &decode_error) == LU_OK);
    CHECK(value != nullptr);
    if (value != nullptr) {
        const std::string long_text(kLongPropertyText);
        const std::uint32_t offset =
            static_cast<std::uint32_t>(value->document.text_pool.size());
        value->document.text_pool.insert(value->document.text_pool.end(), long_text.begin(),
                                         long_text.end());
        const libuasset::ValueTextSpan span{offset,
                                            static_cast<std::uint32_t>(long_text.size())};
        libuasset::DecodedValueNode& node = value->document.nodes[0];
        node.property_name_text = span;
        node.type_text = span;
        node.name_text = span;
        node.string_text = span;
    }
}

void sweep_property_value_getters(lu_property_value* value) {
    if (value == nullptr) {
        return;
    }
    struct NodeOutputs {
        lu_value_node_info info{};
    };
    sweep_package_case<NodeOutputs>(
        "lu_property_value_get_node", value,
        [](const void* context, NodeOutputs& o, lu_error* e) {
            return lu_property_value_get_node(static_cast<const lu_property_value*>(context), 0U,
                                              &o.info, e);
        },
        [](const NodeOutputs&, const SweepResult&) {}, [](NodeOutputs&) {});

    struct WireOutputs {
        lu_value_wire_view view{};
    };
    sweep_package_case<WireOutputs>(
        "lu_property_value_get_wire", value,
        [](const void* context, WireOutputs& o, lu_error* e) {
            return lu_property_value_get_wire(static_cast<const lu_property_value*>(context), 0U,
                                              &o.view, e);
        },
        [](const WireOutputs&, const SweepResult&) {}, [](WireOutputs&) {});

    sweep_package_case<OneString>(
        "lu_property_value_get_property_name", value,
        [](const void* context, OneString& o, lu_error* e) {
            return lu_property_value_get_property_name(
                static_cast<const lu_property_value*>(context), 0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); },
        cleanup_one);

    sweep_package_case<OneString>(
        "lu_property_value_get_type_name", value,
        [](const void* context, OneString& o, lu_error* e) {
            return lu_property_value_get_type_name(static_cast<const lu_property_value*>(context),
                                                   0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); },
        cleanup_one);

    sweep_package_case<OneString>(
        "lu_property_value_get_name_text", value,
        [](const void* context, OneString& o, lu_error* e) {
            return lu_property_value_get_name_text(static_cast<const lu_property_value*>(context),
                                                   0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); },
        cleanup_one);

    sweep_package_case<OneString>(
        "lu_property_value_get_string", value,
        [](const void* context, OneString& o, lu_error* e) {
            return lu_property_value_get_string(static_cast<const lu_property_value*>(context), 0U,
                                                &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); },
        cleanup_one);

    const long fstring_baseline = live_allocations();
    sweep_allocation_failures("lu_property_value_get_fstring", [&](long failure_index) {
        lu_fstring_value* decoded = nullptr;
        lu_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> lu_status {
            return lu_property_value_get_fstring(value, 0U, &decoded, &error);
        });
        if (result.status == LU_OK) {
            CHECK(decoded != nullptr);
            lu_fstring_release(decoded);
        } else if (!result.escaped_exception) {
            CHECK(decoded == nullptr);
            check_structured_internal(error);
        }
        CHECK(live_allocations() == fstring_baseline);
        return result;
    });
}

void sweep_tagged_property_list(const std::vector<std::uint8_t>& bytes) {
    lu_error open_error{};
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_object_property_frame frame{};
    lu_tagged_property_list* list = nullptr;
    lu_error read_error{};
    CHECK(lu_package_read_export_properties(package, 0U, &frame, &list, &read_error) == LU_OK);
    CHECK(list != nullptr);
    if (list != nullptr) {
        struct InfoOutputs {
            lu_tagged_property_info info{};
        };
        sweep_package_case<InfoOutputs>(
            "lu_tagged_property_list_get", list,
            [](const void* context, InfoOutputs& o, lu_error* e) {
                return lu_tagged_property_list_get(
                    static_cast<const lu_tagged_property_list*>(context), 0U, &o.info, e);
            },
            [](const InfoOutputs&, const SweepResult&) {}, [](InfoOutputs&) {});

        struct RootControlOutputs {
            lu_tagged_root_control_info info{};
        };
        sweep_package_case<RootControlOutputs>(
            "lu_tagged_property_list_get_root_control", list,
            [](const void* context, RootControlOutputs& o, lu_error* e) {
                return lu_tagged_property_list_get_root_control(
                    static_cast<const lu_tagged_property_list*>(context), &o.info, e);
            },
            [](const RootControlOutputs&, const SweepResult&) {}, [](RootControlOutputs&) {});

        if (lu_tagged_property_list_type_node_count(list, 0U) > 0U) {
            struct TypeNodeOutputs {
                lu_tagged_type_node_info info{};
            };
            sweep_package_case<TypeNodeOutputs>(
                "lu_tagged_property_list_get_type_node", list,
                [](const void* context, TypeNodeOutputs& o, lu_error* e) {
                    return lu_tagged_property_list_get_type_node(
                        static_cast<const lu_tagged_property_list*>(context), 0U, 0U, &o.info, e);
                },
                [](const TypeNodeOutputs&, const SweepResult&) {}, [](TypeNodeOutputs&) {});
        }
        lu_tagged_property_list_release(list);
    }
    lu_package_release(package);
}

void sweep_object_graph(const std::vector<std::uint8_t>& bytes) {
    lu_error open_error{};
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const long baseline = live_allocations();
    sweep_allocation_failures("lu_package_build_object_graph", [&](long failure_index) {
        lu_object_graph* graph = nullptr;
        lu_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> lu_status {
            return lu_package_build_object_graph(package, &graph, &error);
        });
        if (result.status == LU_OK) {
            CHECK(graph != nullptr);
            lu_object_graph_release(graph);
        } else if (!result.escaped_exception) {
            CHECK(graph == nullptr);
            check_structured_internal(error);
        }
        CHECK(live_allocations() == baseline);
        return result;
    });
    lu_object_graph* graph = nullptr;
    lu_error graph_error{};
    CHECK(lu_package_build_object_graph(package, &graph, &graph_error) == LU_OK);
    CHECK(graph != nullptr);
    if (graph != nullptr) {
        struct NodeOutputs {
            lu_object_graph_node_info info{};
        };
        sweep_package_case<NodeOutputs>(
            "lu_object_graph_get_export_node", graph,
            [](const void* context, NodeOutputs& o, lu_error* e) {
                return lu_object_graph_get_export_node(static_cast<const lu_object_graph*>(context),
                                                       0U, &o.info, e);
            },
            [](const NodeOutputs&, const SweepResult&) {}, [](NodeOutputs&) {});
        sweep_package_case<NodeOutputs>(
            "lu_object_graph_get_import_node", graph,
            [](const void* context, NodeOutputs& o, lu_error* e) {
                return lu_object_graph_get_import_node(static_cast<const lu_object_graph*>(context),
                                                       0U, &o.info, e);
            },
            [](const NodeOutputs&, const SweepResult&) {}, [](NodeOutputs&) {});

        struct BoundariesOutputs {
            lu_object_payload_info info{};
            uint8_t found = 0U;
        };
        sweep_package_case<BoundariesOutputs>(
            "lu_object_graph_get_export_payload_boundaries", graph,
            [](const void* context, BoundariesOutputs& o, lu_error* e) {
                return lu_object_graph_get_export_payload_boundaries(
                    static_cast<const lu_object_graph*>(context), 0U, &o.info, &o.found, e);
            },
            [](const BoundariesOutputs&, const SweepResult&) {}, [](BoundariesOutputs&) {});

        struct ChainOutputs {
            int32_t link = 0;
            uint32_t count = 0U;
        };
        sweep_package_case<ChainOutputs>(
            "lu_object_graph_get_outer_chain", graph,
            [](const void* context, ChainOutputs& o, lu_error* e) {
                return lu_object_graph_get_outer_chain(static_cast<const lu_object_graph*>(context),
                                                       -1, &o.link, 1U, &o.count, e);
            },
            [](const ChainOutputs&, const SweepResult&) {}, [](ChainOutputs&) {});

        sweep_package_case<OneString>(
            "lu_object_graph_get_object_path", graph,
            [](const void* context, OneString& o, lu_error* e) {
                return lu_object_graph_get_object_path(static_cast<const lu_object_graph*>(context),
                                                       -2, &o.value, e);
            },
            [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); },
            cleanup_one);

        lu_object_graph_release(graph);
    }
    lu_package_release(package);
}

} // namespace

int main() {
    const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
    lu_package* property_package = nullptr;
    lu_property_value* value = nullptr;
    sweep_property_value_creation(f6, property_package, value);
    sweep_property_value_getters(value);
    if (value != nullptr) {
        lu_property_value_release(value);
    }
    if (property_package != nullptr) {
        lu_package_release(property_package);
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
