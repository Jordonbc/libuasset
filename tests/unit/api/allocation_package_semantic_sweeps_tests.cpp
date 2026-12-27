// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"
#include "support/api/c_abi_acceptance_fixture.h"
#include "support/property/property_value_fixture.h"

using namespace allocation_test;

namespace {

bool string_equals(const uasset_string& value, const char* expected) {
    const std::size_t length = std::strlen(expected);
    return value.data != nullptr && value.length == length &&
           (length == 0U || std::memcmp(value.data, expected, length) == 0);
}

struct NameLookupOutputs {
    uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
    uint32_t index = 77U;
    uint32_t matches = 77U;
};

struct ObjectLookupOutputs {
    uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
    uasset_object_kind kind = UASSET_OBJECT_IMPORT;
    uint32_t index = 77U;
    uint32_t matches = 77U;
};

struct MetadataOutputs {
    uasset_package_metadata metadata{};
};

struct ObjectMetadataOutputs {
    uasset_object_metadata metadata{};
};

struct SnapshotOutputs {
    uasset_property_snapshot* snapshot = nullptr;
};

struct SnapshotContext {
    uasset_package* package = nullptr;
    const uasset_property_snapshot* snapshot = nullptr;
};

struct InfoOutputs {
    uasset_property_info info{};
};

struct DecodeOutputs {
    uasset_value_tree* tree = nullptr;
};

struct TextContext {
    const uasset_value_tree* tree = nullptr;
};

void sweep_lookups(uasset_package* package) {
    sweep_package_case<NameLookupOutputs>(
        "uasset_package_find_name", package,
        [](uasset_package* p, NameLookupOutputs& o, uasset_error* e) {
            return uasset_package_find_name(p, "Counter", &o.result, &o.index, &o.matches, e);
        },
        [](const NameLookupOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.result == UASSET_LOOKUP_FOUND);
                CHECK(o.index == 13U);
                CHECK(o.matches == 1U);
            }
        },
        [](NameLookupOutputs&) {});

    sweep_package_case<ObjectLookupOutputs>(
        "uasset_package_find_object_by_name", package,
        [](uasset_package* p, ObjectLookupOutputs& o, uasset_error* e) {
            return uasset_package_find_object_by_name(p, "Object", &o.result, &o.kind, &o.index,
                                                      &o.matches, e);
        },
        [](const ObjectLookupOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.result == UASSET_LOOKUP_FOUND);
                CHECK(o.kind == UASSET_OBJECT_IMPORT);
                CHECK(o.index == 1U);
                CHECK(o.matches == 1U);
            }
        },
        [](ObjectLookupOutputs&) {});

    sweep_package_case<ObjectLookupOutputs>(
        "uasset_package_find_object_by_path", package,
        [](uasset_package* p, ObjectLookupOutputs& o, uasset_error* e) {
            return uasset_package_find_object_by_path(p, "/Script/CoreUObject.Object", &o.result,
                                                      &o.kind, &o.index, &o.matches, e);
        },
        [](const ObjectLookupOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.result == UASSET_LOOKUP_FOUND);
                CHECK(o.kind == UASSET_OBJECT_IMPORT);
                CHECK(o.index == 1U);
                CHECK(o.matches == 1U);
            }
        },
        [](ObjectLookupOutputs&) {});
}

