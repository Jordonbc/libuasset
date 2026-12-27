// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/allocation/allocation_failure_support.h"
#include "support/property/tagged_reconstruction_fixture.h"

namespace {

using CPackage = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using CBuffer = std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)>;
using Bytes = std::vector<std::uint8_t>;

constexpr std::int32_t GCoreUObjectObjectImport = -2;
int GFailures = 0;

void check(bool passed, const char* expression, int line) {
    if (!passed) {
        std::cerr << line << ": " << expression << '\n';
        ++GFailures;
    }
}
#undef CHECK
#define CHECK(condition) check(static_cast<bool>(condition), #condition, __LINE__)

Bytes write_ok(uasset_package* package, uasset_error& error) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    const uasset_status status =
        uasset_package_write_memory(package, nullptr, &data, &size, &error);
    const CBuffer guard(data, uasset_buffer_release);
    CHECK(status == UASSET_OK && data != nullptr);
    if (status != UASSET_OK || data == nullptr) {
        std::cerr << "write failed: status=" << status << " msg=" << error.message << '\n';
        return {};
    }
    return Bytes(data, data + size);
}

CPackage open_verify(const Bytes& bytes, uasset_error& error) {
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    return CPackage(uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error),
                    uasset_package_release);
}

Bytes payload_copy(uasset_package* package, std::uint32_t index) {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_get_export_payload(package, index, &data, &size, nullptr) == UASSET_OK);
    return data != nullptr ? Bytes(data, data + size) : Bytes{};
}

