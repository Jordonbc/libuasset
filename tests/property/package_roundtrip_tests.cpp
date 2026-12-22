#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <rapidcheck.h>

#include "error.h"
#include "limits.h"
#include "package.h"
#include "package_tables.h"
#include "package_writer.h"
#include "versioning.h"

namespace {

using libuasset::ExportEntry;
using libuasset::Error;
using libuasset::ImportEntry;
using libuasset::NameRef;
using libuasset::OpenOptions;
using libuasset::Package;
using libuasset::Status;
using libuasset::ValueResult;
using libuasset::WriteOptions;
using libuasset::WriteResult;

std::vector<std::uint8_t> generate_payload() {
    std::vector<std::uint8_t> payload =
        *rc::gen::resize(64, rc::gen::arbitrary<std::vector<std::uint8_t>>()).as("payload");
    if (payload.size() > 64) {
        payload.resize(64);
    }
    return payload;
}

std::string generate_name(std::size_t index) {
    const std::vector<std::uint8_t> raw =
        *rc::gen::resize(8, rc::gen::arbitrary<std::vector<std::uint8_t>>()).as("name bytes");
    std::string name = "N" + std::to_string(index) + "_";
    for (std::uint8_t byte : raw) {
        name.push_back(static_cast<char>('A' + static_cast<int>(byte % 26U)));
    }
    return name;
}

std::uint32_t add_name_or_fail(Package& package, const std::string& name,
                               std::vector<std::string>& expected_names) {
    std::uint32_t index = 0;
    const Status status = package.add_name(name, index);
    RC_ASSERT(status.has_value());
    expected_names.push_back(name);
    return index;
}

std::uint32_t allowed_package_flags_mask() {
    return libuasset::package_flags::kNewlyCreated | libuasset::package_flags::kClientOptional |
           libuasset::package_flags::kServerSideOnly | libuasset::package_flags::kCompiledIn |
           libuasset::package_flags::kForDiffing | libuasset::package_flags::kEditorOnly |
           libuasset::package_flags::kDeveloper | libuasset::package_flags::kUncookedOnly |
           libuasset::package_flags::kContainsNoAsset |
           libuasset::package_flags::kNotExternallyReferenceable |
           libuasset::package_flags::kContainsMapData | libuasset::package_flags::kContainsMap |
           libuasset::package_flags::kContainsScript;
}

void verify_reopened(const Package& original, const Package& reopened,
                     const std::vector<std::string>& expected_names,
                     std::uint32_t expected_package_flags) {
    RC_ASSERT(reopened.name_count() == original.name_count());
    RC_ASSERT(reopened.name_count() == expected_names.size());
    for (std::size_t index = 0; index < expected_names.size(); ++index) {
        RC_ASSERT(reopened.names.entries()[index].name.to_utf8() == expected_names[index]);
    }

    RC_ASSERT(reopened.import_count() == original.import_count());
    RC_ASSERT(reopened.import_count() == 2);
    for (std::size_t index = 0; index < original.import_count(); ++index) {
        RC_ASSERT(reopened.imports.entries()[index] == original.imports.entries()[index]);
    }

    RC_ASSERT(reopened.export_count() == original.export_count());
    RC_ASSERT(reopened.export_count() >= 1);
    RC_ASSERT(reopened.summary.package_flags == expected_package_flags);
    for (std::size_t index = 0; index < original.export_count(); ++index) {
        const ExportEntry& before = original.exports.entries()[index];
        const ExportEntry& after = reopened.exports.entries()[index];
        RC_ASSERT(after.class_index == before.class_index);
        RC_ASSERT(after.super_index == before.super_index);
        RC_ASSERT(after.template_index == before.template_index);
        RC_ASSERT(after.outer_index == before.outer_index);
        RC_ASSERT(after.object_name == before.object_name);
        RC_ASSERT(after.object_flags == before.object_flags);
        RC_ASSERT(after.forced_export == before.forced_export);
        RC_ASSERT(after.not_for_client == before.not_for_client);
        RC_ASSERT(after.not_for_server == before.not_for_server);
        RC_ASSERT(after.is_inherited_instance == before.is_inherited_instance);
        RC_ASSERT(after.package_flags == before.package_flags);
        RC_ASSERT(after.not_always_loaded_for_editor_game ==
                  before.not_always_loaded_for_editor_game);
        RC_ASSERT(after.is_asset == before.is_asset);
        RC_ASSERT(after.generate_public_hash == before.generate_public_hash);
        RC_ASSERT(after.first_export_dependency == before.first_export_dependency);
        RC_ASSERT(after.serialization_before_serialization_dependencies ==
                  before.serialization_before_serialization_dependencies);
        RC_ASSERT(after.create_before_serialization_dependencies ==
                  before.create_before_serialization_dependencies);
        RC_ASSERT(after.serialization_before_create_dependencies ==
                  before.serialization_before_create_dependencies);
        RC_ASSERT(after.create_before_create_dependencies ==
                  before.create_before_create_dependencies);
        RC_ASSERT(after.has_script_offsets == before.has_script_offsets);
        RC_ASSERT(after.script_serialization_start_offset ==
                  before.script_serialization_start_offset);
        RC_ASSERT(after.script_serialization_end_offset ==
                  before.script_serialization_end_offset);

        std::span<const std::uint8_t> before_payload;
        std::span<const std::uint8_t> after_payload;
        RC_ASSERT(original.get_export_payload(static_cast<std::uint32_t>(index),
                                              before_payload));
        RC_ASSERT(reopened.get_export_payload(static_cast<std::uint32_t>(index),
                                              after_payload));
        RC_ASSERT(after.serial_size == static_cast<std::int64_t>(before_payload.size()));
        RC_ASSERT(before_payload.size() == after_payload.size());
        RC_ASSERT(std::equal(before_payload.begin(), before_payload.end(),
                             after_payload.begin()));
    }
}

} // namespace

