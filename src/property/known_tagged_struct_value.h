// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "package/package.h"
#include "property/properties.h"

namespace libuasset::property_detail {

/** Exact serialized identity atoms of the already framed outer StructProperty. */
struct TaggedStructTypeAtom {
    NameRef name;
    std::int32_t children;
    friend bool operator==(const TaggedStructTypeAtom&, const TaggedStructTypeAtom&) = default;
};

/** One exact ordinary nested tag or None terminator in wire preorder. */
struct StrictTaggedStructRecord {
    std::uint64_t tag_offset;
    std::uint64_t value_offset;
    std::uint64_t value_size;
    std::size_t depth;
    bool terminator;
    std::vector<std::uint8_t> header;
    friend bool operator==(const StrictTaggedStructRecord&,
                           const StrictTaggedStructRecord&) = default;
};

struct KnownTaggedStructShape {
    std::vector<TaggedStructTypeAtom> authoritative_outer_type;
    std::vector<StrictTaggedStructRecord> ordered_records;
    friend bool operator==(const KnownTaggedStructShape&, const KnownTaggedStructShape&) = default;
};

using StrictTaggedStructOccurrences = std::set<std::tuple<std::string, std::int32_t, std::int32_t>>;

/** Optional write-only observer for the canonical value decoder. It tracks
 * exact framing identity without reparsing the nested tag stream. No public
 * read snapshot stores these proof records. */
class StrictTaggedStructProof {
  public:
    explicit StrictTaggedStructProof(std::uint64_t root_extent) : extent(root_extent) {}

    /** Check a root-relative base, nested prefix and remaining extent without overflow. */
    bool covers(std::uint64_t base, std::uint64_t prefix, std::uint64_t size) const noexcept;

    /** Check the actual modern authoritatively framed struct tag. */
    Status validate_struct_tag(const Package& package, const TaggedPropertyTag& tag) const;

    /** Accept only fixed ordinary proof input and copy raw stored framing. */
    Status observe(const Package& package, std::span<const std::uint8_t> stream,
                   const TaggedPropertyTag& tag, std::uint64_t base, std::size_t depth,
                   StrictTaggedStructOccurrences& occurrences);

    /** Strict mode will not turn a bounded unsupported field into an UNKNOWN node. */
    Status verify_decoded(const TaggedPropertyTag& tag, std::uint32_t kind) const;

    /** Release proof output after complete successful canonical traversal. */
    KnownTaggedStructShape take() &&;

  private:
    friend ValueResult<KnownTaggedStructShape>
    inspect_known_tagged_struct_value(const Package&, const TaggedPropertyTag&,
                                      std::span<const std::uint8_t>);
    const std::uint64_t extent;
    KnownTaggedStructShape shape;
};

/** Prove one precise ordinary modern StructProperty body for same-extent
 * replacement. The caller must supply the actual enclosing parsed tag and
 * its exact bounded value bytes. No package mutation. Unsupported, skipped,
 * native, legacy, extension or variable-width child values are refused. */
ValueResult<KnownTaggedStructShape>
inspect_known_tagged_struct_value(const Package& package,
                                  const TaggedPropertyTag& authoritative_outer,
                                  std::span<const std::uint8_t> body);

} // namespace libuasset::property_detail