void sweep_metadata(uasset_package* package) {
    sweep_package_case<MetadataOutputs>(
        "uasset_package_get_metadata", package,
        [](uasset_package* p, MetadataOutputs& o, uasset_error* e) {
            return uasset_package_get_metadata(p, &o.metadata, e);
        },
        [](const MetadataOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.metadata.struct_size == sizeof(o.metadata));
                CHECK(o.metadata.name_count == 21U);
                CHECK(o.metadata.import_count == 2U);
                CHECK(o.metadata.export_count == 3U);
                verify_string(o.metadata.package_name, r);
                CHECK(string_equals(o.metadata.package_name, "/Game/Test"));
            }
        },
        [](MetadataOutputs& o) { uasset_string_release(&o.metadata.package_name); });

    sweep_package_case<ObjectMetadataOutputs>(
        "uasset_package_get_object_metadata", package,
        [](uasset_package* p, ObjectMetadataOutputs& o, uasset_error* e) {
            return uasset_package_get_object_metadata(p, UASSET_OBJECT_EXPORT, 2U, &o.metadata, e);
        },
        [](const ObjectMetadataOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.metadata.struct_size == sizeof(o.metadata));
                CHECK(o.metadata.kind == UASSET_OBJECT_EXPORT);
                CHECK(o.metadata.index == 2U);
                verify_string(o.metadata.name, r);
                verify_string(o.metadata.path, r);
                verify_string(o.metadata.class_path, r);
                CHECK(string_equals(o.metadata.name, "Asset"));
                CHECK(string_equals(o.metadata.path, "/Game/Test.Asset"));
                CHECK(string_equals(o.metadata.class_path, "/Script/CoreUObject.Object"));
            }
        },
        [](ObjectMetadataOutputs& o) {
            uasset_string_release(&o.metadata.name);
            uasset_string_release(&o.metadata.path);
            uasset_string_release(&o.metadata.class_path);
        });
}

void sweep_properties(uasset_package* package) {
    uasset_property_snapshot* warmup = nullptr;
    uasset_error warmup_error{};
    if (uasset_package_read_properties(package, 2U, &warmup, &warmup_error) == UASSET_OK) {
        uasset_property_snapshot_release(warmup);
    }
    sweep_package_case<SnapshotOutputs>(
        "uasset_package_read_properties", package,
        [](uasset_package* p, SnapshotOutputs& o, uasset_error* e) {
            return uasset_package_read_properties(p, 2U, &o.snapshot, e);
        },
        [](const SnapshotOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.snapshot != nullptr);
                CHECK(uasset_property_snapshot_count(o.snapshot) == 4U);
            } else if (!r.escaped_exception) {
                CHECK(o.snapshot == nullptr);
            }
        },
        [](SnapshotOutputs& o) { uasset_property_snapshot_release(o.snapshot); });

    uasset_property_snapshot* snapshot = nullptr;
    uasset_error setup_error{};
    CHECK(uasset_package_read_properties(package, 2U, &snapshot, &setup_error) == UASSET_OK);
    CHECK(snapshot != nullptr);
    if (snapshot == nullptr) {
        return;
    }
    const SnapshotContext context{package, snapshot};

    sweep_package_case<InfoOutputs>(
        "uasset_property_snapshot_get_info", context,
        [](const SnapshotContext& c, InfoOutputs& o, uasset_error* e) {
            return uasset_property_snapshot_get_info(c.snapshot, 0U, &o.info, e);
        },
        [](const InfoOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.info.struct_size == sizeof(o.info));
                CHECK(o.info.ordinal == 0U);
                verify_string(o.info.name, r);
                verify_string(o.info.type_name, r);
                CHECK(string_equals(o.info.name, "Caption"));
                CHECK(string_equals(o.info.type_name, "StrProperty"));
            }
        },
        [](InfoOutputs& o) {
            uasset_string_release(&o.info.name);
            uasset_string_release(&o.info.type_name);
        });

    sweep_package_case<DecodeOutputs>(
        "uasset_property_snapshot_decode", context,
        [](const SnapshotContext& c, DecodeOutputs& o, uasset_error* e) {
            return uasset_property_snapshot_decode(c.package, c.snapshot, 1U, &o.tree, e);
        },
        [](const DecodeOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.tree != nullptr);
                CHECK(uasset_value_tree_node_count(o.tree) == 1U);
            } else if (!r.escaped_exception) {
                CHECK(o.tree == nullptr);
            }
        },
        [](DecodeOutputs& o) { uasset_value_tree_release(o.tree); });

    uasset_property_snapshot_release(snapshot);
}

