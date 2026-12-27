# src/schema

Private schema resolution, matching, and immutable-struct domain.

## Boundaries

- Own class/struct/enum resolution, schema matching, registries, external schema
  context bridging, schema lists, class layouts, and immutable struct
  decode/export.
- Keep inheritance, path resolution, and compatibility matching rules here;
  do not duplicate property codecs or package wire parsing.
- Return `schema_unresolved` or the established error category when required
  schema is unavailable; preserve opaque/unknown data instead of guessing.
- Follow declared cross-domain headers only, keep private headers beside
  implementations, and do not include `api/` headers.
