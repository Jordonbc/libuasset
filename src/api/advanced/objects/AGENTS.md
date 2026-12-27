# src/api/advanced/objects

Advanced C ABI adapters for native objects, object payloads, and object graph
queries.

## Boundaries

- Validate package handles, export/import indices, spans, and flags before
  calling the private `objects/` domain.
- Convert graph snapshots, nodes, edges, and payload views without changing
  index semantics or ownership rules; keep `*_internal.h` helpers private.
- Do not embed object-graph traversal or payload framing logic in the adapters;
  reuse private domain functions and `src/api/common/` error helpers.
- Preserve outputs on failure and avoid exposing private C++ types or callback
  state through the public ABI.
