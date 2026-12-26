#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/package/name_table.h>

#include <cstdio>
#include <limits>
#include <memory>
#include <span>
#include <vector>

#include "api/common/c_api_internal.h"
#include "property/known_tagged_struct_value.h"
#include "property/property_values.h"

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

enum Name : uint32_t {
    NNone,
    NStruct,
    NRecord,
    NType,
    NScope,
    NBool,
    NInt,
    NLabel,
    NAmount,
    NUnknown,
    NAlternateScope,
    NCaseAlias,
    NNameProperty
};
constexpr std::size_t GNameBytes = 8;
constexpr std::size_t GTypeBytes = 12;
constexpr std::size_t GWordBytes = 4;
constexpr std::size_t GInlineBoolHeader = 25;
constexpr std::size_t GLeafWithInt = 29;
constexpr uint8_t GBoolTrue = 0x10;
constexpr uint8_t GNative = 0x08;
constexpr uint8_t GPropertyGuid = 0x02;
constexpr uint8_t GArrayIndex = 0x01;
constexpr uint8_t GSkip = 0x20;
constexpr uint32_t GInitialNumber = 17;
constexpr uint32_t GChangedNumber = 0xffffffd6;

void word(std::vector<uint8_t>& bytes, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8)
        bytes.push_back(static_cast<uint8_t>(value >> shift));
}

void name(std::vector<uint8_t>& bytes, Name index) {
    word(bytes, index);
    word(bytes, 0);
}

void type(std::vector<uint8_t>& bytes, Name index, uint32_t arity) {
    name(bytes, index);
    word(bytes, arity);
}

/** Independent outer header in the current modern archive format. */
std::vector<uint8_t> wrap(std::span<const uint8_t> bytes, Name scope = NScope, uint8_t flags = 0) {
    std::vector<uint8_t> result;
    name(result, NRecord);
    type(result, NStruct, 1);
    type(result, NType, 1);
    type(result, scope, 0);
    word(result, static_cast<uint32_t>(bytes.size()));
    result.push_back(flags);
    result.insert(result.end(), bytes.begin(), bytes.end());
    name(result, NNone);
    return result;
}

std::vector<uint8_t> wrap_with_path_depth(std::span<const uint8_t> bytes, uint32_t depth) {
    std::vector<uint8_t> result;
    name(result, NRecord);
    type(result, NStruct, 1);
    type(result, NType, depth);
    for (uint32_t index = 0U; index < depth; ++index) {
        type(result, NScope, 0);
    }
    word(result, static_cast<uint32_t>(bytes.size()));
    result.push_back(0);
    result.insert(result.end(), bytes.begin(), bytes.end());
    name(result, NNone);
    return result;
}

/** Byte fixtures are hand encoded, but the source tag is actually parsed. */
ValueResult<TaggedPropertyTag> outer(const Package& package, std::span<const uint8_t> bytes,
                                     Name scope = NScope) {
    const std::vector<uint8_t> wrapped = wrap(bytes, scope);
    Diagnostics diagnostics;
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(wrapped, false, versions, package.names, ParseLimits{},
                                     diagnostics, package.byte_swapped, false);
    if (!parsed)
        return std::unexpected(parsed.error());
    return parsed->properties.front();
}

ValueResult<TaggedPropertyTag>
outer_with_path_depth(const Package& package, std::span<const uint8_t> bytes, uint32_t path_depth) {
    const std::vector<uint8_t> wrapped = wrap_with_path_depth(bytes, path_depth);
    Diagnostics diagnostics;
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(wrapped, false, versions, package.names, ParseLimits{},
                                     diagnostics, package.byte_swapped, false);
    if (!parsed)
        return std::unexpected(parsed.error());
    return parsed->properties.front();
}

