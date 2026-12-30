// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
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
#include "package/package_writer.h"
#include "property/object_property_frame.h"
#include "property/tagged_stream_writer.h"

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

constexpr std::int32_t kCoreName = 1;
constexpr std::int32_t kPackageName = 2;
constexpr std::int32_t kClassName = 3;
constexpr std::int32_t kObjectName = 4;
constexpr std::int32_t kRootName = 5;
constexpr std::int32_t kChildName = 6;
constexpr std::int32_t kGrandName = 7;
constexpr std::int32_t kRefProperty = 8;
constexpr std::int32_t kObjectPropertyType = 9;
constexpr std::int32_t kSiblingProperty = 10;
constexpr std::int32_t kIntPropertyType = 11;
constexpr std::int32_t kRootRef = 1;
constexpr std::int32_t kChildRef = 2;
constexpr std::int32_t kGrandRef = 3;
constexpr std::int32_t kGrandSiblingRef = 2;

const char* const GNames[] = {
    "None", "/Script/CoreUObject", "Package",    "Class",      "Object", "Root", "Child", "Grand",
    "Ref",  "ObjectProperty",      "SiblingRef", "IntProperty"};

/** Builds a proved ordinary UObject payload with typed reference properties. */
std::vector<std::uint8_t> make_payload(const Package& package, bool swapped, std::int32_t ref_value,
                                       std::int32_t sibling_value, bool with_lazy_guid,
                                       std::size_t* out_script_end) {
    PropertyTagDescriptor ref_descriptor{};
    ref_descriptor.name = NameRef{kRefProperty, 0};
    ref_descriptor.type_tree = TypeNameNode{NameRef{kObjectPropertyType, 0}, 0, {}, {}};
    PropertyTagDescriptor sibling_descriptor{};
    sibling_descriptor.name = NameRef{kSiblingProperty, 0};
    sibling_descriptor.type_tree = TypeNameNode{NameRef{kIntPropertyType, 0}, 0, {}, {}};
    BinaryWriter ref_value_writer(swapped);
    ref_value_writer.write_i32(ref_value);
    BinaryWriter sibling_value_writer(swapped);
    sibling_value_writer.write_i32(sibling_value);
    TaggedStreamInput input;
    input.class_stream = true;
    PropertyEntryInput ref_entry;
    ref_entry.tag = ref_descriptor;
    ref_entry.value = ref_value_writer.bytes();
    input.entries.push_back(std::move(ref_entry));
    PropertyEntryInput sibling_entry;
    sibling_entry.tag = sibling_descriptor;
    sibling_entry.value = sibling_value_writer.bytes();
    input.entries.push_back(std::move(sibling_entry));
    PropertyTagEncodingContext context;
    context.package = &package;
    const ValueResult<std::vector<std::uint8_t>> script = encode_tagged_stream(input, context);
    CHECK(script.has_value());
    if (!script) {
        std::cerr << "encode: " << script.error().message << '\n';
        return {};
    }
    ObjectPayloadFrameInput frame;
    frame.has_script = true;
    frame.include_marker = true;
    frame.has_lazy_guid = with_lazy_guid;
    if (with_lazy_guid) {
        frame.lazy_guid_words = {0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
    }
    frame.script = std::span<const std::uint8_t>(script->data(), script->size());
    const ValueResult<std::vector<std::uint8_t>> payload = compose_object_payload(package, frame);
    CHECK(payload.has_value());
    if (!payload) {
        return {};
    }
    if (out_script_end != nullptr) {
        *out_script_end = script->size();
    }
    return *payload;
}

std::uint32_t add_name(uasset_package* package, const char* text) {
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_name(package, text, &index, nullptr) == UASSET_OK);
    return index;
}

