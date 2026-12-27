# src/world

Private world, level, actor, and World Partition domain.

## Boundaries

- Own world/level/actor data layers, World Partition descriptors, runtime cell
  data, OFPA/reference handling, world composition and serialization codecs,
  reflected codecs, level property access, and world validation helpers.
- Reuse package, property, object, schema, format, and validation primitives;
  do not duplicate generic wire or property codecs.
- Preserve version gates, opaque bytes, naming/ownership rules, and reference
  validation. Reject unsupported world layouts or inconsistent ownership with
  structured errors.
- Keep helper headers private beside implementations and never include `api/`
  headers.
