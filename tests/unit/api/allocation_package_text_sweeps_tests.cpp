// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/compact_string.h>
#include <libuasset/advanced/property/delegates.h>
#include <libuasset/advanced/property/field_path.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "support/allocation/allocation_assets_fixtures.h"
#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"

using namespace allocation_test;

namespace {

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using FStringOwner = std::unique_ptr<uasset_fstring_value, decltype(&uasset_fstring_release)>;
using PropertyValueOwner =
    std::unique_ptr<uasset_property_value, decltype(&uasset_property_value_release)>;

constexpr std::uint32_t GModernUe5 = 1012U;
constexpr std::int32_t GFtextNoneMarkerVersion = 32;
constexpr std::uint32_t GNoneFlags = 2U;
constexpr std::uint8_t GNoneHistory = 255U;
constexpr std::uint16_t GReplacementUnit = 0x03B2U;
constexpr std::uint32_t GTextFieldName = 6U;
constexpr std::uint32_t GTextTypeName = 7U;
constexpr std::uint32_t GNoneValueName = 0U;
constexpr std::uint32_t GNoneValueType = 0U;
constexpr std::uint8_t GRootByte = 0xABU;
constexpr std::uint8_t GTrailingByte = 0xCDU;
constexpr std::uint32_t GCompactLabel = 6U;
constexpr std::uint32_t GUtf8Type = 7U;
constexpr std::size_t GCompactLength = 2U;
constexpr std::uint32_t GCompactTextSize = sizeof(std::uint32_t) + GCompactLength;
constexpr std::uint8_t GCompactFrom[GCompactLength] = {0xC3U, 0x89U};
constexpr std::uint8_t GCompactTo[GCompactLength] = {0xC3U, 0xA9U};
constexpr std::uint8_t GRootControl = 0x5AU;

constexpr int32_t GForniteDelegateVersion = 263;
const uasset_custom_version_key GForniteKey{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU, 0x0DEAC7D6U};
constexpr libuasset::Guid GForniteGuid{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU, 0x0DEAC7D6U};
constexpr std::uint32_t GDelegateFunctionName = 6U;
constexpr std::uint32_t GDelegateSuffixName = 7U;
constexpr std::uint32_t GDelegateType = 8U;
constexpr std::uint32_t GMulticastType = 9U;
constexpr std::uint32_t GDelegateValueName = 11U;
constexpr std::uint32_t GMulticastValueName = 12U;
constexpr std::uint32_t GDelegateObjectIndex = 1U;
constexpr std::uint32_t GDelegateRecordLength = 12U;
constexpr std::uint32_t GPayloadBytes = 4U;
constexpr std::uint32_t GPayloadScalar = 0x1234U;
constexpr std::uint32_t GHookKind = 9U;

constexpr std::uint32_t GFieldPathName = 13U;
constexpr std::uint32_t GFieldPathType = 14U;
constexpr std::uint32_t GFieldSegmentA = 15U;
constexpr std::uint32_t GFieldOwnerExport = 1U;
constexpr std::int32_t GFieldOwnerGate = 33;

constexpr std::uint32_t GSoftNone = 0U;
constexpr std::uint32_t GSoftCore = 1U;
constexpr std::uint32_t GSoftPackageClass = 2U;
constexpr std::uint32_t GSoftClass = 3U;
constexpr std::uint32_t GSoftObject = 4U;
constexpr std::uint32_t GSoftHolder = 5U;
constexpr std::uint32_t GSoftTag = 6U;
constexpr std::uint32_t GSoftType = 7U;
constexpr std::uint32_t GSoftOwnerPath = 8U;
constexpr std::uint32_t GSoftAsset = 10U;
constexpr std::uint32_t GSoftRenamed = 11U;
constexpr std::size_t GSoftFramePrefix = 1U;
constexpr std::size_t GDirectSoftWidth = 22U;
constexpr std::size_t GIndexedSoftWidth = 4U;
constexpr int32_t GSoftModernVersion = 193;
constexpr std::uint32_t GSoftReplacementIndex = 1U;
const uasset_custom_version_key GSoftFortniteKey{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                 0x0DEAC7D6U};

struct PayloadState {
    std::uint32_t schema_kind = GHookKind;
    std::uint64_t scalar = GPayloadScalar;
    std::size_t consumed = GPayloadBytes;
};

uasset_status decode_payload(void* user_data, const std::uint8_t* data, std::size_t available_size,
                             uasset_delegate_payload_value* out_value, std::size_t* consumed,
                             uasset_error* error) {
    (void)data;
    (void)error;
    const PayloadState* state = static_cast<const PayloadState*>(user_data);
    out_value->schema_kind = state->schema_kind;
    out_value->scalar = state->scalar;
    *consumed = state->consumed <= available_size ? state->consumed : available_size;
    return UASSET_OK;
}

void word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(value >> (8U * byte)));
    }
}

