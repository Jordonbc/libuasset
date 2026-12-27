// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/bool.h>
#include <libuasset/advanced/property/enum_property.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/advanced/property/name_property.h>
#include <libuasset/advanced/property/numeric.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged_edit.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"
#include "support/package/golden_packages.h"
#include "support/property/property_value_fixture.h"
#include "support/property/tagged_reconstruction_fixture.h"
#include "support/world/world_asset_fixture.h"

using namespace allocation_test;

namespace {

/** Owns a decoded FString value for property edit sweeps. */
using FStringOwner = std::unique_ptr<uasset_fstring_value, decltype(&uasset_fstring_release)>;
/** Owns a prepared tagged value edit. */
using EditOwner =
    std::unique_ptr<uasset_tagged_value_edit, decltype(&uasset_tagged_value_edit_release)>;

/** Sweeps FString property read, same-size set and resize exports. */
void sweep_fstring_properties() {
    const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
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
        struct FStringOutputs {
            uasset_fstring_value* value = nullptr;
        };
        sweep_package_case<FStringOutputs>(
            "uasset_package_get_fstring_property", package,
            [range](uasset_package* p, FStringOutputs& o, uasset_error* e) {
                return uasset_package_get_fstring_property(p, &range, 0U, &o.value, e);
            },
            [](const FStringOutputs& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value != nullptr);
                } else if (!r.escaped_exception) {
                    CHECK(o.value == nullptr);
                }
            },
            [](FStringOutputs& o) {
                if (o.value != nullptr) {
                    uasset_fstring_release(o.value);
                }
            });
        FStringOwner value(nullptr, &uasset_fstring_release);
        {
            uasset_fstring_value* raw = nullptr;
            uasset_error decode_error{};
            CHECK(uasset_package_get_fstring_property(package, &range, 0U, &raw, &decode_error) ==
                  UASSET_OK);
            value.reset(raw);
        }
        if (value != nullptr) {
            sweep_package_case<OneString>(
                "uasset_package_set_fstring_property", package,
                [range, &value](uasset_package* p, OneString&, uasset_error* e) {
                    return uasset_package_set_fstring_property(p, &range, 0U, value.get(), e);
                },
                [](const OneString&, const SweepResult&) {}, [](OneString&) {});
            sweep_package_case<OneString>(
                "uasset_package_resize_fstring_property", package,
                [&value](uasset_package* p, OneString&, uasset_error* e) {
                    return uasset_package_resize_fstring_property(p, 0U, 0U, value.get(), e);
                },
                [](const OneString&, const SweepResult&) {}, [](OneString&) {});
        }
    }
    uasset_package_release(package);
}

