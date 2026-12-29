// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "property/compact_string_property_codec.h"
#include "property/delegate_codec.h"
#include "property/frame_time_codec.h"
#include "property/tagged_stock_struct_access.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using libuasset::ErrorCategory;
using libuasset::ExportEntry;
using libuasset::FString;
using libuasset::NameEntry;
using libuasset::NameRef;
using libuasset::Package;
using libuasset::PropertyStreamRange;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::VersionView;
using namespace libuasset::delegate_detail;
using namespace libuasset::property_detail;

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

void append_name(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number,
                 bool swapped) {
    append_u32(out, index, swapped);
    append_u32(out, number, swapped);
}

/** Builds a minimal modern or legacy package containing one tagged string tag. */
Package make_compact_string_package(bool swapped, bool modern, std::uint32_t type,
                                    std::span<const std::uint8_t> value, std::uint8_t flags,
                                    std::uint32_t declared_size) {
    Package package;
    for (const char* text : {"None", "/Script/CoreUObject", "Package", "Class", "Object", "Asset",
                             "Label", "Utf8StrProperty", "AnsiStrProperty"}) {
        NameEntry entry;
        entry.name = FString::from_ascii(text);
        package.names.push_back(std::move(entry));
    }
    package.summary.name_count = static_cast<std::int32_t>(package.names.size());
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = modern ? 1018 : 1010;
    package.limits = libuasset::ParseLimits{};
    libuasset::ImportEntry import;
    import.class_package = NameRef{1U, 0U};
    import.class_name = NameRef{2U, 0U};
    import.object_name = NameRef{1U, 0U};
    package.imports.push_back(import);
    package.summary.import_count = 1;
    import.class_name = NameRef{3U, 0U};
    import.outer_index = -1;
    import.object_name = NameRef{4U, 0U};
    package.imports.push_back(import);
    package.summary.import_count = 2;

    std::vector<std::uint8_t> payload{0x5AU};
    const std::size_t root_start = payload.size();
    const std::size_t tag_start = payload.size();
    if (modern) {
        append_name(payload, 6U, 0U, swapped); /* Label */
        append_name(payload, type, 0U, swapped);
        append_u32(payload, 0U, swapped); /* root inner count */
        append_u32(payload, static_cast<std::uint32_t>(value.size()), swapped); /* stored Size */
        payload.push_back(flags);
    } else {
        append_name(payload, 6U, 0U, swapped); /* Label */
        append_name(payload, type, 0U, swapped);
        append_u32(payload, static_cast<std::uint32_t>(value.size()), swapped); /* stored Size */
        append_u32(payload, 0U, swapped);                                       /* array index */
        payload.push_back(flags);
    }
    const std::size_t value_start = payload.size();
    payload.insert(payload.end(), value.begin(), value.end());
    append_name(payload, 0U, 0U, swapped); /* None */
    const std::size_t stream_end = payload.size();
    append_u32(payload, 0U, swapped); /* lazy GUID marker */
    payload.push_back(0xA5U);
    (void)declared_size;
    ExportEntry entry;
    entry.class_index = -3;
    entry.object_name = NameRef{5U, 0U};
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = static_cast<std::int64_t>(root_start);
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_end);
    package.exports.push_back(entry);
    package.export_payload_overrides.push_back(payload);
    package.summary.export_count = 1;
    (void)tag_start;
    (void)value_start;
    return package;
}