void name(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number, bool swapped) {
    word(out, index, swapped);
    word(out, number, swapped);
}

PackageOwner make_text_package(std::uint32_t ue5, const std::vector<std::uint8_t>& wire,
                               std::int32_t custom_version) {
    return allocation_assets_fixtures::make_ftext_package(ue5, wire, custom_version);
}

FStringOwner make_fstring_utf16(std::uint16_t unit) {
    const uasset_fstring_view view{UASSET_FSTRING_UTF16, 1U, nullptr, &unit};
    uasset_fstring_value* value = nullptr;
    CHECK(uasset_fstring_create(&view, &value, nullptr) == UASSET_OK);
    return FStringOwner(value, uasset_fstring_release);
}

PackageOwner make_ftext_none_string_package(uasset_tagged_stream_range& range) {
    std::vector<std::uint8_t> text;
    word(text, GNoneFlags, false);
    text.push_back(GNoneHistory);
    word(text, 1U, false); /* marker */
    word(text, 0xFFFFFFFEU, false);
    text.push_back(0xA9U);
    text.push_back(0x03U);
    text.push_back(0U);
    text.push_back(0U);
    std::vector<std::uint8_t> wire;
    wire.push_back(GRootByte);
    name(wire, GTextFieldName, 0U, false);
    name(wire, GTextTypeName, 0U, false);
    word(wire, 0U, false);
    word(wire, static_cast<std::uint32_t>(text.size()), false);
    wire.push_back(0U);
    wire.insert(wire.end(), text.begin(), text.end());
    name(wire, GNoneValueName, GNoneValueType, false);
    range = uasset_tagged_stream_range{1U, wire.size() - 1U, 0U, 0U};
    return make_text_package(GModernUe5, wire, GFtextNoneMarkerVersion);
}

PackageOwner make_compact_package(uasset_tagged_stream_range& range) {
    std::vector<std::uint8_t> wire{GRootControl};
    name(wire, GCompactLabel, 0U, false);
    name(wire, GUtf8Type, 0U, false);
    word(wire, 0U, false);
    word(wire, GCompactTextSize, false);
    wire.push_back(0U);
    word(wire, GCompactLength, false);
    wire.insert(wire.end(), GCompactFrom, GCompactFrom + GCompactLength);
    name(wire, GNoneValueName, GNoneValueType, false);
    range = uasset_tagged_stream_range{1U, wire.size() - 1U, 0U, 0U};
    wire.push_back(GTrailingByte);
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = static_cast<std::int32_t>(GModernUe5);
    const char* const names[] = {
        "None",  "/Script/CoreUObject", "Package",        "Class", "Object", "Asset",
        "Label", "Utf8StrProperty",     "AnsiStrProperty"};
    std::uint32_t index = 0U;
    for (const char* item : names) {
        CHECK(uasset_package_add_name(package.get(), item, &index, nullptr) == UASSET_OK);
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = 4;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package.get(), &entry, wire.data(), wire.size(), &index,
                                    nullptr) == UASSET_OK);
    return package;
}

