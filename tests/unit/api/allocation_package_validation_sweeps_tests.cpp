// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/assets/data_table_inspection.h>
#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/asset_preservation.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/property_lookup.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/schema/schema_registry.h>
#include <libuasset/advanced/world/data_layers.h>
#include <libuasset/advanced/world/world_partition_validation.h>
#include <libuasset/advanced/world/world_validation.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"
#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"
#include "support/world/world_asset_fixture.h"

using namespace allocation_test;

namespace {

/** Callback used by external package validation that always reports present. */
uasset_status report_package_present(void*, const char*, uint8_t* out_exists, uasset_error* error) {
    if (out_exists == nullptr) {
        return UASSET_ERROR_INVALID_ARGUMENT;
    }
    *out_exists = 1U;
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    return UASSET_OK;
}

/** Sweeps object graph construction with explicit options. */
void sweep_object_graph_with_options(const uasset_package* package) {
    struct GraphOutputs {
        uasset_object_graph* graph = nullptr;
    };
    sweep_package_case<GraphOutputs>(
        "uasset_package_build_object_graph_with_options", package,
        [](const uasset_package* p, GraphOutputs& o, uasset_error* e) {
            uasset_object_graph_build_options options{};
            options.struct_size = static_cast<uint32_t>(sizeof(options));
            return uasset_package_build_object_graph_with_options(p, &options, &o.graph, e);
        },
        [](const GraphOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.graph != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.graph == nullptr);
            }
        },
        [](GraphOutputs& o) {
            if (o.graph != nullptr) {
                uasset_object_graph_release(o.graph);
            }
        });
}

/** Sweeps package consistency validation exports over one fixture package. */
void sweep_validation_exports(const uasset_package* package) {
    struct ConsistencyOutputs {
        uasset_world_data_layers_consistency_report* report = nullptr;
    };
    sweep_package_case<ConsistencyOutputs>(
        "uasset_package_validate_data_layer_membership_consistency", package,
        [](const uasset_package* p, ConsistencyOutputs& o, uasset_error* e) {
            return uasset_package_validate_data_layer_membership_consistency(p, nullptr, &o.report,
                                                                             e);
        },
        [](const ConsistencyOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](ConsistencyOutputs& o) {
            if (o.report != nullptr) {
                uasset_world_data_layers_consistency_report_release(o.report);
            }
        });

    struct CompositionOutputs {
        uasset_world_composition_validation info{};
    };
    sweep_package_case<CompositionOutputs>(
        "uasset_package_validate_world_composition_consistency", package,
        [](const uasset_package* p, CompositionOutputs& o, uasset_error* e) {
            return uasset_package_validate_world_composition_consistency(p, &o.info, e);
        },
        [](const CompositionOutputs&, const SweepResult&) {}, [](CompositionOutputs&) {});

    struct LevelOutputs {
        uasset_level_instance_validation_report* report = nullptr;
    };
    sweep_package_case<LevelOutputs>(
        "uasset_package_validate_level_instance_guids", package,
        [](const uasset_package* p, LevelOutputs& o, uasset_error* e) {
            return uasset_package_validate_level_instance_guids(p, &o.report, e);
        },
        [](const LevelOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](LevelOutputs& o) {
            if (o.report != nullptr) {
                uasset_level_instance_validation_report_release(o.report);
            }
        });

    struct OfpaOutputs {
        uasset_ofpa_package_validation info{};
    };
    sweep_package_case<OfpaOutputs>(
        "uasset_package_validate_ofpa_package_metadata", package,
        [](const uasset_package* p, OfpaOutputs& o, uasset_error* e) {
            return uasset_package_validate_ofpa_package_metadata(p, nullptr, &o.info, e);
        },
        [](const OfpaOutputs&, const SweepResult&) {}, [](OfpaOutputs&) {});

    struct ExternalOutputs {
        uasset_ofpa_external_package_report* report = nullptr;
    };
    sweep_package_case<ExternalOutputs>(
        "uasset_package_validate_ofpa_external_packages", package,
        [](const uasset_package* p, ExternalOutputs& o, uasset_error* e) {
            return uasset_package_validate_ofpa_external_packages(
                p, nullptr, &report_package_present, nullptr, &o.report, e);
        },
        [](const ExternalOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](ExternalOutputs& o) {
            if (o.report != nullptr) {
                uasset_ofpa_external_package_report_release(o.report);
            }
        });
}

