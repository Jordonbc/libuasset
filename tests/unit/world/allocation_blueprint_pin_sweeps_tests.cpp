// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>

#include <cstdint>
#include <cstring>

#include "support/allocation/allocation_blueprint_support.h"

using namespace allocation_test;
using namespace blueprint_allocation_fixture;
using namespace blueprint_allocation_test;

namespace {

struct PinTypeOutputs {
    uasset_blueprint_pin_type type{};
    std::size_t consumed = 0U;
};

struct PinRefOutputs {
    uasset_blueprint_pin_ref ref{};
    std::size_t consumed = 0U;
};

struct RefListOutputs {
    uasset_blueprint_pin_ref_list* list = nullptr;
    std::size_t consumed = 0U;
};

struct RefEntryOutputs {
    uasset_blueprint_pin_ref ref{};
};

struct PinOutputs {
    uasset_blueprint_pin pin{};
    std::size_t consumed = 0U;
};

struct PinListOutputs {
    uasset_blueprint_pin_list* list = nullptr;
    std::size_t consumed = 0U;
};

struct PinPointerOutputs {
    const uasset_blueprint_pin* pin = nullptr;
};

struct TextOutputs {
    uasset_string value{};
};

struct NodePinsExplicitOutputs {
    uasset_blueprint_pin_list* list = nullptr;
    std::size_t consumed = 0U;
};

struct NodePinsAutoOutputs {
    uasset_blueprint_pin_list* list = nullptr;
    std::uint64_t offset = 0U;
};

void release_pin_list(uasset_blueprint_pin_list* list) {
    if (list != nullptr) {
        uasset_blueprint_pin_list_release(list);
    }
}

void release_ref_list(uasset_blueprint_pin_ref_list* list) {
    if (list != nullptr) {
        uasset_blueprint_pin_ref_list_release(list);
    }
}

} // namespace

