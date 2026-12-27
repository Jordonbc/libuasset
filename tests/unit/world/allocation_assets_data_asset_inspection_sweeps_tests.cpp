// SPDX-License-Identifier: MPL-2.0

#include "support/allocation/allocation_assets_data_inspection_fixtures.h"

#include <libuasset/advanced/assets/data_asset.h>
#include <libuasset/advanced/assets/data_table_inspection.h>
#include <libuasset/advanced/property/values.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

using namespace allocation_assets_fixtures;

namespace data_fixtures = allocation_data_inspection_fixtures;

namespace {

void test_data_asset_sweeps() {
    PackageOwner package = data_fixtures::make_data_asset_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_data_asset* asset = nullptr;
    CHECK(uasset_package_decode_data_asset(package.get(), 0U, &asset, nullptr) == UASSET_OK);
    CHECK(asset != nullptr);
    if (asset == nullptr) {
        return;
    }

    struct InfoOutputs {
        uasset_data_asset_info info{};
    };
    sweep_assets_case<InfoOutputs>(
        "uasset_data_asset_get_info", InfoOutputs{},
        [asset](InfoOutputs& out, uasset_error* error) {
            return uasset_data_asset_get_info(asset, &out.info, error);
        },
        [](const InfoOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.property_count == 3U);
            CHECK(out.info.has_asset_bundle_data == 1U);
        },
        [](InfoOutputs&) {}, false);

    struct FrameOutputs {
        uasset_object_property_frame frame{};
    };
    sweep_assets_case<FrameOutputs>(
        "uasset_data_asset_get_property_frame", FrameOutputs{},
        [asset](FrameOutputs& out, uasset_error* error) {
            return uasset_data_asset_get_property_frame(asset, &out.frame, error);
        },
        [](const FrameOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.frame.struct_size == sizeof(out.frame));
            CHECK(out.frame.stream.length > 0U);
        },
        [](FrameOutputs&) {}, false);

    struct PropertyInfoOutputs {
        uasset_tagged_property_info info{};
    };
    sweep_assets_case<PropertyInfoOutputs>(
        "uasset_data_asset_get_property_info", PropertyInfoOutputs{},
        [asset](PropertyInfoOutputs& out, uasset_error* error) {
            return uasset_data_asset_get_property_info(asset, 0U, &out.info, error);
        },
        [](const PropertyInfoOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.has_value_bytes == 1U);
        },
        [](PropertyInfoOutputs&) {}, false);

    struct ValueBytesOutputs {
        const std::uint8_t* data = nullptr;
        std::size_t size = 0U;
    };
    sweep_assets_case<ValueBytesOutputs>(
        "uasset_data_asset_get_property_value_bytes", ValueBytesOutputs{},
        [asset](ValueBytesOutputs& out, uasset_error* error) {
            return uasset_data_asset_get_property_value_bytes(asset, 0U, &out.data, &out.size,
                                                              error);
        },
        [](const ValueBytesOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.data != nullptr && out.size == 4U);
        },
        [](ValueBytesOutputs&) {}, false);

    struct BundleOutputs {
        std::uint8_t present = 0U;
        std::uint32_t ordinal = 0U;
        uasset_tagged_property_info info{};
        const std::uint8_t* data = nullptr;
        std::size_t size = 0U;
    };
    BundleOutputs bundle_before{};
    bundle_before.present = 9U;
    bundle_before.ordinal = 77U;
    sweep_assets_case<BundleOutputs>(
        "uasset_data_asset_get_asset_bundle_data", bundle_before,
        [asset](BundleOutputs& out, uasset_error* error) {
            return uasset_data_asset_get_asset_bundle_data(asset, &out.present, &out.ordinal,
                                                           &out.info, &out.data, &out.size, error);
        },
        [](const BundleOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.present == 1U && out.ordinal == data_fixtures::GBundleOrdinal);
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.size == sizeof(data_fixtures::GBundleBytes) && out.data != nullptr);
            CHECK(std::memcmp(out.data, data_fixtures::GBundleBytes,
                              sizeof(data_fixtures::GBundleBytes)) == 0);
        },
        [](BundleOutputs&) {}, false);

    struct StringOutputs {
        uasset_string text{};
    };
    sweep_assets_case<StringOutputs>(
        "uasset_data_asset_get_class_path", StringOutputs{},
        [asset](StringOutputs& out, uasset_error* error) {
            return uasset_data_asset_get_class_path(asset, &out.text, error);
        },
        [](const StringOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.text.data != nullptr);
            CHECK(out.text.length == std::strlen("/Script/Engine.PrimaryDataAsset"));
            CHECK(std::memcmp(out.text.data, "/Script/Engine.PrimaryDataAsset", out.text.length) ==
                  0);
        },
        [](StringOutputs& out) { uasset_string_release(&out.text); }, false);
    sweep_assets_case<StringOutputs>(
        "uasset_data_asset_get_object_name", StringOutputs{},
        [asset](StringOutputs& out, uasset_error* error) {
            return uasset_data_asset_get_object_name(asset, &out.text, error);
        },
        [](const StringOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.text.data != nullptr);
            CHECK(out.text.length == std::strlen("PrimaryDataAsset"));
            CHECK(std::memcmp(out.text.data, "PrimaryDataAsset", out.text.length) == 0);
        },
        [](StringOutputs& out) { uasset_string_release(&out.text); }, false);
    sweep_assets_case<StringOutputs>(
        "uasset_data_asset_get_object_path", StringOutputs{},
        [asset](StringOutputs& out, uasset_error* error) {
            return uasset_data_asset_get_object_path(asset, &out.text, error);
        },
        [](const StringOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.text.data != nullptr);
            CHECK(out.text.length == std::strlen("PrimaryDataAsset"));
            CHECK(std::memcmp(out.text.data, "PrimaryDataAsset", out.text.length) == 0);
        },
        [](StringOutputs& out) { uasset_string_release(&out.text); }, false);
    sweep_assets_case<StringOutputs>(
        "uasset_data_asset_get_property_name", StringOutputs{},
        [asset](StringOutputs& out, uasset_error* error) {
            return uasset_data_asset_get_property_name(asset, 1U, &out.text, error);
        },
        [](const StringOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.text.data != nullptr && out.text.length == 5U);
            CHECK(std::memcmp(out.text.data, "Label", 5U) == 0);
        },
        [](StringOutputs& out) { uasset_string_release(&out.text); }, false);

    const std::string long_name(128U, 'Q');
    struct FindOutputs {
        std::uint8_t present = 0U;
        std::uint32_t ordinal = 0U;
        uasset_tagged_property_info info{};
    };
    FindOutputs find_before{};
    find_before.present = 9U;
    find_before.ordinal = 77U;
    sweep_assets_case<FindOutputs>(
        "uasset_data_asset_find_property", find_before,
        [asset, &long_name](FindOutputs& out, uasset_error* error) {
            return uasset_data_asset_find_property(asset, long_name.c_str(), &out.present,
                                                   &out.ordinal, &out.info, error);
        },
        [](const FindOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.present == 0U && out.ordinal == 77U);
            CHECK(out.info.struct_size == 0U);
        },
        [](FindOutputs&) {}, true);

    struct DecodeOutputs {
        uasset_property_value* value = nullptr;
    };
    sweep_assets_case<DecodeOutputs>(
        "uasset_data_asset_decode_property_value", DecodeOutputs{},
        [asset](DecodeOutputs& out, uasset_error* error) {
            return uasset_data_asset_decode_property_value(asset, 0U, &out.value, error);
        },
        [](const DecodeOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.value != nullptr);
        },
        [](DecodeOutputs& out) { uasset_property_value_release(out.value); }, true);

    uasset_data_asset_release(asset);
}

