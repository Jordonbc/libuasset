#include "c_api_internal.h"
#include "libuasset/libuasset_object_properties.h"
#include "libuasset/libuasset_object_reference_property.h"
#include "libuasset/libuasset_values.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <string_view>
#include <vector>

namespace {
using PackageHandle = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using Bytes = std::vector<uint8_t>;
using Snapshot = std::unique_ptr<lu_property_value, decltype(&lu_property_value_release)>;

enum : uint32_t { None, Core, PackageClass, Class, Object, Holder, Target, Link, LazyType };
constexpr uint32_t GFieldOffset = 26;
constexpr uint32_t GRootScriptBytes = 38;
constexpr uint32_t GNoneScriptBytes = 9;
constexpr uint32_t GMaxExports = 4096;
constexpr uint32_t GMaxProofBytes = 8 * 1024 * 1024;
constexpr uint8_t GTagGuidPresent = 0x02;
constexpr std::array<uint32_t, 4> GSharedGuid{0x11223344U, 0x55667788U, 0x99aabbccU, 0xddeeff00U};
constexpr uint32_t GTagGuidBytes = sizeof(GSharedGuid);
unsigned GFailures;

#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "%d: %s\n", __LINE__, #e);                                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

/** Encode words independently of the library under test. */
void word(Bytes& out, uint32_t value, bool swapped) {
    for (size_t i = 0; i < sizeof(value); ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? sizeof(value) - 1 - i : i) * 8)));
}

/** Render a synthetic reflected root and one separate unnumbered tag. */
Bytes holder(bool swapped, bool tag_guid) {
    Bytes b{0};
    for (const uint32_t field :
         {static_cast<uint32_t>(Link), 0U, static_cast<uint32_t>(LazyType), 0U, 0U, 4U})
        word(b, field, swapped);
    b.push_back(tag_guid ? GTagGuidPresent : 0);
    if (tag_guid)
        for (const uint32_t part : GSharedGuid)
            word(b, part, swapped);
    for (unsigned i = 0; i < 4; ++i)
        word(b, 0, swapped);
    b.push_back(0x9c);
    return b;
}

/** A verified None stream with a separate nonzero annotation. */
Bytes target(bool swapped, bool annotated = true) {
    Bytes b{0};
    word(b, 0, swapped); // None name index
    word(b, 0, swapped); // None suffix
    word(b, annotated ? 1U : 0U, swapped);
    if (annotated)
        for (const uint32_t part : GSharedGuid)
            word(b, part, swapped);
    b.push_back(0x57);
    return b;
}

/** Author an export with explicit authoritative script coordinates. */
lu_status add(lu_package* p, int32_t name, const Bytes& wire, int64_t script_end) {
    lu_export_info e{};
    e.class_index = -2;
    e.object_name.index = name;
    e.first_export_dependency = -1;
    e.script_serialization_end_offset = script_end;
    uint32_t index = 0;
    return lu_package_add_export(p, &e, wire.data(), wire.size(), &index, nullptr);
}

/** Build stock package metadata in both byte orders without real assets. */
PackageHandle make_package(bool swapped, bool tag_guid, bool annotated = true) {
    PackageHandle p(lu_package_create(nullptr), lu_package_release);
    CHECK(p);
    if (!p)
        return p;
    p->package.byte_swapped = swapped;
    p->package.summary.byte_swapped = swapped;
    const char* const names[]{
        "None", "/Script/CoreUObject", "Package", "Class", "Object", "Holder", "Target",
        "Link", "LazyObjectProperty"};
    uint32_t id = 0;
    for (const char* name : names)
        CHECK(lu_package_add_name(p.get(), name, &id, nullptr) == LU_OK);
    lu_import_info imp{};
    imp.class_package.index = Core;
    imp.class_name.index = PackageClass;
    imp.object_name.index = Core;
    CHECK(lu_package_add_import(p.get(), &imp, &id, nullptr) == LU_OK);
    imp.class_name.index = Class;
    imp.object_name.index = Object;
    imp.outer_index = -1;
    CHECK(lu_package_add_import(p.get(), &imp, &id, nullptr) == LU_OK);
    CHECK(add(p.get(), Holder, holder(swapped, tag_guid),
              GRootScriptBytes + (tag_guid ? GTagGuidBytes : 0)) == LU_OK);
    CHECK(add(p.get(), Target, target(swapped, annotated), GNoneScriptBytes) == LU_OK);
    return p;
}

/** Write and reopen the actual generated image with SavedHash checked. */
PackageHandle reopen(const PackageHandle& p) {
    uint8_t* bytes = nullptr;
    size_t n = 0;
    lu_error error{};
    CHECK(lu_package_write_memory(p.get(), nullptr, &bytes, &n, &error) == LU_OK);
    lu_open_options options{};
    lu_open_options_init(&options);
    options.verify_saved_hash = 1;
    PackageHandle parsed(lu_package_open_memory(bytes, n, &options, &error), lu_package_release);
    lu_buffer_release(bytes);
    if (!parsed)
        std::fprintf(stderr, "lazy fixture reopen: %s\n", error.message);
    CHECK(parsed);
    return parsed;
}

