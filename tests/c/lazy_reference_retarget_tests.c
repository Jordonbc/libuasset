#include <libuasset/libuasset_object_properties.h>
#include <libuasset/libuasset_object_reference_property.h>

#include <stdio.h>
#include <string.h>

static unsigned GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #e);                                             \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_OPAQUE,
    N_HOLDER,
    N_TARGET,
    N_CDO,
    N_NATIVE_CLASS,
    N_LINK,
    N_LAZY
};
enum {
    FRAME_NONE = 9,
    MARKER = 4,
    GUID_BYTES = 16,
    HOLDER_VALUE = 26,
    HOLDER_SCRIPT = 38,
    HOLDER_SECOND_FRAME = HOLDER_SCRIPT + MARKER,
    HOLDER_SIZE = HOLDER_SECOND_FRAME + HOLDER_SCRIPT + 1,
    CDO_FLAG = 0x10,
    TARGET_PACKAGE_INDEX = 4
};

enum Scenario {
    ORDINARY,
    FROM_NULL,
    DUPLICATE,
    OPAQUE_NEIGHBOR,
    ZERO_ANNOTATION,
    TRUNCATED_ANNOTATION,
    GARBLED_MARKER,
    UNKNOWN_TAG_NEIGHBOR,
    ORIGINAL_IMPORT,
    ORIGINAL_UNANNOTATED
};

static const uint8_t GA[GUID_BYTES] = {0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55,
                                       0xcc, 0xbb, 0xaa, 0x99, 0x00, 0xff, 0xee, 0xdd};
static const uint8_t GB[GUID_BYTES] = {0x22, 0x68, 0x81, 0x24, 0x11, 0x37, 0x80, 0x22,
                                       0x03, 0x12, 0x39, 0x50, 0x57, 0xb9, 0x00, 0x6a};

typedef struct fixture_bytes {
    uint8_t holder[HOLDER_SIZE];
    uint8_t target[FRAME_NONE + MARKER + GUID_BYTES + 1];
    uint8_t cdo[HOLDER_SIZE];
    uint8_t native_class[MARKER + GUID_BYTES + 1];
    size_t target_size;
    size_t cdo_size;
    size_t native_class_size;
} fixture_bytes;

/** Manual little-endian words; no use of the writer under test. */
static void word(uint8_t* p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (uint8_t)(v >> (8U * i));
}

/** Root control, exact modern LazyObjectProperty tag, and None terminator. */
static void script(uint8_t* p, uint32_t raw_index) {
    p[0] = 0;
    word(p + 1, N_LINK);
    word(p + 9, N_LAZY);
    word(p + 21, 4);
    p[25] = 0;
    word(p + HOLDER_VALUE, raw_index);
}

/** Keep annotation-like bytes in the CDO native tail and a fake script in the
 * holder native tail. Neither has authorization to be interpreted. */
static fixture_bytes physical(enum Scenario mode) {
    fixture_bytes wire = {0};
    const uint32_t original =
        mode == FROM_NULL ? 0U : (mode == ORIGINAL_IMPORT ? UINT32_MAX - 1 : 2U);
    script(wire.holder, original);
    script(wire.holder + HOLDER_SECOND_FRAME, original);
    wire.holder[HOLDER_SIZE - 1] = 0xce;

    wire.target_size = sizeof(wire.target);
    if (mode == ORIGINAL_UNANNOTATED) {
        wire.target_size = FRAME_NONE + MARKER + 1;
        wire.target[FRAME_NONE + MARKER] = 0xbb;
    } else {
        word(wire.target + FRAME_NONE, 1);
        memcpy(wire.target + FRAME_NONE + MARKER, GA, sizeof(GA));
        wire.target[wire.target_size - 1] = 0xcb;
    }

    wire.cdo_size = FRAME_NONE + MARKER + GUID_BYTES;
    word(wire.cdo + FRAME_NONE, 1);
    memcpy(wire.cdo + FRAME_NONE + MARKER, GB, sizeof(GB)); /* Should not be seen. */
    if (mode == UNKNOWN_TAG_NEIGHBOR) {
        memset(wire.cdo, 0, sizeof(wire.cdo));
        script(wire.cdo, 0);
        wire.cdo[25] = 0x40; /* Unknown flag in an otherwise observable CDO stream. */
        wire.cdo_size = HOLDER_SCRIPT;
    }

    wire.native_class_size = sizeof(wire.native_class);
    word(wire.native_class, mode == GARBLED_MARKER ? 2U : 1U);
    if (mode != ZERO_ANNOTATION)
        memcpy(wire.native_class + MARKER, mode == DUPLICATE ? GA : GB, sizeof(GB));
    wire.native_class[wire.native_class_size - 1] = 0x71;
    if (mode == TRUNCATED_ANNOTATION)
        wire.native_class_size -= 5;
    return wire;
}

