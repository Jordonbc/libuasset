# src/api/advanced/property

Advanced C ABI adapters for tagged properties, containers, structured values,
FText, FString, soft paths, references, delegates, and property edits.

## Boundaries

- Validate public handles, tags, descriptors, value sizes, and callbacks, then
  delegate encoding, decoding, schema checks, and edits to `src/property/` (and
  the owning schema/package domains).
- Keep wire-format knowledge and FText/property conversion logic out of the C
  adapters; reuse private codecs and internal adapter helpers in this directory.
- Route mutations through the package/domain transactional paths so failures do
  not leave partial changes, and map errors via `src/api/common/`.
- Keep private conversion headers (`*_internal.h`, adapter headers) out of the
  installed public include tree.