/** Creates a package with root, child and grandchild exports plus a sibling export. */
CPackage make_chain_package(bool swapped, bool with_lazy_guid = false) {
    CPackage handle(uasset_package_create(nullptr), uasset_package_release);
    CHECK(handle != nullptr);
    if (!handle) {
        return handle;
    }
    handle->package.byte_swapped = swapped;
    handle->package.summary.byte_swapped = swapped;
    for (const char* name : GNames) {
        add_name(handle.get(), name);
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = kCoreName;
    import.class_name.index = kPackageName;
    import.object_name.index = kCoreName;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(handle.get(), &import, &import_index, nullptr) == UASSET_OK);
    import.class_name.index = kClassName;
    import.outer_index = -1;
    import.object_name.index = kObjectName;
    CHECK(uasset_package_add_import(handle.get(), &import, &import_index, nullptr) == UASSET_OK);

    struct Spec {
        std::int32_t name;
        std::int32_t outer;
        std::int32_t ref;
        std::int32_t sibling;
        bool lazy;
    };
    const Spec specs[] = {
        {kRootName, 0, kChildRef, 0, with_lazy_guid},
        {kChildName, kRootRef, kGrandRef, 0, with_lazy_guid},
        {kGrandName, kChildRef, kRootRef, kGrandSiblingRef, with_lazy_guid},
        {kSiblingProperty, 0, kRootRef, 0, false},
    };
    // Payloads are composed after every export row exists so in-package
    // reference indices resolve against the final export table.
    for (const Spec& spec : specs) {
        ExportEntry entry;
        entry.class_index = -2;
        entry.object_name = {spec.name, 0};
        entry.outer_index = spec.outer;
        entry.has_script_offsets = true;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = 0;
        entry.serial_size = 0;
        std::uint32_t index = 0U;
        CHECK(handle->package.add_export(entry, {}, index).has_value());
    }
    const std::size_t spec_count = sizeof(specs) / sizeof(specs[0]);
    for (std::size_t position = 0; position < spec_count; ++position) {
        std::size_t script_end = 0U;
        const std::vector<std::uint8_t> payload =
            make_payload(handle->package, swapped, specs[position].ref, specs[position].sibling,
                         specs[position].lazy, &script_end);
        CHECK(!payload.empty());
        if (payload.empty()) {
            continue;
        }
        CHECK(handle->package
                  .set_export_payload(static_cast<std::uint32_t>(position),
                                      std::span<const std::uint8_t>(payload), 0,
                                      static_cast<std::int64_t>(script_end))
                  .has_value());
    }
    return handle;
}