int main() {
    BlueprintSweepFixture fixture{};
    CHECK(build_fixture(fixture));
    if (fixture.package.package == nullptr) {
        std::fprintf(stderr, "%d allocation pin check(s) failed\n", GFailures);
        return 1;
    }
    uasset_package* package = fixture.package.package;

    sweep_case<PinTypeOutputs>(
        "uasset_blueprint_decode_pin_type",
        [package, &fixture](PinTypeOutputs& o, uasset_error* e) {
            return uasset_blueprint_decode_pin_type(package, fixture.pin_type_bytes.data(),
                                                    fixture.pin_type_bytes.size(), &fixture.format,
                                                    &o.type, &o.consumed, e);
        },
        [&fixture](const PinTypeOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.type.struct_size == sizeof(o.type));
                CHECK(o.consumed == fixture.pin_type_bytes.size());
            }
        },
        [](PinTypeOutputs& o) { uasset_blueprint_pin_type_release(&o.type); });

    free_case<PinRefOutputs>(
        "uasset_blueprint_decode_pin_ref",
        [package, &fixture](PinRefOutputs& o, uasset_error* e) {
            return uasset_blueprint_decode_pin_ref(package, fixture.pin_ref_bytes.data(),
                                                   fixture.pin_ref_bytes.size(), &fixture.format,
                                                   &o.ref, &o.consumed, e);
        },
        [&fixture](const PinRefOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.ref.kind == UASSET_BLUEPRINT_PIN_REF_RECORD);
                CHECK(o.consumed == fixture.pin_ref_bytes.size());
            }
        },
        [](PinRefOutputs&) {});

    sweep_case<RefListOutputs>(
        "uasset_blueprint_decode_pin_ref_array",
        [package, &fixture](RefListOutputs& o, uasset_error* e) {
            return uasset_blueprint_decode_pin_ref_array(
                package, fixture.pin_ref_array_bytes.data(), fixture.pin_ref_array_bytes.size(),
                &fixture.format, &o.list, &o.consumed, e);
        },
        [&fixture](const RefListOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.list != nullptr);
                CHECK(o.consumed == fixture.pin_ref_array_bytes.size());
            }
        },
        [](RefListOutputs& o) { release_ref_list(o.list); });

    uasset_blueprint_pin_ref_list* ref_list = nullptr;
    std::size_t consumed = 0U;
    uasset_error error{};
    CHECK(uasset_blueprint_decode_pin_ref_array(package, fixture.pin_ref_array_bytes.data(),
                                                fixture.pin_ref_array_bytes.size(), &fixture.format,
                                                &ref_list, &consumed, &error) == UASSET_OK);
    CHECK(ref_list != nullptr);
    if (ref_list != nullptr) {
        free_case<RefEntryOutputs>(
            "uasset_blueprint_pin_ref_list_get",
            [ref_list](RefEntryOutputs& o, uasset_error* e) {
                return uasset_blueprint_pin_ref_list_get(ref_list, 0U, &o.ref, e);
            },
            [](const RefEntryOutputs& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.ref.kind == UASSET_BLUEPRINT_PIN_REF_RECORD);
                }
            },
            [](RefEntryOutputs&) {});
    }

    sweep_case<PinOutputs>(
        "uasset_blueprint_decode_pin",
        [package, &fixture](PinOutputs& o, uasset_error* e) {
            return uasset_blueprint_decode_pin(package, fixture.pin_body_bytes.data(),
                                               fixture.pin_body_bytes.size(), &fixture.format,
                                               &o.pin, &o.consumed, e);
        },
        [&fixture](const PinOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.pin.struct_size == sizeof(o.pin));
                CHECK(o.consumed == fixture.pin_body_bytes.size());
            }
        },
        [](PinOutputs& o) { uasset_blueprint_pin_release(&o.pin); });

    sweep_case<PinListOutputs>(
        "uasset_blueprint_decode_pin_array",
        [package, &fixture](PinListOutputs& o, uasset_error* e) {
            return uasset_blueprint_decode_pin_array(package, fixture.pin_array_bytes.data(),
                                                     fixture.pin_array_bytes.size(),
                                                     &fixture.format, &o.list, &o.consumed, e);
        },
        [&fixture](const PinListOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.list != nullptr);
                CHECK(o.consumed == fixture.pin_array_bytes.size());
            }
        },
        [](PinListOutputs& o) { release_pin_list(o.list); });

    uasset_blueprint_pin_list* pin_list = nullptr;
    consumed = 0U;
    CHECK(uasset_blueprint_decode_pin_array(package, fixture.pin_array_bytes.data(),
                                            fixture.pin_array_bytes.size(), &fixture.format,
                                            &pin_list, &consumed, &error) == UASSET_OK);
    CHECK(pin_list != nullptr);
    if (pin_list != nullptr) {
        free_case<PinPointerOutputs>(
            "uasset_blueprint_pin_list_get",
            [pin_list](PinPointerOutputs& o, uasset_error* e) {
                (void)e;
                o.pin = uasset_blueprint_pin_list_get(pin_list, 0U);
                return UASSET_OK;
            },
            [](const PinPointerOutputs& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.pin != nullptr);
                }
            },
            [](PinPointerOutputs&) {});
    }

    sweep_case<TextOutputs>(
        "uasset_blueprint_pin_text_materialize",
        [package, &fixture](TextOutputs& o, uasset_error* e) {
            return uasset_blueprint_pin_text_materialize(
                package, fixture.pin_body_bytes.data(), fixture.pin_body_bytes.size(),
                &fixture.format, &fixture.pin_friendly_span, nullptr, &o.value, e);
        },
        [](const TextOutputs& o, const SweepResult& r) { verify_string(o.value, r); },
        [](TextOutputs& o) { uasset_string_release(&o.value); });

    sweep_case<NodePinsExplicitOutputs>(
        "uasset_blueprint_decode_node_pins_explicit",
        [package, &fixture](NodePinsExplicitOutputs& o, uasset_error* e) {
            return uasset_blueprint_decode_node_pins_explicit(
                package, fixture.node_export, fixture.node_pins_offset, &fixture.format, &o.list,
                &o.consumed, e);
        },
        [](const NodePinsExplicitOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.list != nullptr);
                CHECK(o.consumed > 0U);
            }
        },
        [](NodePinsExplicitOutputs& o) { release_pin_list(o.list); });

    sweep_case<NodePinsAutoOutputs>(
        "uasset_blueprint_decode_node_pins_auto",
        [package, &fixture](NodePinsAutoOutputs& o, uasset_error* e) {
            return uasset_blueprint_decode_node_pins_auto(package, fixture.node_export,
                                                          &fixture.format, &o.list, &o.offset, e);
        },
        [&fixture](const NodePinsAutoOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.list != nullptr);
                CHECK(o.offset == fixture.node_pins_offset);
            }
        },
        [](NodePinsAutoOutputs& o) { release_pin_list(o.list); });

    sweep_case<NodePinsAutoOutputs>(
        "uasset_blueprint_decode_node_pins_auto_package",
        [package, &fixture](NodePinsAutoOutputs& o, uasset_error* e) {
            return uasset_blueprint_decode_node_pins_auto_package(
                package, fixture.node_export, &fixture.format, &o.list, &o.offset, e);
        },
        [&fixture](const NodePinsAutoOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.list != nullptr);
                CHECK(o.offset == fixture.node_pins_offset);
            }
        },
        [](NodePinsAutoOutputs& o) { release_pin_list(o.list); });

    release_pin_list(pin_list);
    release_ref_list(ref_list);
    blueprint_fixture_release_package(&fixture.package);
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_blueprint_pin_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation Blueprint pin check(s) failed\n", GFailures);
    return 1;
}