void sweep_value_tree_text() {
    const char* const extra_names[] = {"Caption", "StrProperty"};
    constexpr uint32_t kCaptionName = 6U;
    constexpr uint32_t kStrPropertyName = 7U;
    constexpr const char* kLongText = "AllocatorFailureLongText";
    uint8_t value[64] = {};
    const size_t value_size = pv_fstring_ansi(value, 0U, kLongText);
    uint8_t stream[256] = {};
    size_t pos = 0U;
    const pv_type_node nodes[] = {{kStrPropertyName, 0U}};
    pos = pv_tag(stream, pos, kCaptionName, nodes, 1U, 0U, value, value_size);
    pos = pv_terminator(stream, pos);
    pv_package fixture = pv_make_framed_package(extra_names, 2U, stream, pos);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    uasset_property_snapshot* snapshot = nullptr;
    uasset_error error{};
    CHECK(uasset_package_read_properties(fixture.package, 0U, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != nullptr);
    if (snapshot != nullptr) {
        uasset_value_tree* tree = nullptr;
        CHECK(uasset_property_snapshot_decode(fixture.package, snapshot, 0U, &tree, &error) ==
              UASSET_OK);
        CHECK(tree != nullptr);
        if (tree != nullptr) {
            sweep_package_case<OneString>(
                "uasset_value_tree_get_text", TextContext{tree},
                [](const TextContext& c, OneString& o, uasset_error* e) {
                    return uasset_value_tree_get_text(c.tree, 0U, UASSET_VALUE_TEXT_STRING,
                                                      &o.value, e);
                },
                [](const OneString& o, const SweepResult& r) {
                    verify_string(o.value, r);
                    if (r.status == UASSET_OK) {
                        CHECK(string_equals(o.value, "AllocatorFailureLongText"));
                    }
                },
                cleanup_one);
            uasset_value_tree_release(tree);
        }
        uasset_property_snapshot_release(snapshot);
    }
    pv_release(&fixture);
}

void sweep_apply_edit(const uint8_t* bytes, std::size_t size) {
    const long baseline = live_allocations();
    sweep_allocation_failures("uasset_property_snapshot_apply_edit", [&](long failure_index) {
        uasset_open_options options{};
        uasset_open_options_init(&options);
        options.verify_saved_hash = 0U;
        uasset_package* package = uasset_package_open_memory(bytes, size, &options, nullptr);
        CHECK(package != nullptr);
        if (package == nullptr) {
            return SweepResult{};
        }
        uasset_property_snapshot* snapshot = nullptr;
        uasset_error setup_error{};
        CHECK(uasset_package_read_properties(package, 2U, &snapshot, &setup_error) == UASSET_OK);
        CHECK(snapshot != nullptr);
        if (snapshot == nullptr) {
            uasset_package_release(package);
            CHECK(live_allocations() == baseline);
            return SweepResult{};
        }
        uasset_property_edit edit{};
        edit.struct_size = sizeof(edit);
        edit.kind = UASSET_PROPERTY_EDIT_STRING;
        edit.text = "Yo";
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_property_snapshot_apply_edit(package, snapshot, 0U, &edit, &error);
        });
        if (result.status == UASSET_OK) {
            CHECK(error.code == UASSET_OK);
        } else if (!result.escaped_exception) {
            check_structured_internal(error);
        }
        uasset_property_snapshot_release(snapshot);
        uasset_package_release(package);
        if (live_allocations() != baseline) {
            std::fprintf(stderr,
                         "allocation imbalance for apply edit at failure index %ld: %ld vs %ld\n",
                         failure_index, live_allocations(), baseline);
        }
        CHECK(live_allocations() == baseline);
        return result;
    });
}

