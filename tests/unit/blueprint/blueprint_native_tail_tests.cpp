// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include "support/blueprint/blueprint_fixture.h"
#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

void put_word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (3U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

std::vector<std::uint8_t> script_none_swapped(bool swapped) {
    std::vector<std::uint8_t> out;
    out.push_back(0U);
    put_word(out, 0U, swapped);
    put_word(out, 0U, swapped);
    return out;
}

uasset_blueprint_format make_format(uint8_t swapped, std::int32_t ue4, std::int32_t framework,
                                    std::int32_t ue5_main) {
    uasset_blueprint_format format{};
    format.struct_size = static_cast<std::uint32_t>(sizeof(format));
    format.swapped = swapped;
    format.file_version_ue4 = ue4;
    format.blueprints_object_version = 10;
    format.framework_object_version = framework;
    format.release_object_version = 32;
    format.ue5_main_stream_version = ue5_main;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

void set_swapped(blueprint_fixture_pkg& pkg, bool swapped) {
    pkg.package->package.summary.byte_swapped = swapped;
    pkg.package->package.byte_swapped = swapped;
}

std::vector<std::uint8_t> legacy_payload(bool swapped, bool include_bool, std::int32_t skeleton,
                                         bool include_generated, std::int32_t generated,
                                         const std::vector<std::uint8_t>& extra) {
    std::vector<std::uint8_t> payload = script_none_swapped(swapped);
    put_word(payload, 0U, swapped); /* lazy marker */
    if (include_bool) {
        put_word(payload, 1U, swapped);
    }
    if (skeleton >= 0) {
        put_word(payload, static_cast<std::uint32_t>(skeleton), swapped);
    }
    if (include_generated) {
        put_word(payload, static_cast<std::uint32_t>(generated), swapped);
    }
    payload.insert(payload.end(), extra.begin(), extra.end());
    return payload;
}

void test_legacy_core_fields(bool swapped) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    set_swapped(pkg, swapped);
    const std::vector<std::uint8_t> payload =
        legacy_payload(swapped, true, 1, true, 0, {0xAAU, 0xBBU});
    const std::int64_t script_end = 9;
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_core_ref,
                                       blueprint_fixture_tag_name(&pkg, "LegacyCore"),
                                       payload.data(), payload.size(), script_end, 0U) == 0);
    uasset_blueprint_format format = make_format(swapped ? 1U : 0U, 239, 34, 50);
    uasset_blueprint_object* object = nullptr;
    uasset_error error{};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, nullptr, &object, &error) ==
          UASSET_OK);
    CHECK(object != nullptr);
    uasset_blueprint_object_info info{};
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.has_legacy_discarded_bool == 1U && info.legacy_discarded_bool == 1U);
    CHECK(info.has_legacy_skeleton_generated_class == 1U &&
          info.legacy_skeleton_generated_class_ref == 1);
    CHECK(info.has_legacy_generated_class == 1U && info.legacy_generated_class_ref == 0);
    CHECK(info.legacy_tail_consumed == 12U && info.trailing_size == 2U);
    const std::uint8_t* trailing = nullptr;
    std::size_t trailing_size = 0U;
    CHECK(uasset_blueprint_object_get_trailing_bytes(object, &trailing, &trailing_size, &error) ==
              UASSET_OK &&
          trailing_size == 2U && trailing[0] == 0xAAU && trailing[1] == 0xBBU);
    uasset_blueprint_object_release(object);

    /* Regenerating context suppresses the GeneratedClass ref read. */
    uasset_blueprint_object_context context{};
    context.struct_size = static_cast<std::uint32_t>(sizeof(context));
    context.legacy_regenerating_on_load = 1U;
    object = nullptr;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, &context, &object, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.has_legacy_discarded_bool == 1U && info.has_legacy_skeleton_generated_class == 1U &&
          info.has_legacy_generated_class == 0U && info.legacy_tail_consumed == 8U &&
          info.trailing_size == 6U);
    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);
}