/** Creates a reopened package with one editable FString nested value. */
uasset_package* make_edit_fixture() {
    const recon_bytes value = re_nested_value("seed", 0);
    const recon_bytes body = re_export(&value, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_package* source = uasset_package_create(nullptr);
    CHECK(source != nullptr);
    if (source == nullptr) {
        return nullptr;
    }
    CHECK(re_add_exports(source, &body, nullptr, 0U) == UASSET_OK);
    std::uint8_t* bytes = nullptr;
    std::size_t extent = 0U;
    CHECK(uasset_package_write_memory(source, nullptr, &bytes, &extent, nullptr) == UASSET_OK);
    uasset_package_release(source);
    uasset_package* reopened = nullptr;
    if (bytes != nullptr) {
        uasset_error open_error{};
        reopened = uasset_package_open_memory(bytes, extent, nullptr, &open_error);
        uasset_buffer_release(bytes);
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
        make_class_package("/Script/Engine", "Actor", payload, static_cast<int64_t>(script_end),
                           {"BoolProperty", "ByteProperty", "NameProperty", "IntProperty",
                            "FieldBool", "FieldByte", "FieldName", "FieldInt"});
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_object_property_frame frame{};
    uasset_tagged_property_list* list = nullptr;
    uasset_error read_error{};
    CHECK(uasset_package_read_export_properties(package.get(), 0U, &frame, &list, &read_error) ==
          UASSET_OK);
    if (list == nullptr) {
        return;
    }
    uasset_tagged_property_list_release(list);
    const uasset_tagged_stream_range range = frame.stream;

    struct BoolOutputs {
        uint8_t value = 77U;
    };
    sweep_package_case<BoolOutputs>(
        "uasset_package_get_bool_property", package.get(),
        [range](uasset_package* p, BoolOutputs& o, uasset_error* e) {
            return uasset_package_get_bool_property(p, &range, 0U, &o.value, e);
        },
        [](const BoolOutputs&, const SweepResult&) {}, [](BoolOutputs&) {});
    uint8_t bool_value = 0U;
    CHECK(uasset_package_get_bool_property(package.get(), &range, 0U, &bool_value, nullptr) ==
          UASSET_OK);
    sweep_package_case<BoolOutputs>(
        "uasset_package_set_bool_property", package.get(),
        [range, bool_value](uasset_package* p, BoolOutputs&, uasset_error* e) {
            return uasset_package_set_bool_property(p, &range, 0U, bool_value, e);
        },
        [](const BoolOutputs&, const SweepResult&) {}, [](BoolOutputs&) {});

    struct ByteOutputs {
        uint8_t value = 77U;
    };
    sweep_package_case<ByteOutputs>(
        "uasset_package_get_byte_property", package.get(),
        [range](uasset_package* p, ByteOutputs& o, uasset_error* e) {
            return uasset_package_get_byte_property(p, &range, 1U, &o.value, e);
        },
        [](const ByteOutputs&, const SweepResult&) {}, [](ByteOutputs&) {});
    uint8_t byte_value = 0U;
    CHECK(uasset_package_get_byte_property(package.get(), &range, 1U, &byte_value, nullptr) ==
          UASSET_OK);
    sweep_package_case<ByteOutputs>(
        "uasset_package_set_byte_property", package.get(),
        [range, byte_value](uasset_package* p, ByteOutputs&, uasset_error* e) {
            return uasset_package_set_byte_property(p, &range, 1U, byte_value, e);
        },
        [](const ByteOutputs&, const SweepResult&) {}, [](ByteOutputs&) {});

    struct NameOutputs {
        uasset_name_ref value{};
    };
    sweep_package_case<NameOutputs>(
        "uasset_package_get_name_property", package.get(),
        [range](uasset_package* p, NameOutputs& o, uasset_error* e) {
            return uasset_package_get_name_property(p, &range, 2U, &o.value, e);
        },
        [](const NameOutputs&, const SweepResult&) {}, [](NameOutputs&) {});
    uasset_name_ref name_value{};
    CHECK(uasset_package_get_name_property(package.get(), &range, 2U, &name_value, nullptr) ==
          UASSET_OK);
    sweep_package_case<NameOutputs>(
        "uasset_package_set_name_property", package.get(),
        [range, &name_value](uasset_package* p, NameOutputs&, uasset_error* e) {
            return uasset_package_set_name_property(p, &range, 2U, name_value, e);
        },
        [](const NameOutputs&, const SweepResult&) {}, [](NameOutputs&) {});

    struct NumericOutputs {
        uasset_numeric_value value{};
    };
    sweep_package_case<NumericOutputs>(
        "uasset_package_get_numeric_property", package.get(),
        [range](uasset_package* p, NumericOutputs& o, uasset_error* e) {
            return uasset_package_get_numeric_property(p, &range, 3U, &o.value, e);
        },
        [](const NumericOutputs&, const SweepResult&) {}, [](NumericOutputs&) {});
    uasset_numeric_value numeric_value{};
    CHECK(uasset_package_get_numeric_property(package.get(), &range, 3U, &numeric_value, nullptr) ==
          UASSET_OK);
    sweep_package_case<NumericOutputs>(
        "uasset_package_set_numeric_property", package.get(),
        [range, &numeric_value](uasset_package* p, NumericOutputs&, uasset_error* e) {
            return uasset_package_set_numeric_property(p, &range, 3U, &numeric_value, e);
        },
        [](const NumericOutputs&, const SweepResult&) {}, [](NumericOutputs&) {});

    struct SimplePropertyCountOutputs {
        uint32_t count = 77U;
    };
    sweep_package_case<SimplePropertyCountOutputs>(
        "uasset_package_property_count", package.get(),
        [](uasset_package* p, SimplePropertyCountOutputs& o, uasset_error* e) {
            return uasset_package_property_count(p, 0U, &o.count, e);
        },
        [](const SimplePropertyCountOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.count == 4U);
            }
        },
        [](SimplePropertyCountOutputs&) {});
    sweep_package_case<OneString>(
        "uasset_package_get_property_name", package.get(),
        [](uasset_package* p, OneString& o, uasset_error* e) {
            return uasset_package_get_property_name(p, 0U, 0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    struct SimpleBoolOutputs {
        uint8_t value = 77U;
    };
    sweep_package_case<SimpleBoolOutputs>(
        "uasset_package_get_property_bool", package.get(),
        [](uasset_package* p, SimpleBoolOutputs& o, uasset_error* e) {
            return uasset_package_get_property_bool(p, 0U, 0U, &o.value, e);
        },
        [](const SimpleBoolOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.value == 1U);
            }
        },
        [](SimpleBoolOutputs&) {});
    uint8_t simple_bool = 0U;
    CHECK(uasset_package_get_property_bool(package.get(), 0U, 0U, &simple_bool, nullptr) ==
          UASSET_OK);
    const uint8_t simple_bool_replacement = simple_bool == 0U ? 1U : 0U;
    sweep_package_case<SimpleBoolOutputs>(
        "uasset_package_set_property_bool", package.get(),
        [simple_bool_replacement](uasset_package* p, SimpleBoolOutputs&, uasset_error* e) {
            return uasset_package_set_property_bool(p, 0U, 0U, simple_bool_replacement, e);
        },
        [](const SimpleBoolOutputs&, const SweepResult&) {}, [](SimpleBoolOutputs&) {});

    struct SimpleInt32Outputs {
        int32_t value = 77;
    };
    sweep_package_case<SimpleInt32Outputs>(
        "uasset_package_get_property_int32", package.get(),
        [](uasset_package* p, SimpleInt32Outputs& o, uasset_error* e) {
            return uasset_package_get_property_int32(p, 0U, 3U, &o.value, e);
        },
        [](const SimpleInt32Outputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.value == 42);
            }
        },
        [](SimpleInt32Outputs&) {});
    int32_t simple_int32 = 0;
    CHECK(uasset_package_get_property_int32(package.get(), 0U, 3U, &simple_int32, nullptr) ==
          UASSET_OK);
    const int32_t simple_int32_replacement = simple_int32 + 1;
    sweep_package_case<SimpleInt32Outputs>(
        "uasset_package_set_property_int32", package.get(),
        [simple_int32_replacement](uasset_package* p, SimpleInt32Outputs&, uasset_error* e) {
            return uasset_package_set_property_int32(p, 0U, 3U, simple_int32_replacement, e);
        },
        [](const SimpleInt32Outputs&, const SweepResult&) {}, [](SimpleInt32Outputs&) {});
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
    uasset_package* package = uasset_package_create(nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_ftext_decode_gates gates{};
    gates.struct_size = static_cast<uint32_t>(sizeof(gates));
    uint8_t value[256] = {};
    const size_t value_size = build_base_ftext(value, 0U, "NS", "Key", "Hello");
    struct FTextOutputs {
        uasset_property_value* decoded = nullptr;
        size_t consumed = 77U;
    };
    sweep_package_case<FTextOutputs>(
        "uasset_package_decode_ftext_value", package,
        [&value, value_size, &gates](uasset_package* p, FTextOutputs& o, uasset_error* e) {
            return uasset_package_decode_ftext_value(p, value, value_size, &gates, &o.decoded,
                                                     &o.consumed, e);
        },
        [](const FTextOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.decoded != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.decoded == nullptr);
            }
        },
        [](FTextOutputs& o) {
            if (o.decoded != nullptr) {
                uasset_property_value_release(o.decoded);
            }
        });

    uint8_t argument_value[16] = {};
    size_t argument_size = 0U;
    argument_value[argument_size++] = 5U;
    argument_size = pv_u64(argument_value, argument_size, 9U);
    sweep_package_case<FTextOutputs>(
        "uasset_package_decode_ftext_argument_value", package,
        [&argument_value, argument_size, &gates](uasset_package* p, FTextOutputs& o,
                                                 uasset_error* e) {
            return uasset_package_decode_ftext_argument_value(p, argument_value, argument_size,
                                                              &gates, &o.decoded, &o.consumed, e);
        },
        [](const FTextOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.decoded != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.decoded == nullptr);
            }
        },
        [](FTextOutputs& o) {
            if (o.decoded != nullptr) {
                uasset_property_value_release(o.decoded);
            }
        });

    uint8_t argument_data[256] = {};
    size_t data_size = pv_fstring_ansi(argument_data, 0U, "Arg");
    data_size = build_base_ftext(argument_data, data_size, "", "", "Body");
    uasset_ftext_decode_gates explicit_gates = gates;
    explicit_gates.argument_name_is_fstring = UASSET_FTEXT_GATE_PRESENT;
    explicit_gates.argument_data_has_variant_type = UASSET_FTEXT_GATE_ABSENT;
    sweep_package_case<FTextOutputs>(
        "uasset_package_decode_ftext_argument_data", package,
        [&argument_data, data_size, &explicit_gates](uasset_package* p, FTextOutputs& o,
                                                     uasset_error* e) {
            return uasset_package_decode_ftext_argument_data(
                p, argument_data, data_size, &explicit_gates, &o.decoded, &o.consumed, e);
        },
        [](const FTextOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.decoded != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.decoded == nullptr);
            }
        },
        [](FTextOutputs& o) {
            if (o.decoded != nullptr) {
                uasset_property_value_release(o.decoded);
            }
        });
    uasset_package_release(package);
}