std::string export_name(const Package& package, std::uint32_t index) {
    const ValueResult<std::string> name =
        package.names.resolve_utf8(package.exports[index].object_name);
    CHECK(name.has_value());
    return name ? *name : std::string();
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

void test_positive_chain_duplication(bool swapped) {
    CPackage handle = make_chain_package(swapped);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    const std::size_t original_count = target.exports.size();
    const std::vector<ExportEntry> original_entries(target.exports.begin(), target.exports.end());
    std::vector<std::vector<std::uint8_t>> original_payloads;
    for (std::uint32_t index = 0; index < original_count; ++index) {
        std::span<const std::uint8_t> span;
        CHECK(target.get_export_payload(index, span));
        original_payloads.emplace_back(span.begin(), span.end());
    }
    PackageTransaction transaction(target);
    CHECK(transaction.refresh_dependencies().has_value());
    DuplicateExportOptions options;
    options.include_descendants = true;
    options.remap_source_references = true;
    options.object_name = std::string("RootClone");
    std::uint32_t clone_root = 0U;
    const Status duplicated = transaction.duplicate_export(0U, clone_root, options);
    CHECK(duplicated.has_value());
    if (!duplicated) {
        std::cerr << duplicated.error().message << '\n';
        return;
    }
    const Package& candidate = transaction.candidate();
    CHECK(candidate.exports.size() == original_count + 3U);
    CHECK(clone_root == original_count);
    // Clones are appended parent-first: root, child, grandchild.
    const std::uint32_t clone_child = clone_root + 1U;
    const std::uint32_t clone_grand = clone_root + 2U;
    CHECK(export_name(candidate, clone_root) == "RootClone");
    CHECK(export_name(candidate, clone_child) == "Child_1");
    CHECK(export_name(candidate, clone_grand) == "Grand_1");
    CHECK(candidate.exports[clone_child].outer_index == static_cast<std::int32_t>(clone_root) + 1);
    CHECK(candidate.exports[clone_grand].outer_index == static_cast<std::int32_t>(clone_child) + 1);
    CHECK(candidate.exports[clone_root].outer_index == original_entries[0].outer_index);
    // In-chain payload references remap to clones; use the typed reader to
    // locate the encoded Ref value inside the cloned frame.
    auto read_ref = [&](std::uint32_t index) {
        std::span<const std::uint8_t> span;
        CHECK(candidate.get_export_payload(index, span));
        const ValueResult<ObjectPropertyFrameRead> frame =
            read_export_property_frame(candidate, index);
        CHECK(frame.has_value());
        if (!frame) {
            return std::int32_t{0};
        }
        for (const TaggedPropertyTag& tag : frame->parsed.properties) {
            if (tag.terminator || tag.name.index != kRefProperty) {
                continue;
            }
            const std::span<const std::uint8_t> value =
                span.subspan(static_cast<std::size_t>(tag.value_offset), 4U);
            BinaryReader reader(value, swapped);
            std::int32_t result = 0;
            CHECK(reader.read_i32(result).has_value());
            return result;
        }
        return std::int32_t{0};
    };
    CHECK(read_ref(clone_root) == static_cast<std::int32_t>(clone_child) + 1);
    CHECK(read_ref(clone_child) == static_cast<std::int32_t>(clone_grand) + 1);
    CHECK(read_ref(clone_grand) == static_cast<std::int32_t>(clone_root) + 1);
    // Original exports and payloads are untouched.
    for (std::uint32_t index = 0; index < original_count; ++index) {
        CHECK(candidate.exports[index].object_name == original_entries[index].object_name);
        CHECK(candidate.exports[index].outer_index == original_entries[index].outer_index);
        std::span<const std::uint8_t> span;
        CHECK(candidate.get_export_payload(index, span));
        CHECK(std::equal(span.begin(), span.end(), original_payloads[index].begin(),
                         original_payloads[index].end()));
    }
    // DependsMap rows carried for clones; a refresh rebuilds them from the
    // remapped typed payloads so they match the cloned chain.
    CHECK(candidate.depends_map.present);
    CHECK(candidate.depends_map.export_dependencies.size() == candidate.exports.size());
    CHECK(candidate.depends_map.export_dependencies[clone_root] ==
          std::vector<std::int32_t>{static_cast<std::int32_t>(clone_child) + 1});
    CHECK(candidate.depends_map.export_dependencies[clone_child] ==
          std::vector<std::int32_t>{static_cast<std::int32_t>(clone_grand) + 1});
    CHECK(candidate.depends_map.export_dependencies[clone_grand] ==
          std::vector<std::int32_t>{static_cast<std::int32_t>(clone_root) + 1});
    CHECK(candidate.reconstruction.structural_changes);
    CHECK(candidate.summary.export_count == static_cast<std::int32_t>(candidate.exports.size()));
    CHECK(transaction.validate().has_value());
    const bool committed = transaction.commit().has_value();
    CHECK(committed);
    if (!committed) {
        return;
    }
    const std::vector<std::uint8_t> bytes = serialize_ok(target);
    CHECK(!bytes.empty());
    const Package reopened = reopen(bytes);
    CHECK(reopened.exports.size() == original_count + 3U);
    CHECK(reopened.exports[clone_child].outer_index == static_cast<std::int32_t>(clone_root) + 1);
    CHECK(reopened.exports[clone_grand].outer_index == static_cast<std::int32_t>(clone_child) + 1);
    CHECK(export_name(reopened, clone_root) == "RootClone");
    CHECK(export_name(reopened, clone_child) == "Child_1");
    CHECK(export_name(reopened, clone_grand) == "Grand_1");
}

void test_include_descendants_false_refused(bool swapped) {
    CPackage handle = make_chain_package(swapped);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    const std::size_t before = target.exports.size();
    PackageTransaction transaction(target);
    std::uint32_t index = 0U;
    const Status status = transaction.duplicate_export(0U, index);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == ErrorCategory::preservation);
    }
    CHECK(transaction.candidate().exports.size() == before);
}

void test_opaque_descendant_remap_fail_closed(bool swapped) {
    CPackage handle = make_chain_package(swapped);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    // Replace the grandchild payload with opaque bytes through the raw expert API.
    const std::uint8_t opaque[3] = {0x7FU, 0x11U, 0x22U};
    CHECK(
        target.set_export_payload(2U, std::span<const std::uint8_t>(opaque, 3U), 0, 0).has_value());
    const Package snapshot = target;
    PackageTransaction transaction(target);
    DuplicateExportOptions options;
    options.include_descendants = true;
    options.remap_source_references = true;
    std::uint32_t index = 0U;
    const Status status = transaction.duplicate_export(0U, index, options);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == ErrorCategory::preservation ||
              status.error().category == ErrorCategory::malformed_property);
    }
    // Staged candidate unchanged and live package untouched.
    CHECK(transaction.candidate().exports == snapshot.exports);
    CHECK(transaction.candidate().names == snapshot.names);
    CHECK(transaction.candidate().summary.export_count == snapshot.summary.export_count);
    CHECK(target.exports == snapshot.exports);
    CHECK(target.export_payload_overrides == snapshot.export_payload_overrides);
}

