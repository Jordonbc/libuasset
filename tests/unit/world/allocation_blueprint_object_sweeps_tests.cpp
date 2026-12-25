#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/blueprint/blueprint_variants.h>

#include <cstdint>
#include <cstring>

#include "support/allocation/allocation_blueprint_support.h"

using namespace allocation_test;
using namespace blueprint_allocation_fixture;
using namespace blueprint_allocation_test;

namespace {

struct ObjectPointerOutputs {
    lu_blueprint_object* object = nullptr;
};

struct VariableDecodeOutputs {
    lu_blueprint_variable* variable = nullptr;
    std::size_t consumed = 0U;
};

struct ObjectInfoOutputs {
    lu_blueprint_object_info info{};
};

struct StringOutputs {
    lu_string value{};
};

struct TagOutputs {
    lu_blueprint_tag_info info{};
};

struct BytesOutputs {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0U;
};

struct RefOutputs {
    std::int32_t ref = 0;
    std::uint8_t present = 0U;
};

struct RefArrayCountOutputs {
    std::uint32_t count = 0U;
};

struct RefArrayGetOutputs {
    std::int32_t ref = 0;
};

struct IntOutputs {
    std::int64_t value = 0;
    std::uint8_t present = 0U;
};

struct UInt64Outputs {
    std::uint64_t value = 0U;
    std::uint8_t present = 0U;
};

struct ByteOutputs {
    std::uint8_t value = 0U;
    std::uint8_t present = 0U;
};

struct BoolOutputs {
    std::uint8_t value = 0U;
    std::uint8_t present = 0U;
};

struct GuidOutputs {
    std::uint8_t guid[16] = {};
    std::uint8_t present = 0U;
};

struct TextCountOutputs {
    std::uint32_t count = 0U;
};

struct TextEntryOutputs {
    lu_name_ref name{};
    std::uint8_t has_name = 0U;
    lu_string text{};
};

struct MapCountOutputs {
    std::uint32_t count = 0U;
};

struct MapEntryOutputs {
    lu_name_ref key{};
    lu_string key_text{};
    std::int32_t value = 0;
};

struct VariablePointerOutputs {
    lu_blueprint_variable* variable = nullptr;
};

struct VariableInfoOutputs {
    lu_blueprint_variable_info info{};
};

struct PinTypeOutputs {
    lu_blueprint_pin_type type{};
};

struct MetadataOutputs {
    lu_string key{};
    lu_string value{};
};

struct RawBytesOutputs {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0U;
};

struct GuidMapEntryOutputs {
    lu_blueprint_guid_entry entry{};
};

struct FindNameOutputs {
    lu_string name{};
    std::uint8_t found = 0U;
};

struct FindGuidOutputs {
    std::uint8_t guid[16] = {};
    std::uint8_t found = 0U;
};

struct GuidValidationOutputs {
    lu_blueprint_guid_validation validation{};
};

struct AnimGroupOutputs {
    lu_blueprint_anim_group group{};
};

struct DisplayNameOutputs {
    lu_blueprint_display_name_entry entry{};
};

struct PropertyIdOutputs {
    lu_blueprint_property_id_entry entry{};
};

void release_object(lu_blueprint_object* object) {
    if (object != nullptr) {
        lu_blueprint_object_release(object);
    }
}

void release_variable(lu_blueprint_variable* variable) {
    if (variable != nullptr) {
        lu_blueprint_variable_release(variable);
    }
}

void test_decode_object_sweep(lu_package* package, const lu_blueprint_format& format,
                              std::uint32_t export_index) {
    sweep_case<ObjectPointerOutputs>(
        "lu_blueprint_decode_object",
        [package, &format, export_index](ObjectPointerOutputs& o, lu_error* e) {
            return lu_blueprint_decode_object(package, export_index, &format, nullptr, &o.object,
                                              e);
        },
        [](const ObjectPointerOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.object != nullptr);
            }
        },
        [](ObjectPointerOutputs& o) { release_object(o.object); });
}

