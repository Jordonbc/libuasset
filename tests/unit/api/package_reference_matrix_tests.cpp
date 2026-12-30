// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/references.h>
#include <libuasset/advanced/package/transaction.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/property/property_mutation_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

std::vector<std::uint8_t> write_memory(uasset_package* package) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    const uasset_status status =
        uasset_package_write_memory(package, nullptr, &data, &size, &error);
    CHECK(status == UASSET_OK);
    std::vector<std::uint8_t> bytes;
    if (status == UASSET_OK && data != nullptr) {
        bytes.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return bytes;
}

PackageOwner open_loaded(const std::vector<std::uint8_t>& bytes, bool verify_hash) {
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = verify_hash ? 1U : 0U;
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        std::fprintf(stderr, "open failed: %s\n", error.message);
    }
    return package;
}

uasset_status attach_stream_export(uasset_package* package, const pm_wire* stream,
                                   std::uint32_t object_name, std::uint32_t* out_index,
                                   uasset_error* error) {
    std::vector<std::uint8_t> payload(1U + stream->pos + 4U, 0U);
    payload[0] = 0U;
    std::memcpy(payload.data() + 1U, stream->bytes, stream->pos);
    uasset_export_info info{};
    info.class_index = -2;
    info.object_name.index = static_cast<std::int32_t>(object_name);
    info.first_export_dependency = -1;
    info.script_serialization_start_offset = 0;
    info.script_serialization_end_offset = static_cast<std::int64_t>(1U + stream->pos);
    return uasset_package_add_export(package, &info, payload.data(), payload.size(), out_index,
                                     error);
}

struct Maps {
    uasset_package_reference_maps maps{};
    std::vector<std::int32_t> names;
    std::vector<std::int32_t> imports;
    std::vector<std::int32_t> soft_paths;
    std::vector<std::int32_t> exports;

    void fill(uasset_package* package) {
        names.resize(uasset_package_name_count(package));
        imports.resize(uasset_package_import_count(package));
        soft_paths.resize(uasset_package_soft_object_path_count(package));
        exports.resize(uasset_package_export_count(package));
        for (std::size_t i = 0U; i < names.size(); ++i) {
            names[i] = static_cast<std::int32_t>(i);
        }
        for (std::size_t i = 0U; i < imports.size(); ++i) {
            imports[i] = static_cast<std::int32_t>(i);
        }
        for (std::size_t i = 0U; i < soft_paths.size(); ++i) {
            soft_paths[i] = static_cast<std::int32_t>(i);
        }
        for (std::size_t i = 0U; i < exports.size(); ++i) {
            exports[i] = static_cast<std::int32_t>(i);
        }
        maps.struct_size = sizeof(maps);
        maps.reserved = 0U;
        maps.name_count = static_cast<std::uint32_t>(names.size());
        maps.import_count = static_cast<std::uint32_t>(imports.size());
        maps.soft_path_count = static_cast<std::uint32_t>(soft_paths.size());
        maps.export_count = static_cast<std::uint32_t>(exports.size());
        maps.names = names.empty() ? nullptr : names.data();
        maps.imports = imports.empty() ? nullptr : imports.data();
        maps.soft_paths = soft_paths.empty() ? nullptr : soft_paths.data();
        maps.exports = exports.empty() ? nullptr : exports.data();
    }
};