PackageOwner make_delegate_package(bool with_export, bool suffix_names) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = static_cast<std::int32_t>(GModernUe5);
    const char* const names[] = {"None",
                                 "/Script/CoreUObject",
                                 "Package",
                                 "Class",
                                 "Object",
                                 "Holder",
                                 "Func",
                                 "Func[bHasPayload]",
                                 "DelegateProperty",
                                 "MulticastInlineDelegateProperty",
                                 "MulticastSparseDelegateProperty",
                                 "DelegateVal",
                                 "MultiVal",
                                 "FieldVal",
                                 "FieldPathProperty",
                                 "SegA",
                                 "SegB",
                                 "Deferred"};
    std::uint32_t index = 0U;
    for (const char* item : names) {
        CHECK(uasset_package_add_name(package.get(), item, &index, nullptr) == UASSET_OK);
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = 4;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    CHECK(uasset_package_declare_custom_version(package.get(), GForniteKey, GForniteDelegateVersion,
                                                nullptr) == UASSET_OK);
    if (with_export) {
        const std::uint8_t holder[] = {0x19U};
        uasset_export_info entry{};
        entry.class_index = -2;
        entry.object_name.index = 5;
        entry.first_export_dependency = -1;
        CHECK(uasset_package_add_export(package.get(), &entry, holder, sizeof(holder), &index,
                                        nullptr) == UASSET_OK);
    } else {
        (void)suffix_names;
    }
    return package;
}

std::vector<std::uint8_t> delegate_record(std::uint32_t object, std::uint32_t function,
                                          std::uint32_t number,
                                          const std::vector<std::uint8_t>& tail) {
    std::vector<std::uint8_t> record;
    word(record, object, false);
    name(record, function, number, false);
    record.insert(record.end(), tail.begin(), tail.end());
    return record;
}

void modern_tag(std::vector<std::uint8_t>& stream, std::uint32_t property, std::uint32_t type,
                const std::vector<std::uint8_t>& value) {
    name(stream, property, 0U, false);
    name(stream, type, 0U, false);
    word(stream, 0U, false);
    word(stream, static_cast<std::uint32_t>(value.size()), false);
    stream.push_back(0U);
    stream.insert(stream.end(), value.begin(), value.end());
}

struct DelegateStream {
    PackageOwner package{nullptr, uasset_package_release};
    std::vector<std::uint8_t> payload;
    uasset_tagged_stream_range range{};
};

DelegateStream make_delegate_stream(std::vector<std::uint8_t> stream) {
    DelegateStream fixture;
    fixture.package = make_delegate_package(false, true);
    if (!fixture.package) {
        return fixture;
    }
    fixture.payload.push_back(0x77U);
    const std::size_t begin = fixture.payload.size();
    fixture.payload.push_back(0U);
    fixture.payload.insert(fixture.payload.end(), stream.begin(), stream.end());
    const std::size_t end = fixture.payload.size();
    word(fixture.payload, 0U, false);
    fixture.payload.push_back(0x88U);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = static_cast<std::int64_t>(begin);
    entry.script_serialization_end_offset = static_cast<std::int64_t>(end);
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_export(fixture.package.get(), &entry, fixture.payload.data(),
                                    fixture.payload.size(), &index, nullptr) == UASSET_OK);
    fixture.range = uasset_tagged_stream_range{begin, end - begin, index, 1U};
    return fixture;
}

struct SoftPathFixture {
    PackageOwner package{nullptr, uasset_package_release};
    std::vector<std::uint8_t> wire;
    uasset_tagged_stream_range range{};
    std::size_t value_start = 0U;
    std::size_t value_size = 0U;
};