void test_data_table_inspection_sweeps() {
    PackageOwner package = data_fixtures::make_data_table_inspection_package();
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_data_table_inspection* report = nullptr;
    CHECK(uasset_package_inspect_data_table(package.get(), 0U, &report, nullptr) == UASSET_OK);
    CHECK(report != nullptr);
    if (report == nullptr) {
        return;
    }

    struct InfoOutputs {
        uasset_data_table_inspection_info info{};
    };
    sweep_assets_case<InfoOutputs>(
        "uasset_data_table_inspection_get_info", InfoOutputs{},
        [report](InfoOutputs& out, uasset_error* error) {
            return uasset_data_table_inspection_get_info(report, &out.info, error);
        },
        [](const InfoOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.property_count == 5U);
            CHECK(out.info.row_count == 1U);
        },
        [](InfoOutputs&) {}, false);

    struct PropertyOutputs {
        uasset_data_table_property_info info{};
    };
    sweep_assets_case<PropertyOutputs>(
        "uasset_data_table_inspection_get_property", PropertyOutputs{},
        [report](PropertyOutputs& out, uasset_error* error) {
            return uasset_data_table_inspection_get_property(report, 0U, &out.info, error);
        },
        [](const PropertyOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.ordinal == 0U);
            CHECK(out.info.has_decoded_value == 1U);
        },
        [](PropertyOutputs&) {}, false);

    struct StringOutputs {
        uasset_string text{};
    };
    sweep_assets_case<StringOutputs>(
        "uasset_data_table_inspection_get_property_name", StringOutputs{},
        [report](StringOutputs& out, uasset_error* error) {
            return uasset_data_table_inspection_get_property_name(report, 1U, &out.text, error);
        },
        [](const StringOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.text.data != nullptr && out.text.length == 17U);
            CHECK(std::memcmp(out.text.data, "RowStructPathName", 17U) == 0);
        },
        [](StringOutputs& out) { uasset_string_release(&out.text); }, false);
    sweep_assets_case<StringOutputs>(
        "uasset_data_table_inspection_get_property_type_name", StringOutputs{},
        [report](StringOutputs& out, uasset_error* error) {
            return uasset_data_table_inspection_get_property_type_name(report, 1U, &out.text,
                                                                       error);
        },
        [](const StringOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.text.data != nullptr && out.text.length == 11U);
            CHECK(std::memcmp(out.text.data, "StrProperty", 11U) == 0);
        },
        [](StringOutputs& out) { uasset_string_release(&out.text); }, false);

    struct RawOutputs {
        const std::uint8_t* data = nullptr;
        std::size_t size = 0U;
    };
    sweep_assets_case<RawOutputs>(
        "uasset_data_table_inspection_get_property_raw_value", RawOutputs{},
        [report](RawOutputs& out, uasset_error* error) {
            return uasset_data_table_inspection_get_property_raw_value(report, 4U, &out.data,
                                                                       &out.size, error);
        },
        [](const RawOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.data != nullptr && out.size == 4U);
            const std::uint8_t expected[4] = {0xEFU, 0xBEU, 0xADU, 0xDEU};
            CHECK(std::memcmp(out.data, expected, sizeof(expected)) == 0);
        },
        [](RawOutputs&) {}, false);

    struct DecodeOutputs {
        uasset_property_value* value = nullptr;
    };
    sweep_assets_case<DecodeOutputs>(
        "uasset_data_table_inspection_get_property_value", DecodeOutputs{},
        [report](DecodeOutputs& out, uasset_error* error) {
            return uasset_data_table_inspection_get_property_value(report, 1U, &out.value, error);
        },
        [](const DecodeOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.value != nullptr);
        },
        [](DecodeOutputs& out) { uasset_property_value_release(out.value); }, true);

    sweep_assets_case<RawOutputs>(
        "uasset_data_table_inspection_get_data_section_raw", RawOutputs{},
        [report](RawOutputs& out, uasset_error* error) {
            return uasset_data_table_inspection_get_data_section_raw(report, &out.data, &out.size,
                                                                     error);
        },
        [](const RawOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.data != nullptr && out.size > 0U);
        },
        [](RawOutputs&) {}, false);

    struct RowOutputs {
        uasset_data_table_row_info info{};
    };
    sweep_assets_case<RowOutputs>(
        "uasset_data_table_inspection_get_row", RowOutputs{},
        [report](RowOutputs& out, uasset_error* error) {
            return uasset_data_table_inspection_get_row(report, 0U, &out.info, error);
        },
        [](const RowOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.info.struct_size == sizeof(out.info));
            CHECK(out.info.ordinal == 0U);
            CHECK(out.info.raw_size > 0U);
        },
        [](RowOutputs&) {}, false);
    sweep_assets_case<StringOutputs>(
        "uasset_data_table_inspection_get_row_name", StringOutputs{},
        [report](StringOutputs& out, uasset_error* error) {
            return uasset_data_table_inspection_get_row_name(report, 0U, &out.text, error);
        },
        [](const StringOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.text.data != nullptr && out.text.length == 4U);
            CHECK(std::memcmp(out.text.data, "Row1", 4U) == 0);
        },
        [](StringOutputs& out) { uasset_string_release(&out.text); }, false);
    sweep_assets_case<RawOutputs>(
        "uasset_data_table_inspection_get_row_raw_bytes", RawOutputs{},
        [report](RawOutputs& out, uasset_error* error) {
            return uasset_data_table_inspection_get_row_raw_bytes(report, 0U, &out.data, &out.size,
                                                                  error);
        },
        [](const RawOutputs& out, const allocation_test::SweepResult&) {
            CHECK(out.data != nullptr && out.size > 0U);
        },
        [](RawOutputs&) {}, false);

    uasset_data_table_inspection_release(report);
}

} // namespace

int main(int argc, char** argv) {
    const char* output_path =
        argc > 1 ? argv[1] : "allocation_assets_data_asset_inspection_sweeps.out";
    (void)output_path;
    test_data_asset_sweeps();
    test_data_table_inspection_sweeps();
    if (allocation_test::GFailures == 0) {
        std::printf("[PASS] unit.allocation_assets_data_asset_inspection_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d failure(s)\n", allocation_test::GFailures);
    return 1;
}