void test_lazy_guid_descendant_refused(bool swapped) {
    CPackage handle = make_chain_package(swapped, true);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    const std::size_t before = target.exports.size();
    PackageTransaction transaction(target);
    DuplicateExportOptions options;
    options.include_descendants = true;
    options.remap_source_references = true;
    std::uint32_t index = 0U;
    const Status status = transaction.duplicate_export(0U, index, options);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == ErrorCategory::preservation);
    }
    CHECK(transaction.candidate().exports.size() == before);
    CHECK(target.exports.size() == before);
}

void test_name_collision_and_explicit_name(bool swapped) {
    CPackage handle = make_chain_package(swapped);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    // An explicit object name colliding with an existing sibling under the same
    // outer is refused and leaves the staged candidate unchanged.
    PackageTransaction collision(target);
    DuplicateExportOptions clash;
    clash.include_descendants = true;
    clash.object_name = std::string("SiblingRef");
    std::uint32_t collision_index = 0U;
    const Status collided = collision.duplicate_export(0U, collision_index, clash);
    CHECK(!collided.has_value());
    if (!collided) {
        CHECK(collided.error().category == ErrorCategory::invalid_argument);
    }
    CHECK(collision.candidate().exports.size() == target.exports.size());
    collision.rollback();
    // Explicit object name applies only to the root; descendants derive names.
    PackageTransaction named(target);
    DuplicateExportOptions options;
    options.include_descendants = true;
    options.remap_source_references = true;
    options.object_name = std::string("CustomRoot");
    std::uint32_t index = 0U;
    const Status duplicated = named.duplicate_export(0U, index, options);
    CHECK(duplicated.has_value());
    if (duplicated) {
        const Package& candidate = named.candidate();
        CHECK(export_name(candidate, index) == "CustomRoot");
        CHECK(export_name(candidate, index + 1U) == "Child_1");
        CHECK(export_name(candidate, index + 2U) == "Grand_1");
    }
}

void test_forward_header_refs_duplication(bool swapped) {
    CPackage handle = make_chain_package(swapped);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    // Super refs target later exports (child->grandchild, grandchild->sibling);
    // clones must validate only once the whole clone row set exists and map
    // forward in-chain targets to the matching clones.
    target.exports[0].super_index = 2; // root super -> child export 1 (forward)
    target.exports[1].super_index = 3; // child super -> grandchild export 2 (forward)
    target.exports[2].super_index = 4; // grandchild super -> sibling export 3 (forward)
    const std::size_t original_count = target.exports.size();
    PackageTransaction transaction(target);
    DuplicateExportOptions options;
    options.include_descendants = true;
    options.remap_source_references = true;
    options.object_name = std::string("RootClone");
    std::uint32_t clone_root = 0U;
    const Status duplicated = transaction.duplicate_export(0U, clone_root, options);
    CHECK(duplicated.has_value());
    if (!duplicated) {
        std::cerr << duplicated.error().message << '\n';
        return;
    }
    const Package& candidate = transaction.candidate();
    CHECK(candidate.exports.size() == original_count + 3U);
    const std::uint32_t clone_child = clone_root + 1U;
    const std::uint32_t clone_grand = clone_root + 2U;
    // Each clone's forward super ref maps to the matching clone row:
    // clone_root super -> clone_child; clone_child super -> clone_grand;
    // clone_grand super -> sibling (out-of-chain) stays 4.
    CHECK(candidate.exports[clone_root].class_index == target.exports[0].class_index);
    CHECK(candidate.exports[clone_root].super_index == static_cast<std::int32_t>(clone_child) + 1);
    CHECK(candidate.exports[clone_child].super_index == static_cast<std::int32_t>(clone_grand) + 1);
    CHECK(candidate.exports[clone_grand].super_index == 4);
    CHECK(candidate.exports[clone_child].outer_index == static_cast<std::int32_t>(clone_root) + 1);
    CHECK(candidate.exports[clone_grand].outer_index == static_cast<std::int32_t>(clone_child) + 1);
    const Status valid = transaction.validate();
    if (!valid) {
        std::cerr << "forward validate: " << valid.error().message << '\n';
    }
    CHECK(valid.has_value());
    const auto committed_result = transaction.commit();
    if (!committed_result) {
        std::cerr << "forward commit: " << committed_result.error().message << '\n';
    }
    const bool committed = committed_result.has_value();
    CHECK(committed);
    if (!committed) {
        return;
    }
    const std::vector<std::uint8_t> bytes = serialize_ok(target);
    CHECK(!bytes.empty());
    const Package reopened = reopen(bytes);
    CHECK(reopened.exports.size() == original_count + 3U);
    CHECK(reopened.exports[clone_root].super_index == static_cast<std::int32_t>(clone_child) + 1);
    CHECK(reopened.exports[clone_child].super_index == static_cast<std::int32_t>(clone_grand) + 1);
    CHECK(reopened.exports[clone_grand].super_index == 4);
    CHECK(reopened.exports[clone_root].class_index == target.exports[0].class_index);
}