std::vector<std::uint8_t> build_soft_wire(bool indexed, std::size_t& value_start,
                                          std::size_t& value_size) {
    std::vector<std::uint8_t> wire{0xAAU};
    name(wire, GSoftTag, 0U, false);
    name(wire, GSoftType, 0U, false);
    word(wire, 0U, false);
    word(wire, static_cast<std::uint32_t>(indexed ? GIndexedSoftWidth : GDirectSoftWidth), false);
    wire.push_back(0U);
    value_start = wire.size();
    if (indexed) {
        word(wire, 0U, false);
    } else {
        name(wire, GSoftOwnerPath, 1U, false);
        name(wire, GSoftAsset, 0U, false);
        word(wire, 2U, false);
        wire.push_back('o');
        wire.push_back('k');
    }
    value_size = wire.size() - value_start;
    name(wire, GSoftNone, 0U, false);
    wire.push_back(0xBEU);
    return wire;
}

SoftPathFixture make_soft_fixture(bool indexed) {
    SoftPathFixture fixture;
    fixture.wire = build_soft_wire(indexed, fixture.value_start, fixture.value_size);
    fixture.range = uasset_tagged_stream_range{GSoftFramePrefix, fixture.wire.size() - 2U, 0U, 0U};
    fixture.package.reset(uasset_package_create(nullptr));
    if (!fixture.package) {
        return fixture;
    }
    CHECK(uasset_package_declare_custom_version(fixture.package.get(), GSoftFortniteKey,
                                                GSoftModernVersion, nullptr) == UASSET_OK);
    const char* const names[] = {
        "None",   "/Script/CoreUObject", "Package",        "Class",       "Object", "Holder",
        "Target", "SoftObjectProperty",  "/Game/Original", "/Game/Other", "Asset",  "Renamed"};
    std::uint32_t index = 0U;
    for (const char* item : names) {
        CHECK(uasset_package_add_name(fixture.package.get(), item, &index, nullptr) == UASSET_OK);
    }
    fixture.package->package.soft_package_references.references.push_back({GSoftOwnerPath, 1});
    if (indexed) {
        std::vector<libuasset::SoftObjectPath>& table =
            fixture.package->package.soft_object_paths.entries;
        libuasset::SoftObjectPath first;
        first.package_name = {GSoftOwnerPath, 1};
        first.asset_name = {GSoftAsset, 0};
        first.sub_path.bytes = "ok";
        table.push_back(first);
        libuasset::SoftObjectPath second;
        second.package_name = {GSoftOwnerPath, 1};
        second.asset_name = {GSoftRenamed, 0};
        second.sub_path.bytes = "different width";
        table.push_back(second);
    }
    uasset_import_info import{};
    import.class_package.index = GSoftCore;
    import.class_name.index = GSoftPackageClass;
    import.object_name.index = GSoftCore;
    CHECK(uasset_package_add_import(fixture.package.get(), &import, &index, nullptr) == UASSET_OK);
    import.class_name.index = GSoftClass;
    import.object_name.index = GSoftObject;
    import.outer_index = -1;
    CHECK(uasset_package_add_import(fixture.package.get(), &import, &index, nullptr) == UASSET_OK);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = GSoftHolder;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = static_cast<std::int64_t>(fixture.range.offset);
    entry.script_serialization_end_offset =
        static_cast<std::int64_t>(fixture.range.offset + fixture.range.length);
    CHECK(uasset_package_add_export(fixture.package.get(), &entry, fixture.wire.data(),
                                    fixture.wire.size(), &index, nullptr) == UASSET_OK);
    fixture.package->package.summary.soft_object_paths_count =
        static_cast<std::int32_t>(fixture.package->package.soft_object_paths.entries.size());
    return fixture;
}

