# src/api/advanced

Advanced C ABI adapter entry layer, partitioned by public domain.

## Boundaries

- One child directory maps to one domain under
  `include/libuasset/advanced/<domain>/`; keep adapters scoped there.
- Convert between public structs/handles and private domain models, validate
  caller inputs, and map errors through `src/api/common/`.
- Do not move wire codecs, schema resolution, validation policy, or package
  mutation rules into adapters; call the owning private domain.
- Internal conversion headers stay beside their adapters and must not appear in
  the installed public include tree.