void test_object_info_and_scalar_sweeps(const lu_blueprint_object* object,
                                        const lu_blueprint_object* struct_object) {
    free_case<ObjectInfoOutputs>(
        "lu_blueprint_object_get_info",
        [object](ObjectInfoOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_info(object, &o.info, e);
        },
        [](const ObjectInfoOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.info.struct_size == sizeof(o.info));
                CHECK(o.info.kind == LU_BLUEPRINT_OBJECT_BLUEPRINT);
            }
        },
        [](ObjectInfoOutputs&) {});

    free_case<StringOutputs>(
        "lu_blueprint_object_get_class_path",
        [object](StringOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_class_path(object, &o.value, e);
        },
        [](const StringOutputs& o, const SweepResult& r) { verify_string(o.value, r); },
        [](StringOutputs& o) { lu_string_release(&o.value); });

    free_case<TagOutputs>(
        "lu_blueprint_object_get_tag",
        [object](TagOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_tag(object, 0U, &o.info, e);
        },
        [](const TagOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.info.struct_size == sizeof(o.info));
                CHECK(o.info.property_name.data != nullptr);
            }
        },
        [](TagOutputs& o) { lu_blueprint_tag_info_release(&o.info); });

    free_case<BytesOutputs>(
        "lu_blueprint_object_get_tag_raw",
        [object](BytesOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_tag_raw(object, 0U, &o.data, &o.size, e);
        },
        [](const BytesOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.data != nullptr && o.size > 0U);
            }
        },
        [](BytesOutputs&) {});

    free_case<BytesOutputs>(
        "lu_blueprint_object_get_trailing_bytes",
        [object](BytesOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_trailing_bytes(object, &o.data, &o.size, e);
        },
        [](const BytesOutputs&, const SweepResult&) {}, [](BytesOutputs&) {});

    free_case<BytesOutputs>(
        "lu_blueprint_object_get_sparse_class_data_bytes",
        [object](BytesOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_sparse_class_data_bytes(object, &o.data, &o.size, e);
        },
        [](const BytesOutputs&, const SweepResult&) {}, [](BytesOutputs&) {});

    free_case<BytesOutputs>(
        "lu_blueprint_object_get_user_struct_data_value",
        [struct_object](BytesOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_user_struct_data_value(struct_object, &o.data, &o.size,
                                                                  e);
        },
        [](const BytesOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.data != nullptr && o.size > 0U);
            }
        },
        [](BytesOutputs&) {});

    free_case<RefOutputs>(
        "lu_blueprint_object_get_ref",
        [object](RefOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_ref(object, LU_BLUEPRINT_FIELD_PARENT_CLASS, &o.ref,
                                               &o.present, e);
        },
        [](const RefOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.present == 1U);
            }
        },
        [](RefOutputs&) {});

    sweep_case<RefArrayCountOutputs>(
        "lu_blueprint_object_ref_array_count",
        [object](RefArrayCountOutputs& o, lu_error* e) {
            return lu_blueprint_object_ref_array_count(object, LU_BLUEPRINT_FIELD_UBERGRAPH_PAGES,
                                                       &o.count, e);
        },
        [](const RefArrayCountOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.count == 2U);
            }
        },
        [](RefArrayCountOutputs&) {});

    sweep_case<RefArrayGetOutputs>(
        "lu_blueprint_object_ref_array_get",
        [object](RefArrayGetOutputs& o, lu_error* e) {
            return lu_blueprint_object_ref_array_get(object, LU_BLUEPRINT_FIELD_UBERGRAPH_PAGES, 0U,
                                                     &o.ref, e);
        },
        [](const RefArrayGetOutputs&, const SweepResult&) {}, [](RefArrayGetOutputs&) {});

    sweep_case<StringOutputs>(
        "lu_blueprint_object_get_string",
        [object](StringOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_string(object, LU_BLUEPRINT_FIELD_BLUEPRINT_DISPLAY_NAME,
                                                  &o.value, e);
        },
        [](const StringOutputs& o, const SweepResult& r) { verify_string(o.value, r); },
        [](StringOutputs& o) { lu_string_release(&o.value); });

    free_case<IntOutputs>(
        "lu_blueprint_object_get_i64",
        [object](IntOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_i64(object, LU_BLUEPRINT_FIELD_BLUEPRINT_SYSTEM_VERSION,
                                               &o.value, &o.present, e);
        },
        [](const IntOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.present == 1U && o.value == 9);
            }
        },
        [](IntOutputs&) {});

    free_case<UInt64Outputs>(
        "lu_blueprint_object_get_u64",
        [object](UInt64Outputs& o, lu_error* e) {
            return lu_blueprint_object_get_u64(object, LU_BLUEPRINT_FIELD_NUM_REPLICATED_PROPERTIES,
                                               &o.value, &o.present, e);
        },
        [](const UInt64Outputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.present == 1U && o.value == 4U);
            }
        },
        [](UInt64Outputs&) {});

    free_case<ByteOutputs>(
        "lu_blueprint_object_get_u8",
        [object](ByteOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_u8(object, LU_BLUEPRINT_FIELD_BLUEPRINT_TYPE, &o.value,
                                              &o.present, e);
        },
        [](const ByteOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.present == 1U && o.value == 2U);
            }
        },
        [](ByteOutputs&) {});

    free_case<BoolOutputs>(
        "lu_blueprint_object_get_bool",
        [object](BoolOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_bool(object, LU_BLUEPRINT_FIELD_B_RECOMPILE_ON_LOAD,
                                                &o.value, &o.present, e);
        },
        [](const BoolOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.present == 1U && o.value == 1U);
            }
        },
        [](BoolOutputs&) {});

    free_case<GuidOutputs>(
        "lu_blueprint_object_get_guid",
        [object](GuidOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_guid(object, LU_BLUEPRINT_FIELD_BLUEPRINT_GUID, o.guid,
                                                &o.present, e);
        },
        [](const GuidOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.present == 1U);
            }
        },
        [](GuidOutputs&) {});

    sweep_case<TextCountOutputs>(
        "lu_blueprint_object_text_collection_count",
        [object](TextCountOutputs& o, lu_error* e) {
            return lu_blueprint_object_text_collection_count(
                object, LU_BLUEPRINT_FIELD_HIDE_CATEGORIES, &o.count, e);
        },
        [](const TextCountOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.count == 2U);
            }
        },
        [](TextCountOutputs&) {});

    sweep_case<TextEntryOutputs>(
        "lu_blueprint_object_get_text_collection_entry",
        [object](TextEntryOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_text_collection_entry(
                object, LU_BLUEPRINT_FIELD_HIDE_CATEGORIES, 0U, &o.name, &o.has_name, &o.text, e);
        },
        [](const TextEntryOutputs& o, const SweepResult& r) { verify_string(o.text, r); },
        [](TextEntryOutputs& o) { lu_string_release(&o.text); });

    sweep_case<MapCountOutputs>(
        "lu_blueprint_object_name_int_map_count",
        [object](MapCountOutputs& o, lu_error* e) {
            return lu_blueprint_object_name_int_map_count(
                object, LU_BLUEPRINT_FIELD_COMPONENT_TEMPLATE_NAME_INDEX, &o.count, e);
        },
        [](const MapCountOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.count == 2U);
            }
        },
        [](MapCountOutputs&) {});

    sweep_case<MapEntryOutputs>(
        "lu_blueprint_object_get_name_int_map_entry",
        [object](MapEntryOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_name_int_map_entry(
                object, LU_BLUEPRINT_FIELD_COMPONENT_TEMPLATE_NAME_INDEX, 0U, &o.key, &o.key_text,
                &o.value, e);
        },
        [](const MapEntryOutputs& o, const SweepResult& r) { verify_string(o.key_text, r); },
        [](MapEntryOutputs& o) { lu_string_release(&o.key_text); });

    sweep_case<MapCountOutputs>(
        "lu_blueprint_object_field_array_count",
        [object](MapCountOutputs& o, lu_error* e) {
            return lu_blueprint_object_field_array_count(object, LU_BLUEPRINT_FIELD_UBERGRAPH_PAGES,
                                                         &o.count, e);
        },
        [](const MapCountOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.count == 2U);
            }
        },
        [](MapCountOutputs&) {});
}

