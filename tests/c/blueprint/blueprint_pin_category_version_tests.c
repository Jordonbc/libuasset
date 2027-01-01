// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <stdio.h>
#include <string.h>

/* Synthetic wire coverage for FEdGraphPinType load-time category fixups. */

enum {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET_OBJECT,
    N_SUBCAT,
    N_TERM_SUBCAT,
    N_MEMBER,
    N_DOUBLE,
    N_FLOAT,
    N_REAL,
    N_ASSET,
    N_ASSETCLASS,
    N_SOFTOBJECT,
    N_SOFTCLASS,
    N_COUNT
};

static const char* const GNames[N_COUNT] = {
    "None",        "/Script/CoreUObject", "Package",    "Class",    "Object", "AssetObject",
    "SubCategory", "TerminalSubCategory", "MemberName", "double",   "float",  "real",
    "asset",       "assetclass",          "softobject", "softclass"};

enum {
    K_UE4_MEMBER_REFERENCE = 355,
    K_UE4_PIN_CONST = 456,
    K_UE4_SOFT_OBJECT_PATH = 514,
    K_UE4_MODERN = 522,
    K_FRAMEWORK_PINS_STORE_FNAME = 31,
    K_RELEASE_UOBJECT_WRAPPER = 32,
    K_UE5RELEASE_REAL_NUMBERS = 29,
    K_UE5RELEASE_SINGLE_PRECISION = 36,
    K_CONTAINER_MAP = 3
};

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "%d: %s\n", __LINE__, #expression);                                    \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

typedef struct test_wire {
    uint8_t data[512];
    size_t size;
} test_wire;

static void put_byte(test_wire* wire, uint8_t value) {
    if (wire->size >= sizeof wire->data) {
        CHECK(0);
        return;
    }
    wire->data[wire->size++] = value;
}

static void put_word(test_wire* wire, uint32_t word) {
    for (uint32_t i = 0U; i < 4U; ++i) {
        put_byte(wire, (uint8_t)(word >> (8U * i)));
    }
}

static void put_i32(test_wire* wire, int32_t value) {
    put_word(wire, (uint32_t)value);
}

static void put_name(test_wire* wire, uint32_t index, int32_t number) {
    put_i32(wire, (int32_t)index);
    put_i32(wire, number);
}

static void put_bool(test_wire* wire, uint32_t value) {
    put_word(wire, value);
}

static void put_fstring(test_wire* wire, const char* text) {
    const size_t length = strlen(text);
    put_i32(wire, (int32_t)(length + 1U));
    for (size_t i = 0U; i < length; ++i) {
        put_byte(wire, (uint8_t)text[i]);
    }
    put_byte(wire, 0U);
}

static void put_guid(test_wire* wire, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    put_word(wire, a);
    put_word(wire, b);
    put_word(wire, c);
    put_word(wire, d);
}

static void put_ftext_none(test_wire* wire) {
    put_word(wire, 0U);
    put_byte(wire, 0xFFU);
}

static uasset_package* make_package(void) {
    uasset_error error = {0};
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return NULL;
    }
    uint32_t index = 0U;
    for (uint32_t i = 0U; i < N_COUNT; ++i) {
        CHECK(uasset_package_add_name(package, GNames[i], &index, &error) == UASSET_OK &&
              index == i);
    }
    uasset_import_info import = {0};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(package, &import, &index, &error) == UASSET_OK && index == 0U);
    import.class_name.index = N_CLASS;
    import.outer_index = -1;
    import.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(package, &import, &index, &error) == UASSET_OK && index == 1U);
    static const uint8_t payload[1] = {0U};
    uasset_export_info export_info = {0};
    export_info.class_index = -2;
    export_info.object_name.index = N_ASSET_OBJECT;
    export_info.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package, &export_info, payload, sizeof payload, &index,
                                    &error) == UASSET_OK &&
          index == 0U);
    return package;
}

static uasset_blueprint_format make_format(int32_t ue4, int32_t framework, int32_t release,
                                           int32_t ue5_release) {
    uasset_blueprint_format format = {0};
    format.struct_size = (uint32_t)sizeof format;
    format.file_version_ue4 = ue4;
    format.framework_object_version = framework;
    format.release_object_version = release;
    format.ue5_release_stream_version = ue5_release;
    return format;
}