/** Sweeps scalar and pointer-returning export inspection exports. */
void sweep_export_inspection(const uasset_package* package) {
    struct InspectionOutputs {
        uasset_asset_export_inspection info{};
    };
    sweep_package_case<InspectionOutputs>(
        "uasset_package_inspect_asset_export", package,
        [](const uasset_package* p, InspectionOutputs& o, uasset_error* e) {
            return uasset_package_inspect_asset_export(p, 0U, &o.info, e);
        },
        [](const InspectionOutputs&, const SweepResult&) {}, [](InspectionOutputs&) {});

    struct PreservationOutputs {
        uasset_asset_preservation_report* report = nullptr;
    };
    sweep_package_case<PreservationOutputs>(
        "uasset_package_inspect_asset_preservation", package,
        [](const uasset_package* p, PreservationOutputs& o, uasset_error* e) {
            return uasset_package_inspect_asset_preservation(p, 0U, &o.report, e);
        },
        [](const PreservationOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](PreservationOutputs& o) {
            if (o.report != nullptr) {
                uasset_asset_preservation_report_release(o.report);
            }
        });

    struct PayloadOutputs {
        uasset_object_payload* payload = nullptr;
    };
    sweep_package_case<PayloadOutputs>(
        "uasset_package_decode_object_payload", package,
        [](const uasset_package* p, PayloadOutputs& o, uasset_error* e) {
            return uasset_package_decode_object_payload(p, 0U, &o.payload, e);
        },
        [](const PayloadOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.payload != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.payload == nullptr);
            }
        },
        [](PayloadOutputs& o) {
            if (o.payload != nullptr) {
                uasset_object_payload_release(o.payload);
            }
        });

    struct ClassifyPayloadOutputs {
        uasset_object_payload_info info{};
        uasset_error detail{};
        uasset_export_payload_state state = UASSET_EXPORT_PAYLOAD_MALFORMED;
    };
    sweep_package_case<ClassifyPayloadOutputs>(
        "uasset_package_classify_export_payload", package,
        [](const uasset_package* p, ClassifyPayloadOutputs& o, uasset_error* e) {
            return uasset_package_classify_export_payload(p, 0U, &o.state, &o.info, &o.detail, e);
        },
        [](const ClassifyPayloadOutputs&, const SweepResult&) {}, [](ClassifyPayloadOutputs&) {});

    struct ClassifyNativeOutputs {
        uasset_export_native_support support = UASSET_EXPORT_NATIVE_MALFORMED;
    };
    sweep_package_case<ClassifyNativeOutputs>(
        "uasset_package_classify_export_native_support", package,
        [](const uasset_package* p, ClassifyNativeOutputs& o, uasset_error* e) {
            return uasset_package_classify_export_native_support(p, 0U, &o.support, e);
        },
        [](const ClassifyNativeOutputs&, const SweepResult&) {}, [](ClassifyNativeOutputs&) {});
}

