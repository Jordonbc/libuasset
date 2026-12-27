# src/api/advanced/schema

Advanced C ABI adapters for class, struct, enum, schema registry, and external
schema context APIs.

## Boundaries

- Keep schema matching, resolution, inheritance, and indexing logic in
  `src/schema/`; adapters validate C descriptors, handles, and callbacks only.
- Convert schema snapshots and lookup results without exposing private C++
  containers or callback state in the public ABI.
- Preserve deterministic registration and error classification, including
  `schema_unresolved` paths, and keep internal adapter headers private.
- Do not parse property payloads or package tables in this directory; call the
  owning private domain functions.
