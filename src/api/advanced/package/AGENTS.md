# src/api/advanced/package

Advanced C ABI adapters for package loading, metadata, sections, tables,
inspection, bulk data, trailers, limits, and preservation controls.

## Boundaries

- Keep parsing, writer planning, relocation proofs, preservation rules, and
  unknown-range handling in `src/package/`; this directory only adapts the C ABI.
- Validate option struct sizes, enums, handles, indices, and output buffers, and
  convert through `src/api/common/` error and allocation helpers.
- Preserve `no_output` guarantees and do not expose partial results after a
  failed call.
- Keep inspection and raw-access adapters strictly read-only; do not add a
  second parsing path or mutate package state for queries.