/** Sweeps DataTable header, row framing and inspection exports. */
void sweep_data_table_exports() {
    using namespace world_asset_fixture;
    constexpr uint32_t kRowStructName = 5U;
    constexpr uint32_t kObjectPropertyName = 6U;
    constexpr uint32_t kRowName = 7U;
    constexpr uint32_t kFieldIntName = 8U;
    constexpr uint32_t kIntPropertyName = 9U;
    std::vector<std::uint8_t> row_stream;
    tag_int(row_stream, kFieldIntName, kIntPropertyName, 42);
    tag_terminator(row_stream);
    std::vector<std::uint8_t> tags;
    tag_object(tags, kRowStructName, kObjectPropertyName, -1);
    std::vector<std::uint8_t> tail;
    put32(tail, 1U);
    put_name(tail, static_cast<int32_t>(kRowName));
    tail.insert(tail.end(), row_stream.begin(), row_stream.end());
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = build_payload(tags, tail, &script_end);
    PackageOwner package =
        make_class_package("/Script/Engine", "DataTable", payload, static_cast<int64_t>(script_end),
                           {"RowStruct", "ObjectProperty", "Row1", "FieldInt", "IntProperty"});
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    struct HeaderOutputs {
        int32_t num_rows = -1;
        uint64_t data_offset = 0U;
        uint64_t data_size = 0U;
        uint8_t is_opaque = 0U;
    };
    sweep_package_case<HeaderOutputs>(
        "uasset_package_decode_data_table_header", package.get(),
        [](const uasset_package* p, HeaderOutputs& o, uasset_error* e) {
            return uasset_package_decode_data_table_header(p, 0U, &o.num_rows, &o.data_offset,
                                                           &o.data_size, &o.is_opaque, e);
        },
        [](const HeaderOutputs&, const SweepResult&) {}, [](HeaderOutputs&) {});

    struct RowsOutputs {
        uasset_data_table_rows* rows = nullptr;
    };
    const auto verify_rows = [](const RowsOutputs& o, const SweepResult& r) {
        if (r.status == UASSET_OK) {
            CHECK(o.rows != nullptr);
        } else if (!r.escaped_exception) {
            CHECK(o.rows == nullptr);
        }
    };
    const auto cleanup_rows = [](RowsOutputs& o) {
        if (o.rows != nullptr) {
            uasset_data_table_rows_release(o.rows);
        }
    };
    sweep_package_case<RowsOutputs>(
        "uasset_package_decode_data_table_rows", package.get(),
        [](const uasset_package* p, RowsOutputs& o, uasset_error* e) {
            return uasset_package_decode_data_table_rows(p, 0U, &o.rows, e);
        },
        verify_rows, cleanup_rows);

    std::vector<std::uint8_t> schema_bytes;
    put32(schema_bytes, 1U);
    put_name(schema_bytes, static_cast<int32_t>(kIntPropertyName));
    put_name(schema_bytes, static_cast<int32_t>(kFieldIntName));
    put32(schema_bytes, 0U);
    put32(schema_bytes, 0U);
    put32(schema_bytes, 1U);
    put32(schema_bytes, 4U);
    put64(schema_bytes, 0U);
    schema_bytes.push_back(0U);
    schema_bytes.push_back(0U);
    put_name(schema_bytes, 0);
    schema_bytes.push_back(0U);
    struct SchemaOutputs {
        uasset_schema_list* schema = nullptr;
        size_t consumed = 0U;
    };
    const auto verify_schema = [&schema_bytes](const SchemaOutputs& o, const SweepResult& r) {
        if (r.status == UASSET_OK) {
            CHECK(o.schema != nullptr);
            CHECK(o.consumed == schema_bytes.size());
        } else if (!r.escaped_exception) {
            CHECK(o.schema == nullptr);
            CHECK(o.consumed == 0U);
        }
    };
    const auto cleanup_schema = [](SchemaOutputs& o) {
        if (o.schema != nullptr) {
            uasset_schema_list_release(o.schema);
        }
    };
    sweep_package_case<SchemaOutputs>(
        "uasset_package_decode_schema_list", package.get(),
        [&schema_bytes](const uasset_package* p, SchemaOutputs& o, uasset_error* e) {
            return uasset_package_decode_schema_list(p, schema_bytes.data(), schema_bytes.size(),
                                                     1U, &o.schema, &o.consumed, e);
        },
        verify_schema, cleanup_schema);
    sweep_package_case<SchemaOutputs>(
        "uasset_package_decode_schema_list_with_registry", package.get(),
        [&schema_bytes](const uasset_package* p, SchemaOutputs& o, uasset_error* e) {
            return uasset_package_decode_schema_list_with_registry(p, nullptr, schema_bytes.data(),
                                                                   schema_bytes.size(), 1U,
                                                                   &o.schema, &o.consumed, e);
        },
        verify_schema, cleanup_schema);

    uasset_data_table_rows* rows = nullptr;
    {
        uasset_error rows_error{};
        CHECK(uasset_package_decode_data_table_rows(package.get(), 0U, &rows, &rows_error) ==
              UASSET_OK);
    }
    uasset_schema_list* schema = nullptr;
    {
        size_t consumed = 0U;
        uasset_error schema_error{};
        CHECK(uasset_package_decode_schema_list(package.get(), schema_bytes.data(),
                                                schema_bytes.size(), 1U, &schema, &consumed,
                                                &schema_error) == UASSET_OK);
    }
    CHECK(rows != nullptr && schema != nullptr);
    if (rows != nullptr && schema != nullptr) {
        struct RowValuesOutputs {
            uasset_data_table_row_values* values = nullptr;
        };
        sweep_package_case<RowValuesOutputs>(
            "uasset_package_decode_data_table_row_values", package.get(),
            [rows, schema](const uasset_package* p, RowValuesOutputs& o, uasset_error* e) {
                return uasset_package_decode_data_table_row_values(p, rows, 0U, schema, &o.values,
                                                                   e);
            },
            [](const RowValuesOutputs& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.values != nullptr);
                } else if (!r.escaped_exception) {
                    CHECK(o.values == nullptr);
                }
            },
            [](RowValuesOutputs& o) {
                if (o.values != nullptr) {
                    uasset_data_table_row_values_release(o.values);
                }
            });
    }
    if (schema != nullptr) {
        uasset_schema_list_release(schema);
    }
    if (rows != nullptr) {
        uasset_data_table_rows_release(rows);
    }

    struct InspectOutputs {
        uasset_data_table_inspection* report = nullptr;
    };
    sweep_package_case<InspectOutputs>(
        "uasset_package_inspect_data_table", package.get(),
        [](const uasset_package* p, InspectOutputs& o, uasset_error* e) {
            return uasset_package_inspect_data_table(p, 0U, &o.report, e);
        },
        [](const InspectOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.report != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.report == nullptr);
            }
        },
        [](InspectOutputs& o) {
            if (o.report != nullptr) {
                uasset_data_table_inspection_release(o.report);
            }
        });
}

