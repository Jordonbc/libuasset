// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/property/property_mutation_fixture.h"

namespace {

int GFailures;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

uasset_status attach_stream_export(uasset_package* package, const pm_wire* stream,
                                   std::uint32_t* out_index, uasset_error* error) {
    const std::size_t payload_size = 1U + stream->pos + 4U;
    std::uint8_t payload[512];
    if (payload_size > sizeof(payload)) {
        return UASSET_ERROR_INTERNAL;
    }
    std::memset(payload, 0, sizeof(payload));
    payload[0] = 0U;
    std::memcpy(payload + 1U, stream->bytes, stream->pos);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(PM_N_ASSET);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(1U + stream->pos);
    return uasset_package_add_export(package, &entry, payload, payload_size, out_index, error);
}

/** Builds canonical strict-clean bytes for one Object export with a SetProperty. */
std::vector<std::uint8_t> build_strict_package_bytes(uasset_error* error) {
    PackageOwner package(pm_package_create(error), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return {};
    }
    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type set_nodes[] = {{PM_N_SET_PROPERTY, 1U}, {PM_N_INT_PROPERTY, 0U}};
    pm_i32(&value, 0, 0); /* no removal keys */
    pm_i32(&value, 2, 0); /* two elements */
    pm_i32(&value, 4, 0);
    pm_i32(&value, 7, 0);
    pm_tag(&stream, PM_N_SET_VALUES, set_nodes, 2U, 0U, 0, NULL, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    std::uint32_t index = 0U;
    CHECK(attach_stream_export(package.get(), &stream, &index, error) == UASSET_OK);
    CHECK(index == 0U);
    /* Add a second export and a metadata entry referencing it by path. */
    pm_wire other;
    std::memset(&other, 0, sizeof(other));
    pm_terminator(&other, 0);
    {
        const std::uint32_t other_name = static_cast<std::uint32_t>(PM_N_OTHER);
        const std::size_t payload_size = 1U + other.pos + 4U;
        std::uint8_t payload[64];
        std::memset(payload, 0, sizeof(payload));
        payload[0] = 0U;
        std::memcpy(payload + 1U, other.bytes, other.pos);
        uasset_export_info other_entry;
        std::memset(&other_entry, 0, sizeof(other_entry));
        other_entry.class_index = -2;
        other_entry.object_name.index = static_cast<std::int32_t>(other_name);
        other_entry.first_export_dependency = -1;
        other_entry.has_script_offsets = 1U;
        other_entry.script_serialization_start_offset = 0;
        other_entry.script_serialization_end_offset = static_cast<std::int64_t>(1U + other.pos);
        CHECK(uasset_package_add_export(package.get(), &other_entry, payload, payload_size, &index,
                                        error) == UASSET_OK);
    }
    CHECK(index == 1U);
    libuasset::SoftObjectPath object_path{};
    object_path.variant = libuasset::SoftObjectPath::Variant::modern_direct;
    object_path.package_name = libuasset::NameRef{0, 0};
    object_path.asset_name = libuasset::NameRef{static_cast<std::int32_t>(PM_N_OTHER), 0};
    package->package.soft_object_paths.entries.push_back(object_path);
    package->package.metadata.present = true;
    libuasset::MetadataObjectEntry metadata_entry{};
    metadata_entry.object_path = object_path;
    metadata_entry.soft_object_path_index = 0;
    package->package.metadata.object_entries.push_back(std::move(metadata_entry));
    /* Drop other empty default sections so the serialized package opens strict. */
    package->package.searchable_names.present = false;
    package->package.import_type_hierarchies.present = false;
    package->package.asset_registry.present = false;
    package->package.soft_package_references.present = false;
    package->package.programmatic = false;
    /* Writer always emits a gatherable-text section; supply one clean entry. */
    libuasset::GatherableTextData text{};
    text.namespace_name = libuasset::FString::from_ascii("");
    text.source_string = libuasset::FString::from_ascii("Text");
    package->package.gatherable_text.entries.push_back(std::move(text));
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    const uasset_status written =
        uasset_package_write_memory(package.get(), nullptr, &bytes, &size, error);
    CHECK(written == UASSET_OK && bytes != nullptr && size > 0U);
    std::vector<std::uint8_t> out;
    if (written == UASSET_OK && bytes != nullptr) {
        out.assign(bytes, bytes + size);
    }
    uasset_buffer_release(bytes);
    return out;
}

PackageOwner open_strict(const std::vector<std::uint8_t>& bytes, uasset_error* error) {
    uasset_open_options options;
    std::memset(&options, 0, sizeof(options));
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    options.validation_mode = UASSET_VALIDATION_MODE_STRICT;
    return PackageOwner(uasset_package_open_memory(bytes.data(), bytes.size(), &options, error),
                        uasset_package_release);
}

/* Strict-loaded package must not downgrade to lenient on commit. */
void test_strict_commit_policy() {
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    const std::vector<std::uint8_t> bytes = build_strict_package_bytes(&error);
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    PackageOwner package = open_strict(bytes, &error);
    if (package == nullptr) {
        std::fprintf(stderr, "strict open failed: %s\n", error.message);
    }
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    CHECK(package->package.validation_mode == libuasset::ValidationMode::strict);

    uasset_edit_session* session = nullptr;
    CHECK(uasset_package_edit_begin(package.get(), &session, &error) == UASSET_OK);
    CHECK(session != nullptr);
    if (session == nullptr) {
        return;
    }
    /* Reparent the metadata-referenced export; metadata becomes stale (strict-invalid). */
    uasset_edit_object_request request;
    std::memset(&request, 0, sizeof(request));
    request.struct_size = static_cast<std::uint32_t>(sizeof(request));
    request.operation = UASSET_EDIT_OBJECT_MODIFY;
    request.path = "Other";
    request.flags = UASSET_EDIT_OBJECT_HAS_OUTER;
    request.outer_path = "Asset";
    const uasset_status applied = uasset_edit_session_apply_object(session, &request, &error);
    if (applied != UASSET_OK) {
        std::fprintf(stderr, "apply status %d: %s\n", static_cast<int>(applied), error.message);
    }
    CHECK(applied == UASSET_OK);
    const uasset_status strict_commit = uasset_edit_session_commit(session, nullptr, &error);
    if (strict_commit == UASSET_OK) {
        std::fprintf(stderr, "strict commit unexpectedly succeeded\n");
    } else {
        std::fprintf(stderr, "strict commit rejected as expected (%d): %s\n",
                     static_cast<int>(strict_commit), error.message);
    }
    CHECK(strict_commit != UASSET_OK);
    if (strict_commit != UASSET_OK) {
        /* Session stays open after a failed strict commit; rollback closes it. */
        uasset_edit_session_rollback(session);
    }
    uasset_edit_session_release(session);

    /* A valid strict change commits and preserves the strict validation mode. */
    std::vector<std::uint8_t> valid_bytes = build_strict_package_bytes(&error);
    CHECK(!valid_bytes.empty());
    if (valid_bytes.empty()) {
        return;
    }
    PackageOwner fresh = open_strict(valid_bytes, &error);
    CHECK(fresh != nullptr);
    if (fresh == nullptr) {
        return;
    }
    CHECK(uasset_package_edit_begin(fresh.get(), &session, &error) == UASSET_OK);
    if (session == nullptr) {
        return;
    }
    std::memset(&request, 0, sizeof(request));
    request.struct_size = static_cast<std::uint32_t>(sizeof(request));
    request.operation = UASSET_EDIT_OBJECT_MODIFY;
    request.path = "Asset";
    request.flags = UASSET_EDIT_OBJECT_HAS_IS_ASSET;
    request.is_asset = 1U;
    const uasset_status valid_applied = uasset_edit_session_apply_object(session, &request, &error);
    if (valid_applied != UASSET_OK) {
        std::fprintf(stderr, "valid apply status %d: %s\n", static_cast<int>(valid_applied),
                     error.message);
    }
    CHECK(valid_applied == UASSET_OK);
    const uasset_status valid_commit = uasset_edit_session_commit(session, nullptr, &error);
    if (valid_commit != UASSET_OK) {
        std::fprintf(stderr, "valid commit status %d: %s\n", static_cast<int>(valid_commit),
                     error.message);
    }
    CHECK(valid_commit == UASSET_OK);
    uasset_edit_session_release(session);
    CHECK(fresh->package.validation_mode == libuasset::ValidationMode::strict);
    std::uint8_t* out_bytes = nullptr;
    std::size_t out_size = 0U;
    CHECK(uasset_package_write_memory(fresh.get(), nullptr, &out_bytes, &out_size, &error) ==
          UASSET_OK);
    CHECK(out_bytes != nullptr && out_size > 0U);
    if (out_bytes != nullptr && out_size > 0U) {
        uasset_open_options options;
        std::memset(&options, 0, sizeof(options));
        uasset_open_options_init(&options);
        options.verify_saved_hash = 0U;
        options.validation_mode = UASSET_VALIDATION_MODE_STRICT;
        uasset_error reopen_error;
        std::memset(&reopen_error, 0, sizeof(reopen_error));
        PackageOwner reopened(
            uasset_package_open_memory(out_bytes, out_size, &options, &reopen_error),
            uasset_package_release);
        if (reopened == nullptr) {
            std::fprintf(stderr, "strict reopen failed: %s\n", reopen_error.message);
        }
        CHECK(reopened != nullptr);
    }
    uasset_buffer_release(out_bytes);
}

} // namespace

int main() {
    test_strict_commit_policy();
    if (GFailures != 0) {
        std::fprintf(stderr, "%d strict semantic edit check(s) failed\n", GFailures);
        return 1;
    }
    std::printf("[PASS] integration.cpp.api.simple_semantic_edit_strict\n");
    return 0;
}
