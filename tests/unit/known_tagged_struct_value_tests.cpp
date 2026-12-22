#include "libuasset/libuasset_tagged_struct_reader.h"

#include <cstddef>
#include <cstdio>
#include <memory>
#include <vector>

#include "c_api_internal.h"
#include "known_tagged_struct_value.h"

namespace {

using namespace libuasset;
using namespace libuasset::c_api_detail;

int GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "%d: %s\n", __LINE__, #e);                                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum Name : int32_t {
    NNone,
    NStruct,
    NType,
    NOuter,
    NField,
    NInt,
    NBool,
    NHidden,
    NUnknown,
    NAlternateOuter
};

void be_word(std::vector<uint8_t>& data, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8)
        data.push_back(static_cast<uint8_t>(value >> shift));
}
void name(std::vector<uint8_t>& data, Name index) {
    be_word(data, index);
    be_word(data, 0);
}

std::vector<uint8_t> body(bool boolean, uint32_t numeric, bool use_array_index, bool skip,
                          bool use_unknown, uint32_t guid_tail = 0) {
    std::vector<uint8_t> data;
    name(data, NField);
    name(data, NBool);
    be_word(data, 0);
    be_word(data, 0);
    data.push_back(static_cast<uint8_t>((boolean ? 0x10 : 0) | (skip ? 0x20 : 0)));
    name(data, NHidden);
    name(data, use_unknown ? NUnknown : NInt);
    be_word(data, 0);
    be_word(data, 4);
    data.push_back(static_cast<uint8_t>((use_array_index ? 0x01 : 0) | (guid_tail ? 0x02 : 0)));
    if (use_array_index)
        be_word(data, 2);
    if (guid_tail) {
        be_word(data, UINT32_C(0x12345678));
        be_word(data, UINT32_C(0x90abcdef));
        be_word(data, 0);
        be_word(data, guid_tail);
    }
    be_word(data, numeric);
    name(data, NNone);
    return data;
}

TypeNameNode authority() {
    TypeNameNode package_path;
    package_path.name = {NOuter, 0};
    package_path.name_text = "/Game/Synthetic";
    TypeNameNode type;
    type.name = {NType, 0};
    type.name_text = "FrameRecord";
    type.inner_count = 1;
    type.children.push_back(std::move(package_path));
    TypeNameNode tag;
    tag.name = {NStruct, 0};
    tag.name_text = "StructProperty";
    tag.inner_count = 1;
    tag.children.push_back(std::move(type));
    return tag;
}

std::vector<uint8_t> nested_empty(uint32_t levels) {
    std::vector<uint8_t> output;
    name(output, NNone);
    for (uint32_t level = 0; level < levels; ++level) {
        std::vector<uint8_t> parent;
        name(parent, NHidden);
        name(parent, NStruct);
        be_word(parent, 1);
        name(parent, NType);
        be_word(parent, 1);
        name(parent, NOuter);
        be_word(parent, 0);
        be_word(parent, static_cast<uint32_t>(output.size()));
        parent.push_back(0);
        parent.insert(parent.end(), output.begin(), output.end());
        name(parent, NNone);
        output = std::move(parent);
    }
    return output;
}