/** Sweeps property stream discovery, lookup and asset property search. */
void sweep_property_search(const uasset_package* package) {
    struct LookupOutputs {
        uasset_property_lookup_result* result = nullptr;
    };
    sweep_package_case<LookupOutputs>(
        "uasset_package_lookup_export_properties", package,
        [](const uasset_package* p, LookupOutputs& o, uasset_error* e) {
            uasset_property_lookup_key key{};
            key.struct_size = static_cast<uint32_t>(sizeof(key));
            key.flags = UASSET_PROPERTY_KEY_HAS_ARRAY_INDEX;
            key.array_index = 0;
            return uasset_package_lookup_export_properties(p, 0U, &key, &o.result, e);
        },
        [](const LookupOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.result != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.result == nullptr);
            }
        },
        [](LookupOutputs& o) {
            if (o.result != nullptr) {
                uasset_property_lookup_result_release(o.result);
            }
        });

    struct FindOutputs {
        uint8_t present = 77U;
        uint32_t ordinal = 77U;
        uasset_tagged_property_info info{};
    };
    sweep_package_case<FindOutputs>(
        "uasset_package_find_asset_tagged_property", package,
        [](const uasset_package* p, FindOutputs& o, uasset_error* e) {
            return uasset_package_find_asset_tagged_property(p, 0U, "ParentClass", &o.present,
                                                             &o.ordinal, &o.info, e);
        },
        [](const FindOutputs&, const SweepResult&) {}, [](FindOutputs&) {});

    struct TaggedListOutputs {
        uasset_tagged_property_list* list = nullptr;
    };
    sweep_package_case<TaggedListOutputs>(
        "uasset_package_read_tagged_properties", package,
        [](const uasset_package* p, TaggedListOutputs& o, uasset_error* e) {
            uasset_object_property_frame frame{};
            uasset_tagged_property_list* frame_list = nullptr;
            const uasset_status discovered = uasset_package_read_export_properties(
                const_cast<uasset_package*>(p), 0U, &frame, &frame_list, e);
            if (discovered != UASSET_OK) {
                return discovered;
            }
            const uasset_tagged_stream_range range = frame.stream;
            uasset_tagged_property_list_release(frame_list);
            return uasset_package_read_tagged_properties(const_cast<uasset_package*>(p), &range,
                                                         &o.list, e);
        },
        [](const TaggedListOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.list != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.list == nullptr);
            }
        },
        [](TaggedListOutputs& o) {
            if (o.list != nullptr) {
                uasset_tagged_property_list_release(o.list);
            }
        });
}