/** Add one stock authoring row; versioned script offsets are separate from
 * the payload's raw marker and can be round-tripped independently. */
static void add(lu_package* pkg, int32_t type, int32_t name, uint32_t flags, int64_t script_size,
                const uint8_t* bytes, size_t size, uint32_t expected) {
    lu_export_info e = {0};
    e.class_index = type;
    e.object_name.index = name;
    e.object_flags = flags;
    e.first_export_dependency = -1;
    e.script_serialization_end_offset = script_size;
    uint32_t index = UINT32_MAX;
    CHECK(lu_package_add_export(pkg, &e, bytes, size, &index, NULL) == LU_OK && index == expected);
}

/** Synthesize ordinary, proven CDO and exact UClass rows with known import
 * provenance, plus an optional untrusted class with similar-looking bytes. */
static lu_package* fixture(enum Scenario mode, const fixture_bytes* wire) {
    lu_package* pkg = lu_package_create(NULL);
    CHECK(pkg);
    if (!pkg)
        return NULL;
    const char* const names[] = {"None",    "/Script/CoreUObject", "Package", "Class",
                                 "Object",  "OtherClass",          "Holder",  "Target",
                                 "Default", "NativeClass",         "Link",    "LazyObjectProperty"};
    for (uint32_t index = 0; index < sizeof(names) / sizeof(names[0]); ++index) {
        uint32_t actual = UINT32_MAX;
        CHECK(lu_package_add_name(pkg, names[index], &actual, NULL) == LU_OK && actual == index);
    }
    lu_import_info imp = {0};
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    uint32_t added = 0;
    CHECK(lu_package_add_import(pkg, &imp, &added, NULL) == LU_OK && added == 0);
    imp.class_name.index = N_CLASS;
    imp.object_name.index = N_OBJECT;
    imp.outer_index = -1;
    CHECK(lu_package_add_import(pkg, &imp, &added, NULL) == LU_OK && added == 1);
    imp.class_name.index = N_OPAQUE; /* Not a supported metaclass. */
    imp.object_name.index = N_OPAQUE;
    CHECK(lu_package_add_import(pkg, &imp, &added, NULL) == LU_OK && added == 2);
    add(pkg, -2, N_HOLDER, 0, HOLDER_SCRIPT, wire->holder, sizeof(wire->holder), 0);
    add(pkg, -2, N_TARGET, 0, FRAME_NONE, wire->target, wire->target_size, 1);
    add(pkg, -2, N_CDO, CDO_FLAG, mode == UNKNOWN_TAG_NEIGHBOR ? HOLDER_SCRIPT : FRAME_NONE,
        wire->cdo, wire->cdo_size, 2);
    add(pkg, 0, N_NATIVE_CLASS, 0, 0, wire->native_class, wire->native_class_size, 3);
    if (mode == OPAQUE_NEIGHBOR)
        add(pkg, -3, N_OPAQUE, 0, FRAME_NONE, wire->target, wire->target_size, 4);
    return pkg;
}