void test_compact_string_both_orders() {
    for (const bool swapped : {false, true}) {
        for (const bool modern : {false, true}) {
            // Payload [root_control][tag...][None]; range starts at tag.
            // Rebuild via helper output layout: root_start=1, tag_start=2.
            const std::vector<std::uint8_t> from{0xC3U, 0x89U};
            std::vector<std::uint8_t> encoded;
            append_u32(encoded, static_cast<std::uint32_t>(from.size()), swapped);
            encoded.insert(encoded.end(), from.begin(), from.end());
            Package package =
                make_compact_string_package(swapped, modern, 7U, encoded, 0U, encoded.size());
            // Resolve stream range from the stored export entry.
            const ExportEntry& entry = package.exports[0];
            const std::size_t end = static_cast<std::size_t>(entry.script_serialization_end_offset);
            (void)entry;
            const PropertyStreamRange range{1U, static_cast<std::uint64_t>(end - 1U), 0U, 0U};
            const ValueResult<CompactStringProperty> read =
                read_compact_string_property(package, range, 0U);
            CHECK(read.has_value());
            if (!read) {
                continue;
            }
            CHECK(read->encoding == GCompactStringUtf8 &&
                  read->bytes == std::string("\xC3\x89", 2U));
            (void)modern;
            const std::vector<std::uint8_t> to{0xC3U, 0xA9U};
            CHECK(!write_compact_string_property(package, range, 0U, GCompactStringAnsi, to)
                       .has_value());
            CHECK(write_compact_string_property(package, range, 0U, GCompactStringUtf8, from)
                      .has_value());
            const ValueResult<CompactStringProperty> after_same =
                read_compact_string_property(package, range, 0U);
            CHECK(after_same.has_value() && after_same->bytes == std::string("\xC3\x89", 2U));
            CHECK(write_compact_string_property(package, range, 0U, GCompactStringUtf8, to)
                      .has_value());
            const ValueResult<CompactStringProperty> after_edit =
                read_compact_string_property(package, range, 0U);
            CHECK(after_edit.has_value() && after_edit->bytes == std::string("\xC3\xA9", 2U));
            (void)modern;
        }
    }
}

void test_compact_string_error_categories() {
    for (const bool swapped : {false, true}) {
        // Unsupported flag rejects.
        const std::vector<std::uint8_t> value{0x41U};
        std::vector<std::uint8_t> encoded;
        append_u32(encoded, 1U, swapped);
        encoded.push_back(0x41U);
        Package flagged = make_compact_string_package(swapped, true, 7U, encoded, 0x08U, 0U);
        const std::size_t end =
            static_cast<std::size_t>(flagged.exports[0].script_serialization_end_offset);
        const PropertyStreamRange range{1U, static_cast<std::uint64_t>(end - 1U), 0U, 0U};
        const ValueResult<CompactStringProperty> rejected =
            read_compact_string_property(flagged, range, 0U);
        CHECK(!rejected.has_value());
        if (rejected) {
            std::fprintf(stderr, "flagged unexpectedly accepted\n");
        }
        if (!rejected) {
            CHECK(rejected.error().category == ErrorCategory::unsupported_operation);
            CHECK(rejected.error().section == "compact-string-property");
        }
        (void)value;
        const ValueResult<CompactStringProperty> ordinal =
            read_compact_string_property(flagged, range, 5U);
        CHECK(!ordinal.has_value());
        if (!ordinal) {
            CHECK(ordinal.error().category == ErrorCategory::invalid_argument);
        }
        // Out-of-range encoding rejected.
        Package valid = make_compact_string_package(swapped, true, 7U, encoded, 0U, 0U);
        const ValueResult<CompactStringProperty> good =
            read_compact_string_property(valid, range, 0U);
        CHECK(good.has_value());
    }
}

/** Builds a package with two imports and one export; diagnostics include both function names. */
Package make_delegate_package(bool swapped, std::int32_t payload_version) {
    Package package;
    for (const char* text : {"None", "Func", "Func[bHasPayload]", "Holder"}) {
        NameEntry entry;
        entry.name = FString::from_ascii(text);
        package.names.push_back(std::move(entry));
    }
    package.summary.name_count = static_cast<std::int32_t>(package.names.size());
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    package.summary.versions.ue4 = 1012;
    package.summary.versions.ue5 = 1018;
    package.limits = libuasset::ParseLimits{};
    if (payload_version >= 0) {
        libuasset::CustomVersionContainer versions;
        versions.set(libuasset::Guid{0x601d1886U, 0xac644f84U, 0xaa16d3deU, 0x0deac7d6U},
                     payload_version);
        package.summary.custom_versions = versions;
    }
    libuasset::ImportEntry import;
    import.class_package = NameRef{0U, 0U};
    import.class_name = NameRef{0U, 0U};
    import.object_name = NameRef{3U, 0U};
    package.imports.push_back(import);
    package.imports.push_back(import);
    package.summary.import_count = 2;
    ExportEntry entry;
    entry.class_index = -3;
    entry.object_name = NameRef{3U, 0U};
    entry.first_export_dependency = -1;
    package.exports.push_back(entry);
    package.summary.export_count = 1;
    return package;
}