void strict_identity_and_be() {
    std::unique_ptr<lu_package, decltype(&lu_package_release)> package(lu_package_create(nullptr),
                                                                       lu_package_release);
    CHECK(package != nullptr);
    if (!package)
        return;
    constexpr const char* names[]{"None",    "StructProperty", "FrameRecord",  "/Game/Synthetic",
                                  "Enabled", "IntProperty",    "BoolProperty", "Count",
                                  "Opaque",  "/Game/Alternate"};
    for (uint32_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        uint32_t index = UINT32_MAX;
        CHECK(lu_package_add_name(package.get(), names[i], &index, nullptr) == LU_OK && index == i);
    }
    package->package.byte_swapped = true;
    package->package.summary.versions.ue5 = ue5_version::kPropertyTagCompleteTypeName;
    const TypeNameNode authoritative = authority();
    const std::vector<uint8_t> original = body(false, UINT32_C(0xffffffd6), false, false, false);
    const std::vector<uint8_t> changed = body(true, 253, false, false, false);
    const std::vector<uint8_t> changed_array = body(false, 42, true, false, false);
    const std::vector<uint8_t> skipped = body(false, 42, false, true, false);
    const std::vector<uint8_t> unknown = body(false, 42, false, false, true);
    const ValueResult<KnownTaggedStructShape> old_shape =
        inspect_known_tagged_struct_value(package->package, authoritative, original);
    const ValueResult<KnownTaggedStructShape> new_shape =
        inspect_known_tagged_struct_value(package->package, authoritative, changed);
    const ValueResult<KnownTaggedStructShape> different =
        inspect_known_tagged_struct_value(package->package, authoritative, changed_array);
    CHECK(old_shape && new_shape && different && *old_shape == *new_shape &&
          *old_shape != *different);
    constexpr std::ptrdiff_t GBoolTagBytes = 25;
    constexpr std::ptrdiff_t GIntTagAndValueBytes = 29;
    constexpr std::ptrdiff_t GNoneNameBytes = 8;
    std::vector<uint8_t> reversed(original.begin() + GBoolTagBytes,
                                  original.begin() + GBoolTagBytes + GIntTagAndValueBytes);
    reversed.insert(reversed.end(), original.begin(), original.begin() + GBoolTagBytes);
    reversed.insert(reversed.end(), original.end() - GNoneNameBytes, original.end());
    const ValueResult<KnownTaggedStructShape> reversed_shape =
        inspect_known_tagged_struct_value(package->package, authoritative, reversed);
    CHECK(old_shape && reversed_shape && *old_shape != *reversed_shape);
    const ValueResult<KnownTaggedStructShape> old_guid = inspect_known_tagged_struct_value(
        package->package, authoritative, body(false, 7, false, false, false, 9));
    const ValueResult<KnownTaggedStructShape> new_guid = inspect_known_tagged_struct_value(
        package->package, authoritative, body(false, 7, false, false, false, 10));
    CHECK(old_shape && old_guid && new_guid && *old_shape != *old_guid && *old_guid != *new_guid);
    TypeNameNode other_path = authoritative;
    TypeNameNode& alternate = other_path.children.front().children.front();
    alternate.name = {NAlternateOuter, 0};
    alternate.name_text = "/Game/Alternate";
    const ValueResult<KnownTaggedStructShape> other_shape =
        inspect_known_tagged_struct_value(package->package, other_path, original);
    CHECK(other_shape && old_shape && *other_shape != *old_shape);
    CHECK(old_shape && old_shape->ordered_fields.size() == 2 &&
          old_shape->authoritative_outer_type.size() == 3);
    const ValueResult<KnownTaggedStructShape> refused_skip =
        inspect_known_tagged_struct_value(package->package, authoritative, skipped);
    CHECK(!refused_skip && refused_skip.error().category == ErrorCategory::unsupported_operation);
    const ValueResult<KnownTaggedStructShape> refused_opaque =
        inspect_known_tagged_struct_value(package->package, authoritative, unknown);
    CHECK(!refused_opaque &&
          refused_opaque.error().category == ErrorCategory::unsupported_operation);
    TypeNameNode forged = authoritative;
    forged.name = {NInt, 0}; /* cached name_text must not override real FName */
    const ValueResult<KnownTaggedStructShape> refused_identity =
        inspect_known_tagged_struct_value(package->package, forged, original);
    CHECK(!refused_identity &&
          refused_identity.error().category == ErrorCategory::unsupported_operation);

    lu_tagged_struct_snapshot* raw = nullptr;
    CHECK(lu_package_decode_tagged_struct_value(package.get(), original.data(), original.size(),
                                                &raw, nullptr) == LU_OK &&
          raw && lu_tagged_struct_snapshot_count(raw) == 2);
    std::unique_ptr<lu_tagged_struct_snapshot, decltype(&lu_tagged_struct_snapshot_release)>
        snapshot(raw, lu_tagged_struct_snapshot_release);
    lu_tagged_struct_snapshot_node field{};
    CHECK(lu_tagged_struct_snapshot_get(raw, 1, &field, nullptr) == LU_OK &&
          field.value.numeric.kind == LU_NUMERIC_INT32 && field.value.numeric.value.i32 == -42);
    const std::vector<uint8_t> within_depth = nested_empty(64);
    const std::vector<uint8_t> too_deep = nested_empty(65);
    lu_tagged_struct_snapshot* deep = nullptr;
    CHECK(lu_package_decode_tagged_struct_value(package.get(), within_depth.data(),
                                                within_depth.size(), &deep, nullptr) == LU_OK &&
          deep && lu_tagged_struct_snapshot_count(deep) == 64);
    CHECK(lu_package_decode_tagged_struct_value(package.get(), too_deep.data(), too_deep.size(),
                                                &deep, nullptr) == LU_ERROR_MALFORMED_PROPERTY &&
          deep && lu_tagged_struct_snapshot_count(deep) == 64);
    lu_tagged_struct_snapshot_release(deep);
    package->package.summary.versions.ue5 = ue5_version::kPropertyTagCompleteTypeName - 1;
    CHECK(lu_package_decode_tagged_struct_value(package.get(), original.data(), original.size(),
                                                &raw, nullptr) == LU_ERROR_UNSUPPORTED_VERSION &&
          raw == snapshot.get());
    package->package.summary.versions.ue5 = ue5_version::kPropertyTagCompleteTypeName;
    package->package.summary.package_flags |= package_flags::kUnversionedProperties;
    CHECK(lu_package_decode_tagged_struct_value(package.get(), original.data(), original.size(),
                                                &raw, nullptr) == LU_ERROR_UNSUPPORTED_OPERATION &&
          raw == snapshot.get());
}

} // namespace

int main() {
    strict_identity_and_be();
    return GFailures ? 1 : 0;
}