PackageOwner make_field_path_package(uasset_tagged_stream_range& range) {
    std::vector<std::uint8_t> value;
    word(value, 1U, false);
    name(value, GFieldSegmentA, 0U, false);
    word(value, GFieldOwnerExport, false);
    std::vector<std::uint8_t> stream;
    modern_tag(stream, GFieldPathName, GFieldPathType, value);
    name(stream, GNoneValueName, GNoneValueType, false);
    DelegateStream fixture = make_delegate_stream(stream);
    if (!fixture.package) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    fixture.package->package.summary.custom_versions.set(GForniteGuid, GFieldOwnerGate);
    range = fixture.range;
    return std::move(fixture.package);
}

void sweep_ftext_histories() {
    allocation_assets_fixtures::FtextFixture base =
        allocation_assets_fixtures::make_ftext_base_fixture();
    CHECK(base.package != nullptr);
    if (base.package) {
        struct BaseOutput {
            uasset_ftext_base_value* value = nullptr;
        };
        sweep_package_case<BaseOutput>(
            "uasset_package_get_ftext_base", base.package.get(),
            [&base](uasset_package* p, BaseOutput& o, uasset_error* e) {
                return uasset_package_get_ftext_base(p, &base.range, 0U, &o.value, e);
            },
            [](const BaseOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value != nullptr);
                } else if (!r.escaped_exception) {
                    CHECK(o.value == nullptr);
                }
            },
            [](BaseOutput& o) { uasset_ftext_base_release(o.value); });
        FStringOwner replacement = make_fstring_utf16(GReplacementUnit);
        struct NoOutput {
            std::uint8_t unused = 0U;
        };
        sweep_package_case<NoOutput>(
            "uasset_package_set_ftext_base_source", base.package.get(),
            [&base, &replacement](uasset_package* p, NoOutput&, uasset_error* e) {
                return uasset_package_set_ftext_base_source(p, &base.range, 0U, replacement.get(),
                                                            e);
            },
            [](const NoOutput&, const SweepResult&) {}, [](NoOutput&) {});
    }

    allocation_assets_fixtures::FtextFixture none =
        allocation_assets_fixtures::make_ftext_none_fixture();
    CHECK(none.package != nullptr);
    if (none.package) {
        struct NoneOutput {
            uasset_ftext_none_value* value = nullptr;
        };
        sweep_package_case<NoneOutput>(
            "uasset_package_get_ftext_none", none.package.get(),
            [&none](uasset_package* p, NoneOutput& o, uasset_error* e) {
                return uasset_package_get_ftext_none(p, &none.range, 0U, &o.value, e);
            },
            [](const NoneOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value != nullptr);
                } else if (!r.escaped_exception) {
                    CHECK(o.value == nullptr);
                }
            },
            [](NoneOutput& o) { uasset_ftext_none_release(o.value); });
    }
    uasset_tagged_stream_range none_range{};
    PackageOwner none_package = make_ftext_none_string_package(none_range);
    CHECK(none_package != nullptr);
    if (none_package) {
        FStringOwner replacement = make_fstring_utf16(GReplacementUnit);
        struct NoOutput {
            std::uint8_t unused = 0U;
        };
        sweep_package_case<NoOutput>(
            "uasset_package_set_ftext_none_string", none_package.get(),
            [none_range, &replacement](uasset_package* p, NoOutput&, uasset_error* e) {
                return uasset_package_set_ftext_none_string(p, &none_range, 0U, replacement.get(),
                                                            e);
            },
            [](const NoOutput&, const SweepResult&) {}, [](NoOutput&) {});
    }

    allocation_assets_fixtures::FtextFixture table =
        allocation_assets_fixtures::make_ftext_table_fixture();
    CHECK(table.package != nullptr);
    if (table.package) {
        struct TableOutput {
            uasset_ftext_table_value* value = nullptr;
        };
        sweep_package_case<TableOutput>(
            "uasset_package_get_ftext_table", table.package.get(),
            [&table](uasset_package* p, TableOutput& o, uasset_error* e) {
                return uasset_package_get_ftext_table(p, &table.range, 0U, &o.value, e);
            },
            [](const TableOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value != nullptr);
                } else if (!r.escaped_exception) {
                    CHECK(o.value == nullptr);
                }
            },
            [](TableOutput& o) { uasset_ftext_table_release(o.value); });
        FStringOwner replacement = make_fstring_utf16(GReplacementUnit);
        struct NoOutput {
            std::uint8_t unused = 0U;
        };
        sweep_package_case<NoOutput>(
            "uasset_package_set_ftext_table_key", table.package.get(),
            [&table, &replacement](uasset_package* p, NoOutput&, uasset_error* e) {
                return uasset_package_set_ftext_table_key(p, &table.range, 0U, replacement.get(),
                                                          e);
            },
            [](const NoOutput&, const SweepResult&) {}, [](NoOutput&) {});
    }

    if (base.package) {
        struct TextOutput {
            uasset_property_value* value = nullptr;
        };
        sweep_package_case<TextOutput>(
            "uasset_package_get_ftext_property_value", base.package.get(),
            [&base](uasset_package* p, TextOutput& o, uasset_error* e) {
                return uasset_package_get_ftext_property_value(p, &base.range, 0U, nullptr,
                                                               &o.value, e);
            },
            [](const TextOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value != nullptr);
                } else if (!r.escaped_exception) {
                    CHECK(o.value == nullptr);
                }
            },
            [](TextOutput& o) { uasset_property_value_release(o.value); });
    }
}

