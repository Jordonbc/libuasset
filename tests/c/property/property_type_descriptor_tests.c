// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/property_types.h>

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static uasset_value_type_desc leaf(const char* name) {
    uasset_value_type_desc descriptor;
    memset(&descriptor, 0, sizeof(descriptor));
    descriptor.struct_size = sizeof(descriptor);
    descriptor.type_name = name;
    return descriptor;
}

static uasset_value_type_desc
with_children(const char* name, const uasset_value_type_desc* children, uint32_t child_count) {
    uasset_value_type_desc descriptor = leaf(name);
    descriptor.children = children;
    descriptor.child_count = child_count;
    return descriptor;
}

static void check_name(const char* name, uint32_t encoding, const char* canonical, int is_tag,
                       int is_descriptor, int is_alias, int documented, int schema_only) {
    uasset_property_type_name_info info;
    memset(&info, 0x5a, sizeof(info));
    CHECK(uasset_property_type_classify_name(name, &info, NULL) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.encoding == encoding &&
          ((info.canonical_tag_name == NULL && canonical == NULL) ||
           (info.canonical_tag_name != NULL && canonical != NULL &&
            strcmp(info.canonical_tag_name, canonical) == 0)) &&
          info.is_tag_type_name == (uint8_t)is_tag &&
          info.is_descriptor_name == (uint8_t)is_descriptor &&
          info.is_legacy_alias == (uint8_t)is_alias &&
          info.has_documented_value_encoding == (uint8_t)documented &&
          info.is_schema_only == (uint8_t)schema_only);
}