recon_bytes proved_payload(bool swapped, const char* text) {
    const recon_bytes value = re_nested_value(text, swapped ? 1 : 0);
    return re_export(&value, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
}

CPackage build_loaded(bool swapped, Bytes& baseline, uasset_error& error) {
    CPackage created(uasset_package_create(nullptr), uasset_package_release);
    CHECK(created != nullptr);
    if (!created) {
        return created;
    }
    created->package.byte_swapped = swapped;
    created->package.summary.byte_swapped = swapped;
    const recon_bytes first = proved_payload(swapped, "OriginalExport");
    CHECK(re_add_exports(created.get(), &first, nullptr, 0U) == UASSET_OK);
    baseline = write_ok(created.get(), error);
    if (baseline.empty()) {
        return CPackage(nullptr, uasset_package_release);
    }
    CPackage loaded = open_verify(baseline, error);
    CHECK(loaded != nullptr);
    return loaded;
}

uasset_status add_loaded_import(uasset_package* package, const char* class_package,
                                const char* class_name, const char* object_name,
                                std::uint32_t& out_index) {
    std::uint32_t class_package_index = 0U;
    std::uint32_t class_name_index = 0U;
    std::uint32_t object_name_index = 0U;
    uasset_error error{};
    if (uasset_package_add_name(package, class_package, &class_package_index, &error) !=
            UASSET_OK ||
        uasset_package_add_name(package, class_name, &class_name_index, &error) != UASSET_OK ||
        uasset_package_add_name(package, object_name, &object_name_index, &error) != UASSET_OK) {
        return UASSET_ERROR_INTERNAL;
    }
    uasset_import_info info{};
    info.class_package.index = static_cast<std::int32_t>(class_package_index);
    info.class_name.index = static_cast<std::int32_t>(class_name_index);
    info.outer_index = -1;
    info.object_name.index = static_cast<std::int32_t>(object_name_index);
    return uasset_package_add_import(package, &info, &out_index, &error);
}

uasset_status add_loaded_export(uasset_package* package, const recon_bytes& body, const char* name,
                                std::uint32_t& out_index) {
    std::uint32_t name_index = 0U;
    uasset_error error{};
    if (uasset_package_add_name(package, name, &name_index, &error) != UASSET_OK) {
        return UASSET_ERROR_INTERNAL;
    }
    uasset_export_info info{};
    info.class_index = GCoreUObjectObjectImport;
    info.object_name.index = static_cast<std::int32_t>(name_index);
    info.first_export_dependency = -1;
    info.script_serialization_end_offset = static_cast<std::int64_t>(body.script_end);
    return uasset_package_add_export(package, &info, body.data, body.size, &out_index, &error);
}

void expect_write_refusal(uasset_package* package, const char* label) {
    uasset_error error{};
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    const uasset_status status =
        uasset_package_write_memory(package, nullptr, &data, &size, &error);
    CBuffer guard(data, uasset_buffer_release);
    if (status == UASSET_OK) {
        std::cerr << "unexpected success at " << label << '\n';
    }
    CHECK(status != UASSET_OK);
    CHECK(data == nullptr && size == 0U);
    CHECK(error.no_output == 1U);
}

void test_name_append_boundary(bool swapped) {
    uasset_error error{};
    Bytes baseline;
    CPackage loaded = build_loaded(swapped, baseline, error);
    CHECK(loaded != nullptr);
    if (!loaded) {
        return;
    }
    const std::uint32_t names_before = uasset_package_name_count(loaded.get());
    const Bytes original_payload = payload_copy(loaded.get(), 0U);
    std::vector<std::string> original_names;
    for (std::uint32_t index = 0U; index < names_before; ++index) {
        uasset_string value{};
        CHECK(uasset_package_get_name(loaded.get(), index, &value, nullptr) == UASSET_OK);
        original_names.emplace_back(value.data != nullptr ? value.data : "", value.length);
        uasset_string_release(&value);
    }

    const char* const appended_name = "ExportBoundaryName";
    std::uint32_t appended_index = 0U;
    CHECK(uasset_package_add_name(loaded.get(), appended_name, &appended_index, &error) ==
          UASSET_OK);
    CHECK(appended_index == names_before);
    CHECK(uasset_package_name_count(loaded.get()) == names_before + 1U);
    CHECK(loaded->package.summary.names_referenced_from_export_data_count >=
          static_cast<std::int32_t>(appended_index + 1U));

    const recon_bytes body = proved_payload(swapped, "BoundaryExport");
    uasset_export_info info{};
    info.class_index = GCoreUObjectObjectImport;
    info.object_name.index = static_cast<std::int32_t>(appended_index);
    info.first_export_dependency = -1;
    info.script_serialization_end_offset = static_cast<std::int64_t>(body.script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(loaded.get(), &info, body.data, body.size, &export_index,
                                    &error) == UASSET_OK);
    const Bytes written = write_ok(loaded.get(), error);
    CHECK(!written.empty() && written != baseline);
    if (written.empty()) {
        return;
    }
    CPackage reopened = open_verify(written, error);
    CHECK(reopened != nullptr);
    if (!reopened) {
        return;
    }
    uasset_package_details details{};
    CHECK(uasset_package_get_details(reopened.get(), &details, &error) == UASSET_OK);
    CHECK(details.names_referenced_from_export_data_count >=
          static_cast<std::int32_t>(appended_index + 1U));
    CHECK(details.names_referenced_from_export_data_count <=
          static_cast<std::int32_t>(uasset_package_name_count(reopened.get())));
    CHECK(uasset_package_name_count(reopened.get()) == names_before + 1U);
    for (std::uint32_t index = 0U; index < names_before; ++index) {
        uasset_string value{};
        CHECK(uasset_package_get_name(reopened.get(), index, &value, nullptr) == UASSET_OK);
        CHECK(std::string(value.data != nullptr ? value.data : "", value.length) ==
              original_names[index]);
        uasset_string_release(&value);
    }
    uasset_string appended_value{};
    CHECK(uasset_package_get_name(reopened.get(), appended_index, &appended_value, nullptr) ==
          UASSET_OK);
    CHECK(std::string(appended_value.data != nullptr ? appended_value.data : "",
                      appended_value.length) == appended_name);
    uasset_string_release(&appended_value);
    uasset_export_info reread{};
    CHECK(uasset_package_get_export(reopened.get(), export_index, &reread, &error) == UASSET_OK);
    CHECK(reread.object_name.index == static_cast<std::int32_t>(appended_index));
    CHECK(payload_copy(reopened.get(), 0U) == original_payload);

    uasset_string resolved{};
    CHECK(uasset_package_resolve_name(reopened.get(), reread.object_name, &resolved, &error) ==
          UASSET_OK);
    CHECK(std::string(resolved.data != nullptr ? resolved.data : "", resolved.length) ==
          appended_name);
    uasset_string_release(&resolved);
    CHECK(uasset_package_validate(reopened.get(), 0U, &error) == UASSET_OK);
    CHECK(uasset_package_validate(reopened.get(), 1U, &error) == UASSET_OK);
}

void test_name_boundary_duplicate_and_edit(bool swapped) {
    uasset_error error{};
    Bytes baseline;
    CPackage loaded = build_loaded(swapped, baseline, error);
    CHECK(loaded != nullptr);
    if (!loaded) {
        return;
    }
    const std::uint32_t name_count = uasset_package_name_count(loaded.get());
    const std::uint32_t header_only_index = name_count - 1U;
    uasset_string selected{};
    CHECK(uasset_package_get_name(loaded.get(), header_only_index, &selected, nullptr) ==
          UASSET_OK);
    const std::string selected_name(selected.data != nullptr ? selected.data : "", selected.length);
    uasset_string_release(&selected);
    CHECK(!selected_name.empty());
    std::vector<std::string> original_names;
    for (std::uint32_t index = 0U; index < name_count; ++index) {
        uasset_string value{};
        CHECK(uasset_package_get_name(loaded.get(), index, &value, nullptr) == UASSET_OK);
        original_names.emplace_back(value.data != nullptr ? value.data : "", value.length);
        uasset_string_release(&value);
    }
    const Bytes original_payload = payload_copy(loaded.get(), 0U);

    // Simulate a source boundary below an existing header-only name.
    loaded->package.summary.names_referenced_from_export_data_count = 2;
    std::uint32_t reused_index = 0U;
    CHECK(uasset_package_add_name(loaded.get(), selected_name.c_str(), &reused_index, &error) ==
          UASSET_OK);
    CHECK(reused_index == header_only_index);
    CHECK(loaded->package.summary.names_referenced_from_export_data_count >=
          static_cast<std::int32_t>(reused_index + 1U));

    const recon_bytes replacement = proved_payload(swapped, "ReplacedExport");
    CHECK(uasset_package_set_export_payload(loaded.get(), 0U, replacement.data, replacement.size, 0,
                                            static_cast<std::int64_t>(replacement.script_end),
                                            &error) == UASSET_OK);
    const Bytes written = write_ok(loaded.get(), error);
    CHECK(!written.empty() && written != baseline);
    if (written.empty()) {
        return;
    }
    CPackage reopened = open_verify(written, error);
    CHECK(reopened != nullptr);
    if (!reopened) {
        return;
    }
    uasset_package_details details{};
    CHECK(uasset_package_get_details(reopened.get(), &details, &error) == UASSET_OK);
    CHECK(details.names_referenced_from_export_data_count >=
          static_cast<std::int32_t>(header_only_index + 1U));
    CHECK(details.names_referenced_from_export_data_count <=
          static_cast<std::int32_t>(uasset_package_name_count(reopened.get())));
    for (std::uint32_t index = 0U; index < name_count; ++index) {
        uasset_string value{};
        CHECK(uasset_package_get_name(reopened.get(), index, &value, nullptr) == UASSET_OK);
        CHECK(std::string(value.data != nullptr ? value.data : "", value.length) ==
              original_names[index]);
        uasset_string_release(&value);
    }
    const Bytes replaced_payload = payload_copy(reopened.get(), 0U);
    CHECK(replaced_payload == Bytes(replacement.data, replacement.data + replacement.size));
    CHECK(replaced_payload != original_payload);
    CHECK(uasset_package_validate(reopened.get(), 0U, &error) == UASSET_OK);
    CHECK(uasset_package_validate(reopened.get(), 1U, &error) == UASSET_OK);
}

void test_name_boundary_duplicate_noop(bool swapped) {
    uasset_error error{};
    Bytes baseline;
    CPackage loaded = build_loaded(swapped, baseline, error);
    CHECK(loaded != nullptr);
    if (!loaded) {
        return;
    }
    const std::int32_t before = loaded->package.summary.names_referenced_from_export_data_count;
    uasset_string early{};
    CHECK(uasset_package_get_name(loaded.get(), 1U, &early, nullptr) == UASSET_OK);
    const std::string early_name(early.data != nullptr ? early.data : "", early.length);
    uasset_string_release(&early);
    std::uint32_t reused_index = 0U;
    CHECK(uasset_package_add_name(loaded.get(), early_name.c_str(), &reused_index, &error) ==
          UASSET_OK);
    CHECK(reused_index == 1U);
    CHECK(loaded->package.summary.names_referenced_from_export_data_count == before);
    CHECK(write_ok(loaded.get(), error) == baseline);
}

void test_payload_only_boundary(bool swapped) {
    uasset_error error{};
    Bytes baseline;
    CPackage loaded = build_loaded(swapped, baseline, error);
    CHECK(loaded != nullptr);
    if (!loaded) {
        return;
    }
    const std::uint32_t name_count = uasset_package_name_count(loaded.get());
    std::vector<std::string> original_names;
    for (std::uint32_t index = 0U; index < name_count; ++index) {
        uasset_string value{};
        CHECK(uasset_package_get_name(loaded.get(), index, &value, nullptr) == UASSET_OK);
        original_names.emplace_back(value.data != nullptr ? value.data : "", value.length);
        uasset_string_release(&value);
    }
    const Bytes original_payload = payload_copy(loaded.get(), 0U);
    const recon_bytes replacement = proved_payload(swapped, "ReplacedExport");
    CHECK(replacement.size == original_payload.size());

    // Lower the stored boundary below the existing export/payload name refs.
    loaded->package.summary.names_referenced_from_export_data_count = 2;
    const Bytes lowered = write_ok(loaded.get(), error);
    CHECK(!lowered.empty() && lowered != baseline);
    if (lowered.empty()) {
        return;
    }
    CHECK(uasset_package_set_export_payload(loaded.get(), 0U, replacement.data, replacement.size, 0,
                                            static_cast<std::int64_t>(replacement.script_end),
                                            &error) == UASSET_OK);
    CHECK(loaded->package.summary.names_referenced_from_export_data_count ==
          static_cast<std::int32_t>(name_count));

    const Bytes written = write_ok(loaded.get(), error);
    CHECK(!written.empty());
    if (written.empty()) {
        return;
    }
    CPackage reopened = open_verify(written, error);
    CHECK(reopened != nullptr);
    if (!reopened) {
        return;
    }
    uasset_package_details details{};
    CHECK(uasset_package_get_details(reopened.get(), &details, &error) == UASSET_OK);
    CHECK(details.names_referenced_from_export_data_count >= static_cast<std::int32_t>(name_count));
    CHECK(details.names_referenced_from_export_data_count <=
          static_cast<std::int32_t>(uasset_package_name_count(reopened.get())));
    for (std::uint32_t index = 0U; index < name_count; ++index) {
        uasset_string value{};
        CHECK(uasset_package_get_name(reopened.get(), index, &value, nullptr) == UASSET_OK);
        CHECK(std::string(value.data != nullptr ? value.data : "", value.length) ==
              original_names[index]);
        uasset_string_release(&value);
    }
    const Bytes replaced_payload = payload_copy(reopened.get(), 0U);
    CHECK(replaced_payload == Bytes(replacement.data, replacement.data + replacement.size));
    CHECK(replaced_payload != original_payload);
    CHECK(uasset_package_validate(reopened.get(), 0U, &error) == UASSET_OK);
    CHECK(uasset_package_validate(reopened.get(), 1U, &error) == UASSET_OK);
}

void test_refused_append_atomic_state(bool swapped) {
    uasset_error error{};
    Bytes baseline;
    CPackage loaded = build_loaded(swapped, baseline, error);
    CHECK(loaded != nullptr);
    if (!loaded) {
        return;
    }
    const std::uint32_t header_only_index = uasset_package_name_count(loaded.get()) - 1U;
    loaded->package.summary.names_referenced_from_export_data_count = 2;
    const Bytes before = write_ok(loaded.get(), error);
    CHECK(!before.empty());
    if (before.empty()) {
        return;
    }
    const std::size_t exports_before = loaded->package.exports.entries().size();
    const std::size_t proofs_before = loaded->package.loaded_export_append_proofs.size();
    const std::size_t depends_before = loaded->package.depends_map.export_dependencies.size();
    const std::int32_t boundary_before =
        loaded->package.summary.names_referenced_from_export_data_count;
    const bool modified_before = loaded->package.modified;
    const std::int32_t export_count_before = loaded->package.summary.export_count;

    uasset_export_info info{};
    info.class_index = GCoreUObjectObjectImport;
    info.object_name.index = static_cast<std::int32_t>(header_only_index);
    info.first_export_dependency = -1;
    const std::uint8_t opaque[1] = {0x7FU};
    std::uint32_t index = 0xDEADBEEFU;
    CHECK(uasset_package_add_export(loaded.get(), &info, opaque, sizeof(opaque), &index, &error) ==
          UASSET_ERROR_PRESERVATION);
    CHECK(error.no_output == 1U);
    CHECK(index == 0xDEADBEEFU);
    CHECK(loaded->package.summary.names_referenced_from_export_data_count == boundary_before);
    CHECK(loaded->package.modified == modified_before);
    CHECK(loaded->package.loaded_export_append_proofs.size() == proofs_before);
    CHECK(loaded->package.exports.entries().size() == exports_before);
    CHECK(loaded->package.depends_map.export_dependencies.size() == depends_before);
    CHECK(loaded->package.summary.export_count == export_count_before);
    CHECK(write_ok(loaded.get(), error) == before);
}

void test_tagged_edit_rollback_restores_name_boundary(bool swapped) {
    uasset_error error{};
    Bytes baseline;
    CPackage package = build_loaded(swapped, baseline, error);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_tagged_value_edit* edit = nullptr;
    CHECK(uasset_package_prepare_tagged_value_edit(package.get(), 0U, 0U, &edit, &error) ==
              UASSET_OK &&
          edit != nullptr);
    if (edit == nullptr) {
        return;
    }
    const std::uint32_t name_count = uasset_package_name_count(package.get());
    package->package.summary.names_referenced_from_export_data_count = 2;
    const Bytes before_edit = write_ok(package.get(), error);
    CHECK(!before_edit.empty() && before_edit != baseline);

    const Bytes payload_before = payload_copy(package.get(), 0U);
    const std::size_t override_before = package->package.export_payload_overrides.size();
    const bool override_present = !package->package.export_payload_overrides.empty() &&
                                  package->package.export_payload_overrides[0U].has_value();
    const Bytes prior_override = override_present
                                     ? Bytes(package->package.export_payload_overrides[0U]->begin(),
                                             package->package.export_payload_overrides[0U]->end())
                                     : Bytes{};
    const libuasset::ExportEntry entry_before = package->package.exports.entries()[0U];
    const bool modified_before = package->package.modified;
    const std::int32_t boundary_before =
        package->package.summary.names_referenced_from_export_data_count;
    const recon_bytes new_value = re_nested_value("rollback-value", swapped ? 1 : 0);

    // Fail injection after set_export_payload has raised the loaded name boundary
    // and published the override; rollback must restore every captured field.
    int GFailuresAfterPublish = 0;
    allocation_test::sweep_allocation_failures(
        "uasset_package_apply_tagged_value_edit rollback", [&](long failure_index) {
            const allocation_test::SweepResult result =
                allocation_test::injected_call(failure_index, [&]() {
                    return uasset_package_apply_tagged_value_edit(
                        package.get(), edit, new_value.data, new_value.size, &error);
                });
            CHECK(!result.escaped_exception);
            if (result.status == UASSET_OK) {
                CHECK(package->package.summary.names_referenced_from_export_data_count ==
                      static_cast<std::int32_t>(name_count));
                CHECK(package->package.modified);
                return result;
            }
            if (result.allocation_attempts > 0) {
                ++GFailuresAfterPublish;
            }
            CHECK(package->package.summary.names_referenced_from_export_data_count ==
                  boundary_before);
            CHECK(package->package.modified == modified_before);
            CHECK(package->package.exports.entries()[0U] == entry_before);
            CHECK(package->package.export_payload_overrides.size() == override_before);
            if (override_present) {
                CHECK(package->package.export_payload_overrides[0U].has_value() &&
                      Bytes(package->package.export_payload_overrides[0U]->begin(),
                            package->package.export_payload_overrides[0U]->end()) ==
                          prior_override);
            } else if (!package->package.export_payload_overrides.empty()) {
                CHECK(!package->package.export_payload_overrides[0U].has_value());
            }
            CHECK(payload_copy(package.get(), 0U) == payload_before);
            return result;
        });
    CHECK(GFailuresAfterPublish > 0);
    uasset_tagged_value_edit_release(edit);
    CHECK(payload_copy(package.get(), 0U) != payload_before);

    Bytes success_baseline;
    CPackage success_package = build_loaded(swapped, success_baseline, error);
    CHECK(success_package != nullptr);
    if (!success_package) {
        return;
    }
    success_package->package.summary.names_referenced_from_export_data_count = 2;
    uasset_tagged_value_edit* success_edit = nullptr;
    CHECK(uasset_package_prepare_tagged_value_edit(success_package.get(), 0U, 0U, &success_edit,
                                                   &error) == UASSET_OK &&
          success_edit != nullptr);
    if (success_edit != nullptr) {
        const recon_bytes success_value = re_nested_value("success-value", swapped ? 1 : 0);
        CHECK(uasset_package_apply_tagged_value_edit(success_package.get(), success_edit,
                                                     success_value.data, success_value.size,
                                                     &error) == UASSET_OK);
        CHECK(success_package->package.summary.names_referenced_from_export_data_count ==
              static_cast<std::int32_t>(name_count));
        CHECK(success_package->package.modified);
        const Bytes written = write_ok(success_package.get(), error);
        CHECK(!written.empty() && written != success_baseline);
        if (!written.empty()) {
            CPackage reopened = open_verify(written, error);
            CHECK(reopened != nullptr);
            if (reopened) {
                uasset_package_details details{};
                CHECK(uasset_package_get_details(reopened.get(), &details, &error) == UASSET_OK);
                CHECK(details.names_referenced_from_export_data_count >=
                      static_cast<std::int32_t>(name_count));
                CHECK(details.names_referenced_from_export_data_count <=
                      static_cast<std::int32_t>(uasset_package_name_count(reopened.get())));
                CHECK(uasset_package_validate(reopened.get(), 1U, &error) == UASSET_OK);
            }
        }
    }
    if (success_edit != nullptr) {
        uasset_tagged_value_edit_release(success_edit);
    }
}

void test_loaded_append_success(bool swapped) {
    uasset_error error{};
    Bytes baseline;
    CPackage loaded = build_loaded(swapped, baseline, error);
    CHECK(loaded != nullptr);
    if (!loaded) {
        return;
    }
    const Bytes original_payload = payload_copy(loaded.get(), 0U);
    const std::uint32_t imports_before = uasset_package_import_count(loaded.get());
    const std::uint32_t exports_before = uasset_package_export_count(loaded.get());

    std::uint32_t import_index = 0U;
    CHECK(add_loaded_import(loaded.get(), "/Script/Appended", "Package", "AppendedClass",
                            import_index) == UASSET_OK);
    CHECK(import_index == imports_before);
    CHECK(uasset_package_import_count(loaded.get()) == imports_before + 1U);
    const Bytes after_import = write_ok(loaded.get(), error);
    CHECK(!after_import.empty() && after_import != baseline);
    if (after_import.empty()) {
        return;
    }
    {
        CPackage reopened = open_verify(after_import, error);
        CHECK(reopened != nullptr);
        if (reopened) {
            CHECK(uasset_package_import_count(reopened.get()) == imports_before + 1U);
            CHECK(uasset_package_export_count(reopened.get()) == exports_before);
            CHECK(payload_copy(reopened.get(), 0U) == original_payload);
            uasset_import_info info{};
            CHECK(uasset_package_get_import(reopened.get(), import_index, &info, &error) ==
                  UASSET_OK);
            CHECK(info.outer_index == -1);
        }
    }

    const recon_bytes appended = proved_payload(swapped, "AppendedExport");
    std::uint32_t export_index = 0U;
    CHECK(add_loaded_export(loaded.get(), appended, "AppendedExportObject", export_index) ==
          UASSET_OK);
    CHECK(export_index == exports_before);
    CHECK(uasset_package_export_count(loaded.get()) == exports_before + 1U);
    const Bytes after_both = write_ok(loaded.get(), error);
    CHECK(!after_both.empty() && after_both != after_import);
    if (after_both.empty()) {
        return;
    }
    {
        CPackage reopened = open_verify(after_both, error);
        CHECK(reopened != nullptr);
        if (reopened) {
            CHECK(uasset_package_import_count(reopened.get()) == imports_before + 1U);
            CHECK(uasset_package_export_count(reopened.get()) == exports_before + 1U);
            CHECK(payload_copy(reopened.get(), 0U) == original_payload);
            const Bytes appended_copy = payload_copy(reopened.get(), export_index);
            CHECK(appended_copy.size() == appended.size);
            CHECK(appended_copy == Bytes(appended.data, appended.data + appended.size));
            uasset_export_info info{};
            CHECK(uasset_package_get_export(reopened.get(), export_index, &info, &error) ==
                  UASSET_OK);
            CHECK(info.script_serialization_end_offset ==
                  static_cast<std::int64_t>(appended.script_end));
            CHECK(info.serial_size == static_cast<std::int64_t>(appended.size));
            CHECK(info.serial_offset >= info.serial_size);
        }
    }
}

void test_loaded_append_refusals(bool swapped) {
    uasset_error error{};
    Bytes baseline;
    CPackage loaded = build_loaded(swapped, baseline, error);
    CHECK(loaded != nullptr);
    if (!loaded) {
        return;
    }
    const std::uint32_t imports_before = uasset_package_import_count(loaded.get());
    const std::uint32_t exports_before = uasset_package_export_count(loaded.get());

    uasset_export_info unproved{};
    unproved.class_index = GCoreUObjectObjectImport;
    unproved.object_name.index = 5;
    unproved.first_export_dependency = -1;
    const std::uint8_t opaque[1] = {0x7FU};
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_export(loaded.get(), &unproved, opaque, sizeof(opaque), &index,
                                    &error) == UASSET_ERROR_PRESERVATION);
    CHECK(error.no_output == 1U);
    CHECK(uasset_package_export_count(loaded.get()) == exports_before);
    CHECK(write_ok(loaded.get(), error) == baseline);

    uasset_import_info invalid{};
    invalid.class_package.index = 1;
    invalid.class_name.index = 3;
    invalid.object_name.index = 999;
    CHECK(uasset_package_add_import(loaded.get(), &invalid, &index, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_package_import_count(loaded.get()) == imports_before);
    CHECK(write_ok(loaded.get(), error) == baseline);

    uasset_import_info valid_import{};
    valid_import.class_package.index = 1;
    valid_import.class_name.index = 3;
    valid_import.outer_index = -1;
    valid_import.object_name.index = 4;
    const auto expect_import_refusal = [&]() {
        index = 0U;
        CHECK(uasset_package_add_import(loaded.get(), &valid_import, &index, &error) ==
              UASSET_ERROR_PRESERVATION);
        CHECK(uasset_package_import_count(loaded.get()) == imports_before);
    };

    loaded->package.summary.versions.ue5 =
        static_cast<std::int32_t>(libuasset::ue5_version::kImportTypeHierarchies) - 1;
    expect_import_refusal();
    loaded->package.summary.versions.ue5 =
        static_cast<std::int32_t>(libuasset::ue5_version::kImportTypeHierarchies);

    loaded->package.has_trailer = true;
    expect_import_refusal();
    loaded->package.has_trailer = false;

    loaded->package.bulk_region_override = true;
    expect_import_refusal();
    loaded->package.bulk_region_override = false;

    loaded->package.summary.package_flags = 0x00000200U;
    expect_import_refusal();
    loaded->package.summary.package_flags = 0;

    const recon_bytes proved = proved_payload(swapped, "RefusedLayoutExport");
    CHECK(add_loaded_export(loaded.get(), proved, "RefusedLayout", index) == UASSET_OK);
    const Bytes after_append = write_ok(loaded.get(), error);
    CHECK(!after_append.empty());
    if (after_append.empty()) {
        return;
    }

    loaded->package.summary.versions.ue5 =
        static_cast<std::int32_t>(libuasset::ue5_version::kImportTypeHierarchies) - 1;
    expect_write_refusal(loaded.get(), "older-ue5");
    loaded->package.summary.versions.ue5 =
        static_cast<std::int32_t>(libuasset::ue5_version::kImportTypeHierarchies);

    loaded->package.offset_table.present = true;
    expect_write_refusal(loaded.get(), "offset-table");
    loaded->package.offset_table.present = false;

    loaded->package.has_trailer = true;
    expect_write_refusal(loaded.get(), "trailer");
    loaded->package.has_trailer = false;

    loaded->package.summary.package_flags = 0x00000200U;
    expect_write_refusal(loaded.get(), "cooked-flags");
    loaded->package.summary.package_flags = 0;

    CHECK(write_ok(loaded.get(), error) == after_append);
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    test_name_append_boundary(false);
    test_name_append_boundary(true);
    test_name_boundary_duplicate_and_edit(false);
    test_name_boundary_duplicate_and_edit(true);
    test_name_boundary_duplicate_noop(false);
    test_name_boundary_duplicate_noop(true);
    test_payload_only_boundary(false);
    test_payload_only_boundary(true);
    test_refused_append_atomic_state(false);
    test_refused_append_atomic_state(true);
    test_tagged_edit_rollback_restores_name_boundary(false);
    test_tagged_edit_rollback_restores_name_boundary(true);
    test_loaded_append_success(false);
    test_loaded_append_success(true);
    test_loaded_append_refusals(false);
    test_loaded_append_refusals(true);
    std::error_code ignored;
    std::filesystem::remove(argv[1], ignored);
    return GFailures == 0 ? 0 : 1;
}
