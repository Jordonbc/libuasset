# src/assets

Private asset-family wire and payload domain.

## Boundaries

- Own asset class classification, asset wire prefixes/tails, data-table rows
  and validation, material/texture/animation record handling, and asset
  payload write helpers.
- Layer asset-specific framing over package/property/object primitives; do not
  duplicate generic binary, property, or package table codecs.
- Keep unknown/opaque tails preserved, reject cooked or unsupported asset
  layouts at the established boundary, and validate row/field boundaries before
  publishing output.
- Keep private helpers in headers beside implementations and never include
  `api/` headers.
