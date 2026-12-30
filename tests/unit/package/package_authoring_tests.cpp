// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "objects/object_payload.h"
#include "package/package_authoring.h"
#include "package/package_authoring_references.h"
#include "package/package_export_metadata.h"
#include "package/package_sections.h"
#include "package/package_writer.h"
#include "property/object_property_frame.h"
#include "property/tagged_stream_writer.h"
#include "support/property/tagged_reconstruction_fixture.h"

namespace {

using namespace libuasset;

using CPackage = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
int GFailures = 0;

void check(bool passed, const char* expression, int line) {
    if (!passed) {
        std::cerr << line << ": " << expression << '\n';
        ++GFailures;
    }
}
#define CHECK(condition) check(static_cast<bool>(condition), #condition, __LINE__)

recon_bytes fixture_payload(bool swapped, const char* text) {
    const recon_bytes value = re_nested_value(text, swapped ? 1 : 0);
    recon_bytes result = re_export(&value, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    // Replace the fixture's lazy GUID annotation with an absent marker so
    // independently authored fixtures do not reuse a GUID.
    std::memset(result.data + result.script_end, 0, 4U);
    result.size = result.script_end + 4U;
    return result;
}

CPackage make_package(bool swapped, const char* first_text, const char* second_text) {
    CPackage handle(uasset_package_create(nullptr), uasset_package_release);
    CHECK(handle != nullptr);
    if (!handle) {
        return handle;
    }
    handle->package.byte_swapped = swapped;
    handle->package.summary.byte_swapped = swapped;
    const recon_bytes first = fixture_payload(swapped, first_text);
    std::uint8_t* later = nullptr;
    std::size_t later_size = 0U;
    recon_bytes second{};
    if (second_text != nullptr) {
        second = fixture_payload(swapped, second_text);
        later = second.data;
        later_size = second.size;
    }
    CHECK(re_add_exports(handle.get(), &first, later, later_size) == UASSET_OK);
    if (second_text != nullptr) {
        CHECK(uasset_package_set_export_payload(handle.get(), 1U, second.data, second.size, 0,
                                                static_cast<std::int64_t>(second.script_end),
                                                nullptr) == UASSET_OK);
    }
    return handle;
}

std::vector<std::uint8_t> serialize_ok(const Package& package) {
    libuasset::WriteOptions options;
    const libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, options);
    CHECK(written.has_value());
    if (!written) {
        std::cerr << written.error().message << '\n';
        return {};
    }
    return written->bytes;
}

libuasset::Package reopen(const std::vector<std::uint8_t>& bytes) {
    libuasset::OpenOptions options;
    options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(bytes, options);
    CHECK(loaded.has_value());
    if (!loaded) {
        std::cerr << loaded.error().message << '\n';
        return {};
    }
    return std::move(*loaded);
}

recon_bytes payload_for(const Package& package, std::uint32_t index) {
    recon_bytes result{};
    std::span<const std::uint8_t> span;
    CHECK(package.get_export_payload(index, span));
    if (span.size() <= sizeof(result.data)) {
        std::memcpy(result.data, span.data(), span.size());
        result.size = span.size();
    }
    return result;
}

void test_programmatic_batch_and_reopen(bool swapped) {
    CPackage handle = make_package(swapped, "FirstText", nullptr);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    PackageTransaction transaction(target);
    std::uint32_t later_name = 0U;
    CHECK(transaction.add_name("AddedExport", later_name).has_value());
    CHECK(later_name == target.names.size());
    std::uint32_t new_import = 0U;
    ImportEntry import;
    import.class_package = {1, 0};
    import.class_name = {3, 0};
    import.outer_index = -1;
    import.object_name = {4, 0};
    CHECK(transaction.add_import(import, new_import).has_value());
    CHECK(new_import == 2U);
    ExportEntry entry = target.exports[0];
    entry.object_name = {static_cast<std::int32_t>(later_name), 0};
    entry.outer_index = 0;
    entry.script_serialization_start_offset = 0;
    const recon_bytes added = fixture_payload(swapped, "AddedPayload");
    entry.script_serialization_end_offset = static_cast<std::int64_t>(added.script_end);
    std::uint32_t out_index = 99U;
    CHECK(transaction
              .add_export(entry, std::span<const std::uint8_t>(added.data, added.size), out_index)
              .has_value());
    CHECK(out_index == 1U);
    // Mutually referencing update after append.
    ExportEntryPatch patch;
    patch.is_asset = true;
    patch.outer_index = 0;
    CHECK(transaction.modify_export(0U, patch).has_value());
    // Mutually referencing batch: new export outer points to appended pair.
    const bool written = transaction.commit().has_value();
    CHECK(written);
    if (!written) {
        return;
    }
    CHECK(target.export_count() == 2U);
    CHECK(target.import_count() == 3U);
    const std::vector<std::uint8_t> bytes = serialize_ok(target);
    CHECK(!bytes.empty());
    const Package reopened = reopen(bytes);
    CHECK(reopened.export_count() == 2U);
    CHECK(reopened.import_count() == 3U);
    CHECK(reopened.exports[0].is_asset);
    const ValueResult<std::string> added_name =
        reopened.names.resolve_utf8(reopened.exports[1].object_name);
    CHECK(added_name.has_value() && *added_name == "AddedExport");
    CHECK(payload_for(reopened, 1U).size == added.size);
}

void test_duplicate_modify_and_remove_programmatic(bool swapped) {
    CPackage handle = make_package(swapped, "AlphaText", "BetaText");
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    PackageTransaction transaction(target);
    std::uint32_t duplicate_index = 0U;
    CHECK(transaction.duplicate_export(0U, duplicate_index).has_value());
    CHECK(duplicate_index == 2U);
    const ValueResult<std::string> duplicated_name =
        transaction.candidate().names.resolve_utf8(transaction.candidate().exports[2U].object_name);
    CHECK(duplicated_name.has_value() && *duplicated_name == "Asset_1");
    // Removing the middle export compacts indices and keeps unique names.
    CHECK(transaction.remove_export(1U).has_value());
    CHECK(transaction.candidate().export_count() == 2U);
    CHECK(transaction.commit().has_value());
    CHECK(target.export_count() == 2U);
    const std::vector<std::uint8_t> bytes = serialize_ok(target);
    const Package reopened = reopen(bytes);
    CHECK(reopened.export_count() == 2U);
    const ValueResult<std::string> first =
        reopened.names.resolve_utf8(reopened.exports[0].object_name);
    const ValueResult<std::string> second =
        reopened.names.resolve_utf8(reopened.exports[1].object_name);
    CHECK(first.has_value() && *first == "Asset");
    CHECK(second.has_value() && *second == "Asset_1");
}

void test_loaded_modify_and_append(bool swapped) {
    CPackage base = make_package(swapped, "LoadedFirst", "LoadedSecond");
    CHECK(base != nullptr);
    if (!base) {
        return;
    }
    const std::vector<std::uint8_t> base_bytes = serialize_ok(base->package);
    CHECK(!base_bytes.empty());
    Package loaded = reopen(base_bytes);
    if (loaded.export_count() != 2U) {
        CHECK(false);
        return;
    }
    Package snapshot = loaded;
    PackageTransaction transaction(loaded);
    ExportEntryPatch patch;
    patch.is_asset = true;
    CHECK(transaction.modify_export(0U, patch).has_value());
    std::uint32_t name_index = 0U;
    CHECK(transaction.add_name("LoadedAppended", name_index).has_value());
    ExportEntry entry = loaded.exports[0];
    entry.object_name = {static_cast<std::int32_t>(name_index), 0};
    const recon_bytes added = fixture_payload(swapped, "LoadedAddedBody");
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(added.script_end);
    std::uint32_t out_index = 0U;
    CHECK(transaction
              .add_export(entry, std::span<const std::uint8_t>(added.data, added.size), out_index)
              .has_value());
    const bool committed = transaction.commit().has_value();
    CHECK(committed);
    if (!committed) {
        return;
    }
    const std::vector<std::uint8_t> bytes = serialize_ok(loaded);
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    const Package reopened = reopen(bytes);
    CHECK(reopened.export_count() == 3U);
    CHECK(reopened.exports[0].is_asset);
    CHECK(reopened.exports[2].class_index == loaded.exports[2].class_index);
    (void)snapshot;
}

void test_loaded_failure_leaves_package_unchanged(bool swapped) {
    CPackage base = make_package(swapped, "StableFirst", nullptr);
    CHECK(base != nullptr);
    if (!base) {
        return;
    }
    const std::vector<std::uint8_t> base_bytes = serialize_ok(base->package);
    Package loaded = reopen(base_bytes);
    const Package snapshot = loaded;
    PackageTransaction transaction(loaded);
    // Replace payload with opaque bytes that the writer cannot prove movable.
    const std::uint8_t opaque[3] = {0x7FU, 0x11U, 0x22U};
    const Status rejected = transaction.set_export_payload(0U, opaque, 0, 0);
    CHECK(!rejected.has_value());
    if (rejected) {
        return;
    }
    CHECK(rejected.error().category == ErrorCategory::preservation);
    // A validation failure on another staged edit also leaves live state intact.
    CHECK(transaction.modify_export(0U, ExportEntryPatch{}).has_value());
    ExportEntryPatch cycle;
    cycle.outer_index = 1;
    CHECK(transaction.modify_export(0U, cycle).has_value());
    const ValueResult<WriteResult> attempted = transaction.commit();
    CHECK(!attempted.has_value());
    if (attempted) {
        return;
    }
    CHECK(loaded.exports == snapshot.exports);
    CHECK(loaded.names == snapshot.names);
    CHECK(loaded.imports == snapshot.imports);
    CHECK(loaded.modified == snapshot.modified);
    CHECK(loaded.reconstruction.present == snapshot.reconstruction.present);
    CHECK(loaded.summary.export_count == snapshot.summary.export_count);
    CHECK(loaded.export_payload_overrides == snapshot.export_payload_overrides);
    // Rollback restores the staged candidate as well.
    transaction.rollback();
    CHECK(transaction.candidate().exports == snapshot.exports);
}

void test_loaded_removal_roundtrip(bool swapped) {
    CPackage base = make_package(swapped, "RemoveLoadedA", "RemoveLoadedB");
    CHECK(base != nullptr);
    if (!base) {
        return;
    }
    const std::vector<std::uint8_t> base_bytes = serialize_ok(base->package);
    Package loaded = reopen(base_bytes);
    if (loaded.export_count() != 2U) {
        CHECK(false);
        return;
    }
    PackageTransaction transaction(loaded);
    CHECK(transaction.remove_export(0U).has_value());
    const ValueResult<WriteResult> commit_result = transaction.commit();
    const bool committed = commit_result.has_value();
    CHECK(committed);
    if (!committed) {
        return;
    }
    const std::vector<std::uint8_t> bytes = serialize_ok(loaded);
    CHECK(!bytes.empty());
    const Package reopened = reopen(bytes);
    CHECK(reopened.export_count() == 1U);
    const ValueResult<std::string> name =
        reopened.names.resolve_utf8(reopened.exports[0].object_name);
    CHECK(name.has_value() && *name == "Later");
}

void test_opaque_removal_refused(bool swapped) {
    CPackage handle = make_package(swapped, "OpaqueFirst", "OpaqueSecond");
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    const std::uint8_t opaque[2] = {0x90U, 0x91U};
    std::uint32_t name_index = 0U;
    CHECK(target.add_name("RawOpaque", name_index).has_value());
    ExportEntry entry = target.exports[0];
    entry.object_name = {static_cast<std::int32_t>(name_index), 0};
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = 0;
    std::uint32_t out_index = 0U;
    // The transaction refuses raw arbitrary semantic payload authoring.
    {
        PackageTransaction raw_attempt(target);
        CHECK(!raw_attempt.add_export(entry, opaque, out_index).has_value());
        const std::uint8_t bad_payload[3] = {0x7FU, 1U, 2U};
        CHECK(!raw_attempt.set_export_payload(0U, bad_payload, 0, 0).has_value());
    }
    // Existing expert raw API remains available; a later remove that relocates
    // the opaque row must fail preservation instead of guessing its indices.
    CHECK(target.add_export(entry, opaque, out_index).has_value());
    CHECK(out_index == 2U);
    PackageTransaction transaction(target);
    const Status removed0 = transaction.remove_export(0U);
    CHECK(!removed0.has_value());
    if (removed0) {
        return;
    }
    CHECK(removed0.error().category == ErrorCategory::preservation);
}

void test_extract_reference_helpers_basic() {
    CPackage handle = make_package(false, "RefsFirst", "RefsSecond");
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    const ValueResult<PackageReferenceCoverage> coverage =
        scan_package_reference_coverage(handle->package);
    CHECK(coverage.has_value());
    if (coverage) {
        CHECK(coverage->payloads_fully_covered);
        CHECK(coverage->undecoded_exports.empty());
    }
}

void test_export_removal_remaps_outer_references(bool swapped) {
    CPackage handle = make_package(swapped, "OuterRefA", "OuterRefB");
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    std::uint32_t third_name = 0U;
    CHECK(target.add_name("ThirdOuter", third_name).has_value());
    ExportEntry third = target.exports[0];
    third.object_name = {static_cast<std::int32_t>(third_name), 0};
    third.outer_index = 1; // references export index 0
    const recon_bytes body = fixture_payload(swapped, "ThirdBody");
    third.script_serialization_start_offset = 0;
    third.script_serialization_end_offset = static_cast<std::int64_t>(body.script_end);
    std::uint32_t out_index = 0U;
    CHECK(target.add_export(third, std::span<const std::uint8_t>(body.data, body.size), out_index)
              .has_value());
    CHECK(out_index == 2U);
    PackageTransaction transaction(target);
    RemoveExportOptions options;
    options.replacement_export_index = 1U;
    const Status remove_status = transaction.remove_export(0U, options);
    CHECK(remove_status.has_value());
    CHECK(transaction.candidate().export_count() == 2U);
    // Export 0 was removed; the former export 1 moved to 0, export 2 moved to 1
    // and its outer reference to old export 0 redirects to replacement old 1.
    CHECK(transaction.candidate().exports[1].outer_index == 1);
    CHECK(transaction.commit().has_value());
    const std::vector<std::uint8_t> bytes = serialize_ok(target);
    const Package reopened = reopen(bytes);
    CHECK(reopened.export_count() == 2U);
    CHECK(reopened.exports[1].outer_index == 1);
}

void test_name_removal_unused_and_used(bool swapped) {
    CPackage handle = make_package(swapped, "NameKeep", nullptr);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    std::uint32_t unused = 0U;
    CHECK(target.add_name("UnusedOnlyName", unused).has_value());
    PackageTransaction transaction(target);
    CHECK(transaction.remove_name(unused).has_value());
    CHECK(transaction.commit().has_value());
    const std::vector<std::uint8_t> bytes = serialize_ok(target);
    const Package reopened = reopen(bytes);
    CHECK(reopened.name_count() == target.name_count());
    // Removing a referenced tag name must be refused cleanly rather than
    // silently retargeting the successor name.
    PackageTransaction used(handle->package);
    const Status removed = used.remove_name(RE_TEXTS);
    CHECK(!removed.has_value());
    if (!removed) {
        CHECK(removed.error().category == ErrorCategory::preservation);
    }
    CHECK(used.candidate().name_count() == handle->package.name_count());
}

void test_dependency_refresh_and_soft_path_transition(bool swapped) {
    CPackage handle = make_package(swapped, "SoftBase", nullptr);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    std::uint32_t soft_property = 0U;
    std::uint32_t soft_type = 0U;
    CHECK(target.add_name("SoftProp", soft_property).has_value());
    CHECK(target.add_name("SoftObjectProperty", soft_type).has_value());
    const std::uint32_t package_name_index =
        static_cast<std::uint32_t>(target.imports[0].object_name.index);
    SoftObjectPath path;
    path.variant = SoftObjectPath::Variant::modern_direct;
    path.package_name = {static_cast<std::int32_t>(package_name_index), 0};
    path.asset_name = {RE_ASSET, 0};
    path.sub_path.bytes = "Sub";
    BinaryWriter value_writer(swapped);
    const VersionView versions(target.summary.versions, target.summary.custom_versions);
    if (!write_soft_object_path(value_writer, path, versions)) {
        CHECK(false);
        return;
    }
    const PropertyTagDescriptor descriptor{
        NameRef{static_cast<std::int32_t>(soft_property), 0},
        TypeNameNode{NameRef{static_cast<std::int32_t>(soft_type), 0}, 0, {}, {}},
        {},
        {},
        {},
        {},
        Guid{},
        {},
        0U,
        false,
        0,
        false,
        Guid{},
        false,
        0U,
        0U,
        false,
        false,
        false,
        false,
        false,
    };
    PropertyTagEncodingContext context;
    context.package = &target;
    TaggedStreamInput stream_input;
    stream_input.class_stream = true;
    PropertyEntryInput entry_input;
    entry_input.tag = descriptor;
    entry_input.value = value_writer.bytes();
    stream_input.entries.push_back(std::move(entry_input));
    const ValueResult<std::vector<std::uint8_t>> script_or =
        encode_tagged_stream(stream_input, context);
    CHECK(script_or.has_value());
    if (!script_or) {
        return;
    }
    ObjectPayloadFrameInput frame;
    frame.has_script = true;
    frame.include_marker = true;
    frame.script = std::span<const std::uint8_t>(script_or->data(), script_or->size());
    const ValueResult<std::vector<std::uint8_t>> payload = compose_object_payload(target, frame);
    CHECK(payload.has_value());
    if (!payload) {
        return;
    }
    std::uint32_t name_index = 0U;
    CHECK(target.add_name("SoftExport", name_index).has_value());
    ExportEntry soft_export = target.exports[0];
    soft_export.object_name = {static_cast<std::int32_t>(name_index), 0};
    soft_export.script_serialization_start_offset = 0;
    soft_export.script_serialization_end_offset = static_cast<std::int64_t>(script_or->size());
    std::uint32_t soft_index = 0U;
    CHECK(target.add_export(soft_export, *payload, soft_index).has_value());
    // The property currently stores the soft path inline (table count zero).
    PackageTransaction transaction(target);
    std::uint32_t table_index = 0U;
    CHECK(transaction.add_soft_object_path(path, table_index).has_value());
    CHECK(table_index == 0U);
    CHECK(transaction.candidate().soft_object_paths.entries.size() == 1U);
    const bool committed = transaction.commit().has_value();
    CHECK(committed);
    if (!committed) {
        return;
    }
    const std::vector<std::uint8_t> bytes = serialize_ok(target);
    const Package reopened = reopen(bytes);
    CHECK(reopened.soft_object_paths.entries.size() == 1U);
    std::span<const std::uint8_t> new_payload;
    CHECK(reopened.get_export_payload(soft_index, new_payload));
    CHECK(new_payload.size() ==
          static_cast<std::size_t>(reopened.exports[soft_index].script_serialization_end_offset) +
              4U);
    // The encoded soft path property now stores the indexed table slot.
    {
        const ValueResult<ObjectPropertyFrameRead> frame =
            read_export_property_frame(reopened, soft_index);
        CHECK(frame.has_value());
        if (frame && !frame->parsed.properties.empty()) {
            const TaggedPropertyTag& tag = frame->parsed.properties[0];
            std::span<const std::uint8_t> payload_span;
            CHECK(reopened.get_export_payload(soft_index, payload_span));
            const std::span<const std::uint8_t> value =
                payload_span.subspan(static_cast<std::size_t>(tag.value_offset),
                                     static_cast<std::size_t>(tag.value_size));
            CHECK(value.size() == 4U);
            std::int32_t encoded_index = -1;
            BinaryReader reader(value, swapped);
            CHECK(reader.read_i32(encoded_index).has_value());
            CHECK(encoded_index == 0);
        }
    }
    // Refreshing dependencies succeeds on typed payloads and the soft-only
    // property produces no hard dependency entries.
    PackageTransaction dependencies(target);
    CHECK(dependencies.refresh_dependencies().has_value());
    CHECK(dependencies.candidate().depends_map.present);
    CHECK(dependencies.candidate().depends_map.export_dependencies.size() ==
          dependencies.candidate().exports.size());
    CHECK(dependencies.candidate().depends_map.export_dependencies[soft_index].empty());
}

void test_nested_metadata_isolation_and_lifecycle(bool swapped) {
    CPackage handle = make_package(swapped, "MetaBase", nullptr);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    GatherableTextData data;
    data.namespace_name = FString::from_ascii("NS");
    data.source_string = FString::from_ascii("Source");
    LocMetadataObject::Entry entry;
    entry.type = 4;
    entry.object_value = std::make_shared<LocMetadataObject>();
    LocMetadataObject::Entry nested;
    nested.type = 2;
    nested.string_value = FString::from_ascii("OriginalNested");
    entry.object_value->entries.push_back(nested);
    data.source_metadata.entries.push_back(entry);
    target.gatherable_text.present = true;
    target.gatherable_text.entries.push_back(data);
    const void* original_nested = reinterpret_cast<const void*>(
        target.gatherable_text.entries[0].source_metadata.entries[0].object_value.get());
    PackageTransaction transaction(target);
    const LocMetadataObject* staged_nested = transaction.candidate()
                                                 .gatherable_text.entries[0]
                                                 .source_metadata.entries[0]
                                                 .object_value.get();
    CHECK(staged_nested != nullptr &&
          reinterpret_cast<const void*>(staged_nested) != original_nested);
    // Mutating live nested metadata after staging must not affect the candidate.
    target.gatherable_text.entries[0]
        .source_metadata.entries[0]
        .object_value->entries[0]
        .string_value = FString::from_ascii("MutatedLive");
    CHECK(transaction.candidate()
              .gatherable_text.entries[0]
              .source_metadata.entries[0]
              .object_value->entries[0]
              .string_value.to_utf8() == "OriginalNested");
    transaction.rollback();
    // Closed transaction rejects further mutations.
    std::uint32_t index = 0U;
    CHECK(!transaction.add_name("AfterClose", index).has_value());
    // Overlapping transaction on the same live package is rejected.
    PackageTransaction first(target);
    PackageTransaction second(target);
    CHECK(!second.validate().has_value());
    CHECK(!second.set_package_flags(0U).has_value());
    CHECK(first.set_package_flags(0U).has_value());
    first.rollback();
}

void test_post_commit_baseline_and_class_proof_refusal(bool swapped) {
    CPackage base = make_package(swapped, "BaselineFirst", "BaselineSecond");
    CHECK(base != nullptr);
    if (!base) {
        return;
    }
    const std::vector<std::uint8_t> base_bytes = serialize_ok(base->package);
    Package loaded = reopen(base_bytes);
    PackageTransaction first(loaded);
    CHECK(first.remove_export(0U).has_value());
    CHECK(first.commit().has_value());
    CHECK(!loaded.reconstruction.present);
    CHECK(!loaded.reconstruction.structural_changes);
    // Fresh parsed baseline supports stationary serialization and repeat edits.
    CHECK(serialize_stationary_package(loaded).has_value());
    PackageTransaction second(loaded);
    CHECK(second.remove_export(0U).has_value());
    CHECK(second.commit().has_value());
    CHECK(loaded.export_count() == 0U);
    // Programmatic class change to a non-grounded frame is refused.
    CPackage programmatic = make_package(swapped, "ProgramBase", nullptr);
    CHECK(programmatic != nullptr);
    if (!programmatic) {
        return;
    }
    PackageTransaction class_change(programmatic->package);
    ExportEntryPatch to_import_class;
    to_import_class.class_index = -1;
    CHECK(!class_change.modify_export(0U, to_import_class).has_value());
}

void test_loaded_section_masks_and_private_helpers(bool swapped) {
    CPackage base = make_package(swapped, "MaskFirst", "MaskSecond");
    CHECK(base != nullptr);
    if (!base) {
        return;
    }
    Package loaded = reopen(serialize_ok(base->package));
    if (loaded.export_count() != 2U) {
        CHECK(false);
        return;
    }
    // Duplicate and remove rows with loaded DependsMap must serialize/reopen.
    PackageTransaction duplicate(loaded);
    std::uint32_t duplicate_index = 0U;
    CHECK(duplicate.duplicate_export(0U, duplicate_index).has_value());
    CHECK(duplicate.commit().has_value());
    Package duplicate_reopened = reopen(serialize_ok(loaded));
    CHECK(duplicate_reopened.export_count() == 3U);
    PackageTransaction remove(duplicate_reopened);
    CHECK(remove.remove_export(0U).has_value());
    CHECK(remove.commit().has_value());
    Package remove_reopened = reopen(serialize_ok(duplicate_reopened));
    CHECK(remove_reopened.export_count() == 2U);
    // Private add-or-reuse import helper and dependency refresh keep package writable.
    ImportEntry import;
    import.class_package = {1, 0};
    import.class_name = {3, 0};
    import.outer_index = -1;
    import.object_name = {4, 0};
    std::uint32_t first_index = 0U;
    std::uint32_t reused_index = 0U;
    {
        PackageTransaction imports_transaction(remove_reopened);
        CHECK(imports_transaction.add_or_reuse_import(import, first_index).has_value());
        CHECK(imports_transaction.add_or_reuse_import(import, reused_index).has_value());
        CHECK(first_index == reused_index);
        CHECK(imports_transaction.commit().has_value());
    }
    CHECK(refresh_package_dependencies(remove_reopened).has_value());
    CHECK(serialize_package(remove_reopened).has_value());
}

void test_zero_export_append_and_preserved_section_tamper(bool swapped) {
    CPackage base = make_package(swapped, "ZeroExportBase", nullptr);
    CHECK(base != nullptr);
    if (!base) {
        return;
    }
    const std::vector<std::uint8_t> one_export = serialize_ok(base->package);
    Package loaded_one = reopen(one_export);
    PackageTransaction remove(loaded_one);
    CHECK(remove.remove_export(0U).has_value());
    CHECK(remove.commit().has_value());
    CHECK(loaded_one.export_count() == 0U);
    const std::vector<std::uint8_t> zero_bytes = serialize_ok(loaded_one);
    CHECK(!zero_bytes.empty());
    Package zero_loaded = reopen(zero_bytes);
    CHECK(zero_loaded.export_count() == 0U);
    // First export append onto a canonical zero-export loaded package.
    std::uint32_t name_index = 0U;
    CHECK(zero_loaded.add_name("ZeroAppend", name_index).has_value());
    ExportEntry entry = base->package.exports[0];
    entry.object_name = {static_cast<std::int32_t>(name_index), 0};
    const recon_bytes body = fixture_payload(swapped, "ZeroAppendBody");
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(body.script_end);
    std::uint32_t out_index = 0U;
    const Status zero_append = zero_loaded.add_export(
        entry, std::span<const std::uint8_t>(body.data, body.size), out_index,
        LoadedExportAppendProof::canonical_offset_independent_uobject);
    if (!zero_append) {
        std::cerr << "zero append failed: " << zero_append.error().message << "\n";
    }
    CHECK(zero_append.has_value());
    const std::vector<std::uint8_t> appended = serialize_ok(zero_loaded);
    CHECK(!appended.empty());
    CHECK(reopen(appended).export_count() == 1U);

    // Tampering an untouched preserved section must refuse reconstruction.
    CPackage gatherable = make_package(swapped, "TamperBase", nullptr);
    CHECK(gatherable != nullptr);
    if (!gatherable) {
        return;
    }
    GatherableTextData item;
    item.namespace_name = FString::from_ascii("TamperNamespace");
    item.source_string = FString::from_ascii("TamperSource");
    gatherable->package.gatherable_text.present = true;
    gatherable->package.gatherable_text.entries.push_back(item);
    const std::vector<std::uint8_t> original = serialize_ok(gatherable->package);
    Package tampered = reopen(original);
    if (tampered.gatherable_range.present && tampered.gatherable_range.size() > 4U) {
        std::vector<std::uint8_t> bytes = tampered.original_bytes.copy();
        const std::size_t where = static_cast<std::size_t>(tampered.gatherable_range.offset + 4U);
        if (where < bytes.size()) {
            bytes[where] ^= 0x20U;
        }
        tampered.original_bytes.assign(bytes.begin(), bytes.end());
        PackageTransaction transaction(tampered);
        ExportEntryPatch patch;
        patch.is_asset = true;
        CHECK(transaction.modify_export(0U, patch).has_value());
        const ValueResult<WriteResult> committed = transaction.commit();
        CHECK(!committed.has_value());
        if (!committed) {
            CHECK(committed.error().category == ErrorCategory::preservation);
        }
    }
}

void test_duplicate_lazy_guid_refused(bool swapped) {
    CPackage handle = make_package(swapped, "LazyBase", nullptr);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    const recon_bytes value = re_nested_value("LazyBody", swapped ? 1 : 0);
    const recon_bytes with_guid =
        re_export(&value, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    CHECK(target
              .set_export_payload(0U, std::span<const std::uint8_t>(with_guid.data, with_guid.size),
                                  0, static_cast<std::int64_t>(with_guid.script_end))
              .has_value());
    PackageTransaction transaction(target);
    std::uint32_t duplicate = 0U;
    const Status status = transaction.duplicate_export(0U, duplicate);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == ErrorCategory::preservation);
    }
    // Nonzero template authoring is rejected.
    ExportEntryPatch template_patch;
    template_patch.template_index = -2;
    CHECK(!transaction.modify_export(0U, template_patch).has_value());
    // Self-super is rejected at validation.
    ExportEntryPatch self_super;
    self_super.super_index = 1;
    CHECK(transaction.modify_export(0U, self_super).has_value());
    CHECK(!transaction.validate().has_value());
    transaction.rollback();
}

