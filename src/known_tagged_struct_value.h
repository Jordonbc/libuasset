#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "package.h"
#include "properties.h"

namespace libuasset::c_api_detail {

/** Exact serialized identity atoms; no basename or alias comparisons. */
struct TaggedStructTypeAtom {
    NameRef name;
    int32_t children;
    friend bool operator==(const TaggedStructTypeAtom&, const TaggedStructTypeAtom&) = default;
};

struct KnownTaggedStructFieldIdentity {
    NameRef name;
    std::vector<TaggedStructTypeAtom> type;
    uint32_t depth;
    int32_t array_index;
    uint8_t identity_flags;
    Guid property_guid;
    friend bool operator==(const KnownTaggedStructFieldIdentity&,
                           const KnownTaggedStructFieldIdentity&) = default;
};

struct KnownTaggedStructShape {
    std::vector<TaggedStructTypeAtom> authoritative_outer_type;
    std::vector<KnownTaggedStructFieldIdentity> ordered_fields;
    friend bool operator==(const KnownTaggedStructShape&, const KnownTaggedStructShape&) = default;
};

/** Read-only preflight for an already-authoritatively typed, ordinary modern
 * StructProperty body. Caller proves the enclosing tag is neither native,
 * skipped nor extended. No span/path guessing. Unsupported or opaque
 * descendants are rejected by this strict preflight, not rewritten. */
ValueResult<KnownTaggedStructShape>
inspect_known_tagged_struct_value(const Package& package, const TypeNameNode& authoritative_outer,
                                  std::span<const uint8_t> body);

} // namespace libuasset::c_api_detail