ValueResult<KnownTaggedStructShape> prove(const Package& package, std::span<const uint8_t> bytes,
                                          Name scope = NScope) {
    const ValueResult<TaggedPropertyTag> tag = outer(package, bytes, scope);
    if (!tag)
        return std::unexpected(tag.error());
    return inspect_known_tagged_struct_value(package, *tag, bytes);
}

ValueResult<DecodedPropertyValue> canonical(const Package& package,
                                            std::span<const uint8_t> bytes) {
    const ValueResult<TaggedPropertyTag> tag = outer(package, bytes);
    if (!tag)
        return std::unexpected(tag.error());
    return decode_tagged_property_value(package, *tag, bytes, ParseLimits{});
}

void bool_tag(std::vector<uint8_t>& bytes, Name field, uint8_t flags) {
    name(bytes, field);
    type(bytes, NBool, 0);
    word(bytes, 0);
    bytes.push_back(flags);
}

/** Independent Bool + numeric body preserving or perturbing identity as specified. */
std::vector<uint8_t> body(uint8_t bool_flags, uint32_t number, Name field_type = NInt,
                          uint32_t optional_guid = 0U, bool has_index = false) {
    std::vector<uint8_t> bytes;
    bool_tag(bytes, NLabel, bool_flags);
    name(bytes, NAmount);
    type(bytes, field_type, 0);
    word(bytes, GWordBytes);
    bytes.push_back(static_cast<uint8_t>((optional_guid ? GPropertyGuid : 0U) |
                                         (has_index ? GArrayIndex : 0U)));
    if (has_index)
        word(bytes, 2U);
    if (optional_guid) {
        word(bytes, UINT32_C(0x01020304));
        word(bytes, UINT32_C(0x11223344));
        word(bytes, UINT32_C(0x55667788));
        word(bytes, optional_guid);
    }
    word(bytes, number);
    name(bytes, NNone);
    return bytes;
}

std::vector<uint8_t> name_body(uint32_t value_index, uint32_t suffix) {
    std::vector<uint8_t> bytes;
    name(bytes, NLabel);
    type(bytes, NNameProperty, 0);
    word(bytes, GNameBytes);
    bytes.push_back(0);
    word(bytes, value_index);
    word(bytes, suffix);
    name(bytes, NNone);
    return bytes;
}

std::vector<uint8_t> nested_empty(uint32_t depth) {
    std::vector<uint8_t> bytes;
    name(bytes, NNone);
    for (uint32_t i = 0; i < depth; ++i)
        bytes = wrap(bytes);
    return bytes;
}