pm_wire build_matrix_stream(int swapped) {
    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type object_nodes[] = {{PM_N_OBJECT_PROPERTY, 0U}};
    const pm_type enum_nodes[] = {{PM_N_BYTE_PROPERTY, 1U}, {PM_N_ENUM_PATH, 0U}};
    const pm_type field_path_nodes[] = {{PM_N_FIELD_PATH_PROPERTY, 0U}};
    const pm_type soft_nodes[] = {{PM_N_SOFT_OBJECT_PROPERTY, 0U}};
    const pm_type name_nodes[] = {{PM_N_NAME_PROPERTY, 0U}};

    /* Target: external import 2 raw package index -3. */
    pm_i32(&value, -3, swapped);
    pm_tag(&stream, PM_N_TARGET, object_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, swapped);
    /* Outer: local export index 1 raw package index +2. */
    value.pos = 0U;
    pm_i32(&value, 2, swapped);
    pm_tag(&stream, PM_N_OUTER, object_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, swapped);
    /* Inner: enum-backed ByteProperty FName value. */
    value.pos = 0U;
    pm_fname_value(&value, PM_N_MUNICH, swapped);
    pm_tag(&stream, PM_N_INNER, enum_nodes, 2U, 0U, 0, nullptr, value.bytes, value.pos, swapped);
    /* Label: FieldPath with two segment names and external import owner. */
    value.pos = 0U;
    pm_i32(&value, 2, swapped);
    pm_name(&value, PM_N_OUTER, 0, swapped);
    pm_name(&value, PM_N_FLAG, 0, swapped);
    pm_i32(&value, -3, swapped);
    pm_tag(&stream, PM_N_LABEL, field_path_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos,
           swapped);
    /* Opt: inline modern soft object path with two FNames and compact sub-path. */
    value.pos = 0U;
    pm_name(&value, PM_N_SOFT_PKG, 0, swapped);
    pm_name(&value, PM_N_SOFT_ASSET, 0, swapped);
    pm_compact_string(&value, "Sub", swapped);
    pm_tag(&stream, PM_N_OPT, soft_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, swapped);
    /* Count: NameProperty value FName. */
    value.pos = 0U;
    pm_fname_value(&value, PM_N_OTHER, swapped);
    pm_tag(&stream, PM_N_COUNT, name_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, swapped);
    pm_terminator(&stream, swapped);
    return stream;
}

pm_wire build_simple_stream(int swapped) {
    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    pm_i32(&value, 9, swapped);
    pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, swapped);
    pm_terminator(&stream, swapped);
    return stream;
}

PackageOwner make_matrix_package(int swapped) {
    uasset_error error{};
    uasset_package* created = pm_package_create(&error);
    PackageOwner package(created, uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return package;
    }
    if (swapped != 0) {
        package->package.byte_swapped = true;
        package->package.summary.byte_swapped = true;
    }
    std::uint32_t external_pkg = 0U;
    std::uint32_t engine_pkg = 0U;
    CHECK(uasset_package_add_name(package.get(), "/Game/ExternalPkg", &external_pkg, &error) ==
          UASSET_OK);
    CHECK(uasset_package_add_name(package.get(), "/Script/Engine", &engine_pkg, &error) ==
          UASSET_OK);
    uasset_import_info import{};
    import.class_package.index = static_cast<std::int32_t>(external_pkg);
    import.class_name.index = PM_N_CLASS;
    import.outer_index = -1;
    import.object_name.index = PM_N_TARGET;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, &error) == UASSET_OK);
    CHECK(import_index == 2U);
    import.class_package.index = static_cast<std::int32_t>(engine_pkg);
    import.object_name.index = PM_N_ASSET;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, &error) == UASSET_OK);
    CHECK(import_index == 3U);
    const pm_wire rich = build_matrix_stream(swapped);
    const pm_wire simple = build_simple_stream(swapped);
    std::uint32_t export_index = 0U;
    CHECK(attach_stream_export(package.get(), &rich, PM_N_ASSET, &export_index, &error) ==
          UASSET_OK);
    CHECK(export_index == 0U);
    CHECK(attach_stream_export(package.get(), &simple, PM_N_EXTRA, &export_index, &error) ==
          UASSET_OK);
    CHECK(export_index == 1U);
    return package;
}

bool get_node_info(uasset_property_value* value, std::uint32_t node, uasset_value_node_info& info) {
    std::memset(&info, 0, sizeof(info));
    return uasset_property_value_get_node(value, node, &info, nullptr) == UASSET_OK;
}