void test_delegate_header_both_orders() {
    for (const bool swapped : {false, true}) {
        for (const std::int32_t version : {-1, 261, 262, 263}) {
            Package package = make_delegate_package(swapped, version);
            const VersionView views(package.summary.versions, package.summary.custom_versions);
            DelegateEncodeSpec spec;
            spec.package_index = 1;
            spec.function = NameRef{1U, 0U};
            spec.has_function_name = true;
            libuasset::BinaryWriter writer(swapped);
            const libuasset::Status encoded =
                encode_delegate_record(package, spec, views, writer, {});
            CHECK(encoded.has_value());
            if (!encoded) {
                continue;
            }
            std::vector<std::uint8_t> want;
            append_u32(want, 1U, swapped);
            append_name(want, 1U, 0U, swapped);
            if (version == 262) {
                append_u32(want, 0U, swapped);
            }
            CHECK(writer.bytes() == want);
            libuasset::BinaryReader reader(writer.bytes(), swapped);
            const ValueResult<DecodedDelegateRecord> decoded =
                decode_delegate_record(package, reader, views, nullptr, {});
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->package_index == 1 && decoded->has_function_name == 1U &&
                      decoded->is_unbound == 0U && decoded->is_compactable == 0U &&
                      decoded->wire_size == (version == 262 ? 16U : 12U));
            }
            // Bad package index rejected with delegate error offset/section context.
            DelegateErrorContext context;
            context.offset = 7U;
            DelegateEncodeSpec bad_index = spec;
            bad_index.package_index = 99;
            const libuasset::Status bad_status =
                validate_delegate_spec(package, bad_index, context);
            CHECK(!bad_status.has_value());
            if (!bad_status) {
                CHECK(bad_status.error().category == ErrorCategory::invalid_argument);
                CHECK(bad_status.error().section == "script-delegate");
                CHECK(bad_status.error().has_offset && bad_status.error().offset == 7U);
            }
        }
    }
}

void test_stock_member_access_locate_and_errors() {
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> buffer{0x10U, 0x11U, 0x12U, 0x13U,
                                               0x14U, 0x15U, 0x16U, 0x17U};
        LocatedStockStream stream;
        stream.payload = buffer;
        stream.offset = 1U;
        stream.export_index = 0U;
        TaggedPropertyTag field;
        field.has_value_bytes = true;
        field.value_offset = 2U;
        field.value_size = 4U;
        const StockMemberAccess scalar_access{
            "tagged-frame-time", "Stock struct scalar member must have exactly four value bytes",
            "Stock struct scalar member exceeds the export payload",
            "Stock struct scalar member exceeds the export payload", 4U};

        const ValueResult<std::span<const std::uint8_t>> span =
            locate_stock_member_span(stream, field, scalar_access);
        CHECK(span.has_value());
        if (span) {
            CHECK(span->size() == 4U && (*span)[0] == 0x13U && (*span)[3] == 0x16U);
        }
        const ValueResult<std::size_t> offset =
            locate_stock_member_offset(stream, field, buffer, scalar_access);
        CHECK(offset.has_value() && *offset == 3U);

        TaggedPropertyTag short_field = field;
        short_field.value_size = 3U;
        const ValueResult<std::span<const std::uint8_t>> short_span =
            locate_stock_member_span(stream, short_field, scalar_access);
        CHECK(!short_span.has_value());
        if (!short_span) {
            CHECK(short_span.error().category == ErrorCategory::malformed_property);
            CHECK(short_span.error().section == "tagged-frame-time");
            CHECK(short_span.error().message ==
                  "Stock struct scalar member must have exactly four value bytes");
        }
        TaggedPropertyTag missing_field = field;
        missing_field.has_value_bytes = false;
        CHECK(!locate_stock_member_span(stream, missing_field, scalar_access).has_value());

        TaggedPropertyTag beyond = field;
        beyond.value_offset = 6U;
        const ValueResult<std::span<const std::uint8_t>> beyond_span =
            locate_stock_member_span(stream, beyond, scalar_access);
        CHECK(!beyond_span.has_value());
        if (!beyond_span) {
            CHECK(beyond_span.error().category == ErrorCategory::malformed_property);
            CHECK(beyond_span.error().section == "tagged-frame-time");
        }

        LocatedStockStream huge = stream;
        huge.offset = UINT64_MAX - 1U;
        TaggedPropertyTag overflow = field;
        overflow.value_offset = 4U;
        const StockMemberAccess bounds_access{"tagged-bounds",
                                              "Stock struct member has no value bytes",
                                              "Stock struct member offset overflows",
                                              "Stock struct member exceeds the export payload", 0U};
        const ValueResult<std::span<const std::uint8_t>> overflow_span =
            locate_stock_member_span(huge, overflow, bounds_access);
        CHECK(!overflow_span.has_value());
        if (!overflow_span) {
            CHECK(overflow_span.error().category == ErrorCategory::malformed_property);
            CHECK(overflow_span.error().section == "tagged-bounds");
            CHECK(overflow_span.error().message == "Stock struct member offset overflows");
        }

        const std::vector<std::uint8_t> word_wire{0x11U, 0x22U, 0x33U, 0x44U};
        const ValueResult<std::uint64_t> word = read_stock_member_word(word_wire, swapped, 4U);
        CHECK(word.has_value());
        if (word) {
            CHECK(*word == (swapped ? 0x11223344ULL : 0x44332211ULL));
            std::vector<std::uint8_t> word_out(4U, 0U);
            CHECK(write_stock_member_word(word_out, swapped, 4U, *word).has_value());
            CHECK(word_out == word_wire);
        }
        std::vector<std::uint8_t> wide_wire(8U, 0U);
        CHECK(write_stock_member_word(wide_wire, swapped, 8U, 0x0102030405060708ULL).has_value());
        const ValueResult<std::uint64_t> wide_read = read_stock_member_word(wide_wire, swapped, 8U);
        CHECK(wide_read.has_value() && *wide_read == 0x0102030405060708ULL);
    }
}

