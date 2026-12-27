# src

Private C++23 implementation for libuasset. Public C headers live only under
`include/libuasset/`.

## Boundaries

- Keep the dependency direction `api` -> private domain -> `core`/`format`.
- Keep each subdirectory's public boundary limited to its own private headers;
  do not include `api/simple` or `api/advanced` headers from private domains.
- Follow the repository root `AGENTS.md` for SPDX lines, build commands,
  rejection rules, naming, and documentation boundaries.
- Each subdirectory has its own `AGENTS.md` with local ownership and constraints.