std::string node_name_text(uasset_property_value* value, std::uint32_t node) {
    uasset_string text{};
    if (uasset_property_value_get_name_text(value, node, &text, nullptr) != UASSET_OK) {
        return {};
    }
    std::string result;
    if (text.data != nullptr) {
        result.assign(text.data, text.length);
    }
    uasset_string_release(&text);
    return result;
}

void check_matrix_decoded(uasset_package* package, bool remapped) {
    uasset_property_value* decoded = nullptr;
    CHECK(pm_decode_property_named(package, 0U, "Target", &decoded, nullptr));
    if (decoded != nullptr) {
        uasset_value_node_info info{};
        CHECK(get_node_info(decoded, 0U, info) && info.kind == UASSET_VALUE_OBJECT_REF &&
              info.has_package_index == 1U);
        CHECK(info.package_index == (remapped ? -4 : -3));
        uasset_property_value_release(decoded);
    }
    decoded = nullptr;
    CHECK(pm_decode_property_named(package, 0U, "Outer", &decoded, nullptr));
    if (decoded != nullptr) {
        uasset_value_node_info info{};
        CHECK(get_node_info(decoded, 0U, info));
        CHECK(info.package_index == (remapped ? 1 : 2));
        uasset_property_value_release(decoded);
    }
    decoded = nullptr;
    CHECK(pm_decode_property_named(package, 0U, "Inner", &decoded, nullptr));
    if (decoded != nullptr) {
        CHECK(node_name_text(decoded, 0U) == (remapped ? "Other" : "Munich"));
        uasset_property_value_release(decoded);
    }
    decoded = nullptr;
    CHECK(pm_decode_property_named(package, 0U, "Count", &decoded, nullptr));
    if (decoded != nullptr) {
        CHECK(node_name_text(decoded, 0U) == (remapped ? "Munich" : "Other"));
        uasset_property_value_release(decoded);
    }
    decoded = nullptr;
    CHECK(pm_decode_property_named(package, 0U, "Label", &decoded, nullptr));
    if (decoded != nullptr) {
        uasset_value_node_info root{};
        CHECK(get_node_info(decoded, 0U, root) && root.kind == UASSET_VALUE_FIELD_PATH &&
              root.has_package_index == 1U);
        CHECK(root.package_index == (remapped ? -4 : -3));
        CHECK(root.child_count == 2U);
        uasset_value_node_info first{};
        uasset_value_node_info second{};
        CHECK(get_node_info(decoded, 1U, first) && get_node_info(decoded, 2U, second));
        CHECK(first.role == UASSET_VALUE_ROLE_PATH_SEGMENT &&
              first.name_ref.index == static_cast<std::int32_t>(PM_N_OUTER));
        CHECK(second.role == UASSET_VALUE_ROLE_PATH_SEGMENT &&
              second.name_ref.index == static_cast<std::int32_t>(PM_N_FLAG));
        uasset_property_value_release(decoded);
    }
    decoded = nullptr;
    CHECK(pm_decode_property_named(package, 0U, "Opt", &decoded, nullptr));
    if (decoded != nullptr) {
        uasset_value_node_info root{};
        CHECK(get_node_info(decoded, 0U, root) && root.kind == UASSET_VALUE_SOFT_OBJECT_REF &&
              root.table_index == -1 && root.has_soft_path_names == 1U);
        CHECK(root.soft_package_name.index ==
              static_cast<std::int32_t>(remapped ? PM_N_SOFT_ASSET : PM_N_SOFT_PKG));
        CHECK(root.soft_asset_name.index ==
              static_cast<std::int32_t>(remapped ? PM_N_SOFT_PKG : PM_N_SOFT_ASSET));
        uasset_property_value_release(decoded);
    }
}