/** Sweeps direct tagged value decoding variants over the F6 string property. */
void sweep_property_value_decode_variants(const std::vector<std::uint8_t>& f6) {
    uasset_error open_error{};
    uasset_package* package =
        uasset_package_open_memory(f6.data(), f6.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_object_property_frame frame{};
    uasset_tagged_property_list* list = nullptr;
    uasset_error read_error{};
    CHECK(uasset_package_read_export_properties(package, 0U, &frame, &list, &read_error) ==
          UASSET_OK);
    if (list != nullptr) {
        uasset_tagged_property_list_release(list);
        const uasset_tagged_stream_range range = frame.stream;
        struct ValueOutputs {
            uasset_property_value* value = nullptr;
        };
        const auto verify_value = [](const ValueOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.value != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.value == nullptr);
            }
        };
        const auto cleanup_value = [](ValueOutputs& o) {
            if (o.value != nullptr) {
                uasset_property_value_release(o.value);
            }
        };
        sweep_package_case<ValueOutputs>(
            "uasset_package_decode_property_value", package,
            [range](const uasset_package* p, ValueOutputs& o, uasset_error* e) {
                return uasset_package_decode_property_value(p, &range, 0U, &o.value, e);
            },
            verify_value, cleanup_value);
        sweep_package_case<ValueOutputs>(
            "uasset_package_decode_property_value_with_options", package,
            [range](const uasset_package* p, ValueOutputs& o, uasset_error* e) {
                return uasset_package_decode_property_value_with_options(p, &range, 0U, nullptr,
                                                                         &o.value, e);
            },
            verify_value, cleanup_value);
        uasset_value_type_desc destination{};
        destination.struct_size = static_cast<uint32_t>(sizeof(destination));
        destination.type_name = "StrProperty";
        sweep_package_case<ValueOutputs>(
            "uasset_package_decode_property_value_as", package,
            [range, &destination](const uasset_package* p, ValueOutputs& o, uasset_error* e) {
                return uasset_package_decode_property_value_as(p, &range, 0U, &destination,
                                                               &o.value, e);
            },
            verify_value, cleanup_value);
        sweep_package_case<ValueOutputs>(
            "uasset_package_decode_property_value_as_with_options", package,
            [range, &destination](const uasset_package* p, ValueOutputs& o, uasset_error* e) {
                return uasset_package_decode_property_value_as_with_options(
                    p, &range, 0U, &destination, nullptr, &o.value, e);
            },
            verify_value, cleanup_value);
        sweep_package_case<ValueOutputs>(
            "uasset_package_decode_export_property_value_with_options", package,
            [](const uasset_package* p, ValueOutputs& o, uasset_error* e) {
                return uasset_package_decode_export_property_value_with_options(
                    const_cast<uasset_package*>(p), 0U, 0U, nullptr, &o.value, e);
            },
            verify_value, cleanup_value);
    }
    uasset_package_release(package);
}

} // namespace

int main() {
    const std::vector<std::uint8_t> metadata = test_fixtures::build_metadata_rich_package();
    uasset_error open_error{};
    uasset_package* package =
        uasset_package_open_memory(metadata.data(), metadata.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package != nullptr) {
        sweep_object_graph_with_options(package);
        sweep_validation_exports(package);
        sweep_export_inspection(package);
        sweep_property_search(package);
        uasset_package_release(package);
    }
    sweep_data_table_exports();
    sweep_property_value_decode_variants(test_fixtures::build_f6_base_package());
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_package_validation_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation package validation check(s) failed\n", GFailures);
    return 1;
}
