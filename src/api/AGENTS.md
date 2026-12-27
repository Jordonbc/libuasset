# src/api

C ABI adapter layer.

## Boundaries

- Translate only across the public C ABI and private C++ domains; do not
  implement package, property, schema, or wire codec behaviour here.
- `simple/` implements the sole simple API from
  `include/libuasset/libuasset.h`; `advanced/` mirrors the public advanced API
  domains; `common/` holds shared C-boundary helpers only.
- Public declarations belong under `include/libuasset/`, never in this tree.
- Keep handle lifetime, option validation, error mapping, and callback bridging
  at this boundary; use existing helpers in `common/` instead of duplicating
  conversion logic.
