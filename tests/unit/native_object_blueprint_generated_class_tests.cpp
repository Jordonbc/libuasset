#include <libuasset/libuasset_native_object.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace {

using Bytes = std::vector<std::uint8_t>;
using Package = std::unique_ptr<lu_package, decltype(&lu_package_release)>;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

void put32(Bytes& out, std::uint32_t value) {
    for (unsigned index = 0; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}
void putName(Bytes& out, std::uint32_t index) {
    put32(out, index);
    put32(out, 0U);
}

bool test_blueprint_generated_class_native_payload() {
    const char* names[] = {"None", "/Script/CoreUObject", "Package", "Class", "/Script/Engine",
                           "BlueprintGeneratedClass", "Object", "Asset"};
    Package package(lu_package_create(nullptr), lu_package_release);
    CHECK(package != nullptr);
    std::uint32_t index = 0U;
    for (const char* name : names) {
        CHECK(lu_package_add_name(package.get(), name, &index, nullptr) == LU_OK);
    }
    lu_import_info import{};
    import.class_package.index = 1U;
    import.class_name.index = 2U;
    import.object_name.index = 4U; /* /Script/Engine */
    CHECK(lu_package_add_import(package.get(), &import, &index, nullptr) == LU_OK && index == 0U);
    import.class_name.index = 3U;
    import.object_name.index = 5U; /* BlueprintGeneratedClass */
    import.outer_index = -1;
    CHECK(lu_package_add_import(package.get(), &import, &index, nullptr) == LU_OK && index == 1U);

    Bytes payload;
    payload.push_back(0U); /* root class control */
    putName(payload, 0U);  /* None script terminator */
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    put32(payload, 0U); /* lazy marker without GUID */
    put32(payload, 0U); /* UStruct SuperStruct */
    put32(payload, 0U); /* UStruct Children count */
    put32(payload, 0U); /* PropertyCount */
    put32(payload, 0U); /* ScriptBytecodeSize */
    put32(payload, 0U); /* SerializedScriptSize */
    put32(payload, 0U); /* FuncMap count */
    put32(payload, 0x00000001U); /* ClassFlags */
    put32(payload, 0U);         /* ClassWithin */
    putName(payload, 0U);       /* ClassConfigName None */
    put32(payload, 0U);         /* Interfaces count */
    put32(payload, 0U);         /* ClassGeneratedBy */
    put32(payload, 0U);         /* bDeprecatedForceScriptOrder */
    putName(payload, 0U);       /* dummy FName */
    put32(payload, 0U);         /* bCooked */
    put32(payload, 1U);         /* ClassDefaultObject reference */
    payload.push_back(0x5AU);   /* opaque trailing sparse class data */
    payload.push_back(0xA5U);

    lu_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 7U;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    CHECK(lu_package_add_export(package.get(), &entry, payload.data(), payload.size(), &index,
                                nullptr) == LU_OK &&
          index == 0U);

    lu_native_object* object = nullptr;
    CHECK(lu_package_decode_native_object(package.get(), 0U, &object, nullptr) == LU_OK);
    lu_native_object_info info{};
    CHECK(lu_native_object_get_info(object, &info, nullptr) == LU_OK);
    CHECK(info.kind == LU_NATIVE_OBJECT_CLASS && info.native_tail_offset == 13U &&
          info.class_flags == 1U && info.has_class_default_object &&
          info.class_default_object == 1 && info.trailing_size == 2U &&
          info.trailing_offset + info.trailing_size == payload.size());
    lu_native_object_release(object);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_blueprint_generated_class_native_payload() ? 0 : 1;
}