void test_out_of_range_header_ref_fail_closed(bool swapped) {
    CPackage handle = make_chain_package(swapped);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    // A descendant super ref pointing outside the package tables must fail
    // closed and leave the staged candidate untouched.
    target.exports[1].super_index = 99;
    const Package snapshot = target;
    PackageTransaction transaction(target);
    DuplicateExportOptions options;
    options.include_descendants = true;
    options.remap_source_references = true;
    std::uint32_t index = 0U;
    const Status status = transaction.duplicate_export(0U, index, options);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == ErrorCategory::invalid_argument);
    }
    CHECK(transaction.candidate().exports == snapshot.exports);
    CHECK(transaction.candidate().names == snapshot.names);
    CHECK(target.exports == snapshot.exports);
}

void test_no_remap_header_and_payload_preserved(bool swapped) {
    CPackage handle = make_chain_package(swapped);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    target.exports[0].super_index = 2;
    target.exports[1].super_index = 3;
    target.exports[2].super_index = 4;
    std::vector<std::vector<std::uint8_t>> source_payloads;
    for (std::uint32_t index = 0; index < 3U; ++index) {
        std::span<const std::uint8_t> span;
        CHECK(target.get_export_payload(index, span));
        source_payloads.emplace_back(span.begin(), span.end());
    }
    const std::size_t original_count = target.exports.size();
    PackageTransaction transaction(target);
    DuplicateExportOptions options;
    options.include_descendants = true;
    options.remap_source_references = false;
    options.object_name = std::string("NoRemapRoot");
    std::uint32_t clone_root = 0U;
    const Status duplicated = transaction.duplicate_export(0U, clone_root, options);
    CHECK(duplicated.has_value());
    if (!duplicated) {
        std::cerr << duplicated.error().message << '\n';
        return;
    }
    const Package& candidate = transaction.candidate();
    CHECK(candidate.exports.size() == original_count + 3U);
    const std::uint32_t clone_child = clone_root + 1U;
    const std::uint32_t clone_grand = clone_root + 2U;
    // Ownership structure always maps to cloned parents.
    CHECK(candidate.exports[clone_root].outer_index == target.exports[0].outer_index);
    CHECK(candidate.exports[clone_child].outer_index == static_cast<std::int32_t>(clone_root) + 1);
    CHECK(candidate.exports[clone_grand].outer_index == static_cast<std::int32_t>(clone_child) + 1);
    // Non-ownership header refs and payload bytes are preserved without remap.
    CHECK(candidate.exports[clone_root].super_index == 2);
    CHECK(candidate.exports[clone_child].super_index == 3);
    CHECK(candidate.exports[clone_grand].super_index == 4);
    CHECK(candidate.exports[clone_root].class_index == target.exports[0].class_index);
    for (std::uint32_t position = 0; position < 3U; ++position) {
        std::span<const std::uint8_t> span;
        CHECK(candidate.get_export_payload(clone_root + position, span));
        CHECK(span.size() == source_payloads[position].size());
        CHECK(std::equal(span.begin(), span.end(), source_payloads[position].begin(),
                         source_payloads[position].end()));
    }
    CHECK(transaction.validate().has_value());
    const bool committed = transaction.commit().has_value();
    CHECK(committed);
    if (!committed) {
        return;
    }
    const std::vector<std::uint8_t> bytes = serialize_ok(target);
    CHECK(!bytes.empty());
    const Package reopened = reopen(bytes);
    CHECK(reopened.exports.size() == original_count + 3U);
    CHECK(reopened.exports[clone_root].super_index == 2);
    CHECK(reopened.exports[clone_child].super_index == 3);
    CHECK(reopened.exports[clone_grand].super_index == 4);
}