void test_reference_matrix(int swapped) {
    PackageOwner package = make_matrix_package(swapped);
    if (package == nullptr) {
        return;
    }
    uasset_package_reference_coverage_info coverage{};
    uasset_error error{};
    CHECK(uasset_package_scan_references(package.get(), &coverage, &error) == UASSET_OK);
    CHECK(coverage.payloads_covered == 1U && coverage.payloads_fully_covered == 1U);
    CHECK(coverage.undecoded_payload_count == 0U);
    CHECK(coverage.hard_reference_count == 2U);
    CHECK(coverage.soft_path_reference_count == 1U);
    CHECK(coverage.lazy_reference_target_count == 0U);
    check_matrix_decoded(package.get(), false);

    Maps maps;
    maps.fill(package.get());
    CHECK(maps.names.size() > PM_N_SOFT_ASSET);
    CHECK(maps.imports.size() == 4U && maps.exports.size() == 2U);
    const std::int32_t munich = static_cast<std::int32_t>(PM_N_MUNICH);
    const std::int32_t other = static_cast<std::int32_t>(PM_N_OTHER);
    const std::int32_t soft_pkg = static_cast<std::int32_t>(PM_N_SOFT_PKG);
    const std::int32_t soft_asset = static_cast<std::int32_t>(PM_N_SOFT_ASSET);
    maps.names[static_cast<std::size_t>(munich)] = other;
    maps.names[static_cast<std::size_t>(other)] = munich;
    maps.names[static_cast<std::size_t>(soft_pkg)] = soft_asset;
    maps.names[static_cast<std::size_t>(soft_asset)] = soft_pkg;
    maps.imports[2] = 3;
    maps.imports[3] = 2;
    maps.exports[0] = 1;
    maps.exports[1] = 0;
    maps.maps.names = maps.names.data();
    maps.maps.imports = maps.imports.data();
    maps.maps.soft_paths = maps.soft_paths.empty() ? nullptr : maps.soft_paths.data();
    maps.maps.exports = maps.exports.data();
    CHECK(uasset_package_remap_references(package.get(), &maps.maps, &error) == UASSET_OK);
    check_matrix_decoded(package.get(), true);

    coverage = {};
    CHECK(uasset_package_scan_references(package.get(), &coverage, &error) == UASSET_OK);
    CHECK(coverage.hard_reference_count == 1U); /* Engine import is dependency-ineligible. */
    CHECK(coverage.soft_path_reference_count == 1U);
    CHECK(uasset_package_refresh_dependencies(package.get(), &error) == UASSET_OK);
    CHECK(uasset_package_depends_count(package.get(), 0U, &error) == 1U);
    std::int32_t dependency = 0;
    CHECK(uasset_package_get_depends(package.get(), 0U, 0U, &dependency, &error) == UASSET_OK);
    CHECK(dependency == 1);
    CHECK(uasset_package_depends_count(package.get(), 1U, &error) == 0U);

    const std::vector<std::uint8_t> bytes = write_memory(package.get());
    CHECK(!bytes.empty());
    PackageOwner reopened = open_loaded(bytes, true);
    if (reopened != nullptr) {
        check_matrix_decoded(reopened.get(), true);
        CHECK(uasset_package_scan_references(reopened.get(), &coverage, &error) == UASSET_OK);
        CHECK(coverage.hard_reference_count == 1U);
        CHECK(uasset_package_depends_count(reopened.get(), 0U, &error) == 1U);
        dependency = 0;
        CHECK(uasset_package_get_depends(reopened.get(), 0U, 0U, &dependency, &error) == UASSET_OK);
        CHECK(dependency == 1);
    }
}