static void put_pin_type(test_wire* wire, const uasset_blueprint_format* format,
                         uint32_t pin_category, int32_t container_type,
                         uint32_t terminal_category) {
    const int use_fname = format->framework_object_version >= K_FRAMEWORK_PINS_STORE_FNAME;
    if (use_fname) {
        put_name(wire, pin_category, 0);
    } else {
        put_fstring(wire, GNames[pin_category]);
    }
    if (use_fname) {
        put_name(wire, N_SUBCAT, 0);
    } else {
        put_fstring(wire, GNames[N_SUBCAT]);
    }
    put_i32(wire, 0); /* PinSubCategoryObject */
    put_byte(wire, (uint8_t)container_type);
    if (container_type == K_CONTAINER_MAP) {
        if (use_fname) {
            put_name(wire, terminal_category, 0);
            put_name(wire, N_TERM_SUBCAT, 0);
        } else {
            put_fstring(wire, GNames[terminal_category]);
            put_fstring(wire, GNames[N_TERM_SUBCAT]);
        }
        put_i32(wire, 0);   /* TerminalSubCategoryObject */
        put_bool(wire, 0U); /* bTerminalIsConst */
        put_bool(wire, 0U); /* bTerminalIsWeakPointer */
        if (format->release_object_version >= K_RELEASE_UOBJECT_WRAPPER) {
            put_bool(wire, 0U); /* bTerminalIsUObjectWrapper */
        }
    }
    put_bool(wire, 0U); /* bIsReference */
    put_bool(wire, 0U); /* bIsWeakPointer */
    if (format->file_version_ue4 >= K_UE4_MEMBER_REFERENCE) {
        put_i32(wire, 0); /* MemberParent */
        put_name(wire, N_MEMBER, 0);
        put_guid(wire, 0U, 0U, 0U, 0U);
    }
    if (format->file_version_ue4 >= K_UE4_PIN_CONST) {
        put_bool(wire, 0U); /* bIsConst */
    }
    if (format->release_object_version >= K_RELEASE_UOBJECT_WRAPPER) {
        put_bool(wire, 0U); /* bIsUObjectWrapper */
    }
    if (format->ue5_release_stream_version >= K_UE5RELEASE_SINGLE_PRECISION) {
        put_bool(wire, 0U); /* bSerializeAsSinglePrecisionFloat */
    }
}

static void check_string(const uasset_string* value, const char* expected) {
    CHECK(value->data != NULL && value->length == strlen(expected) &&
          strcmp(value->data, expected) == 0);
}

static void check_categories(const uasset_blueprint_format* format, uint32_t pin_category,
                             int32_t container_type, uint32_t terminal_category,
                             const char* expected_pin_raw, const char* expected_pin_normalized,
                             const char* expected_terminal_raw,
                             const char* expected_terminal_normalized) {
    uasset_package* package = make_package();
    test_wire wire = {0};
    put_pin_type(&wire, format, pin_category, container_type, terminal_category);
    uasset_blueprint_pin_type out = {0};
    size_t consumed = 0U;
    uasset_error error = {0};
    CHECK(uasset_blueprint_decode_pin_type(package, wire.data, wire.size, format, &out, &consumed,
                                           &error) == UASSET_OK);
    CHECK(consumed == wire.size && out.struct_size == (uint32_t)sizeof out);
    check_string(&out.pin_category, expected_pin_raw);
    check_string(&out.pin_category_normalized, expected_pin_normalized);
    CHECK(out.has_terminal_type ==
          ((container_type == K_CONTAINER_MAP) ? (uint8_t)1U : (uint8_t)0U));
    if (container_type == K_CONTAINER_MAP) {
        check_string(&out.terminal_category, expected_terminal_raw);
        check_string(&out.terminal_category_normalized, expected_terminal_normalized);
    } else {
        check_string(&out.terminal_category, "");
        check_string(&out.terminal_category_normalized, "");
    }
    uasset_blueprint_pin_type_release(&out);
    CHECK(out.pin_category.data == NULL && out.pin_category_normalized.data == NULL &&
          out.terminal_category.data == NULL && out.terminal_category_normalized.data == NULL);
    uasset_package_release(package);
}

static void test_modern_categories_unchanged(void) {
    uasset_blueprint_format format =
        make_format(K_UE4_MODERN, K_FRAMEWORK_PINS_STORE_FNAME, K_RELEASE_UOBJECT_WRAPPER,
                    K_UE5RELEASE_SINGLE_PRECISION);
    check_categories(&format, N_DOUBLE, K_CONTAINER_MAP, N_ASSET, "double", "double", "asset",
                     "asset");
}