int main() {
    const bool passed = rc::check(
        "property.package_roundtrip: programmatic packages round-trip deterministically", [] {
            ValueResult<Package> created = libuasset::create_empty_package();
            RC_ASSERT(created.has_value());
            Package package = std::move(*created);

            std::vector<std::string> expected_names;
            expected_names.push_back("None");

            const std::uint32_t core_index =
                add_name_or_fail(package, "/Script/CoreUObject", expected_names);
            const std::uint32_t class_index = add_name_or_fail(package, "Class", expected_names);
            const std::uint32_t object_index = add_name_or_fail(package, "Object", expected_names);
            const std::uint32_t package_class_index =
                add_name_or_fail(package, "Package", expected_names);
            const std::uint32_t package_name_index =
                add_name_or_fail(package, "/Game/GeneratedPackage", expected_names);

            ImportEntry package_import;
            package_import.class_package = NameRef{static_cast<std::int32_t>(core_index), 0};
            package_import.class_name = NameRef{static_cast<std::int32_t>(package_class_index), 0};
            package_import.outer_index = 0;
            package_import.object_name = NameRef{static_cast<std::int32_t>(core_index), 0};
            package_import.package_name =
                NameRef{static_cast<std::int32_t>(package_name_index), 0};
            package_import.has_package_name = true;
            package_import.import_optional = *rc::gen::arbitrary<bool>().as("import optional 0");

            ImportEntry object_import;
            object_import.class_package = NameRef{static_cast<std::int32_t>(core_index), 0};
            object_import.class_name = NameRef{static_cast<std::int32_t>(class_index), 0};
            object_import.outer_index = -1;
            object_import.object_name = NameRef{static_cast<std::int32_t>(object_index), 0};
            object_import.package_name = NameRef{static_cast<std::int32_t>(package_name_index), 0};
            object_import.has_package_name = true;
            object_import.import_optional = *rc::gen::arbitrary<bool>().as("import optional 1");

            std::uint32_t added_index = 0;
            RC_ASSERT(package.add_import(package_import, added_index).has_value());
            RC_ASSERT(added_index == 0);
            RC_ASSERT(package.add_import(object_import, added_index).has_value());
            RC_ASSERT(added_index == 1);

            const int export_count = *rc::gen::inRange(1, 3).as("export count");
            for (int export_number = 0; export_number < export_count; ++export_number) {
                const std::uint32_t export_name_index = add_name_or_fail(
                    package, generate_name(static_cast<std::size_t>(export_number) + 1U),
                    expected_names);
                const std::vector<std::uint8_t> payload = generate_payload();

                ExportEntry entry;
                entry.class_index = -2;
                entry.super_index = 0;
                entry.template_index = 0;
                if (export_number == 0) {
                    entry.outer_index = 0;
                } else {
                    entry.outer_index = *rc::gen::arbitrary<bool>().as("nested export") ? 1 : 0;
                }
                entry.object_name =
                    NameRef{static_cast<std::int32_t>(export_name_index), 0};
                entry.object_flags = *rc::gen::arbitrary<std::uint32_t>().as("object flags");
                entry.forced_export = *rc::gen::arbitrary<bool>().as("forced export");
                entry.not_for_client = *rc::gen::arbitrary<bool>().as("not for client");
                entry.not_for_server = *rc::gen::arbitrary<bool>().as("not for server");
                entry.is_inherited_instance = *rc::gen::arbitrary<bool>().as("inherited");
                entry.package_flags = 0;
                entry.not_always_loaded_for_editor_game =
                    *rc::gen::arbitrary<bool>().as("not always loaded");
                entry.is_asset = *rc::gen::arbitrary<bool>().as("is asset");
                entry.generate_public_hash = *rc::gen::arbitrary<bool>().as("public hash");
                entry.first_export_dependency = -1;
                entry.has_script_offsets = true;
                entry.script_serialization_start_offset = 0;
                const bool use_script_end = *rc::gen::arbitrary<bool>().as("use script end");
                entry.script_serialization_end_offset =
                    use_script_end ? static_cast<std::int64_t>(payload.size()) : 0;

                const std::span<const std::uint8_t> payload_span(payload.data(), payload.size());
                RC_ASSERT(package.add_export(entry, payload_span, added_index).has_value());
                RC_ASSERT(added_index == static_cast<std::uint32_t>(export_number));
            }

            const std::uint32_t package_flags_value =
                *rc::gen::arbitrary<std::uint32_t>().as("package flags") &
                allowed_package_flags_mask();
            RC_ASSERT(package.set_package_flags(package_flags_value).has_value());

            WriteOptions write_options;
            write_options.verify_after_write = true;
            write_options.verify_saved_hash = true;
            ValueResult<WriteResult> first = libuasset::serialize_package(package, write_options);
            RC_ASSERT(first.has_value());

            OpenOptions open_options;
            open_options.verify_saved_hash = true;
            ValueResult<Package> reopened =
                libuasset::load_package_from_memory(first->bytes, open_options);
            RC_ASSERT(reopened.has_value());

            verify_reopened(package, *reopened, expected_names, package_flags_value);

            ValueResult<WriteResult> second =
                libuasset::serialize_package(*reopened, write_options);
            RC_ASSERT(second.has_value());
            RC_ASSERT(second->bytes == first->bytes);
        });
    return passed ? 0 : 1;
}