void test_guid_map_sweeps(const lu_blueprint_object* object, const std::uint8_t map_guid[16]) {
    free_case<GuidMapEntryOutputs>(
        "lu_blueprint_object_get_guid_map_entry",
        [object](GuidMapEntryOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_guid_map_entry(
                object, LU_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS, 0U, &o.entry, e);
        },
        [](const GuidMapEntryOutputs& o, const SweepResult& r) {
            verify_string(o.entry.name_text, r);
        },
        [](GuidMapEntryOutputs& o) { lu_blueprint_guid_entry_release(&o.entry); });

    free_case<FindNameOutputs>(
        "lu_blueprint_object_find_name_by_guid",
        [object, map_guid](FindNameOutputs& o, lu_error* e) {
            return lu_blueprint_object_find_name_by_guid(
                object, LU_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS, map_guid, &o.name, &o.found, e);
        },
        [](const FindNameOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.found == 1U);
                verify_string(o.name, r);
            } else {
                CHECK(o.name.data == nullptr);
            }
        },
        [](FindNameOutputs& o) { lu_string_release(&o.name); });

    free_case<FindGuidOutputs>(
        "lu_blueprint_object_find_guid_by_name",
        [object](FindGuidOutputs& o, lu_error* e) {
            return lu_blueprint_object_find_guid_by_name(
                object, LU_BLUEPRINT_GUID_MAP_PROPERTY_GUIDS, "VarA", o.guid, &o.found, e);
        },
        [](const FindGuidOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.found == 1U);
            }
        },
        [](FindGuidOutputs&) {});

    free_case<GuidValidationOutputs>(
        "lu_blueprint_object_validate_property_guids",
        [object](GuidValidationOutputs& o, lu_error* e) {
            return lu_blueprint_object_validate_property_guids(object, &o.validation, e);
        },
        [](const GuidValidationOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.validation.map_entry_count == 2U);
                CHECK(o.validation.duplicate_map_name_count == 1U);
            }
        },
        [](GuidValidationOutputs&) {});
}

