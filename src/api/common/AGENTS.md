# src/api/common

Shared C ABI conversion, lifetime, and error helpers used by `api/simple/` and
`api/advanced/`.

## Boundaries

- Hold only bridge-level helpers: error/status mapping, option parsing, bounded
  strings, owned allocations, numeric bounds, and handle lifetime tokens.
- Never put package parsing, property codecs, schema logic, or domain policy in
  this directory; call or accept private-domain results instead.
- Keep headers private to the C ABI layer and preserve outputs on failure. All
  allocations and conversions must clean up staged partial results.
- Keep platform-specific handling, such as UTF-8 path conversion, isolated to
  these helpers and consistent across Linux and Windows.