std::vector<uint8_t> build_nested_numeric_fixture() {
    static const char* const names[] = {
        "None",     "/Script/CoreUObject", "Package", "Class",       "Object", "Asset",
        "MyStruct", "/Game/Test",          "Data",    "IntProperty", "Value",  "StructProperty"};
    uasset_package* package = uasset_package_create(nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return {};
    }
    for (size_t i = 0U; i < sizeof(names) / sizeof(names[0]); ++i) {
        uint32_t index = 0U;
        CHECK(uasset_package_add_name(package, names[i], &index, nullptr) == UASSET_OK);
        CHECK(index == i);
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    uint32_t unused = 0U;
    CHECK(uasset_package_add_import(package, &import, &unused, nullptr) == UASSET_OK);
    import.class_name.index = 3;
    import.object_name.index = 4;
    import.outer_index = -1;
    CHECK(uasset_package_add_import(package, &import, &unused, nullptr) == UASSET_OK);

    std::vector<uint8_t> stream;
    stream.push_back(0U);
    auto put_u32 = [&](uint32_t value) {
        for (uint32_t shift = 0U; shift < 32U; shift += 8U) {
            stream.push_back(static_cast<uint8_t>((value >> shift) & 0xFFU));
        }
    };
    auto put_name = [&](uint32_t index) {
        put_u32(index);
        put_u32(0U);
    };
    auto put_type = [&](uint32_t index, uint32_t children) {
        put_name(index);
        put_u32(children);
    };
    put_name(8U);
    put_type(11U, 1U);
    put_type(6U, 1U);
    put_type(7U, 0U);
    const size_t size_pos = stream.size();
    put_u32(0U);
    stream.push_back(0U);
    const size_t body_pos = stream.size();
    put_name(10U);
    put_type(9U, 0U);
    put_u32(4U);
    stream.push_back(0U);
    put_u32(5U);
    put_name(0U);
    const uint32_t body_size = static_cast<uint32_t>(stream.size() - body_pos);
    for (uint32_t shift = 0U; shift < 32U; shift += 8U) {
        stream[size_pos + shift / 8U] = static_cast<uint8_t>((body_size >> shift) & 0xFFU);
    }
    put_name(0U);
    const size_t script_end = stream.size();
    put_u32(0U);
    uasset_export_info export_info{};
    export_info.class_index = -2;
    export_info.object_name.index = 5;
    export_info.first_export_dependency = -1;
    export_info.script_serialization_start_offset = 0;
    export_info.script_serialization_end_offset = static_cast<int64_t>(script_end);
    uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package, &export_info, stream.data(), stream.size(),
                                    &export_index, nullptr) == UASSET_OK);
    uint8_t* bytes = nullptr;
    size_t extent = 0U;
    CHECK(uasset_package_write_memory(package, nullptr, &bytes, &extent, nullptr) == UASSET_OK);
    uasset_package_release(package);
    if (bytes == nullptr) {
        CHECK(extent == 0U);
        return {};
    }
    const std::vector<uint8_t> result(bytes, bytes + extent);
    uasset_buffer_release(bytes);
    return result;
}