void test_opaque_script_with_exact_marker_fail_closed(bool swapped) {
    CPackage handle = make_chain_package(swapped);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    // Keep valid script offsets and an exact false lazy-GUID marker but replace
    // the script bytes with opaque data; the typed payload proof must fail
    // closed in both remap and non-remap modes.
    std::span<const std::uint8_t> original_payload;
    CHECK(target.get_export_payload(2U, original_payload));
    const std::size_t script_end =
        static_cast<std::size_t>(target.exports[2].script_serialization_end_offset);
    CHECK(script_end > 0U && script_end <= original_payload.size());
    std::vector<std::uint8_t> opaque_payload(original_payload.begin(), original_payload.end());
    for (std::size_t index = 0; index < script_end && index < opaque_payload.size(); ++index) {
        opaque_payload[index] = 0x7FU;
    }
    CHECK(target
              .set_export_payload(2U, std::span<const std::uint8_t>(opaque_payload), 0,
                                  static_cast<std::int64_t>(script_end))
              .has_value());
    const Package snapshot = target;
    for (const bool remap : {false, true}) {
        PackageTransaction transaction(target);
        DuplicateExportOptions options;
        options.include_descendants = true;
        options.remap_source_references = remap;
        std::uint32_t index = 0U;
        const Status status = transaction.duplicate_export(0U, index, options);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == ErrorCategory::preservation ||
                  status.error().category == ErrorCategory::malformed_property);
        }
        CHECK(transaction.candidate().exports == snapshot.exports);
        CHECK(transaction.candidate().names == snapshot.names);
        CHECK(transaction.candidate().summary.export_count == snapshot.summary.export_count);
        CHECK(target.exports == snapshot.exports);
    }
}

void test_asset_identity_duplication_refused(bool swapped) {
    CPackage handle = make_chain_package(swapped);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    const std::size_t before = target.exports.size();
    // Asset-flagged source export cannot be duplicated while registry
    // regeneration is unsupported.
    target.exports[0].is_asset = true;
    const Package asset_snapshot = target;
    {
        PackageTransaction transaction(target);
        DuplicateExportOptions options;
        options.include_descendants = true;
        std::uint32_t index = 0U;
        const Status status = transaction.duplicate_export(0U, index, options);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == ErrorCategory::preservation);
        }
        CHECK(transaction.candidate().exports == asset_snapshot.exports);
        CHECK(target.exports == asset_snapshot.exports);
        CHECK(target.exports.size() == before);
    }
    // A registry record matching the source export path also refuses duplication.
    target.exports[0].is_asset = false;
    const ValueResult<std::string> path = resolve_export_object_path(target, 0U);
    CHECK(path.has_value());
    if (path) {
        RegistryObjectEntry record;
        record.object_path = FString::from_ascii(*path);
        record.object_class_name = FString::from_ascii("Object");
        target.asset_registry.objects.push_back(record);
        const Package registry_snapshot = target;
        {
            PackageTransaction transaction(target);
            DuplicateExportOptions options;
            options.include_descendants = true;
            std::uint32_t index = 0U;
            const Status status = transaction.duplicate_export(0U, index, options);
            CHECK(!status.has_value());
            if (!status) {
                CHECK(status.error().category == ErrorCategory::preservation);
            }
            CHECK(transaction.candidate().exports == registry_snapshot.exports);
            CHECK(target.asset_registry.objects.size() ==
                  registry_snapshot.asset_registry.objects.size());
        }
        target.asset_registry.objects.clear();
    }
    // Non-asset duplicate without a matching registry record still succeeds.
    {
        PackageTransaction transaction(target);
        DuplicateExportOptions options;
        options.include_descendants = true;
        options.remap_source_references = true;
        std::uint32_t index = 0U;
        const Status status = transaction.duplicate_export(0U, index, options);
        CHECK(status.has_value());
        if (status) {
            CHECK(transaction.candidate().exports.size() == before + 3U);
        }
    }
}

