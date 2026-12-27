# src/api/simple

Implementation of the sole simple C API declared in
`include/libuasset/libuasset.h`.

## Boundaries

- Expose only the ordinary semantic workflow promised by the simple header; do
  not add raw table, wire, or payload APIs, or second simple headers.
- Delegate package, property, object, world, asset, and validation work to the
  private domains. Do not include advanced API headers or duplicate codec logic.
- Validate public options/handles and publish errors through
  `src/api/common/`; keep all public ABI symbols C11-compatible.
- Preserve the simple header's self-contained contract and <=800 physical-line
  budget when changing its declarations elsewhere.