void test_variable_sweeps(const BlueprintSweepFixture& fixture, const lu_blueprint_object* object,
                          lu_blueprint_variable* variable) {
    sweep_case<VariablePointerOutputs>(
        "lu_blueprint_object_get_variable",
        [object](VariablePointerOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_variable(object, LU_BLUEPRINT_FIELD_NEW_VARIABLES, 0U,
                                                    &o.variable, e);
        },
        [](const VariablePointerOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.variable != nullptr);
            }
        },
        [](VariablePointerOutputs& o) { release_variable(o.variable); });

    sweep_case<VariableDecodeOutputs>(
        "lu_blueprint_decode_variable",
        [&fixture](VariableDecodeOutputs& o, lu_error* e) {
            return lu_blueprint_decode_variable(
                fixture.package.package, fixture.variable_bytes.data(),
                fixture.variable_bytes.size(), &fixture.format, &o.variable, &o.consumed, e);
        },
        [&fixture](const VariableDecodeOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.variable != nullptr);
                CHECK(o.consumed == fixture.variable_bytes.size());
            }
        },
        [](VariableDecodeOutputs& o) { release_variable(o.variable); });

    free_case<VariableInfoOutputs>(
        "lu_blueprint_variable_get_info",
        [variable](VariableInfoOutputs& o, lu_error* e) {
            return lu_blueprint_variable_get_info(variable, &o.info, e);
        },
        [](const VariableInfoOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.info.struct_size == sizeof(o.info));
                CHECK(o.info.metadata_count == 2U);
            }
        },
        [](VariableInfoOutputs&) {});

    free_case<StringOutputs>(
        "lu_blueprint_variable_get_string",
        [variable](StringOutputs& o, lu_error* e) {
            return lu_blueprint_variable_get_string(variable, LU_BLUEPRINT_VAR_STRING_FRIENDLY_NAME,
                                                    &o.value, e);
        },
        [](const StringOutputs& o, const SweepResult& r) { verify_string(o.value, r); },
        [](StringOutputs& o) { lu_string_release(&o.value); });

    free_case<PinTypeOutputs>(
        "lu_blueprint_variable_get_pin_type",
        [variable](PinTypeOutputs& o, lu_error* e) {
            return lu_blueprint_variable_get_pin_type(variable, &o.type, e);
        },
        [](const PinTypeOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.type.struct_size == sizeof(o.type));
            }
        },
        [](PinTypeOutputs& o) { lu_blueprint_pin_type_release(&o.type); });

    free_case<MetadataOutputs>(
        "lu_blueprint_variable_get_metadata",
        [variable](MetadataOutputs& o, lu_error* e) {
            return lu_blueprint_variable_get_metadata(variable, 0U, &o.key, &o.value, e);
        },
        [](const MetadataOutputs& o, const SweepResult& r) {
            verify_string(o.key, r);
            verify_string(o.value, r);
        },
        [](MetadataOutputs& o) {
            lu_string_release(&o.key);
            lu_string_release(&o.value);
        });

    free_case<RawBytesOutputs>(
        "lu_blueprint_variable_get_raw",
        [variable](RawBytesOutputs& o, lu_error* e) {
            return lu_blueprint_variable_get_raw(variable, &o.data, &o.size, e);
        },
        [](const RawBytesOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.data != nullptr && o.size > 0U);
            }
        },
        [](RawBytesOutputs&) {});
}

