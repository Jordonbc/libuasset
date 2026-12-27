# src/api/advanced/world

Advanced C ABI adapters for world, level, actor, data-layer, World Partition,
OFPA, and world composition/serialization APIs.

## Boundaries

- Delegate world decoding, encoding, naming, reference validation, and ownership
  checks to `src/world/` and supporting private domains; adapters only validate
  and convert C ABI inputs/outputs.
- Keep World Partition helper headers and validation internals private in this
  directory, with `*_internal.h` headers beside implementations.
- Validate handles, indices, spans, strings, and enum values before domain calls
  and preserve output buffers on failure.
- Use `src/api/common/` for errors/allocations; do not expose private world
  structs or callbacks through public ABI types.