/** Serialize then verify the actual emitted SavedHash on reopen. */
static lu_package* reopen(lu_package* p) {
    if (!p)
        return NULL;
    uint8_t* bytes = NULL;
    size_t size = 0;
    lu_error error = {0};
    const lu_status status = lu_package_write_memory(p, NULL, &bytes, &size, &error);
    CHECK(status == LU_OK);
    lu_package_release(p);
    if (status != LU_OK) {
        fprintf(stderr, "lazy reference write: %s\n", error.message);
        lu_buffer_release(bytes);
        return NULL;
    }
    lu_open_options options = {0};
    lu_open_options_init(&options);
    options.verify_saved_hash = 1;
    lu_package* next = lu_package_open_memory(bytes, size, &options, &error);
    CHECK(next);
    if (!next)
        fprintf(stderr, "lazy reference reopen: %s\n", error.message);
    lu_buffer_release(bytes);
    return next;
}

/** Prove an export and its script coordinates were not silently rewritten. */
static void exact(lu_package* p, uint32_t index, const uint8_t* bytes, size_t size, int64_t end) {
    const uint8_t* actual = NULL;
    size_t n = 0;
    lu_export_info row = {0};
    CHECK(lu_package_get_export_payload(p, index, &actual, &n, NULL) == LU_OK && actual &&
          size == n && memcmp(bytes, actual, n) == 0);
    CHECK(lu_package_get_export(p, index, &row, NULL) == LU_OK &&
          row.script_serialization_start_offset == 0 && row.script_serialization_end_offset == end);
}

static void visible(lu_package* p, const lu_tagged_stream_range* range, int32_t expected) {
    lu_object_ref_property_value parsed = {0};
    CHECK(lu_package_get_object_ref_property(p, range, 0, &parsed, NULL) == LU_OK &&
          parsed.property_kind == LU_OBJECT_REF_PROPERTY_LAZY && parsed.package_index == expected);
}

/** Each failed proof must preserve every export. Successful lookup updates
 * only the root lazy slot, retaining the fake tail and target annotations. */