void test_variant_sweeps(const lu_blueprint_object* anim_object,
                         const lu_blueprint_object* enum_object,
                         const lu_blueprint_object* struct_object) {
    free_case<AnimGroupOutputs>(
        "lu_blueprint_object_get_anim_group",
        [anim_object](AnimGroupOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_anim_group(anim_object, 0U, &o.group, e);
        },
        [](const AnimGroupOutputs& o, const SweepResult& r) {
            verify_string(o.group.name_text, r);
        },
        [](AnimGroupOutputs& o) { lu_blueprint_anim_group_release(&o.group); });

    free_case<DisplayNameOutputs>(
        "lu_blueprint_object_get_display_name",
        [enum_object](DisplayNameOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_display_name(enum_object, 0U, &o.entry, e);
        },
        [](const DisplayNameOutputs& o, const SweepResult& r) {
            verify_string(o.entry.name_text, r);
            verify_string(o.entry.display_text, r);
        },
        [](DisplayNameOutputs& o) { lu_blueprint_display_name_entry_release(&o.entry); });

    free_case<PropertyIdOutputs>(
        "lu_blueprint_object_get_property_id",
        [struct_object](PropertyIdOutputs& o, lu_error* e) {
            return lu_blueprint_object_get_property_id(struct_object, 0U, &o.entry, e);
        },
        [](const PropertyIdOutputs& o, const SweepResult& r) {
            verify_string(o.entry.name_text, r);
        },
        [](PropertyIdOutputs& o) { lu_blueprint_property_id_entry_release(&o.entry); });
}

} // namespace

int main() {
    BlueprintSweepFixture fixture{};
    CHECK(build_fixture(fixture));
    if (fixture.package.package == nullptr) {
        std::fprintf(stderr, "%d allocation object check(s) failed\n", GFailures);
        return 1;
    }
    test_decode_object_sweep(fixture.package.package, fixture.format, fixture.blueprint_export);

    lu_error error{};
    lu_blueprint_object* blueprint_object = nullptr;
    lu_blueprint_object* anim_object = nullptr;
    lu_blueprint_object* enum_object = nullptr;
    lu_blueprint_object* struct_object = nullptr;
    lu_blueprint_variable* variable = nullptr;
    CHECK(lu_blueprint_decode_object(fixture.package.package, fixture.blueprint_export,
                                     &fixture.format, nullptr, &blueprint_object, &error) == LU_OK);
    CHECK(lu_blueprint_decode_object(fixture.package.package, fixture.anim_export, &fixture.format,
                                     nullptr, &anim_object, &error) == LU_OK);
    CHECK(lu_blueprint_decode_object(fixture.package.package, fixture.enum_export, &fixture.format,
                                     nullptr, &enum_object, &error) == LU_OK);
    CHECK(lu_blueprint_decode_object(fixture.package.package, fixture.struct_export,
                                     &fixture.format, &fixture.struct_context, &struct_object,
                                     &error) == LU_OK);
    std::size_t variable_consumed = 0U;
    CHECK(lu_blueprint_decode_variable(fixture.package.package, fixture.variable_bytes.data(),
                                       fixture.variable_bytes.size(), &fixture.format, &variable,
                                       &variable_consumed, &error) == LU_OK);
    if (blueprint_object != nullptr && anim_object != nullptr && enum_object != nullptr &&
        struct_object != nullptr && variable != nullptr) {
        test_object_info_and_scalar_sweeps(blueprint_object, struct_object);
        test_guid_map_sweeps(blueprint_object, fixture.map_guid);
        test_variable_sweeps(fixture, blueprint_object, variable);
        test_variant_sweeps(anim_object, enum_object, struct_object);
    }
    release_variable(variable);
    release_object(struct_object);
    release_object(enum_object);
    release_object(anim_object);
    release_object(blueprint_object);
    blueprint_fixture_release_package(&fixture.package);
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_blueprint_object_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation Blueprint object check(s) failed\n", GFailures);
    return 1;
}
