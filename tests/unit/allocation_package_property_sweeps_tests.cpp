#include <libuasset/libuasset.h>
#include <libuasset/libuasset_bool.h>
#include <libuasset/libuasset_enum_property.h>
#include <libuasset/libuasset_fstring.h>
#include <libuasset/libuasset_ftext.h>
#include <libuasset/libuasset_name_property.h>
#include <libuasset/libuasset_numeric.h>
#include <libuasset/libuasset_object_properties.h>
#include <libuasset/libuasset_tagged_edit.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "support/allocation_failure_support.h"
#include "support/allocation_sweep_case.h"
#include "support/golden_packages.h"
#include "support/property_value_fixture.h"
#include "support/tagged_reconstruction_fixture.h"
#include "unit/world_asset_fixture.h"

using namespace allocation_test;

namespace {

/** Owns a decoded FString value for property edit sweeps. */
using FStringOwner = std::unique_ptr<lu_fstring_value, decltype(&lu_fstring_release)>;
/** Owns a prepared tagged value edit. */
using EditOwner = std::unique_ptr<lu_tagged_value_edit, decltype(&lu_tagged_value_edit_release)>;

/** Sweeps FString property read, same-size set and resize exports. */
void sweep_fstring_properties() {
    const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
    lu_error open_error{};
    lu_package* package = lu_package_open_memory(f6.data(), f6.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_object_property_frame frame{};
    lu_tagged_property_list* list = nullptr;
    lu_error read_error{};
    CHECK(lu_package_read_export_properties(package, 0U, &frame, &list, &read_error) == LU_OK);
    if (list != nullptr) {
        lu_tagged_property_list_release(list);
        const lu_tagged_stream_range range = frame.stream;
        struct FStringOutputs {
            lu_fstring_value* value = nullptr;
        };
        sweep_package_case<FStringOutputs>(
            "lu_package_get_fstring_property", package,
            [range](lu_package* p, FStringOutputs& o, lu_error* e) {
                return lu_package_get_fstring_property(p, &range, 0U, &o.value, e);
            },
            [](const FStringOutputs& o, const SweepResult& r) {
                if (r.status == LU_OK) {
                    CHECK(o.value != nullptr);
                } else if (!r.escaped_exception) {
                    CHECK(o.value == nullptr);
                }
            },
            [](FStringOutputs& o) {
                if (o.value != nullptr) {
                    lu_fstring_release(o.value);
                }
            });
        FStringOwner value(nullptr, &lu_fstring_release);
        {
            lu_fstring_value* raw = nullptr;
            lu_error decode_error{};
            CHECK(lu_package_get_fstring_property(package, &range, 0U, &raw, &decode_error) ==
                  LU_OK);
            value.reset(raw);
        }
        if (value != nullptr) {
            sweep_package_case<OneString>(
                "lu_package_set_fstring_property", package,
                [range, &value](lu_package* p, OneString&, lu_error* e) {
                    return lu_package_set_fstring_property(p, &range, 0U, value.get(), e);
                },
                [](const OneString&, const SweepResult&) {}, [](OneString&) {});
            sweep_package_case<OneString>(
                "lu_package_resize_fstring_property", package,
                [&value](lu_package* p, OneString&, lu_error* e) {
                    return lu_package_resize_fstring_property(p, 0U, 0U, value.get(), e);
                },
                [](const OneString&, const SweepResult&) {}, [](OneString&) {});
        }
    }
    lu_package_release(package);
}

/** Creates a reopened package with one editable FString nested value. */
lu_package* make_edit_fixture() {
    const recon_bytes value = re_nested_value("seed", 0);
    const recon_bytes body = re_export(&value, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    lu_package* source = lu_package_create(nullptr);
    CHECK(source != nullptr);
    if (source == nullptr) {
        return nullptr;
    }
    CHECK(re_add_exports(source, &body, nullptr, 0U) == LU_OK);
    std::uint8_t* bytes = nullptr;
    std::size_t extent = 0U;
    CHECK(lu_package_write_memory(source, nullptr, &bytes, &extent, nullptr) == LU_OK);
    lu_package_release(source);
    lu_package* reopened = nullptr;
    if (bytes != nullptr) {
        lu_error open_error{};
        reopened = lu_package_open_memory(bytes, extent, nullptr, &open_error);
        lu_buffer_release(bytes);
    }
    CHECK(reopened != nullptr);
    return reopened;
}

/** Sweeps scalar, bool, byte and name property getters and setters. */
void sweep_basic_properties() {
    using namespace world_asset_fixture;
    constexpr uint32_t kBoolType = 5U;
    constexpr uint32_t kByteType = 6U;
    constexpr uint32_t kNameType = 7U;
    constexpr uint32_t kIntType = 8U;
    constexpr uint32_t kFieldBool = 9U;
    constexpr uint32_t kFieldByte = 10U;
    constexpr uint32_t kFieldName = 11U;
    constexpr uint32_t kFieldInt = 12U;
    std::vector<std::uint8_t> tags;
    tag_bool(tags, kFieldBool, kBoolType, true);
    tag_byte(tags, kFieldByte, kByteType, 7U);
    tag_name(tags, kFieldName, kNameType, 1);
    tag_int(tags, kFieldInt, kIntType, 42);
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = build_payload(tags, {}, &script_end);
    PackageOwner package =
        make_class_package("/Script/Engine", "Actor", payload,
                           static_cast<int64_t>(script_end),
                           {"BoolProperty", "ByteProperty", "NameProperty", "IntProperty",
                            "FieldBool", "FieldByte", "FieldName", "FieldInt"});
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    lu_object_property_frame frame{};
    lu_tagged_property_list* list = nullptr;
    lu_error read_error{};
    CHECK(lu_package_read_export_properties(package.get(), 0U, &frame, &list, &read_error) ==
          LU_OK);
    if (list == nullptr) {
        return;
    }
    lu_tagged_property_list_release(list);
    const lu_tagged_stream_range range = frame.stream;

    struct BoolOutputs {
        uint8_t value = 77U;
    };
    sweep_package_case<BoolOutputs>(
        "lu_package_get_bool_property", package.get(),
        [range](lu_package* p, BoolOutputs& o, lu_error* e) {
            return lu_package_get_bool_property(p, &range, 0U, &o.value, e);
        },
        [](const BoolOutputs&, const SweepResult&) {}, [](BoolOutputs&) {});
    uint8_t bool_value = 0U;
    CHECK(lu_package_get_bool_property(package.get(), &range, 0U, &bool_value, nullptr) == LU_OK);
    sweep_package_case<BoolOutputs>(
        "lu_package_set_bool_property", package.get(),
        [range, bool_value](lu_package* p, BoolOutputs&, lu_error* e) {
            return lu_package_set_bool_property(p, &range, 0U, bool_value, e);
        },
        [](const BoolOutputs&, const SweepResult&) {}, [](BoolOutputs&) {});

    struct ByteOutputs {
        uint8_t value = 77U;
    };
    sweep_package_case<ByteOutputs>(
        "lu_package_get_byte_property", package.get(),
        [range](lu_package* p, ByteOutputs& o, lu_error* e) {
            return lu_package_get_byte_property(p, &range, 1U, &o.value, e);
        },
        [](const ByteOutputs&, const SweepResult&) {}, [](ByteOutputs&) {});
    uint8_t byte_value = 0U;
    CHECK(lu_package_get_byte_property(package.get(), &range, 1U, &byte_value, nullptr) == LU_OK);
    sweep_package_case<ByteOutputs>(
        "lu_package_set_byte_property", package.get(),
        [range, byte_value](lu_package* p, ByteOutputs&, lu_error* e) {
            return lu_package_set_byte_property(p, &range, 1U, byte_value, e);
        },
        [](const ByteOutputs&, const SweepResult&) {}, [](ByteOutputs&) {});

    struct NameOutputs {
        lu_name_ref value{};
    };
    sweep_package_case<NameOutputs>(
        "lu_package_get_name_property", package.get(),
        [range](lu_package* p, NameOutputs& o, lu_error* e) {
            return lu_package_get_name_property(p, &range, 2U, &o.value, e);
        },
        [](const NameOutputs&, const SweepResult&) {}, [](NameOutputs&) {});
    lu_name_ref name_value{};
    CHECK(lu_package_get_name_property(package.get(), &range, 2U, &name_value, nullptr) == LU_OK);
    sweep_package_case<NameOutputs>(
        "lu_package_set_name_property", package.get(),
        [range, &name_value](lu_package* p, NameOutputs&, lu_error* e) {
            return lu_package_set_name_property(p, &range, 2U, name_value, e);
        },
        [](const NameOutputs&, const SweepResult&) {}, [](NameOutputs&) {});

    struct NumericOutputs {
        lu_numeric_value value{};
    };
    sweep_package_case<NumericOutputs>(
        "lu_package_get_numeric_property", package.get(),
        [range](lu_package* p, NumericOutputs& o, lu_error* e) {
            return lu_package_get_numeric_property(p, &range, 3U, &o.value, e);
        },
        [](const NumericOutputs&, const SweepResult&) {}, [](NumericOutputs&) {});
    lu_numeric_value numeric_value{};
    CHECK(lu_package_get_numeric_property(package.get(), &range, 3U, &numeric_value, nullptr) ==
          LU_OK);
    sweep_package_case<NumericOutputs>(
        "lu_package_set_numeric_property", package.get(),
        [range, &numeric_value](lu_package* p, NumericOutputs&, lu_error* e) {
            return lu_package_set_numeric_property(p, &range, 3U, &numeric_value, e);
        },
        [](const NumericOutputs&, const SweepResult&) {}, [](NumericOutputs&) {});
}

/** Appends a simple base FText record for standalone decode sweeps. */
size_t build_base_ftext(uint8_t* out, size_t pos, const char* ns, const char* key,
                        const char* source) {
    pos = pv_word(out, pos, 0U);
    out[pos++] = 0U;
    pos = pv_fstring_ansi(out, pos, ns);
    pos = pv_fstring_ansi(out, pos, key);
    return pv_fstring_ansi(out, pos, source);
}

/** Sweeps standalone FText, argument value and argument data decode exports. */
void sweep_ftext_decode() {
    lu_package* package = lu_package_create(nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_ftext_decode_gates gates{};
    gates.struct_size = static_cast<uint32_t>(sizeof(gates));
    uint8_t value[256] = {};
    const size_t value_size = build_base_ftext(value, 0U, "NS", "Key", "Hello");
    struct FTextOutputs {
        lu_property_value* decoded = nullptr;
        size_t consumed = 77U;
    };
    sweep_package_case<FTextOutputs>(
        "lu_package_decode_ftext_value", package,
        [&value, value_size, &gates](lu_package* p, FTextOutputs& o, lu_error* e) {
            return lu_package_decode_ftext_value(p, value, value_size, &gates, &o.decoded,
                                                 &o.consumed, e);
        },
        [](const FTextOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.decoded != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.decoded == nullptr);
            }
        },
        [](FTextOutputs& o) {
            if (o.decoded != nullptr) {
                lu_property_value_release(o.decoded);
            }
        });

    uint8_t argument_value[16] = {};
    size_t argument_size = 0U;
    argument_value[argument_size++] = 5U;
    argument_size = pv_u64(argument_value, argument_size, 9U);
    sweep_package_case<FTextOutputs>(
        "lu_package_decode_ftext_argument_value", package,
        [&argument_value, argument_size, &gates](lu_package* p, FTextOutputs& o, lu_error* e) {
            return lu_package_decode_ftext_argument_value(
                p, argument_value, argument_size, &gates, &o.decoded, &o.consumed, e);
        },
        [](const FTextOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.decoded != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.decoded == nullptr);
            }
        },
        [](FTextOutputs& o) {
            if (o.decoded != nullptr) {
                lu_property_value_release(o.decoded);
            }
        });

