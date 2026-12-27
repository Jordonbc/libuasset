// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_graph_semantic.h>

#include <array>
#include <cstdint>
#include <cstring>

#include "support/allocation/allocation_blueprint_support.h"

using namespace allocation_test;
using namespace blueprint_allocation_fixture;
using namespace blueprint_allocation_test;

namespace {

struct GraphPointerOutputs {
    uasset_blueprint_graph* graph = nullptr;
};

struct NetworkPointerOutputs {
    uasset_blueprint_graph_network* network = nullptr;
};

struct NetworkPinOutputs {
    uasset_blueprint_graph_pin_info info{};
};

struct GraphInfoOutputs {
    uasset_blueprint_graph_info info{};
};

struct StringOutputs {
    uasset_string value{};
};

struct TagOutputs {
    uasset_blueprint_tag_info info{};
};

struct BytesOutputs {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0U;
};

struct CountOutputs {
    std::uint32_t count = 0U;
};

struct RefOutputs {
    std::int32_t ref = 0;
};

void release_graph(uasset_blueprint_graph* graph) {
    if (graph != nullptr) {
        uasset_blueprint_graph_release(graph);
    }
}

/**
 * Verifies StrProperty-backed string getters propagate allocation failure as an internal error.
 */
void test_strproperty_allocation_error_propagation(const uasset_blueprint_graph* node_graph) {
    const long baseline = live_allocations();
    long failure_points = 0;
    bool saw_success = false;
    for (long failure_index = 0; failure_index <= kMaximumFailurePoints; ++failure_index) {
        char sentinel = 0;
        StringOutputs outputs{};
        outputs.value.data = &sentinel;
        outputs.value.length = 77U;
        const std::array<unsigned char, sizeof(StringOutputs)> before =
            snapshot_object_bytes(outputs);
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_blueprint_graph_get_string(
                node_graph, UASSET_BLUEPRINT_FIELD_NODE_COMMENT, &outputs.value, &error);
        });
        end_injection();
        CHECK(!result.escaped_exception);
        if (result.escaped_exception) {
            break;
        }
        const bool failure_injected = result.allocation_attempts > failure_index;
        if (!failure_injected) {
            CHECK(result.status == UASSET_OK);
            saw_success = result.status == UASSET_OK;
            if (result.status == UASSET_OK) {
                uasset_string_release(&outputs.value);
            }
            CHECK(live_allocations() == baseline);
            break;
        }
        if (result.status == UASSET_OK) {
            uasset_string_release(&outputs.value);
            CHECK(live_allocations() == baseline);
            continue;
        }
        ++failure_points;
        CHECK(result.status == UASSET_ERROR_INTERNAL);
        CHECK(error.code == UASSET_ERROR_INTERNAL);
        CHECK(object_bytes_equal(outputs, before));
        CHECK(live_allocations() == baseline);
    }
    CHECK(saw_success);
    CHECK(failure_points > 0);
    CHECK(live_allocations() == baseline);
}

void test_graph_getters(const uasset_blueprint_graph* graph,
                        const uasset_blueprint_graph* node_graph) {
    sweep_case<GraphInfoOutputs>(
        "uasset_blueprint_graph_get_info",
        [graph](GraphInfoOutputs& o, uasset_error* e) {
            return uasset_blueprint_graph_get_info(graph, &o.info, e);
        },
        [](const GraphInfoOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.info.struct_size == sizeof(o.info));
                CHECK(o.info.kind == UASSET_BLUEPRINT_GRAPH_ED_GRAPH);
            }
        },
        [](GraphInfoOutputs&) {});

    free_case<StringOutputs>(
        "uasset_blueprint_graph_get_class_path",
        [graph](StringOutputs& o, uasset_error* e) {
            return uasset_blueprint_graph_get_class_path(graph, &o.value, e);
        },
        [](const StringOutputs& o, const SweepResult& r) { verify_string(o.value, r); },
        [](StringOutputs& o) { uasset_string_release(&o.value); });

    free_case<TagOutputs>(
        "uasset_blueprint_graph_get_tag",
        [graph](TagOutputs& o, uasset_error* e) {
            return uasset_blueprint_graph_get_tag(graph, 0U, &o.info, e);
        },
        [](const TagOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.info.struct_size == sizeof(o.info));
                CHECK(o.info.property_name.data != nullptr);
            }
        },
        [](TagOutputs& o) { uasset_blueprint_tag_info_release(&o.info); });

    free_case<BytesOutputs>(
        "uasset_blueprint_graph_get_tag_raw",
        [graph](BytesOutputs& o, uasset_error* e) {
            return uasset_blueprint_graph_get_tag_raw(graph, 0U, &o.data, &o.size, e);
        },
        [](const BytesOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.data != nullptr && o.size > 0U);
            }
        },
        [](BytesOutputs&) {});

    free_case<BytesOutputs>(
        "uasset_blueprint_graph_get_trailing_bytes",
        [graph](BytesOutputs& o, uasset_error* e) {
            return uasset_blueprint_graph_get_trailing_bytes(graph, &o.data, &o.size, e);
        },
        [](const BytesOutputs&, const SweepResult&) {}, [](BytesOutputs&) {});

    sweep_case<CountOutputs>(
        "uasset_blueprint_graph_ref_array_count",
        [graph](CountOutputs& o, uasset_error* e) {
            return uasset_blueprint_graph_ref_array_count(graph, UASSET_BLUEPRINT_FIELD_NODES,
                                                          &o.count, e);
        },
        [](const CountOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.count == 2U);
            }
        },
        [](CountOutputs&) {});

    sweep_case<RefOutputs>(
        "uasset_blueprint_graph_ref_array_get",
        [graph](RefOutputs& o, uasset_error* e) {
            return uasset_blueprint_graph_ref_array_get(graph, UASSET_BLUEPRINT_FIELD_NODES, 0U,
                                                        &o.ref, e);
        },
        [](const RefOutputs&, const SweepResult&) {}, [](RefOutputs&) {});

    sweep_case<StringOutputs>(
        "uasset_blueprint_graph_get_string",
        [node_graph](StringOutputs& o, uasset_error* e) {
            return uasset_blueprint_graph_get_string(
                node_graph, UASSET_BLUEPRINT_FIELD_NODE_COMMENT, &o.value, e);
        },
        [](const StringOutputs& o, const SweepResult& r) { verify_string(o.value, r); },
        [](StringOutputs& o) { uasset_string_release(&o.value); });

    test_strproperty_allocation_error_propagation(node_graph);

    free_case<BytesOutputs>(
        "uasset_blueprint_graph_get_raw_stream",
        [graph](BytesOutputs& o, uasset_error* e) {
            return uasset_blueprint_graph_get_raw_stream(graph, &o.data, &o.size, e);
        },
        [](const BytesOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.data != nullptr && o.size > 0U);
            }
        },
        [](BytesOutputs&) {});
}

} // namespace

