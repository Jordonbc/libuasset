# src/blueprint

Private Blueprint and Kismet domain.

## Boundaries

- Own Blueprint format snapshots, graph/pin/object/variable decode and encode,
  Blueprint reflected data, Kismet codecs, value nodes, link editing, and graph
  semantic helpers.
- Reuse package, property, schema, object, and format primitives; do not
  duplicate their codecs or add parallel wire paths.
- Preserve version-gated layouts, pin/node/variable GUIDs, and opaque/unknown
  bytes; reject unsupported Blueprint variants with structured errors.
- Route mutations through validated transactional edit helpers and keep private
  headers beside implementations; never include `api/` headers.