static void exercise(enum Scenario mode, lu_status expected) {
    fixture_bytes wire = physical(mode);
    lu_package* p = reopen(fixture(mode, &wire));
    if (!p)
        return;
    lu_object_property_frame frame = {0};
    lu_tagged_property_list* tags = NULL;
    CHECK(lu_package_read_export_properties(p, 0, &frame, &tags, NULL) == LU_OK && tags &&
          frame.stream.offset == 0 && frame.stream.length == HOLDER_SCRIPT &&
          frame.stream.class_stream == 1);
    lu_tagged_property_list_release(tags);
    const int32_t original = mode == FROM_NULL ? 0 : (mode == ORIGINAL_IMPORT ? -2 : 2);
    visible(p, &frame.stream, original);

    if (mode == DUPLICATE || mode == OPAQUE_NEIGHBOR) {
        CHECK(lu_package_retarget_lazy_object_ref_property(p, &frame.stream, 0, original, NULL) ==
              LU_ERROR_UNSUPPORTED_OPERATION);
        exact(p, 0, wire.holder, sizeof(wire.holder), HOLDER_SCRIPT);
    }

    if (mode == ORDINARY) {
        CHECK(lu_package_retarget_lazy_object_ref_property(p, &frame.stream, 0, 0, NULL) ==
              LU_ERROR_INVALID_ARGUMENT);
        CHECK(lu_package_retarget_lazy_object_ref_property(p, &frame.stream, 0, -2, NULL) ==
              LU_ERROR_INVALID_ARGUMENT);
        CHECK(lu_package_retarget_lazy_object_ref_property(p, &frame.stream, 0, 5, NULL) ==
              LU_ERROR_INVALID_ARGUMENT);
        CHECK(lu_package_retarget_lazy_object_ref_property(p, &frame.stream, 0, 3, NULL) ==
              LU_ERROR_UNSUPPORTED_OPERATION); /* Proven absent CDO GUID. */
        lu_tagged_stream_range fake = frame.stream;
        fake.offset = HOLDER_SECOND_FRAME;
        CHECK(lu_package_retarget_lazy_object_ref_property(p, &fake, 0, TARGET_PACKAGE_INDEX,
                                                           NULL) == LU_ERROR_INVALID_ARGUMENT);
        // Reject untrusted ranges before decoding even a single native byte.
        fake.offset = HOLDER_SIZE - 1;
        fake.length = 1;
        CHECK(lu_package_retarget_lazy_object_ref_property(p, &fake, 0, TARGET_PACKAGE_INDEX,
                                                           NULL) == LU_ERROR_INVALID_ARGUMENT);
        exact(p, 0, wire.holder, sizeof(wire.holder), HOLDER_SCRIPT);
    }

    lu_error error = {0};
    const lu_status actual = lu_package_retarget_lazy_object_ref_property(
        p, &frame.stream, 0, TARGET_PACKAGE_INDEX, &error);
    if (actual != expected)
        fprintf(stderr, "lazy scenario %d expected %d got %d: %s\n", mode, expected, actual,
                error.message);
    CHECK(actual == expected);
    if (actual == LU_OK) {
        visible(p, &frame.stream, TARGET_PACKAGE_INDEX);
        CHECK(lu_package_retarget_lazy_object_ref_property(p, &frame.stream, 0,
                                                           TARGET_PACKAGE_INDEX, NULL) == LU_OK);
        word(wire.holder + HOLDER_VALUE, TARGET_PACKAGE_INDEX);
    } else {
        visible(p, &frame.stream, original);
    }
    exact(p, 0, wire.holder, sizeof(wire.holder), HOLDER_SCRIPT);
    p = reopen(p);
    if (!p)
        return;
    visible(p, &frame.stream, expected == LU_OK ? TARGET_PACKAGE_INDEX : original);
    exact(p, 0, wire.holder, sizeof(wire.holder), HOLDER_SCRIPT);
    exact(p, 1, wire.target, wire.target_size, FRAME_NONE);
    exact(p, 2, wire.cdo, wire.cdo_size, mode == UNKNOWN_TAG_NEIGHBOR ? HOLDER_SCRIPT : FRAME_NONE);
    exact(p, 3, wire.native_class, wire.native_class_size, 0);
    if (mode == OPAQUE_NEIGHBOR)
        exact(p, 4, wire.target, wire.target_size, FRAME_NONE);
    if (mode == ORDINARY) {
        // The existing generic setter still requires explicit opt-in for a
        // non-null retarget, and can still clear without invoking this proof.
        CHECK(lu_package_set_object_ref_property(p, &frame.stream, 0, LU_OBJECT_REF_PROPERTY_LAZY,
                                                 original, NULL) == LU_ERROR_UNSUPPORTED_OPERATION);
        exact(p, 0, wire.holder, sizeof(wire.holder), HOLDER_SCRIPT);
        CHECK(lu_package_set_object_ref_property(p, &frame.stream, 0, LU_OBJECT_REF_PROPERTY_LAZY,
                                                 0, NULL) == LU_OK);
        word(wire.holder + HOLDER_VALUE, 0);
        visible(p, &frame.stream, 0);
        exact(p, 0, wire.holder, sizeof(wire.holder), HOLDER_SCRIPT);
    }
    lu_package_release(p);
}

int main(void) {
    exercise(ORDINARY, LU_OK);
    exercise(FROM_NULL, LU_OK);
    exercise(DUPLICATE, LU_ERROR_UNSUPPORTED_OPERATION);
    exercise(OPAQUE_NEIGHBOR, LU_ERROR_UNSUPPORTED_OPERATION);
    exercise(ZERO_ANNOTATION, LU_ERROR_MALFORMED_PROPERTY);
    exercise(TRUNCATED_ANNOTATION, LU_ERROR_MALFORMED_PROPERTY);
    exercise(GARBLED_MARKER, LU_ERROR_MALFORMED_PROPERTY);
    exercise(UNKNOWN_TAG_NEIGHBOR, LU_ERROR_UNSUPPORTED_OPERATION);
    exercise(ORIGINAL_IMPORT, LU_ERROR_UNSUPPORTED_OPERATION);
    exercise(ORIGINAL_UNANNOTATED, LU_ERROR_UNSUPPORTED_OPERATION);
    return GFailures != 0;
}