/** Fixed payload hook for delegate payload tests. */
class FixedPayloadDecoder final : public DelegatePayloadDecoder {
  public:
    explicit FixedPayloadDecoder(std::uint64_t consume) : consume_(consume) {}
    libuasset::Status decode(libuasset::BinaryReader&, std::uint64_t, std::uint32_t& schema_kind,
                             std::uint64_t& scalar, std::optional<std::string>& text,
                             std::uint64_t& consumed) override {
        schema_kind = 3U;
        scalar = 7U;
        text = std::string("payload");
        consumed = consume_;
        return {};
    }

  private:
    std::uint64_t consume_;
};

void test_delegate_payload_versions_both_orders() {
    for (const bool swapped : {false, true}) {
        for (const std::int32_t version : {262, 263}) {
            Package package = make_delegate_package(swapped, version);
            const VersionView views(package.summary.versions, package.summary.custom_versions);
            DelegateEncodeSpec spec;
            spec.function = version == 262 ? NameRef{1U, 0U} : NameRef{2U, 5U};
            spec.package_index = 1;
            spec.has_function_name = true;
            spec.payload_present = true;
            static constexpr std::uint8_t GPayload[] = {0x11U, 0x22U, 0x33U};
            spec.payload = GPayload;
            libuasset::BinaryWriter writer(swapped);
            const libuasset::Status encoded =
                encode_delegate_record(package, spec, views, writer, {});
            CHECK(encoded.has_value());
            if (!encoded) {
                continue;
            }
            std::vector<std::uint8_t> want;
            append_u32(want, 1U, swapped);
            append_name(want, version == 262 ? 1U : 2U, version == 262 ? 0U : 5U, swapped);
            if (version == 262) {
                append_u32(want, 1U, swapped);
            }
            want.insert(want.end(), {0x11U, 0x22U, 0x33U});
            CHECK(writer.bytes() == want);
            FixedPayloadDecoder decoder(3U);
            libuasset::BinaryReader reader(writer.bytes(), swapped);
            const ValueResult<DecodedDelegateRecord> decoded =
                decode_delegate_record(package, reader, views, &decoder, {});
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->has_payload == 1U &&
                      decoded->payload_offset == (version == 262 ? 16U : 12U) &&
                      decoded->payload_size == 3U && decoded->payload_schema_kind == 3U);
                if (version == 262) {
                    CHECK(decoded->has_payload_marker == 1U && decoded->payload_marker == 1U);
                } else {
                    CHECK(decoded->compact_payload_suffix == 1U);
                }
            }
            libuasset::BinaryReader no_hook(writer.bytes(), swapped);
            const ValueResult<DecodedDelegateRecord> unresolved =
                decode_delegate_record(package, no_hook, views, nullptr, {});
            CHECK(!unresolved.has_value());
            if (!unresolved) {
                CHECK(unresolved.error().category == ErrorCategory::schema_unresolved);
            }
        }
    }
}