void test_legacy_version_gates(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    set_swapped(pkg, false);
    /* FileVersionUE4 221 skips both legacy class refs; framework gate still reads bool. */
    std::vector<std::uint8_t> payload = legacy_payload(false, true, -1, false, 0, {0xEEU, 0xFFU});
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "Version221"),
                                       payload.data(), payload.size(), 9, 0U) == 0);
    uasset_blueprint_format format = make_format(0U, 221, 34, 50);
    uasset_blueprint_object* object = nullptr;
    uasset_error error{};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, nullptr, &object, &error) ==
          UASSET_OK);
    uasset_blueprint_object_info info{};
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.has_legacy_discarded_bool == 1U && info.has_legacy_skeleton_generated_class == 0U &&
          info.has_legacy_generated_class == 0U && info.legacy_tail_consumed == 4U &&
          info.trailing_size == 2U);
    uasset_blueprint_object_release(object);

    /* Framework >= 35 omits bool but old UE4 still carries class refs. */
    blueprint_fixture_release_package(&pkg);
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    set_swapped(pkg, false);
    payload = legacy_payload(false, false, 1, true, 0, {0xCCU, 0xDDU});
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "Version35"),
                                       payload.data(), payload.size(), 9, 0U) == 0);
    format = make_format(0U, 239, 35, 50);
    object = nullptr;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, nullptr, &object, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.has_legacy_discarded_bool == 0U && info.has_legacy_skeleton_generated_class == 1U &&
          info.has_legacy_generated_class == 1U && info.legacy_tail_consumed == 8U &&
          info.trailing_size == 2U);
    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);
}

void test_legacy_malformed(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    set_swapped(pkg, false);
    std::vector<std::uint8_t> payload = script_none_swapped(false);
    put_word(payload, 0U, false); /* lazy only, missing required legacy bool */
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "BadLegacy"),
                                       payload.data(), payload.size(), 9, 0U) == 0);
    uasset_blueprint_format format = make_format(0U, 239, 34, 50);
    uasset_blueprint_object* sentinel = reinterpret_cast<uasset_blueprint_object*>(0x1234U);
    uasset_blueprint_object* unchanged = sentinel;
    uasset_error error{};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, nullptr, &unchanged, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unchanged == sentinel);
    blueprint_fixture_release_package(&pkg);

    /* Truncated SkeletonGeneratedClass reference is malformed. */
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    set_swapped(pkg, false);
    payload = script_none_swapped(false);
    put_word(payload, 0U, false); /* lazy */
    put_word(payload, 0U, false); /* bool false */
    payload.push_back(0x01U);
    payload.push_back(0x02U);
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_blueprint_ref,
                                       blueprint_fixture_tag_name(&pkg, "BadSkeleton"),
                                       payload.data(), payload.size(), 9, 0U) == 0);
    unchanged = sentinel;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, nullptr, &unchanged, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unchanged == sentinel);
    blueprint_fixture_release_package(&pkg);
}

void test_bgc_sparse_gate(bool swapped) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    set_swapped(pkg, swapped);
    std::vector<std::uint8_t> payload = script_none_swapped(swapped);
    const std::int64_t script_end = 9;
    put_word(payload, 1U, swapped); /* SparseClassDataStruct ref */
    payload.push_back(0xAAU);
    payload.push_back(0xBBU);
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_bgc_ref, blueprint_fixture_tag_name(&pkg, "BGC_CDO"), payload.data(),
              payload.size(), script_end, BLUEPRINT_FIXTURE_CLASS_DEFAULT_OBJECT_FLAG) == 0);
    uasset_blueprint_format format = make_format(swapped ? 1U : 0U, 522, 40, 50);
    uasset_blueprint_object_context context{};
    context.struct_size = static_cast<std::uint32_t>(sizeof(context));
    context.sparse_class_data_serializable = 1U;
    uasset_blueprint_object* object = nullptr;
    uasset_error error{};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, &context, &object, &error) ==
          UASSET_OK);
    uasset_blueprint_object_info info{};
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.has_sparse_class_struct_ref == 1U && info.sparse_class_struct_ref == 1);
    CHECK(info.has_sparse_class_data == 1U && info.sparse_class_data_size == 2U &&
          info.sparse_class_data_offset == 13U);
    CHECK(info.legacy_tail_consumed == 6U && info.trailing_size == 0U);
    const std::uint8_t* sparse = nullptr;
    std::size_t sparse_size = 0U;
    CHECK(uasset_blueprint_object_get_sparse_class_data_bytes(object, &sparse, &sparse_size,
                                                              &error) == UASSET_OK &&
          sparse_size == 2U && sparse[0] == 0xAAU && sparse[1] == 0xBBU);
    uasset_blueprint_object_release(object);

    /* Skipped sparse block preserves tail without parsing a ref. */
    context.sparse_class_data_serializable = 0U;
    context.sparse_class_data_skipped = 1U;
    object = nullptr;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, &context, &object, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.sparse_class_data_skipped == 1U && info.has_sparse_class_struct_ref == 0U &&
          info.legacy_tail_consumed == 0U && info.trailing_size == 6U);
    uasset_blueprint_object_release(object);

    /* Missing/mismatched SparseClassDataStruct skips data and preserves tail. */
    context.sparse_class_data_skipped = 0U;
    context.sparse_class_data_serializable = 1U;
    context.sparse_class_data_struct_unavailable = 1U;
    format.ue5_main_stream_version = 50;
    object = nullptr;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, &context, &object, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.has_sparse_class_struct_ref == 1U && info.sparse_class_struct_ref == 1);
    CHECK(info.has_sparse_class_data == 0U && info.sparse_class_data_skipped == 1U &&
          info.sparse_class_data_struct_unavailable == 1U);
    CHECK(info.legacy_tail_consumed == 4U && info.trailing_size == 2U);
    const std::uint8_t* trailing = nullptr;
    std::size_t trailing_size = 0U;
    CHECK(uasset_blueprint_object_get_trailing_bytes(object, &trailing, &trailing_size, &error) ==
              UASSET_OK &&
          trailing_size == 2U && trailing[0] == 0xAAU && trailing[1] == 0xBBU);
    CHECK(uasset_blueprint_object_get_sparse_class_data_bytes(object, &sparse, &sparse_size,
                                                              &error) == UASSET_OK &&
          sparse == nullptr && sparse_size == 0U);
    uasset_blueprint_object_release(object);

    /* Pre-33 gate carries serialized sparse bytes directly without struct ref. */
    context.sparse_class_data_struct_unavailable = 0U;
    context.sparse_class_data_skipped = 0U;
    context.sparse_class_data_serializable = 1U;
    format.ue5_main_stream_version = 32;
    object = nullptr;
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, &context, &object, &error) ==
          UASSET_OK);
    CHECK(uasset_blueprint_object_get_info(object, &info, &error) == UASSET_OK);
    CHECK(info.has_sparse_class_struct_ref == 0U && info.has_sparse_class_data == 1U &&
          info.sparse_class_data_offset == 9U && info.sparse_class_data_size == 6U);
    uasset_blueprint_object_release(object);
    blueprint_fixture_release_package(&pkg);
}