void sweep_compact_strings() {
    uasset_tagged_stream_range range{};
    PackageOwner package = make_compact_package(range);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    struct CompactOutput {
        std::uint32_t encoding = 77U;
        std::uint8_t* bytes = nullptr;
        std::size_t size = 77U;
    };
    sweep_package_case<CompactOutput>(
        "uasset_package_get_compact_string_property", package.get(),
        [range](uasset_package* p, CompactOutput& o, uasset_error* e) {
            return uasset_package_get_compact_string_property(p, &range, 0U, &o.encoding, &o.bytes,
                                                              &o.size, e);
        },
        [](const CompactOutput& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.encoding == UASSET_COMPACT_STRING_UTF8 && o.bytes != nullptr &&
                      o.size == GCompactLength);
            } else if (!r.escaped_exception) {
                CHECK(o.bytes == nullptr);
            }
        },
        [](CompactOutput& o) { uasset_buffer_release(o.bytes); });
    struct NoOutput {
        std::uint8_t unused = 0U;
    };
    sweep_package_case<NoOutput>(
        "uasset_package_set_compact_string_property", package.get(),
        [range](uasset_package* p, NoOutput&, uasset_error* e) {
            return uasset_package_set_compact_string_property(
                p, &range, 0U, UASSET_COMPACT_STRING_UTF8, GCompactTo, GCompactLength, e);
        },
        [](const NoOutput&, const SweepResult&) {}, [](NoOutput&) {});
}