void test_descendant_asset_identity_duplication_refused(bool swapped) {
    CPackage handle = make_chain_package(swapped);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    Package& target = handle->package;
    const std::size_t before = target.exports.size();
    // Non-asset root with an asset-flagged child must still fail closed: the
    // guard applies to every node in the duplicated chain.
    target.exports[1].is_asset = true;
    const Package child_asset_snapshot = target;
    {
        PackageTransaction transaction(target);
        DuplicateExportOptions options;
        options.include_descendants = true;
        options.remap_source_references = true;
        std::uint32_t index = 0U;
        const Status status = transaction.duplicate_export(0U, index, options);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == ErrorCategory::preservation);
        }
        CHECK(transaction.candidate().exports == child_asset_snapshot.exports);
        CHECK(transaction.candidate().names == child_asset_snapshot.names);
        CHECK(target.exports == child_asset_snapshot.exports);
        CHECK(target.exports.size() == before);
    }
    // Non-asset root with a descendant matched by a registry record also fails.
    target.exports[1].is_asset = false;
    const ValueResult<std::string> grand_path = resolve_export_object_path(target, 2U);
    CHECK(grand_path.has_value());
    if (grand_path) {
        RegistryObjectEntry record;
        record.object_path = FString::from_ascii(*grand_path);
        record.object_class_name = FString::from_ascii("Object");
        target.asset_registry.objects.push_back(record);
        const Package registry_snapshot = target;
        {
            PackageTransaction transaction(target);
            DuplicateExportOptions options;
            options.include_descendants = true;
            options.remap_source_references = true;
            std::uint32_t index = 0U;
            const Status status = transaction.duplicate_export(0U, index, options);
            CHECK(!status.has_value());
            if (!status) {
                CHECK(status.error().category == ErrorCategory::preservation);
            }
            CHECK(transaction.candidate().exports == registry_snapshot.exports);
            CHECK(target.asset_registry.objects.size() ==
                  registry_snapshot.asset_registry.objects.size());
        }
        target.asset_registry.objects.clear();
    }
    // A clean non-asset chain without matching registry records still clones
    // and round-trips.
    {
        PackageTransaction transaction(target);
        DuplicateExportOptions options;
        options.include_descendants = true;
        options.remap_source_references = true;
        options.object_name = std::string("CleanRoot");
        std::uint32_t index = 0U;
        const Status status = transaction.duplicate_export(0U, index, options);
        CHECK(status.has_value());
        if (!status) {
            std::cerr << status.error().message << '\n';
            return;
        }
        CHECK(transaction.candidate().exports.size() == before + 3U);
        CHECK(export_name(transaction.candidate(), index) == "CleanRoot");
        CHECK(export_name(transaction.candidate(), index + 1U) == "Child_1");
        CHECK(export_name(transaction.candidate(), index + 2U) == "Grand_1");
        CHECK(transaction.validate().has_value());
        const bool committed = transaction.commit().has_value();
        CHECK(committed);
        if (!committed) {
            return;
        }
        const std::vector<std::uint8_t> bytes = serialize_ok(target);
        CHECK(!bytes.empty());
        if (bytes.empty()) {
            return;
        }
        const Package reopened = reopen(bytes);
        CHECK(reopened.exports.size() == before + 3U);
        CHECK(export_name(reopened, index) == "CleanRoot");
    }
}

} // namespace

int main() {
    test_positive_chain_duplication(false);
    test_positive_chain_duplication(true);
    test_include_descendants_false_refused(false);
    test_include_descendants_false_refused(true);
    test_opaque_descendant_remap_fail_closed(false);
    test_opaque_descendant_remap_fail_closed(true);
    test_lazy_guid_descendant_refused(false);
    test_lazy_guid_descendant_refused(true);
    test_name_collision_and_explicit_name(false);
    test_name_collision_and_explicit_name(true);
    test_forward_header_refs_duplication(false);
    test_forward_header_refs_duplication(true);
    test_out_of_range_header_ref_fail_closed(false);
    test_out_of_range_header_ref_fail_closed(true);
    test_no_remap_header_and_payload_preserved(false);
    test_no_remap_header_and_payload_preserved(true);
    test_opaque_script_with_exact_marker_fail_closed(false);
    test_opaque_script_with_exact_marker_fail_closed(true);
    test_asset_identity_duplication_refused(false);
    test_asset_identity_duplication_refused(true);
    test_descendant_asset_identity_duplication_refused(false);
    test_descendant_asset_identity_duplication_refused(true);
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package.package_authoring_descendant_duplication\n";
        return 0;
    }
    std::cerr << GFailures << " descendant duplication check(s) failed\n";
    return 1;
}