int main() {
    BlueprintSweepFixture fixture{};
    CHECK(build_fixture(fixture));
    if (fixture.package.package == nullptr) {
        std::fprintf(stderr, "%d allocation graph check(s) failed\n", GFailures);
        return 1;
    }
    sweep_case<GraphPointerOutputs>(
        "uasset_blueprint_decode_graph",
        [&fixture](GraphPointerOutputs& o, uasset_error* e) {
            return uasset_blueprint_decode_graph(fixture.package.package, fixture.graph_export,
                                                 &fixture.format, &o.graph, e);
        },
        [](const GraphPointerOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.graph != nullptr);
            }
        },
        [](GraphPointerOutputs& o) { release_graph(o.graph); });

    sweep_case<GraphPointerOutputs>(
        "uasset_blueprint_decode_graph_auto",
        [&fixture](GraphPointerOutputs& o, uasset_error* e) {
            return uasset_blueprint_decode_graph_auto(fixture.package.package, fixture.graph_export,
                                                      &fixture.format, &o.graph, e);
        },
        [](const GraphPointerOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.graph != nullptr);
            }
        },
        [](GraphPointerOutputs& o) { release_graph(o.graph); });

    sweep_case<NetworkPointerOutputs>(
        "uasset_blueprint_decode_graph_network",
        [&fixture](NetworkPointerOutputs& o, uasset_error* e) {
            return uasset_blueprint_decode_graph_network(
                fixture.package.package, fixture.graph_export, &fixture.format, &o.network, e);
        },
        [](const NetworkPointerOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.network != nullptr);
            }
        },
        [](NetworkPointerOutputs& o) {
            if (o.network != nullptr) {
                uasset_blueprint_graph_network_release(o.network);
            }
        });

    uasset_error error{};
    uasset_blueprint_graph* graph = nullptr;
    uasset_blueprint_graph* node_graph = nullptr;
    CHECK(uasset_blueprint_decode_graph(fixture.package.package, fixture.graph_export,
                                        &fixture.format, &graph, &error) == UASSET_OK);
    CHECK(uasset_blueprint_decode_graph(fixture.package.package, fixture.node_export,
                                        &fixture.format, &node_graph, &error) == UASSET_OK);
    if (graph != nullptr && node_graph != nullptr) {
        test_graph_getters(graph, node_graph);
    }
    uasset_blueprint_graph_network* network = nullptr;
    CHECK(uasset_blueprint_decode_graph_network(fixture.package.package, fixture.graph_export,
                                                &fixture.format, &network, &error) == UASSET_OK);
    if (network != nullptr) {
        sweep_case<NetworkPinOutputs>(
            "uasset_blueprint_graph_network_get_pin",
            [network](NetworkPinOutputs& o, uasset_error* e) {
                return uasset_blueprint_graph_network_get_pin(network, 0U, 1U, &o.info, e);
            },
            [](const NetworkPinOutputs& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.info.struct_size == sizeof(o.info));
                }
            },
            [](NetworkPinOutputs& o) { uasset_blueprint_graph_pin_info_release(&o.info); });
        uasset_blueprint_graph_network_release(network);
    }
    release_graph(node_graph);
    release_graph(graph);
    blueprint_fixture_release_package(&fixture.package);
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_blueprint_graph_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation Blueprint graph check(s) failed\n", GFailures);
    return 1;
}