void sweep_delegates() {
    PackageOwner package = make_delegate_package(true, true);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::vector<std::uint8_t> tail(GPayloadBytes, 0x5AU);
    const std::vector<std::uint8_t> suffix_record =
        delegate_record(GDelegateObjectIndex, GDelegateSuffixName, 0U, tail);
    PayloadState state{};
    uasset_delegate_payload_hook hook{};
    hook.struct_size = sizeof(hook);
    hook.user_data = &state;
    hook.decode = decode_payload;
    struct ScriptOutput {
        uasset_script_delegate_value value{};
        std::size_t consumed = 77U;
    };
    sweep_package_case<ScriptOutput>(
        "uasset_package_decode_script_delegate", package.get(),
        [&suffix_record, &hook](uasset_package* p, ScriptOutput& o, uasset_error* e) {
            return uasset_package_decode_script_delegate(
                p, suffix_record.data(), suffix_record.size(), &hook, &o.value, &o.consumed, e);
        },
        [](const ScriptOutput& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.consumed == GDelegateRecordLength + GPayloadBytes);
            }
        },
        [](ScriptOutput& o) { uasset_script_delegate_value_release(&o.value); });

    std::vector<std::uint8_t> multicast;
    word(multicast, 1U, false);
    const std::vector<std::uint8_t> bound =
        delegate_record(GDelegateObjectIndex, GDelegateFunctionName, 0U, {});
    multicast.insert(multicast.end(), bound.begin(), bound.end());
    struct ListOutput {
        uasset_delegate_list_value* list = nullptr;
    };
    sweep_package_case<ListOutput>(
        "uasset_package_decode_multicast_delegate", package.get(),
        [&multicast](uasset_package* p, ListOutput& o, uasset_error* e) {
            return uasset_package_decode_multicast_delegate(p, multicast.data(), multicast.size(),
                                                            nullptr, &o.list, e);
        },
        [](const ListOutput& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.list != nullptr && uasset_delegate_list_count(o.list) == 1U);
            } else if (!r.escaped_exception) {
                CHECK(o.list == nullptr);
            }
        },
        [](ListOutput& o) { uasset_delegate_list_release(o.list); });

    std::vector<std::uint8_t> values;
    const std::vector<std::uint8_t> single_record =
        delegate_record(GDelegateObjectIndex, GDelegateFunctionName, 0U, {});
    modern_tag(values, GDelegateValueName, GDelegateType, single_record);
    std::vector<std::uint8_t> multi;
    word(multi, 1U, false);
    multi.insert(multi.end(), single_record.begin(), single_record.end());
    modern_tag(values, GMulticastValueName, GMulticastType, multi);
    name(values, GNoneValueName, GNoneValueType, false);
    DelegateStream stream = make_delegate_stream(values);
    CHECK(stream.package != nullptr);
    if (stream.package) {
        struct SingleOutput {
            uasset_script_delegate_value value{};
        };
        sweep_package_case<SingleOutput>(
            "uasset_package_get_delegate_property", stream.package.get(),
            [&stream](uasset_package* p, SingleOutput& o, uasset_error* e) {
                return uasset_package_get_delegate_property(p, &stream.range, 0U, nullptr, &o.value,
                                                            e);
            },
            [](const SingleOutput&, const SweepResult&) {},
            [](SingleOutput& o) { uasset_script_delegate_value_release(&o.value); });
        sweep_package_case<ListOutput>(
            "uasset_package_get_multicast_delegate_property", stream.package.get(),
            [&stream](uasset_package* p, ListOutput& o, uasset_error* e) {
                return uasset_package_get_multicast_delegate_property(p, &stream.range, 1U, nullptr,
                                                                      &o.list, e);
            },
            [](const ListOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.list != nullptr && uasset_delegate_list_count(o.list) == 1U);
                } else if (!r.escaped_exception) {
                    CHECK(o.list == nullptr);
                }
            },
            [](ListOutput& o) { uasset_delegate_list_release(o.list); });
    }
}

void sweep_field_path() {
    uasset_tagged_stream_range range{};
    PackageOwner package = make_field_path_package(range);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    struct PathOutput {
        uasset_field_path_value* value = nullptr;
    };
    sweep_package_case<PathOutput>(
        "uasset_package_get_field_path_property", package.get(),
        [range](uasset_package* p, PathOutput& o, uasset_error* e) {
            return uasset_package_get_field_path_property(p, &range, 0U, &o.value, e);
        },
        [](const PathOutput& o, const SweepResult& r) {
            if (r.status == UASSET_OK) {
                CHECK(o.value != nullptr);
            } else if (!r.escaped_exception) {
                CHECK(o.value == nullptr);
            }
        },
        [](PathOutput& o) { uasset_field_path_release(o.value); });
}

