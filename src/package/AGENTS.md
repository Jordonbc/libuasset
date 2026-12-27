# src/package

Private package model, parsing, and writing domain.

## Boundaries

- Own package loading/creation, summaries, name/import/export tables, section
  parsing and validation, dependency/path resolution, bulk data, trailers,
  offset tables, unknown-byte ranges, and writer planning/relocation.
- Preserve original bytes, unknown gaps, opaque fields, historical version
  gates, and index stability for loaded packages; unchanged round trips must
  remain byte-identical where required.
- Writers must validate and plan relocation before publishing output, reject
  unsupported layouts, and never leave partially mutated package state on
  failure.
- Keep shared wire primitives in `format/`, domain codecs in their owning
  private domains, and C ABI conversion in `api/`. Cross-domain calls must use
  declared private headers only.