    uint8_t argument_data[256] = {};
    size_t data_size = pv_fstring_ansi(argument_data, 0U, "Arg");
    data_size = build_base_ftext(argument_data, data_size, "", "", "Body");
    lu_ftext_decode_gates explicit_gates = gates;
    explicit_gates.argument_name_is_fstring = LU_FTEXT_GATE_PRESENT;
    explicit_gates.argument_data_has_variant_type = LU_FTEXT_GATE_ABSENT;
    sweep_package_case<FTextOutputs>(
        "lu_package_decode_ftext_argument_data", package,
        [&argument_data, data_size, &explicit_gates](lu_package* p, FTextOutputs& o,
                                                     lu_error* e) {
            return lu_package_decode_ftext_argument_data(
                p, argument_data, data_size, &explicit_gates, &o.decoded, &o.consumed, e);
        },
        [](const FTextOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.decoded != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.decoded == nullptr);
            }
        },
        [](FTextOutputs& o) {
            if (o.decoded != nullptr) {
                lu_property_value_release(o.decoded);
            }
        });
    lu_package_release(package);
}

/** Sweeps tagged value edit preparation over a reopened synthetic package. */
void sweep_prepare_tagged_edit() {
    lu_package* package = make_edit_fixture();
    if (package == nullptr) {
        return;
    }
    struct EditOutputs {
        lu_tagged_value_edit* edit = nullptr;
    };
    // The first successful preparation lazily binds a package-owned edit
    // identity; establish it before measuring the sweep baseline so each
    // iteration's failures and cleanup are compared against a stable package.
    EditOutputs warmup{};
    lu_error warmup_error{};
    if (lu_package_prepare_tagged_value_edit(package, 0U, 0U, &warmup.edit, &warmup_error) ==
        LU_OK) {
        lu_tagged_value_edit_release(warmup.edit);
    }
    sweep_package_case<EditOutputs>(
        "lu_package_prepare_tagged_value_edit", package,
        [](lu_package* p, EditOutputs& o, lu_error* e) {
            return lu_package_prepare_tagged_value_edit(p, 0U, 0U, &o.edit, e);
        },
        [](const EditOutputs& o, const SweepResult& r) {
            if (r.status == LU_OK) {
                CHECK(o.edit != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.edit == nullptr);
            }
        },
        [](EditOutputs& o) {
            if (o.edit != nullptr) {
                lu_tagged_value_edit_release(o.edit);
            }
        });
    lu_package_release(package);
}

} // namespace

int main() {
    sweep_fstring_properties();
    sweep_basic_properties();
    sweep_ftext_decode();
    sweep_prepare_tagged_edit();
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_package_property_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation package property check(s) failed\n", GFailures);
    return 1;
}