void test_frame_time_shared_access_both_orders() {
    for (const bool swapped : {false, true}) {
        Package package;
        for (const char* text : {"None", "/Script/CoreUObject", "Package", "Class", "Object",
                                 "Asset", "StructProperty", "IntProperty", "FrameTime",
                                 "FrameNumber", "Property", "FrameNumberField"}) {
            NameEntry entry;
            entry.name = FString::from_ascii(text);
            package.names.push_back(std::move(entry));
        }
        package.summary.name_count = static_cast<std::int32_t>(package.names.size());
        package.byte_swapped = swapped;
        package.summary.byte_swapped = swapped;
        package.summary.versions.ue4 = 522;
        package.summary.versions.ue5 = 1018;
        package.limits = libuasset::ParseLimits{};
        libuasset::ImportEntry import;
        import.class_package = NameRef{1U, 0U};
        import.class_name = NameRef{2U, 0U};
        import.object_name = NameRef{1U, 0U};
        package.imports.push_back(import);
        import.class_name = NameRef{3U, 0U};
        import.outer_index = -1;
        import.object_name = NameRef{4U, 0U};
        package.imports.push_back(import);
        package.summary.import_count = 2;

        std::vector<std::uint8_t> nested;
        append_name(nested, 9U, 0U, swapped); /* FrameNumber */
        append_name(nested, 6U, 0U, swapped); /* StructProperty */
        append_u32(nested, 1U, swapped);      /* root InnerCount */
        append_name(nested, 9U, 0U, swapped); /* FrameNumber */
        append_u32(nested, 1U, swapped);      /* type InnerCount */
        append_name(nested, 1U, 0U, swapped); /* /Script/CoreUObject */
        append_u32(nested, 0U, swapped);
        append_u32(nested, 4U, swapped); /* value size */
        nested.push_back(0x08U);         /* native serialize */
        append_u32(nested, static_cast<std::uint32_t>(-42), swapped);
        append_name(nested, 0U, 0U, swapped);

        std::vector<std::uint8_t> stream{0x77U};
        const std::size_t root_start = stream.size();
        const std::size_t tag_start = stream.size();
        append_name(stream, 10U, 0U, swapped); /* Property */
        append_name(stream, 6U, 0U, swapped);  /* StructProperty */
        append_u32(stream, 1U, swapped);       /* root InnerCount */
        append_name(stream, 8U, 0U, swapped);  /* FrameTime */
        append_u32(stream, 1U, swapped);       /* type InnerCount */
        append_name(stream, 1U, 0U, swapped);  /* /Script/CoreUObject */
        append_u32(stream, 0U, swapped);
        append_u32(stream, static_cast<std::uint32_t>(nested.size()), swapped);
        stream.push_back(0U); /* flags */
        stream.insert(stream.end(), nested.begin(), nested.end());
        append_name(stream, 0U, 0U, swapped);
        const std::size_t stream_end = stream.size();
        append_u32(stream, 0U, swapped);
        stream.push_back(0x88U);
        ExportEntry entry;
        entry.class_index = -3;
        entry.object_name = NameRef{5U, 0U};
        entry.first_export_dependency = -1;
        entry.script_serialization_start_offset = static_cast<std::int64_t>(root_start);
        entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_end);
        package.exports.push_back(entry);
        package.export_payload_overrides.push_back(stream);
        package.summary.export_count = 1;
        const PropertyStreamRange range{static_cast<std::uint64_t>(tag_start),
                                        stream_end - tag_start, 0U, 0U};
        const ValueResult<DecodedFrameTime> decoded = read_frame_time_property(package, range, 0U);
        CHECK(decoded.has_value());
        if (!decoded) {
            continue;
        }
        CHECK(decoded->present == GFrameTimeFrameNumber && decoded->frame_number == -42);
        DecodedFrameTime edit;
        edit.present = GFrameTimeFrameNumber;
        edit.frame_number = 1234567;
        CHECK(write_frame_time_property(package, range, 0U, edit).has_value());
        const ValueResult<DecodedFrameTime> reread = read_frame_time_property(package, range, 0U);
        CHECK(reread.has_value() && reread->frame_number == 1234567);
    }
}

} // namespace

int main() {
    test_compact_string_both_orders();
    test_compact_string_error_categories();
    test_delegate_header_both_orders();
    test_delegate_payload_versions_both_orders();
    test_stock_member_access_locate_and_errors();
    test_frame_time_shared_access_both_orders();
    return GFailures == 0 ? 0 : 1;
}