void test_soft_path_table_remap(int swapped) {
    uasset_error error{};
    PackageOwner package(pm_package_create(&error), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    if (swapped != 0) {
        package->package.byte_swapped = true;
        package->package.summary.byte_swapped = true;
    }
    uasset_package_transaction* transaction = nullptr;
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    if (transaction == nullptr) {
        return;
    }
    uasset_transaction_soft_path_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.variant = UASSET_TRANSACTION_SOFT_PATH_MODERN;
    desc.package_name.index = PM_N_SOFT_PKG;
    desc.asset_name.index = PM_N_SOFT_ASSET;
    std::uint32_t soft_index = 0U;
    desc.sub_path = "Sub0";
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &soft_index,
                                                          &error) == UASSET_OK);
    CHECK(soft_index == 0U);
    desc.sub_path = "Sub1";
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &soft_index,
                                                          &error) == UASSET_OK);
    CHECK(soft_index == 1U);
    std::uint8_t* committed = nullptr;
    std::size_t committed_size = 0U;
    CHECK(uasset_package_transaction_commit(transaction, nullptr, &committed, &committed_size,
                                            &error) == UASSET_OK);
    uasset_buffer_release(committed);
    uasset_package_transaction_release(transaction);
    CHECK(uasset_package_soft_object_path_count(package.get()) == 2U);

    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type soft_nodes[] = {{PM_N_SOFT_OBJECT_PROPERTY, 0U}};
    pm_i32(&value, 0, swapped);
    pm_tag(&stream, PM_N_OPT, soft_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, swapped);
    pm_terminator(&stream, swapped);
    std::uint32_t export_index = 0U;
    CHECK(attach_stream_export(package.get(), &stream, PM_N_ASSET, &export_index, &error) ==
          UASSET_OK);
    CHECK(export_index == 0U);

    uasset_package_reference_coverage_info coverage{};
    CHECK(uasset_package_scan_references(package.get(), &coverage, &error) == UASSET_OK);
    CHECK(coverage.payloads_fully_covered == 1U && coverage.soft_path_reference_count == 1U);

    Maps maps;
    maps.fill(package.get());
    CHECK(maps.soft_paths.size() == 2U);
    maps.soft_paths[0] = 1;
    maps.soft_paths[1] = 0;
    maps.maps.soft_paths = maps.soft_paths.data();
    const std::vector<std::uint8_t> before_invalid = write_memory(package.get());
    maps.soft_paths[1] = 1; /* Duplicate target rejected. */
    CHECK(uasset_package_remap_references(package.get(), &maps.maps, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(write_memory(package.get()) == before_invalid);
    maps.soft_paths[1] = 0;
    CHECK(uasset_package_remap_references(package.get(), &maps.maps, &error) == UASSET_OK);

    uasset_property_value* decoded = nullptr;
    CHECK(pm_decode_property_named(package.get(), 0U, "Opt", &decoded, nullptr));
    if (decoded != nullptr) {
        uasset_value_node_info root{};
        CHECK(get_node_info(decoded, 0U, root) && root.kind == UASSET_VALUE_SOFT_OBJECT_REF);
        CHECK(root.table_index == 1);
        uasset_property_value_release(decoded);
    }
    CHECK(uasset_package_refresh_dependencies(package.get(), &error) == UASSET_OK);
    CHECK(uasset_package_depends_count(package.get(), 0U, &error) == 0U);
    const std::vector<std::uint8_t> bytes = write_memory(package.get());
    CHECK(!bytes.empty());
    PackageOwner reopened = open_loaded(bytes, true);
    if (reopened != nullptr) {
        CHECK(uasset_package_soft_object_path_count(reopened.get()) == 2U);
        decoded = nullptr;
        CHECK(pm_decode_property_named(reopened.get(), 0U, "Opt", &decoded, nullptr));
        if (decoded != nullptr) {
            uasset_value_node_info root{};
            CHECK(get_node_info(decoded, 0U, root) && root.table_index == 1);
            uasset_property_value_release(decoded);
        }
    }
}

void test_fail_closed_payloads(int swapped) {
    uasset_error error{};
    {
        PackageOwner package(pm_package_create(&error), uasset_package_release);
        CHECK(package != nullptr);
        if (package == nullptr) {
            return;
        }
        if (swapped != 0) {
            package->package.byte_swapped = true;
            package->package.summary.byte_swapped = true;
        }
        const std::uint8_t opaque[2] = {0x7FU, 0x11U};
        uasset_export_info info{};
        info.class_index = -2;
        info.object_name.index = PM_N_ASSET;
        info.first_export_dependency = -1;
        info.script_serialization_start_offset = 0;
        info.script_serialization_end_offset = 0;
        std::uint32_t export_index = 0U;
        CHECK(uasset_package_add_export(package.get(), &info, opaque, sizeof(opaque), &export_index,
                                        &error) == UASSET_OK);
        uasset_package_reference_coverage_info coverage{};
        CHECK(uasset_package_scan_references(package.get(), &coverage, &error) == UASSET_OK);
        CHECK(coverage.payloads_covered == 0U && coverage.payloads_fully_covered == 0U);
        CHECK(coverage.undecoded_payload_count == 1U);
        const std::vector<std::uint8_t> baseline = write_memory(package.get());
        Maps maps;
        maps.fill(package.get());
        const std::int32_t munich = static_cast<std::int32_t>(PM_N_MUNICH);
        const std::int32_t other = static_cast<std::int32_t>(PM_N_OTHER);
        maps.names[static_cast<std::size_t>(munich)] = other;
        maps.names[static_cast<std::size_t>(other)] = munich;
        maps.maps.names = maps.names.data();
        CHECK(uasset_package_remap_references(package.get(), &maps.maps, &error) ==
              UASSET_ERROR_PRESERVATION);
        CHECK(write_memory(package.get()) == baseline);
        CHECK(uasset_package_refresh_dependencies(package.get(), &error) ==
              UASSET_ERROR_PRESERVATION);
        CHECK(write_memory(package.get()) == baseline);
    }
    {
        PackageOwner package(pm_package_create(&error), uasset_package_release);
        CHECK(package != nullptr);
        if (package == nullptr) {
            return;
        }
        if (swapped != 0) {
            package->package.byte_swapped = true;
            package->package.summary.byte_swapped = true;
        }
        pm_wire stream;
        pm_wire value;
        std::memset(&stream, 0, sizeof(stream));
        std::memset(&value, 0, sizeof(value));
        const pm_type object_nodes[] = {{PM_N_OBJECT_PROPERTY, 0U}};
        pm_i32(&value, 99, swapped); /* References no existing import/export. */
        pm_tag(&stream, PM_N_TARGET, object_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos,
               swapped);
        pm_terminator(&stream, swapped);
        std::uint32_t export_index = 0U;
        CHECK(attach_stream_export(package.get(), &stream, PM_N_ASSET, &export_index, &error) ==
              UASSET_OK);
        const std::vector<std::uint8_t> baseline = write_memory(package.get());
        uasset_package_reference_coverage_info coverage{};
        CHECK(uasset_package_scan_references(package.get(), &coverage, &error) == UASSET_OK);
        CHECK(coverage.payloads_covered == 0U && coverage.payloads_fully_covered == 0U);
        CHECK(coverage.undecoded_payload_count == 1U);
        CHECK(write_memory(package.get()) == baseline);
        Maps maps;
        maps.fill(package.get());
        const std::int32_t munich = static_cast<std::int32_t>(PM_N_MUNICH);
        const std::int32_t other = static_cast<std::int32_t>(PM_N_OTHER);
        maps.names[static_cast<std::size_t>(munich)] = other;
        maps.names[static_cast<std::size_t>(other)] = munich;
        maps.maps.names = maps.names.data();
        CHECK(uasset_package_remap_references(package.get(), &maps.maps, &error) ==
              UASSET_ERROR_PRESERVATION);
        CHECK(write_memory(package.get()) == baseline);
        CHECK(uasset_package_refresh_dependencies(package.get(), &error) ==
              UASSET_ERROR_PRESERVATION);
        CHECK(write_memory(package.get()) == baseline);
    }
}

} // namespace

int main() {
    test_reference_matrix(0);
    test_reference_matrix(1);
    test_soft_path_table_remap(0);
    test_soft_path_table_remap(1);
    test_fail_closed_payloads(0);
    test_fail_closed_payloads(1);
    if (GFailures == 0) {
        std::printf("[PASS] unit.api.package_reference_matrix\n");
        return 0;
    }
    std::fprintf(stderr, "%d reference matrix check(s) failed\n", GFailures);
    return 1;
}
