# src/api/advanced/assets

Advanced C ABI adapters for asset-family inspection, readers, and writes.

## Boundaries

- Translate public asset handles, descriptors, and output buffers to the private
  `assets/` domain and supporting package/property/object APIs.
- Validate indices, spans, strings, enums, and output pointers before calling
  private code; publish allocations and errors via `src/api/common/`.
- Keep asset-specific framing and field decoding in `src/assets/`; adapters
  must not grow parallel codecs or reinterpret opaque tails.
- Preserve outputs unchanged on failure and keep borrowed-versus-owned output
  lifetime rules consistent with the public headers.