void sweep_nested_numeric_edit() {
    const std::vector<uint8_t> bytes = build_nested_numeric_fixture();
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    uasset_package* fixture =
        uasset_package_open_memory(bytes.data(), bytes.size(), &options, nullptr);
    CHECK(fixture != nullptr);
    if (fixture == nullptr) {
        return;
    }
    uasset_property_snapshot* snapshot = nullptr;
    uasset_error setup_error{};
    CHECK(uasset_package_read_properties(fixture, 0U, &snapshot, &setup_error) == UASSET_OK);
    uasset_value_tree* tree = nullptr;
    if (snapshot != nullptr) {
        CHECK(uasset_property_snapshot_decode(fixture, snapshot, 0U, &tree, &setup_error) ==
              UASSET_OK);
    }
    const bool valid_fixture =
        snapshot != nullptr && tree != nullptr && uasset_value_tree_node_count(tree) == 2U;
    CHECK(valid_fixture);
    uasset_value_tree_release(tree);
    uasset_property_snapshot_release(snapshot);
    uasset_package_release(fixture);
    if (!valid_fixture) {
        return;
    }

    const long baseline = live_allocations();
    sweep_allocation_failures(
        "uasset_property_snapshot_apply_nested_numeric_edit", [&](long failure_index) {
            uasset_package* package =
                uasset_package_open_memory(bytes.data(), bytes.size(), &options, nullptr);
            CHECK(package != nullptr);
            if (package == nullptr) {
                return SweepResult{};
            }
            uasset_property_snapshot* local_snapshot = nullptr;
            uasset_value_tree* local_tree = nullptr;
            uasset_error local_setup{};
            if (uasset_package_read_properties(package, 0U, &local_snapshot, &local_setup) !=
                    UASSET_OK ||
                local_snapshot == nullptr ||
                uasset_property_snapshot_decode(package, local_snapshot, 0U, &local_tree,
                                                &local_setup) != UASSET_OK ||
                local_tree == nullptr) {
                uasset_value_tree_release(local_tree);
                uasset_property_snapshot_release(local_snapshot);
                uasset_package_release(package);
                CHECK(live_allocations() == baseline);
                return SweepResult{};
            }
            uasset_property_edit edit{};
            edit.struct_size = sizeof(edit);
            edit.kind = UASSET_PROPERTY_EDIT_INT64;
            edit.integer = 77;
            uasset_error error{};
            std::memset(&error, 0x5A, sizeof(error));
            uasset_value_tree* const tree_before = local_tree;
            uasset_property_snapshot* const snapshot_before = local_snapshot;
            SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
                return uasset_property_snapshot_apply_nested_numeric_edit(
                    package, local_snapshot, local_tree, 1U, &edit, &error);
            });
            if (result.status == UASSET_OK) {
                CHECK(error.code == UASSET_OK);
                CHECK(local_tree == tree_before && local_snapshot == snapshot_before);
            } else if (!result.escaped_exception) {
                check_structured_internal(error);
                CHECK(local_tree == tree_before && local_snapshot == snapshot_before);
                uint8_t* after_bytes = nullptr;
                size_t after_size = 0U;
                CHECK(uasset_package_write_memory(package, nullptr, &after_bytes, &after_size,
                                                  nullptr) == UASSET_OK);
                CHECK(after_bytes != nullptr && after_size == bytes.size());
                if (after_bytes != nullptr && after_size == bytes.size()) {
                    CHECK(std::memcmp(after_bytes, bytes.data(), bytes.size()) == 0);
                }
                uasset_buffer_release(after_bytes);
            }
            uasset_value_tree_release(local_tree);
            uasset_property_snapshot_release(local_snapshot);
            uasset_package_release(package);
            if (live_allocations() != baseline) {
                std::fprintf(stderr,
                             "allocation imbalance for nested edit at failure index %ld: %ld "
                             "vs %ld\n",
                             failure_index, live_allocations(), baseline);
            }
            CHECK(live_allocations() == baseline);
            return result;
        });
}