void test_commit_preserves_strict_reparse_policy() {
    // Build a loaded package carrying a semantic warning (duplicate serialized
    // property slot) that lenient loading accepts and strict loading rejects.
    CPackage base = make_package(false, "StrictPolicyBase", nullptr);
    CHECK(base != nullptr);
    if (!base) {
        return;
    }
    const std::vector<std::uint8_t> clean_bytes = serialize_ok(base->package);
    CHECK(!clean_bytes.empty());
    if (clean_bytes.empty()) {
        return;
    }
    Package loaded = reopen(clean_bytes);
    if (loaded.exports.empty()) {
        CHECK(false);
        return;
    }
    {
        PropertyTagDescriptor descriptor{};
        descriptor.name = NameRef{6, 0};                                // "Texts"
        descriptor.type_tree = TypeNameNode{NameRef{11, 0}, 0, {}, {}}; // "IntProperty"
        BinaryWriter value_writer(false);
        value_writer.write_i32(7);
        TaggedStreamInput input;
        input.class_stream = true;
        PropertyEntryInput first;
        first.tag = descriptor;
        first.value = value_writer.bytes();
        input.entries.push_back(std::move(first));
        PropertyEntryInput second;
        second.tag = descriptor;
        second.value = value_writer.bytes();
        input.entries.push_back(std::move(second));
        PropertyTagEncodingContext context;
        context.package = &loaded;
        const ValueResult<std::vector<std::uint8_t>> script = encode_tagged_stream(input, context);
        CHECK(script.has_value());
        if (!script) {
            return;
        }
        ObjectPayloadFrameInput frame;
        frame.has_script = true;
        frame.include_marker = true;
        frame.script = std::span<const std::uint8_t>(script->data(), script->size());
        const ValueResult<std::vector<std::uint8_t>> payload =
            compose_object_payload(loaded, frame);
        CHECK(payload.has_value());
        if (!payload) {
            return;
        }
        PackageTransaction anomaly_transaction(loaded);
        std::uint32_t export_name = 0U;
        CHECK(anomaly_transaction.add_name("AnomalousExport", export_name).has_value());
        ExportEntry entry = loaded.exports[0];
        entry.object_name = {static_cast<std::int32_t>(export_name), 0};
        entry.outer_index = 0;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = static_cast<std::int64_t>(script->size());
        std::uint32_t new_export = 0U;
        CHECK(anomaly_transaction
                  .add_export(entry, std::span<const std::uint8_t>(*payload), new_export)
                  .has_value());
        const bool anomaly_committed = anomaly_transaction.commit().has_value();
        CHECK(anomaly_committed);
        if (!anomaly_committed) {
            return;
        }
    }
    const std::vector<std::uint8_t> anomalous = serialize_ok(loaded);
    CHECK(!anomalous.empty());
    if (anomalous.empty()) {
        return;
    }
    libuasset::ValueResult<Package> reopened = load_package_from_memory(anomalous, {});
    CHECK(reopened.has_value());
    if (!reopened) {
        return;
    }
    // Caller policy is strict; commit reparse must preserve and reject.
    reopened->validation_mode = ValidationMode::strict;
    Package target = *reopened;
    const Package snapshot = target;
    PackageTransaction transaction(target);
    std::uint32_t name_index = 0U;
    CHECK(transaction.add_name("StrictPolicyName", name_index).has_value());
    const ValueResult<WriteResult> committed = transaction.commit();
    CHECK(!committed.has_value());
    if (!committed) {
        CHECK(committed.error().category == ErrorCategory::preservation);
    }
    // Live package remains unchanged after the strict reparse refusal.
    CHECK(target.validation_mode == ValidationMode::strict);
    CHECK(target.names == snapshot.names);
    CHECK(target.exports == snapshot.exports);
    // A failed commit leaves the transaction open; close it before retrying.
    transaction.rollback();
    // With lenient policy the same commit publishes and retains the policy.
    target.validation_mode = ValidationMode::lenient;
    PackageTransaction lenient(target);
    std::uint32_t lenient_index = 0U;
    CHECK(lenient.add_name("LenientPolicyName", lenient_index).has_value());
    CHECK(lenient.commit().has_value());
    CHECK(target.names != snapshot.names);
    CHECK(target.validation_mode == ValidationMode::lenient);
}

} // namespace

