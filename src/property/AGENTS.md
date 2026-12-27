# src/property

Private tagged-property, value, and container codec domain.

## Boundaries

- Own tagged property streams, modern/legacy tags, scalar/container/struct
  values, FText/FString, soft paths, references, delegates, FFrameTime, field
  paths, delta handling, and transactional property edits.
- Reuse `core/` and `format/` primitives and package/schema interfaces instead
  of duplicating byte decoding or schema resolution. Do not include `api/`
  headers.
- Preserve unknown flags, legacy forms, tail/opaque bytes, and version-gated
  layouts; reject unsupported encodings with structured errors/diagnostics.
- Validate all offsets and bounds, and keep mutations transactional so failed
  edits cannot partially modify package or export payload state.
- Keep private helpers in headers beside implementations with no `.hpp` files.