void sweep_reference_edit() {
    uint8_t* raw = nullptr;
    size_t extent = 0U;
    uasset_test_build_c_abi_reference_edit_package(0, &raw, &extent);
    CHECK(raw != nullptr && extent > 0U);
    if (raw == nullptr || extent == 0U) {
        uasset_buffer_release(raw);
        return;
    }
    const std::vector<uint8_t> bytes(raw, raw + extent);
    uasset_buffer_release(raw);
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    uasset_package* fixture =
        uasset_package_open_memory(bytes.data(), bytes.size(), &options, nullptr);
    CHECK(fixture != nullptr);
    if (fixture == nullptr) {
        return;
    }
    uasset_property_snapshot* snapshot = nullptr;
    uasset_error setup_error{};
    CHECK(uasset_package_read_properties(fixture, 0U, &snapshot, &setup_error) == UASSET_OK);
    const bool valid_fixture =
        snapshot != nullptr && uasset_property_snapshot_count(snapshot) == 6U;
    CHECK(valid_fixture);
    uasset_property_snapshot_release(snapshot);
    uasset_package_release(fixture);
    if (!valid_fixture) {
        return;
    }

    const long baseline = live_allocations();
    sweep_allocation_failures(
        "uasset_property_snapshot_apply_edit.reference", [&](long failure_index) {
            uasset_package* package =
                uasset_package_open_memory(bytes.data(), bytes.size(), &options, nullptr);
            CHECK(package != nullptr);
            if (package == nullptr) {
                return SweepResult{};
            }
            uasset_property_snapshot* local_snapshot = nullptr;
            uasset_error local_setup{};
            if (uasset_package_read_properties(package, 0U, &local_snapshot, &local_setup) !=
                    UASSET_OK ||
                local_snapshot == nullptr) {
                uasset_property_snapshot_release(local_snapshot);
                uasset_package_release(package);
                CHECK(live_allocations() == baseline);
                return SweepResult{};
            }
            uasset_property_edit edit{};
            edit.struct_size = sizeof(edit);
            edit.kind = UASSET_PROPERTY_EDIT_REFERENCE;
            edit.text = "/Game/Test.Target";
            uasset_error error{};
            std::memset(&error, 0x5A, sizeof(error));
            SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
                return uasset_property_snapshot_apply_edit(package, local_snapshot, 1U, &edit,
                                                           &error);
            });
            if (result.status == UASSET_OK) {
                CHECK(error.code == UASSET_OK);
            } else if (!result.escaped_exception) {
                check_structured_internal(error);
                /* Failure leaves the reference stream unchanged; decode through the snapshot. */
                uasset_value_tree* tree = nullptr;
                uasset_error read_error{};
                CHECK(uasset_property_snapshot_decode(package, local_snapshot, 1U, &tree,
                                                      &read_error) == UASSET_OK);
                if (tree != nullptr) {
                    uasset_string text{};
                    CHECK(uasset_value_tree_get_text(tree, 0U, UASSET_VALUE_TEXT_REFERENCE, &text,
                                                     &read_error) == UASSET_OK);
                    CHECK(string_equals(text, ""));
                    uasset_string_release(&text);
                }
                uasset_value_tree_release(tree);
            }
            uasset_property_snapshot_release(local_snapshot);
            uasset_package_release(package);
            if (live_allocations() != baseline) {
                std::fprintf(stderr,
                             "allocation imbalance for reference edit at failure index %ld: "
                             "%ld vs %ld\n",
                             failure_index, live_allocations(), baseline);
            }
            CHECK(live_allocations() == baseline);
            return result;
        });
}

} // namespace

int main() {
    uint8_t* bytes = nullptr;
    size_t size = 0U;
    size_t script_end = 0U;
    uint8_t opaque[4] = {0};
    uasset_test_build_c_abi_acceptance_package(0, &bytes, &size, &script_end, opaque);
    CHECK(bytes != nullptr && size > 0U && script_end > 0U);
    if (bytes == nullptr) {
        return 1;
    }
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    uasset_error open_error{};
    uasset_package* package = uasset_package_open_memory(bytes, size, &options, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        uasset_buffer_release(bytes);
        return 1;
    }
    sweep_lookups(package);
    sweep_metadata(package);
    sweep_properties(package);
    uasset_package_release(package);
    sweep_value_tree_text();
    sweep_apply_edit(bytes, size);
    sweep_reference_edit();
    sweep_nested_numeric_edit();
    uasset_buffer_release(bytes);
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_package_semantic_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation package semantic sweep check(s) failed\n", GFailures);
    return 1;
}