static void test_real_number_fixup(void) {
    uasset_blueprint_format legacy =
        make_format(K_UE4_MODERN, K_FRAMEWORK_PINS_STORE_FNAME, K_RELEASE_UOBJECT_WRAPPER,
                    K_UE5RELEASE_REAL_NUMBERS - 1);
    check_categories(&legacy, N_DOUBLE, K_CONTAINER_MAP, N_DOUBLE, "double", "real", "double",
                     "real");
    check_categories(&legacy, N_FLOAT, K_CONTAINER_MAP, N_FLOAT, "float", "double", "float",
                     "double");
    check_categories(&legacy, N_REAL, K_CONTAINER_MAP, N_REAL, "real", "real", "real", "real");

    uasset_blueprint_format boundary =
        make_format(K_UE4_MODERN, K_FRAMEWORK_PINS_STORE_FNAME, K_RELEASE_UOBJECT_WRAPPER,
                    K_UE5RELEASE_REAL_NUMBERS);
    check_categories(&boundary, N_DOUBLE, K_CONTAINER_MAP, N_FLOAT, "double", "double", "float",
                     "float");
}

static void test_soft_object_fixup(void) {
    uasset_blueprint_format legacy = make_format(
        K_UE4_SOFT_OBJECT_PATH - 1, K_FRAMEWORK_PINS_STORE_FNAME, 0, K_UE5RELEASE_REAL_NUMBERS - 1);
    check_categories(&legacy, N_ASSET, K_CONTAINER_MAP, N_ASSETCLASS, "asset", "softobject",
                     "assetclass", "softclass");
    check_categories(&legacy, N_FLOAT, K_CONTAINER_MAP, N_DOUBLE, "float", "double", "double",
                     "real");

    uasset_blueprint_format boundary = make_format(
        K_UE4_SOFT_OBJECT_PATH, K_FRAMEWORK_PINS_STORE_FNAME, 0, K_UE5RELEASE_REAL_NUMBERS);
    check_categories(&boundary, N_ASSET, K_CONTAINER_MAP, N_ASSETCLASS, "asset", "asset",
                     "assetclass", "assetclass");
}

static void test_legacy_fstring_categories(void) {
    uasset_blueprint_format legacy =
        make_format(K_UE4_SOFT_OBJECT_PATH - 1, K_FRAMEWORK_PINS_STORE_FNAME - 1, 0,
                    K_UE5RELEASE_REAL_NUMBERS - 1);
    check_categories(&legacy, N_ASSET, K_CONTAINER_MAP, N_ASSETCLASS, "asset", "softobject",
                     "assetclass", "softclass");
    check_categories(&legacy, N_DOUBLE, 0, N_DOUBLE, "double", "real", "", "");
}

static void test_pin_body_nested_normalization(void) {
    uasset_package* package = make_package();
    uasset_blueprint_format format =
        make_format(K_UE4_SOFT_OBJECT_PATH - 1, K_FRAMEWORK_PINS_STORE_FNAME - 1, 0,
                    K_UE5RELEASE_REAL_NUMBERS - 1);
    test_wire wire = {0};
    put_i32(&wire, 0); /* OwningNode */
    put_guid(&wire, 0U, 0U, 0U, 0U);
    put_fstring(&wire, "PinNameValue");
    put_fstring(&wire, "Tip");
    put_byte(&wire, 1U); /* Direction */
    put_pin_type(&wire, &format, N_ASSET, 0, N_DOUBLE);
    put_fstring(&wire, "Default");
    put_fstring(&wire, "Auto");
    put_i32(&wire, 0); /* DefaultObject */
    put_ftext_none(&wire);
    put_i32(&wire, 0);   /* LinkedTo count */
    put_i32(&wire, 0);   /* SubPins count */
    put_bool(&wire, 1U); /* ParentPin null */
    put_bool(&wire, 1U); /* ReferencePassThroughConnection null */

    uasset_blueprint_pin out = {0};
    size_t consumed = 0U;
    CHECK(uasset_blueprint_decode_pin(package, wire.data, wire.size, &format, &out, &consumed,
                                      NULL) == UASSET_OK);
    CHECK(consumed == wire.size);
    check_string(&out.pin_type.pin_category, "asset");
    check_string(&out.pin_type.pin_category_normalized, "softobject");
    check_string(&out.pin_type.pin_sub_category, "SubCategory");
    check_string(&out.pin_type.terminal_category_normalized, "");
    uasset_blueprint_pin_release(&out);
    CHECK(out.pin_type.pin_category_normalized.data == NULL);
    uasset_package_release(package);
}

int main(void) {
    test_modern_categories_unchanged();
    test_real_number_fixup();
    test_soft_object_fixup();
    test_legacy_fstring_categories();
    test_pin_body_nested_normalization();
    return GFailures == 0 ? 0 : 1;
}