void sweep_soft_paths() {
    SoftPathFixture direct = make_soft_fixture(false);
    CHECK(direct.package != nullptr);
    if (direct.package) {
        struct DecodedOutput {
            uasset_soft_path_decoded value{};
        };
        struct ValueOutput {
            uasset_soft_path_value value{};
        };
        const std::uint8_t* value_data = direct.wire.data() + direct.value_start;
        sweep_package_case<ValueOutput>(
            "uasset_package_decode_soft_path_value", direct.package.get(),
            [value_data, &direct](uasset_package* p, ValueOutput& o, uasset_error* e) {
                return uasset_package_decode_soft_path_value(p, value_data, direct.value_size,
                                                             &o.value, e);
            },
            [](const ValueOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value.table_index == -1);
                }
            },
            [](ValueOutput& o) { uasset_string_release(&o.value.sub_path); });
        sweep_package_case<DecodedOutput>(
            "uasset_package_decode_soft_path_compat", direct.package.get(),
            [value_data, &direct](uasset_package* p, DecodedOutput& o, uasset_error* e) {
                return uasset_package_decode_soft_path_compat(p, value_data, direct.value_size,
                                                              &o.value, e);
            },
            [](const DecodedOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value.table_index == -1);
                }
            },
            [](DecodedOutput& o) { uasset_soft_path_decoded_release(&o.value); });
        struct SoftOutput {
            uasset_soft_path_value value{};
        };
        sweep_package_case<SoftOutput>(
            "uasset_package_get_soft_path_property", direct.package.get(),
            [&direct](uasset_package* p, SoftOutput& o, uasset_error* e) {
                return uasset_package_get_soft_path_property(p, &direct.range, 0U, &o.value, e);
            },
            [](const SoftOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value.table_index == -1);
                }
            },
            [](SoftOutput& o) { uasset_string_release(&o.value.sub_path); });
        sweep_package_case<DecodedOutput>(
            "uasset_package_get_soft_path_property_compat", direct.package.get(),
            [&direct](uasset_package* p, DecodedOutput& o, uasset_error* e) {
                return uasset_package_get_soft_path_property_compat(p, &direct.range, 0U, &o.value,
                                                                    e);
            },
            [](const DecodedOutput& o, const SweepResult& r) {
                if (r.status == UASSET_OK) {
                    CHECK(o.value.table_index == -1);
                }
            },
            [](DecodedOutput& o) { uasset_soft_path_decoded_release(&o.value); });
        struct NoOutput {
            std::uint8_t unused = 0U;
        };
        const std::uint8_t sub_path[2] = {0xC2U, 0xA9U};
        sweep_package_case<NoOutput>(
            "uasset_package_set_soft_path_property_inline", direct.package.get(),
            [&direct, &sub_path](uasset_package* p, NoOutput&, uasset_error* e) {
                return uasset_package_set_soft_path_property_inline(
                    p, &direct.range, 0U, {GSoftRenamed, 2}, sub_path, sizeof(sub_path), e);
            },
            [](const NoOutput&, const SweepResult&) {}, [](NoOutput&) {});
    }

    SoftPathFixture indexed = make_soft_fixture(true);
    CHECK(indexed.package != nullptr);
    if (indexed.package) {
        struct NoOutput {
            std::uint8_t unused = 0U;
        };
        sweep_package_case<NoOutput>(
            "uasset_package_set_soft_path_property_index", indexed.package.get(),
            [&indexed](uasset_package* p, NoOutput&, uasset_error* e) {
                return uasset_package_set_soft_path_property_index(
                    p, &indexed.range, 0U, static_cast<std::int32_t>(GSoftReplacementIndex), e);
            },
            [](const NoOutput&, const SweepResult&) {}, [](NoOutput&) {});
    }
}

} // namespace

int main() {
    sweep_ftext_histories();
    sweep_compact_strings();
    sweep_delegates();
    sweep_field_path();
    sweep_soft_paths();
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_package_text_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d package text allocation sweep check(s) failed\n", GFailures);
    return 1;
}
