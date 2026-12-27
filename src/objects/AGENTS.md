# src/objects

Private object payload, native object, and object graph domain.

## Boundaries

- Own native object encode/decode, object payload framing/classification, and
  object graph snapshots, queries, and traversal helpers.
- Reuse package table/index semantics, format primitives, and property/schema
  helpers; do not duplicate wire codecs or parsing rules from other domains.
- Preserve signed package index semantics, handle cycles/bad outer chains
  safely, and keep opaque/unaligned payload bytes intact where required.
- Keep private headers beside implementations and never include `api/` headers.
