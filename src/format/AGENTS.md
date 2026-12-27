# src/format

Shared binary wire and package-format primitives.

## Boundaries

- Own `BinaryReader`/`BinaryWriter`, numeric/string wire helpers, byte-swap
  handling, compressed-buffer primitives, SavedHash helpers, section parsing
  utilities, and package-format constants.
- Depend only on `core/` and the standard library; never include domain or
  `api/` headers.
- Keep bounds checks, truncation classification, offset handling, and endian
  behaviour in these shared primitives so domains do not duplicate them.
- Preserve historical version gates and exact wire representations; unknown or
  unsupported formats must fail with the established error category rather than
  being tolerated or normalized.
