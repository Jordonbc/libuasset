// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

void put32(Bytes& out, std::uint32_t value) {
    for (unsigned index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void putName(Bytes& out, std::uint32_t index) {
    put32(out, index);
    put32(out, 0U);
}

void appendScript(Bytes& out) {
    out.push_back(0U);
    putName(out, 0U);
}

void appendMarker(Bytes& out, bool has_guid) {
    put32(out, has_guid ? 1U : 0U);
    if (has_guid) {
        put32(out, 0x11223344U);
        put32(out, 0x55667788U);
        put32(out, 0x99AABBCCU);
        put32(out, 0xDDEEFF00U);
    }
}

void addName(uasset_package* package, const char* text, std::uint32_t& out) {
    uasset_package_add_name(package, text, &out, nullptr);
}

PackageOwner makePackage(std::int32_t ue5, const char* package_path, const char* class_name,
                         int32_t class_index, const Bytes& payload, bool set_offsets,
                         int64_t script_start, int64_t script_end, std::uint32_t object_flags,
                         std::uint32_t* out_export_count = nullptr) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue5 = ue5;
    std::uint32_t core = 0U;
    std::uint32_t package_name = 0U;
    std::uint32_t class_object = 0U;
    std::uint32_t object_name = 0U;
    std::uint32_t asset_name = 0U;
    std::uint32_t path_index = 0U;
    std::uint32_t class_name_index = 0U;
    addName(package.get(), "/Script/CoreUObject", core);
    addName(package.get(), "Package", package_name);
    addName(package.get(), "Class", class_object);
    addName(package.get(), "Object", object_name);
    addName(package.get(), "Asset", asset_name);
    addName(package.get(), package_path, path_index);
    addName(package.get(), class_name, class_name_index);
    std::uint32_t func_name_index = 0U;
    std::uint32_t config_name_index = 0U;
    addName(package.get(), "FuncName", func_name_index);
    addName(package.get(), "ConfigName", config_name_index);
    (void)func_name_index;
    (void)config_name_index;
    uasset_import_info import{};
    import.class_package.index = static_cast<int32_t>(core);
    import.class_name.index = static_cast<int32_t>(package_name);
    import.object_name.index = static_cast<int32_t>(path_index);
    std::uint32_t import_index = 0U;
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    import.class_name.index = static_cast<int32_t>(class_object);
    import.object_name.index = static_cast<int32_t>(class_name_index);
    import.outer_index = -1;
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_export_info entry{};
    entry.class_index = class_index;
    entry.object_name.index =
        class_index == 0 ? static_cast<int32_t>(object_name) : static_cast<int32_t>(asset_name);
    entry.first_export_dependency = -1;
    entry.object_flags = object_flags;
    if (set_offsets) {
        entry.has_script_offsets = 1U;
        entry.script_serialization_start_offset = script_start;
        entry.script_serialization_end_offset = script_end;
    }
    std::uint32_t export_index = 0U;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                  &export_index, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    if (out_export_count != nullptr) {
        *out_export_count = export_index + 1U;
    }
    return package;
}

uasset_export_payload_state classify_state(const uasset_package* package,
                                           uasset_error* detail = nullptr) {
    uasset_export_payload_state state = UASSET_EXPORT_PAYLOAD_MALFORMED;
    uasset_error local{};
    if (package == nullptr) {
        return state;
    }
    if (uasset_package_classify_export_payload(package, 0U, &state, nullptr, &local, nullptr) !=
        UASSET_OK) {
        return UASSET_EXPORT_PAYLOAD_MALFORMED;
    }
    if (detail != nullptr) {
        *detail = local;
    }
    return state;
}

void test_decoded_plain_and_tail(void) {
    Bytes payload;
    appendScript(payload);
    const int64_t script_end = static_cast<int64_t>(payload.size());
    appendMarker(payload, false);
    PackageOwner plain =
        makePackage(1018, "/Script/CoreUObject", "Object", -2, payload, true, 0, script_end, 0U);
    CHECK(plain != nullptr);
    if (plain) {
        uasset_error detail{};
        CHECK(classify_state(plain.get(), &detail) == UASSET_EXPORT_PAYLOAD_DECODED);
        CHECK(detail.code == UASSET_OK);
    }

    Bytes tailed = payload;
    tailed.push_back(0xAAU);
    tailed.push_back(0xBBU);
    tailed.push_back(0xCCU);
    PackageOwner tail =
        makePackage(1018, "/Script/CoreUObject", "Object", -2, tailed, true, 0, script_end, 0U);
    CHECK(tail != nullptr);
    if (tail) {
        uasset_error detail{};
        CHECK(classify_state(tail.get(), &detail) == UASSET_EXPORT_PAYLOAD_DECODED_OPAQUE_TAIL);
        CHECK(detail.code == UASSET_OK);
    }
}

void test_empty_payload(void) {
    PackageOwner empty =
        makePackage(1018, "/Script/CoreUObject", "Object", -2, Bytes{}, true, 0, 0, 0U);
    CHECK(empty != nullptr);
    if (empty) {
        uasset_error detail{};
        CHECK(classify_state(empty.get(), &detail) == UASSET_EXPORT_PAYLOAD_EMPTY);
        CHECK(detail.code == UASSET_OK);
    }
}

void test_missing_context(void) {
    /* Current UE5 package where a non-CDO ordinary object stores a zero script
     * range: there is no authoritative range to locate the lazy marker. */
    Bytes payload;
    appendScript(payload);
    appendMarker(payload, false);
    PackageOwner missing =
        makePackage(1018, "/Script/CoreUObject", "Object", -2, payload, true, 0, 0, 0U);
    CHECK(missing != nullptr);
    if (missing) {
        uasset_error detail{};
        CHECK(classify_state(missing.get(), &detail) == UASSET_EXPORT_PAYLOAD_MISSING_CONTEXT);
        CHECK(detail.message[0] != '\0' && detail.code != UASSET_OK);
    }
    /* A package version that mandates script offsets but stores none on the
     * export (missing offset fields) is malformed, not missing context. */
    PackageOwner missing_fields =
        makePackage(1018, "/Script/CoreUObject", "Object", -2, payload, true, 0, 0, 0U);
    CHECK(missing_fields != nullptr);
    if (missing_fields) {
        missing_fields->package.exports[0].has_script_offsets = false;
        uasset_error detail{};
        CHECK(classify_state(missing_fields.get(), &detail) == UASSET_EXPORT_PAYLOAD_MALFORMED);
        CHECK(detail.code != UASSET_OK);
    }
    /* Legacy offsetless exact UObject frame remains supported and decodes. */
    Bytes legacy_payload;
    putName(legacy_payload, 0U);
    put32(legacy_payload, 0U);
    PackageOwner legacy =
        makePackage(1000, "/Script/CoreUObject", "Object", -2, legacy_payload, false, 0, 0, 0U);
    CHECK(legacy != nullptr);
    if (legacy) {
        CHECK(classify_state(legacy.get()) == UASSET_EXPORT_PAYLOAD_DECODED);
    }
    /* A non-exact class on a legacy offsetless package has no proven frame. */
    PackageOwner legacy_class = makePackage(1000, "/Script/CoreUObject", "ScriptStruct", -2,
                                            legacy_payload, false, 0, 0, 0U);
    CHECK(legacy_class != nullptr);
    if (legacy_class) {
        CHECK(classify_state(legacy_class.get()) == UASSET_EXPORT_PAYLOAD_UNSUPPORTED_FRAMING);
    }
}

void test_unsupported_framing(void) {
    Bytes payload;
    appendScript(payload);
    appendMarker(payload, false);
    PackageOwner non_ue5 =
        makePackage(0, "/Script/CoreUObject", "Object", -2, payload, false, 0, 0, 0U);
    CHECK(non_ue5 != nullptr);
    if (non_ue5) {
        uasset_error detail{};
        CHECK(classify_state(non_ue5.get(), &detail) == UASSET_EXPORT_PAYLOAD_UNSUPPORTED_FRAMING);
        CHECK(detail.message[0] != '\0' && detail.code != UASSET_OK);
    }
}

void test_malformed(void) {
    Bytes payload;
    appendScript(payload);
    const int64_t script_end = static_cast<int64_t>(payload.size());
    put32(payload, 2U);
    PackageOwner bad =
        makePackage(1018, "/Script/CoreUObject", "Object", -2, payload, true, 0, script_end, 0U);
    CHECK(bad != nullptr);
    if (bad) {
        uasset_error detail{};
        CHECK(classify_state(bad.get(), &detail) == UASSET_EXPORT_PAYLOAD_MALFORMED);
        CHECK(detail.message[0] != '\0' && detail.code != UASSET_OK);
    }
}

void test_native_support(void) {
    Bytes payload;
    appendScript(payload);
    const int64_t script_end = static_cast<int64_t>(payload.size());
    appendMarker(payload, false);
    /* A class-specific export whose native layout is unspecified. */
    const char* classes[] = {"/Script/ControlRig",         "/Script/ControlRig",
                             "/Script/AnimationBlueprint", "/Script/AnimationBlueprint",
                             "/Script/MapBuildData",       "/Script/MapBuildData"};
    const char* leaves[] = {"ControlRigBlueprintGeneratedClass",
                            "RigHierarchy",
                            "AnimBlueprintGeneratedClass",
                            "RigVM",
                            "MapBuildDataRegistry",
                            "MapBuildDataRegistry"};
    for (std::size_t index = 0U; index < 6U; ++index) {
        PackageOwner package =
            makePackage(1018, classes[index], leaves[index], -2, payload, true, 0, script_end, 0U);
        CHECK(package != nullptr);
        if (package) {
            uasset_export_native_support support = UASSET_EXPORT_NATIVE_SUPPORTED;
            CHECK(uasset_package_classify_export_native_support(package.get(), 0U, &support,
                                                                nullptr) == UASSET_OK);
            CHECK(support == UASSET_EXPORT_NATIVE_UNSUPPORTED_CLASS);
        }
    }
    /* CDO exports are not UStruct-family native frames. */
    PackageOwner cdo =
        makePackage(1018, "/Script/CoreUObject", "Object", -2, payload, true, 0, script_end, 0x10U);
    CHECK(cdo != nullptr);
    if (cdo) {
        uasset_export_native_support support = UASSET_EXPORT_NATIVE_SUPPORTED;
        CHECK(uasset_package_classify_export_native_support(cdo.get(), 0U, &support, nullptr) ==
              UASSET_OK);
        CHECK(support == UASSET_EXPORT_NATIVE_WRONG_FRAME);
    }
    /* A verified exact UClass native frame is positively supported. */
    {
        Bytes native;
        appendMarker(native, false);
        put32(native, 0U);   /* SuperStruct */
        put32(native, 0U);   /* Children */
        put32(native, 0U);   /* schema count */
        put32(native, 0U);   /* script bytecode size */
        put32(native, 0U);   /* serialized script size */
        put32(native, 0U);   /* FuncMap count */
        put32(native, 0U);   /* ClassFlags */
        put32(native, 0U);   /* ClassWithin */
        putName(native, 8U); /* ClassConfigName "ConfigName" */
        put32(native, 0U);   /* Interfaces count */
        put32(native, 0U);   /* ClassGeneratedBy */
        put32(native, 0U);   /* bDeprecatedForceScriptOrder */
        putName(native, 0U); /* dummy FName */
        put32(native, 0U);   /* bCooked */
        put32(native, 0U);   /* CDO ref */
        PackageOwner package =
            makePackage(1018, "/Script/CoreUObject", "ClassFixture", 0, native, true, 0, 0, 0U);
        CHECK(package != nullptr);
        if (package) {
            uasset_export_native_support support = UASSET_EXPORT_NATIVE_MALFORMED;
            CHECK(uasset_package_classify_export_native_support(package.get(), 0U, &support,
                                                                nullptr) == UASSET_OK);
            CHECK(support == UASSET_EXPORT_NATIVE_SUPPORTED);
        }
    }
    /* A legacy pre-FProperties ScriptStruct fixture that omits its script
     * section is malformed, not an unsupported class. */
    {
        Bytes legacy_payload;
        appendScript(legacy_payload);
        const int64_t legacy_script_end = static_cast<int64_t>(legacy_payload.size());
        appendMarker(legacy_payload, false);
        put32(legacy_payload, 0U); /* SuperStruct */
        put32(legacy_payload, 0U); /* Children count */
        PackageOwner package = makePackage(1018, "/Script/CoreUObject", "ScriptStruct", -2,
                                           legacy_payload, true, 0, legacy_script_end, 0U);
        CHECK(package != nullptr);
        if (package) {
            package->package.summary.custom_versions.set(libuasset::kCoreObjectVersionKey, 3);
            uasset_export_native_support support = UASSET_EXPORT_NATIVE_SUPPORTED;
            CHECK(uasset_package_classify_export_native_support(package.get(), 0U, &support,
                                                                nullptr) == UASSET_OK);
            CHECK(support == UASSET_EXPORT_NATIVE_MALFORMED);
        }
    }
    /* A malformed native payload for a supported class family. */
    Bytes malformed;
    appendScript(malformed);
    const int64_t malformed_end = static_cast<int64_t>(malformed.size());
    put32(malformed, 2U);
    PackageOwner bad = makePackage(1018, "/Script/CoreUObject", "ScriptStruct", -2, malformed, true,
                                   0, malformed_end, 0U);
    CHECK(bad != nullptr);
    if (bad) {
        uasset_export_native_support support = UASSET_EXPORT_NATIVE_SUPPORTED;
        CHECK(uasset_package_classify_export_native_support(bad.get(), 0U, &support, nullptr) ==
              UASSET_OK);
        CHECK(support == UASSET_EXPORT_NATIVE_MALFORMED);
    }
}

void test_partial_extraction_tolerates_bad_export(void) {
    /* One malformed export and one valid export in the same package: the
     * graph still builds, per-export framing status is preserved, and the
     * valid export remains independently decodable. */
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    package->package.summary.versions.ue5 = 1018;
    std::uint32_t bogus = 0U;
    std::uint32_t core = 0U;
    std::uint32_t package_name = 0U;
    std::uint32_t class_object = 0U;
    std::uint32_t object_name = 0U;
    std::uint32_t asset_name = 0U;
    addName(package.get(), "/Script/CoreUObject", core);
    addName(package.get(), "Package", package_name);
    addName(package.get(), "Class", class_object);
    addName(package.get(), "Object", object_name);
    addName(package.get(), "Asset", asset_name);
    (void)bogus;
    uasset_import_info import{};
    import.class_package.index = static_cast<int32_t>(core);
    import.class_name.index = static_cast<int32_t>(package_name);
    import.object_name.index = static_cast<int32_t>(package_name);
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK);
    import.class_name.index = static_cast<int32_t>(class_object);
    import.object_name.index = static_cast<int32_t>(object_name);
    import.outer_index = -1;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK);

    Bytes good;
    appendScript(good);
    const int64_t good_end = static_cast<int64_t>(good.size());
    appendMarker(good, false);
    good.push_back(0x42U);
    Bytes bad;
    appendScript(bad);
    const int64_t bad_end = static_cast<int64_t>(bad.size());
    put32(bad, 3U); /* invalid marker boolean */

    uasset_export_info bad_entry{};
    bad_entry.class_index = -2;
    bad_entry.object_name.index = static_cast<int32_t>(asset_name);
    bad_entry.first_export_dependency = -1;
    bad_entry.has_script_offsets = 1U;
    bad_entry.script_serialization_start_offset = 0;
    bad_entry.script_serialization_end_offset = bad_end;
    std::uint32_t bad_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &bad_entry, bad.data(), bad.size(), &bad_index,
                                    nullptr) == UASSET_OK);

    uasset_export_info good_entry = bad_entry;
    good_entry.script_serialization_end_offset = good_end;
    std::uint32_t good_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &good_entry, good.data(), good.size(),
                                    &good_index, nullptr) == UASSET_OK);
    CHECK(bad_index == 0U && good_index == 1U);

    uasset_object_graph* graph = nullptr;
    CHECK(uasset_package_build_object_graph(package.get(), &graph, nullptr) == UASSET_OK);
    CHECK(graph != nullptr);
    if (graph != nullptr) {
        uasset_object_graph_release(graph);
    }
    uasset_object_payload* payload = nullptr;
    CHECK(uasset_package_decode_object_payload(package.get(), good_index, &payload, nullptr) ==
          UASSET_OK);
    CHECK(payload != nullptr);
    if (payload != nullptr) {
        uasset_object_payload_info info{};
        CHECK(uasset_object_payload_get_info(payload, &info, nullptr) == UASSET_OK);
        CHECK(info.payload_size == good.size() && info.native_tail_size == 1U);
        uasset_object_payload_release(payload);
    }
    uasset_export_payload_state state = UASSET_EXPORT_PAYLOAD_DECODED;
    CHECK(uasset_package_classify_export_payload(package.get(), good_index, &state, nullptr,
                                                 nullptr, nullptr) == UASSET_OK);
    CHECK(state == UASSET_EXPORT_PAYLOAD_DECODED_OPAQUE_TAIL);
    CHECK(uasset_package_classify_export_payload(package.get(), bad_index, &state, nullptr, nullptr,
                                                 nullptr) == UASSET_OK);
    CHECK(state == UASSET_EXPORT_PAYLOAD_MALFORMED);
}

} // namespace

int main() {
    test_decoded_plain_and_tail();
    test_empty_payload();
    test_missing_context();
    test_unsupported_framing();
    test_malformed();
    test_native_support();
    test_partial_extraction_tolerates_bad_export();
    return GFailures == 0 ? 0 : 1;
}