int main() {
    test_programmatic_batch_and_reopen(false);
    test_programmatic_batch_and_reopen(true);
    test_duplicate_modify_and_remove_programmatic(false);
    test_duplicate_modify_and_remove_programmatic(true);
    test_loaded_modify_and_append(false);
    test_loaded_modify_and_append(true);
    test_loaded_failure_leaves_package_unchanged(false);
    test_loaded_failure_leaves_package_unchanged(true);
    test_loaded_removal_roundtrip(false);
    test_loaded_removal_roundtrip(true);
    test_opaque_removal_refused(false);
    test_opaque_removal_refused(true);
    test_extract_reference_helpers_basic();
    test_export_removal_remaps_outer_references(false);
    test_export_removal_remaps_outer_references(true);
    test_name_removal_unused_and_used(false);
    test_name_removal_unused_and_used(true);
    test_dependency_refresh_and_soft_path_transition(false);
    test_dependency_refresh_and_soft_path_transition(true);
    test_nested_metadata_isolation_and_lifecycle(false);
    test_nested_metadata_isolation_and_lifecycle(true);
    test_post_commit_baseline_and_class_proof_refusal(false);
    test_post_commit_baseline_and_class_proof_refusal(true);
    test_zero_export_append_and_preserved_section_tamper(false);
    test_zero_export_append_and_preserved_section_tamper(true);
    test_loaded_section_masks_and_private_helpers(false);
    test_loaded_section_masks_and_private_helpers(true);
    test_duplicate_lazy_guid_refused(false);
    test_duplicate_lazy_guid_refused(true);
    test_commit_preserves_strict_reparse_policy();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package.package_authoring\n";
        return 0;
    }
    std::cerr << GFailures << " package authoring check(s) failed\n";
    return 1;
}