/** Sweeps tagged value edit preparation over a reopened synthetic package. */
void sweep_prepare_tagged_edit() {
    uasset_package* package = make_edit_fixture();
    if (package == nullptr) {
        return;
    }
    struct EditOutputs {
        uasset_tagged_value_edit* edit = nullptr;
    };
    // The first successful preparation lazily binds a package-owned edit
    // identity; establish it before measuring the sweep baseline so each
    // iteration's failures and cleanup are compared against a stable package.
    EditOutputs warmup{};
    uasset_error warmup_error{};
    if (uasset_package_prepare_tagged_value_edit(package, 0U, 0U, &warmup.edit, &warmup_error) ==
        UASSET_OK) {
        uasset_tagged_value_edit_release(warmup.edit);
    }
    sweep_package_case<EditOutputs>(
        "uasset_package_prepare_tagged_value_edit", package,
        [](uasset_package* p, EditOutputs& o, uasset_error* e) {
            return uasset_package_prepare_tagged_value_edit(p, 0U, 0U, &o.edit, e);
        },
        [](const EditOutputs& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.edit != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.edit == nullptr);
            }
        },
        [](EditOutputs& o) {
            if (o.edit != nullptr) {
                uasset_tagged_value_edit_release(o.edit);
            }
        });
    uasset_package_release(package);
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