void test_bgc_sparse_malformed(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    set_swapped(pkg, false);
    std::vector<std::uint8_t> payload = script_none_swapped(false);
    payload.push_back(0xAAU);
    payload.push_back(0xBBU);
    CHECK(blueprint_fixture_add_export(
              &pkg, pkg.class_bgc_ref, blueprint_fixture_tag_name(&pkg, "TruncatedSparse"),
              payload.data(), payload.size(), 9, BLUEPRINT_FIXTURE_CLASS_DEFAULT_OBJECT_FLAG) == 0);
    uasset_blueprint_format format = make_format(0U, 522, 40, 50);
    uasset_blueprint_object_context context{};
    context.struct_size = static_cast<std::uint32_t>(sizeof(context));
    uasset_blueprint_object* sentinel = reinterpret_cast<uasset_blueprint_object*>(0x1234U);
    uasset_blueprint_object* unchanged = sentinel;
    uasset_error error{};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, &context, &unchanged, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unchanged == sentinel);
    blueprint_fixture_release_package(&pkg);
}

void test_blueprint_native_class_identity(void) {
    blueprint_fixture_pkg pkg;
    CHECK(blueprint_fixture_setup_package(&pkg) != 0);
    set_swapped(pkg, false);
    const size_t engine_index = (size_t)(-pkg.engine_top_ref - 1);
    pkg.package->package.imports.entries()[engine_index].class_name.index = (int32_t)pkg.n_class;
    const std::vector<std::uint8_t> payload = [&]() {
        std::vector<std::uint8_t> bytes = script_none_swapped(false);
        put_word(bytes, 0U, false); /* lazy marker without GUID */
        return bytes;
    }();
    CHECK(blueprint_fixture_add_export(&pkg, pkg.class_bgc_ref,
                                       blueprint_fixture_tag_name(&pkg, "WrongIdentity"),
                                       payload.data(), payload.size(), 9, 0U) == 0);
    uasset_blueprint_format format = make_format(0U, 522, 40, 50);
    uasset_blueprint_object* sentinel = reinterpret_cast<uasset_blueprint_object*>(0x1234U);
    uasset_blueprint_object* unchanged = sentinel;
    uasset_error error{};
    CHECK(uasset_blueprint_decode_object(pkg.package, 0U, &format, nullptr, &unchanged, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(unchanged == sentinel);
    blueprint_fixture_release_package(&pkg);
}

} // namespace

int main() {
    test_legacy_core_fields(false);
    test_legacy_core_fields(true);
    test_legacy_version_gates();
    test_legacy_malformed();
    test_bgc_sparse_gate(false);
    test_bgc_sparse_gate(true);
    test_bgc_sparse_malformed();
    test_blueprint_native_class_identity();
    if (GFailures != 0) {
        std::fprintf(stderr, "%d failures\n", GFailures);
        return 1;
    }
    return 0;
}