/** Test both definitive proof and unchanged tolerant canonical read semantics. */
void run(uasset_package* package) {
    const std::vector<uint8_t> old = body(0U, GInitialNumber);
    const std::vector<uint8_t> updated = body(GBoolTrue, GChangedNumber);
    const ValueResult<KnownTaggedStructShape> first = prove(package->package, old);
    const ValueResult<KnownTaggedStructShape> second = prove(package->package, updated);
    CHECK(first && second && *first == *second && first->ordered_records.size() == 3);
    CHECK(first && first->ordered_records.back().terminator);

    const ValueResult<DecodedPropertyValue> ordinary = canonical(package->package, updated);
    CHECK(ordinary && ordinary->nodes.size() == 3 && ordinary->nodes[0].kind == UASSET_VALUE_STRUCT &&
          ordinary->nodes[1].kind == UASSET_VALUE_BOOL && ordinary->nodes[1].boolean == 1 &&
          ordinary->nodes[1].modern_tag != 0 && ordinary->nodes[1].raw_tag_flags == GBoolTrue &&
          ordinary->nodes[1].has_tag_extensions == 0 && ordinary->nodes[2].kind == UASSET_VALUE_INT32 &&
          ordinary->nodes[2].numeric.value.i32 == -42 && ordinary->value_bytes == updated);

    const ValueResult<KnownTaggedStructShape> different_outer =
        prove(package->package, old, NAlternateScope);
    const ValueResult<KnownTaggedStructShape> array =
        prove(package->package, body(0U, GInitialNumber, NInt, 0U, true));
    const ValueResult<KnownTaggedStructShape> guid_a =
        prove(package->package, body(0U, GInitialNumber, NInt, 1U));
    const ValueResult<KnownTaggedStructShape> guid_b =
        prove(package->package, body(0U, GInitialNumber, NInt, 2U));
    CHECK(first && different_outer && *first != *different_outer);
    CHECK(first && array && *first != *array);
    CHECK(guid_a && guid_b && *guid_a != *guid_b);

    std::vector<uint8_t> reverse(old.begin() + GInlineBoolHeader,
                                 old.begin() + GInlineBoolHeader + GLeafWithInt);
    reverse.insert(reverse.end(), old.begin(), old.begin() + GInlineBoolHeader);
    reverse.insert(reverse.end(), old.end() - GNameBytes, old.end());
    const ValueResult<KnownTaggedStructShape> reordered = prove(package->package, reverse);
    CHECK(first && reordered && *first != *reordered);

    const std::vector<uint8_t> unknown = body(0U, GInitialNumber, NUnknown);
    const ValueResult<DecodedPropertyValue> tolerated = canonical(package->package, unknown);
    CHECK(tolerated && tolerated->nodes.size() == 3 &&
          tolerated->nodes[2].kind == UASSET_VALUE_UNKNOWN && tolerated->value_bytes == unknown);
    const ValueResult<KnownTaggedStructShape> refused = prove(package->package, unknown);
    CHECK(!refused && refused.error().category == ErrorCategory::unsupported_operation);

    const std::vector<uint8_t> skipped = body(GSkip, GInitialNumber);
    const ValueResult<DecodedPropertyValue> read_skip = canonical(package->package, skipped);
    CHECK(read_skip && read_skip->nodes.size() == 3 &&
          (read_skip->nodes[1].flags & UASSET_VALUE_FLAG_SKIPPED) != 0 &&
          read_skip->nodes[1].raw_tag_flags == GSkip);
    const ValueResult<KnownTaggedStructShape> refused_skip = prove(package->package, skipped);
    CHECK(!refused_skip && refused_skip.error().category == ErrorCategory::unsupported_operation);

    constexpr std::size_t GNestedFlagsOffset = GNameBytes + 3U * GTypeBytes + GWordBytes;
    std::vector<uint8_t> native = nested_empty(1U);
    CHECK(native.size() > GNestedFlagsOffset);
    if (native.size() > GNestedFlagsOffset)
        native[GNestedFlagsOffset] = GNative;
    const ValueResult<DecodedPropertyValue> opaque_native = canonical(package->package, native);
    CHECK(opaque_native && opaque_native->nodes.size() == 2 &&
          opaque_native->nodes[1].kind == UASSET_VALUE_UNKNOWN &&
          (opaque_native->nodes[1].flags & UASSET_VALUE_FLAG_BINARY_OR_NATIVE) != 0 &&
          opaque_native->nodes[1].raw_tag_flags == GNative);
    const ValueResult<KnownTaggedStructShape> refused_native = prove(package->package, native);
    CHECK(!refused_native &&
          refused_native.error().category == ErrorCategory::unsupported_operation);

    const ValueResult<KnownTaggedStructShape> name_a =
        prove(package->package, name_body(NScope, 0U));
    const ValueResult<KnownTaggedStructShape> name_b =
        prove(package->package, name_body(NAlternateScope, 7U));
    CHECK(name_a && name_b && *name_a == *name_b);
    const ValueResult<KnownTaggedStructShape> bad_name =
        prove(package->package, name_body(UINT32_C(0x00ffffff), 0U));
    CHECK(!bad_name && bad_name.error().category == ErrorCategory::malformed_property);

    std::vector<uint8_t> repeated;
    bool_tag(repeated, NCaseAlias, 0U);
    repeated.insert(repeated.end(), old.begin(), old.end());
    const ValueResult<KnownTaggedStructShape> duplicate = prove(package->package, repeated);
    CHECK(!duplicate && duplicate.error().category == ErrorCategory::malformed_property);

    std::vector<uint8_t> surplus = old;
    surplus.push_back(0xa5U);
    const ValueResult<KnownTaggedStructShape> trailing = prove(package->package, surplus);
    CHECK(!trailing && trailing.error().category == ErrorCategory::malformed_property);
    const ValueResult<KnownTaggedStructShape> deep = prove(package->package, nested_empty(64U));
    CHECK(deep && !deep->ordered_records.empty());
    const ValueResult<KnownTaggedStructShape> too_deep = prove(package->package, nested_empty(65U));
    CHECK(!too_deep && too_deep.error().category == ErrorCategory::malformed_property);

    const ValueResult<TaggedPropertyTag> path_tag =
        outer_with_path_depth(package->package, old, 3U);
    CHECK(path_tag.has_value());
    if (path_tag) {
        StrictTaggedStructProof path_proof(old.size());
        package->package.limits = ParseLimits{};
        package->package.limits.max_value_depth = 1U;
        CHECK(path_proof.validate_struct_tag(package->package, *path_tag).has_value());
        package->package.limits = ParseLimits{};
        package->package.limits.max_nesting_depth = 2U;
        const Status limited = path_proof.validate_struct_tag(package->package, *path_tag);
        CHECK(!limited.has_value());
        package->package.limits = ParseLimits{};
    }

    constexpr std::uint64_t GWrappedCoordinate = std::numeric_limits<std::uint64_t>::max();
    const StrictTaggedStructProof bounds(old.size());
    CHECK(bounds.covers(2U, 3U, old.size() - 5U));
    CHECK(!bounds.covers(GWrappedCoordinate, 0U, 1U));
    CHECK(!bounds.covers(1U, GWrappedCoordinate, 1U));
    CHECK(!bounds.covers(1U, 1U, GWrappedCoordinate));
    const ValueResult<TaggedPropertyTag> recorded = outer(package->package, old);
    CHECK(recorded.has_value());
    if (recorded) {
        const ValueResult<KnownTaggedStructShape> short_input = inspect_known_tagged_struct_value(
            package->package, *recorded, std::span<const uint8_t>(old).first(old.size() - 1U));
        CHECK(!short_input && short_input.error().category == ErrorCategory::invalid_argument);
        const std::uint32_t flags = package->package.summary.package_flags;
        package->package.summary.package_flags |= package_flags::kUnversionedProperties;
        const ValueResult<KnownTaggedStructShape> unversioned =
            inspect_known_tagged_struct_value(package->package, *recorded, old);
        CHECK(!unversioned && unversioned.error().category == ErrorCategory::unsupported_operation);
        package->package.summary.package_flags = flags;
    }
}

} // namespace

int main() {
    std::unique_ptr<uasset_package, decltype(&uasset_package_release)> package(uasset_package_create(nullptr),
                                                                       uasset_package_release);
    if (!package)
        return 1;
    constexpr const char* GNames[]{
        "None",        "StructProperty", "Root",  "FrameRecord", "/Game/Synthetic", "BoolProperty",
        "IntProperty", "Enabled",        "Count", "Opaque",      "/Game/Alternate", "enabled",
        "NameProperty"};
    for (uint32_t i = 0; i < sizeof(GNames) / sizeof(GNames[0]); ++i) {
        uint32_t index = UINT32_MAX;
        CHECK(uasset_package_add_name(package.get(), GNames[i], &index, nullptr) == UASSET_OK &&
              index == i);
    }
    package->package.byte_swapped = true;
    package->package.summary.versions.ue5 = ue5_version::kPropertyTagCompleteTypeName;
    run(package.get());
    return GFailures ? 1 : 0;
}