/** Check bytes rather than just comparing decoded reference values. */
void exact(lu_package* p, uint32_t export_index, const Bytes& wire) {
    const uint8_t* bytes = nullptr;
    size_t n = 0;
    CHECK(lu_package_get_export_payload(p, export_index, &bytes, &n, nullptr) == LU_OK && bytes &&
          n == wire.size() && std::equal(wire.begin(), wire.end(), bytes));
}

/** The value snapshot exposes a tag GUID and the stored index separately. */
void snapshot_value(const Snapshot& snapshot, int32_t expected) {
    Bytes tag_guid;
    for (const uint32_t part : GSharedGuid)
        word(tag_guid, part, false); // Owner snapshot's canonical order.
    lu_value_node_info value{};
    CHECK(snapshot && lu_property_value_get_node(snapshot.get(), 0, &value, nullptr) == LU_OK &&
          value.kind == LU_VALUE_LAZY_OBJECT_REF && value.has_package_index &&
          value.package_index == expected && value.has_property_guid &&
          tag_guid.size() == sizeof(value.property_guid) &&
          std::equal(tag_guid.begin(), tag_guid.end(), value.property_guid));
}

/** Snapshot identity remains read-only, even when the tag GUID coincides
 * with the real target annotation. The tag GUID is never counted as one. */
void endian(bool swapped, bool annotated) {
    const PackageHandle source = make_package(swapped, true, annotated);
    if (!source)
        return;
    const PackageHandle p = reopen(source);
    if (!p)
        return;
    const lu_tagged_stream_range range{0, GRootScriptBytes + GTagGuidBytes, 0, 1};
    lu_property_value* old_raw = nullptr;
    CHECK(lu_package_decode_property_value(p.get(), &range, 0, &old_raw, nullptr) == LU_OK);
    const Snapshot old(old_raw, lu_property_value_release);
    snapshot_value(old, 0);

    CHECK(lu_package_retarget_lazy_object_ref_property(p.get(), &range, 0, 2, nullptr) ==
          (annotated ? LU_OK : LU_ERROR_UNSUPPORTED_OPERATION));
    Bytes expect = holder(swapped, true);
    if (annotated) {
        Bytes exact_index{};
        word(exact_index, 2, swapped);
        std::copy(exact_index.begin(), exact_index.end(),
                  expect.begin() + GFieldOffset + GTagGuidBytes);
    }
    const PackageHandle roundtripped = reopen(p);
    if (!roundtripped)
        return;
    exact(roundtripped.get(), 0, expect);
    exact(roundtripped.get(), 1, target(swapped, annotated));
    lu_property_value* updated_raw = nullptr;
    CHECK(lu_package_decode_property_value(roundtripped.get(), &range, 0, &updated_raw, nullptr) ==
          LU_OK);
    const Snapshot updated(updated_raw, lu_property_value_release);
    snapshot_value(updated, annotated ? 2 : 0);
    snapshot_value(old, 0);
    lu_object_ref_property_value value{};
    CHECK(lu_package_get_object_ref_property(roundtripped.get(), &range, 0, &value, nullptr) ==
              LU_OK &&
          value.package_index == (annotated ? 2 : 0) &&
          value.reference_kind == (annotated ? LU_REFERENCE_EXPORT : LU_REFERENCE_NULL) &&
          value.table_index == (annotated ? 1 : -1));
}

/** Refuse excessive work before parsing or editing any extra export. */
void bounded(bool export_count) {
    const PackageHandle p = make_package(false, false);
    if (!p)
        return;
    const Bytes small = target(false);
    if (export_count) {
        for (uint32_t i = 2; i <= GMaxExports; ++i)
            CHECK(add(p.get(), Target, small, GNoneScriptBytes) == LU_OK);
    } else {
        // One pass over all recorded scripts fits exactly. Both holder
        // passes and annotation reads must still be charged in addition.
        const uint32_t single_pass_width = GMaxProofBytes - GRootScriptBytes - GNoneScriptBytes;
        Bytes oversized(single_pass_width, 0);
        CHECK(add(p.get(), Target, oversized, single_pass_width) == LU_OK);
    }
    const lu_tagged_stream_range range{0, GRootScriptBytes, 0, 1};
    lu_error error{};
    CHECK(lu_package_retarget_lazy_object_ref_property(p.get(), &range, 0, 2, &error) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(std::string_view(error.message)
              .find(export_count ? "Export count" : "Export frame bytes") !=
          std::string_view::npos);
    if (!export_count) {
        lu_tagged_stream_range oversized_holder = range;
        oversized_holder.length = static_cast<uint64_t>(GMaxProofBytes) + 1;
        CHECK(lu_package_retarget_lazy_object_ref_property(
                  p.get(), &oversized_holder, 0, 2, &error) == LU_ERROR_UNSUPPORTED_OPERATION);
        CHECK(std::string_view(error.message).starts_with("Holder script bytes"));
    }
    exact(p.get(), 0, holder(false, false));
    exact(p.get(), 1, small);
}
} // namespace

int main() {
    endian(false, true);
    endian(true, true);
    endian(false, false);
    bounded(false);
    bounded(true);
    return GFailures == 0 ? 0 : 1;
}