static void test_name_classification(void) {
    check_name("Int8Property", UASSET_PROPERTY_TYPE_ENCODING_INT8, "Int8Property", 1, 0, 0, 1, 0);
    check_name("Int16Property", UASSET_PROPERTY_TYPE_ENCODING_INT16, "Int16Property", 1, 0, 0, 1,
               0);
    check_name("IntProperty", UASSET_PROPERTY_TYPE_ENCODING_INT32, "IntProperty", 1, 0, 0, 1, 0);
    check_name("Int64Property", UASSET_PROPERTY_TYPE_ENCODING_INT64, "Int64Property", 1, 0, 0, 1,
               0);
    check_name("UInt16Property", UASSET_PROPERTY_TYPE_ENCODING_UINT16, "UInt16Property", 1, 0, 0, 1,
               0);
    check_name("UInt32Property", UASSET_PROPERTY_TYPE_ENCODING_UINT32, "UInt32Property", 1, 0, 0, 1,
               0);
    check_name("UInt64Property", UASSET_PROPERTY_TYPE_ENCODING_UINT64, "UInt64Property", 1, 0, 0, 1,
               0);
    check_name("FloatProperty", UASSET_PROPERTY_TYPE_ENCODING_FLOAT, "FloatProperty", 1, 0, 0, 1,
               0);
    check_name("DoubleProperty", UASSET_PROPERTY_TYPE_ENCODING_DOUBLE, "DoubleProperty", 1, 0, 0, 1,
               0);
    check_name("BoolProperty", UASSET_PROPERTY_TYPE_ENCODING_BOOL, "BoolProperty", 1, 0, 0, 1, 0);
    check_name("ByteProperty", UASSET_PROPERTY_TYPE_ENCODING_BYTE, "ByteProperty", 1, 0, 0, 1, 0);
    check_name("EnumProperty", UASSET_PROPERTY_TYPE_ENCODING_ENUM, "EnumProperty", 1, 0, 0, 1, 0);
    check_name("NameProperty", UASSET_PROPERTY_TYPE_ENCODING_NAME, "NameProperty", 1, 0, 0, 1, 0);
    check_name("StrProperty", UASSET_PROPERTY_TYPE_ENCODING_STRING, "StrProperty", 1, 0, 0, 1, 0);
    check_name("Utf8StrProperty", UASSET_PROPERTY_TYPE_ENCODING_UTF8_STRING, "Utf8StrProperty", 1,
               0, 0, 1, 0);
    check_name("AnsiStrProperty", UASSET_PROPERTY_TYPE_ENCODING_ANSI_STRING, "AnsiStrProperty", 1,
               0, 0, 1, 0);
    check_name("TextProperty", UASSET_PROPERTY_TYPE_ENCODING_TEXT, "TextProperty", 1, 0, 0, 1, 0);
    check_name("ObjectProperty", UASSET_PROPERTY_TYPE_ENCODING_OBJECT_REFERENCE, "ObjectProperty",
               1, 0, 0, 1, 0);
    check_name("WeakObjectProperty", UASSET_PROPERTY_TYPE_ENCODING_WEAK_OBJECT_REFERENCE,
               "WeakObjectProperty", 1, 0, 0, 1, 0);
    check_name("LazyObjectProperty", UASSET_PROPERTY_TYPE_ENCODING_LAZY_OBJECT_REFERENCE,
               "LazyObjectProperty", 1, 0, 0, 1, 0);
    check_name("InterfaceProperty", UASSET_PROPERTY_TYPE_ENCODING_INTERFACE_REFERENCE,
               "InterfaceProperty", 1, 0, 0, 1, 0);
    check_name("SoftObjectProperty", UASSET_PROPERTY_TYPE_ENCODING_SOFT_OBJECT_REFERENCE,
               "SoftObjectProperty", 1, 0, 0, 1, 0);
    check_name("DelegateProperty", UASSET_PROPERTY_TYPE_ENCODING_DELEGATE, "DelegateProperty", 1, 0,
               0, 1, 0);
    check_name("MulticastInlineDelegateProperty",
               UASSET_PROPERTY_TYPE_ENCODING_MULTICAST_INLINE_DELEGATE,
               "MulticastInlineDelegateProperty", 1, 0, 0, 1, 0);
    check_name("MulticastSparseDelegateProperty",
               UASSET_PROPERTY_TYPE_ENCODING_MULTICAST_SPARSE_DELEGATE,
               "MulticastSparseDelegateProperty", 1, 0, 0, 1, 0);
    check_name("FieldPathProperty", UASSET_PROPERTY_TYPE_ENCODING_FIELD_PATH, "FieldPathProperty",
               1, 0, 0, 1, 0);
    check_name("StructProperty", UASSET_PROPERTY_TYPE_ENCODING_STRUCT, "StructProperty", 1, 0, 0, 1,
               0);
    check_name("ArrayProperty", UASSET_PROPERTY_TYPE_ENCODING_ARRAY, "ArrayProperty", 1, 0, 0, 1,
               0);
    check_name("SetProperty", UASSET_PROPERTY_TYPE_ENCODING_SET, "SetProperty", 1, 0, 0, 1, 0);
    check_name("MapProperty", UASSET_PROPERTY_TYPE_ENCODING_MAP, "MapProperty", 1, 0, 0, 1, 0);
    check_name("OptionalProperty", UASSET_PROPERTY_TYPE_ENCODING_OPTIONAL, "OptionalProperty", 1, 0,
               0, 1, 0);
    check_name("ClassProperty", UASSET_PROPERTY_TYPE_ENCODING_CLASS_REFERENCE, "ObjectProperty", 0,
               1, 0, 1, 0);
    check_name("SoftClassProperty", UASSET_PROPERTY_TYPE_ENCODING_SOFT_CLASS_REFERENCE,
               "SoftObjectProperty", 0, 1, 0, 1, 0);
    check_name("AssetObjectProperty", UASSET_PROPERTY_TYPE_ENCODING_SOFT_OBJECT_REFERENCE,
               "SoftObjectProperty", 0, 0, 1, 1, 0);
    check_name("OptionProperty", UASSET_PROPERTY_TYPE_ENCODING_OPTIONAL, "OptionalProperty", 0, 0,
               1, 0, 1);
    check_name("VerseClassProperty", UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN, NULL, 0, 1, 0, 0, 1);
    check_name("VerseStringProperty", UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN, NULL, 0, 1, 0, 0, 1);
    check_name("VValueProperty", UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN, NULL, 0, 1, 0, 0, 1);
    check_name("UInt8Property", UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN, NULL, 0, 0, 0, 0, 0);

    uasset_property_type_name_info sentinel;
    memset(&sentinel, 0x33, sizeof(sentinel));
    const uasset_property_type_name_info before = sentinel;
    CHECK(uasset_property_type_classify_name(NULL, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    CHECK(uasset_property_type_classify_name("", &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    CHECK(uasset_property_type_classify_name("IntProperty", NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_descriptor_validation(void) {
    uasset_property_type_descriptor_info info;
    uasset_property_type_descriptor_info sentinel;
    memset(&sentinel, 0x44, sizeof(sentinel));
    const uasset_property_type_descriptor_info before = sentinel;
    uasset_value_type_desc descriptor = leaf("IntProperty");
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_INT32 && info.node_count == 1U &&
          info.max_depth == 0U && !info.uses_alias && !info.uses_schema_only &&
          info.all_value_encodings_documented && !info.root_is_byte_backed_enum);

    const uasset_value_type_desc enum_path = leaf("EState");
    descriptor = with_children("ByteProperty", &enum_path, 1U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_BYTE_ENUM && info.node_count == 2U &&
          info.max_depth == 1U && info.root_is_byte_backed_enum &&
          info.all_value_encodings_documented);

    const uasset_value_type_desc enum_children[2] = {leaf("EState"), leaf("IntProperty")};
    descriptor = with_children("EnumProperty", enum_children, 2U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_ENUM && info.node_count == 3U &&
          info.max_depth == 1U && info.all_value_encodings_documented);

    const uasset_value_type_desc enum_owner = leaf("MyGame");
    const uasset_value_type_desc enum_path_with_owner = with_children("EState", &enum_owner, 1U);
    const uasset_value_type_desc enum_with_path[2] = {enum_path_with_owner, leaf("ByteProperty")};
    descriptor = with_children("EnumProperty", enum_with_path, 2U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_ENUM && info.node_count == 4U &&
          info.max_depth == 2U && info.all_value_encodings_documented);

    const uasset_value_type_desc byte_enum_with_path =
        with_children("ByteProperty", &enum_path_with_owner, 1U);
    CHECK(uasset_property_type_validate_descriptor(&byte_enum_with_path, &info, NULL) ==
              UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_BYTE_ENUM && info.node_count == 3U &&
          info.max_depth == 2U && info.root_is_byte_backed_enum);

    const uasset_value_type_desc nested_enum_children[2] = {enum_path_with_owner,
                                                            leaf("UInt64Property")};
    const uasset_value_type_desc nested_enum =
        with_children("EnumProperty", nested_enum_children, 2U);
    descriptor = with_children("ArrayProperty", &nested_enum, 1U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_ARRAY && info.node_count == 5U &&
          info.max_depth == 3U && info.all_value_encodings_documented);
    const uasset_value_type_desc none_path_desc = leaf("None");
    const uasset_value_type_desc bad_nested_byte =
        with_children("ByteProperty", &none_path_desc, 1U);
    descriptor = with_children("ArrayProperty", &bad_nested_byte, 1U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    const uasset_value_type_desc bad_nested_enum_children[2] = {leaf("EState"),
                                                                leaf("FloatProperty")};
    const uasset_value_type_desc bad_nested_enum =
        with_children("EnumProperty", bad_nested_enum_children, 2U);
    descriptor = with_children("OptionalProperty", &bad_nested_enum, 1U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    const uasset_value_type_desc nested_none_enum_children[2] = {leaf("None"),
                                                                 leaf("ByteProperty")};
    const uasset_value_type_desc nested_none_enum =
        with_children("EnumProperty", nested_none_enum_children, 2U);
    descriptor = with_children("OptionalProperty", &nested_none_enum, 1U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    const uasset_value_type_desc byte_enum_child = with_children("ByteProperty", &enum_path, 1U);
    descriptor = with_children("ArrayProperty", &byte_enum_child, 1U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_ARRAY && info.node_count == 3U &&
          !info.root_is_byte_backed_enum && info.all_value_encodings_documented);

    const uasset_value_type_desc none_path = leaf("None");
    descriptor = with_children("ByteProperty", &none_path, 1U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    const uasset_value_type_desc enum_none_children[2] = {leaf("None"), leaf("IntProperty")};
    descriptor = with_children("EnumProperty", enum_none_children, 2U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    const uasset_value_type_desc enum_underlying_byte_enum[2] = {leaf("EState"), byte_enum_child};
    descriptor = with_children("EnumProperty", enum_underlying_byte_enum, 2U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    const uasset_value_type_desc bad_enum_children[2] = {leaf("EState"), leaf("FloatProperty")};
    descriptor = with_children("EnumProperty", bad_enum_children, 2U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    const uasset_value_type_desc bool_leaf = leaf("BoolProperty");
    const uasset_value_type_desc optional_child = with_children("OptionalProperty", &bool_leaf, 1U);
    descriptor = with_children("ArrayProperty", &optional_child, 1U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_ARRAY && info.node_count == 3U &&
          info.max_depth == 2U && info.all_value_encodings_documented);

    const uasset_value_type_desc array_child = with_children("ArrayProperty", &bool_leaf, 1U);
    const uasset_value_type_desc map_children[2] = {leaf("IntProperty"), array_child};
    descriptor = with_children("MapProperty", map_children, 2U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_MAP && info.node_count == 4U &&
          info.max_depth == 2U && info.all_value_encodings_documented);

    const uasset_value_type_desc alias_children[2] = {leaf("IntProperty"),
                                                      leaf("AssetObjectProperty")};
    descriptor = with_children("MapProperty", alias_children, 2U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.uses_alias && !info.uses_schema_only && info.all_value_encodings_documented);

    const uasset_value_type_desc struct_children[2] = {leaf("MyStruct"),
                                                       leaf("/Script/CoreUObject")};
    descriptor = with_children("StructProperty", struct_children, 2U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_STRUCT && info.node_count == 3U &&
          info.max_depth == 1U && info.all_value_encodings_documented);

    const uasset_value_type_desc struct_owners[2] = {leaf("Outer"), leaf("Inner")};
    const uasset_value_type_desc struct_path = with_children("MyStruct", struct_owners, 2U);
    const uasset_value_type_desc guid_child = leaf("TypeGuid");
    const uasset_value_type_desc nested_struct_children[2] = {struct_path, guid_child};
    descriptor = with_children("StructProperty", nested_struct_children, 2U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_STRUCT && info.node_count == 5U &&
          info.max_depth == 2U && info.all_value_encodings_documented);

    const uasset_value_type_desc verse_child = leaf("IntProperty");
    descriptor = with_children("VerseStringProperty", &verse_child, 1U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_UNKNOWN && info.node_count == 2U &&
          info.uses_alias && info.uses_schema_only && !info.all_value_encodings_documented);

    descriptor = leaf("OptionProperty");
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_OPTIONAL && info.uses_alias &&
          info.uses_schema_only && !info.all_value_encodings_documented);
    descriptor = with_children("OptionProperty", &bool_leaf, 1U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_OPTIONAL && info.node_count == 2U &&
          info.uses_alias && info.uses_schema_only && !info.all_value_encodings_documented);

    uasset_value_type_desc legacy_enum = with_children("EnumProperty", &enum_path, 1U);
    legacy_enum.legacy = 1U;
    CHECK(uasset_property_type_validate_descriptor(&legacy_enum, &info, NULL) == UASSET_OK &&
          info.encoding == UASSET_PROPERTY_TYPE_ENCODING_ENUM && info.node_count == 2U);
    uasset_value_type_desc legacy_struct = leaf("StructProperty");
    legacy_struct.legacy = 1U;
    CHECK(uasset_property_type_validate_descriptor(&legacy_struct, &sentinel, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    descriptor = leaf("MysteryProperty");
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &sentinel, NULL) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

    descriptor = with_children("ArrayProperty", NULL, 0U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    const uasset_value_type_desc int_child = leaf("IntProperty");
    descriptor = with_children("IntProperty", &int_child, 1U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &sentinel, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    const uasset_value_type_desc byte_children[2] = {leaf("EState"), leaf("IntProperty")};
    descriptor = with_children("ByteProperty", byte_children, 2U);
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &sentinel, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    descriptor = leaf("StructProperty");
    CHECK(uasset_property_type_validate_descriptor(&descriptor, &sentinel, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_property_type_validate_descriptor(NULL, &sentinel, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_property_type_validate_descriptor(&int_child, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

int main(void) {
    test_name_classification();
    test_descriptor_validation();
    return GFailures == 0 ? 0 : 1;
}
