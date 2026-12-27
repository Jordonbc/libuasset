# src/api/advanced/validation

Advanced C ABI adapters for validation reports, dependency and semantic checks,
and world-ownership validation.

## Boundaries

- Keep layered report construction, policy handling, and validation predicates
  in `src/validation/` and the owning private domains; this directory only
  converts requests, reports, and errors.
- Validate public package handles, option values, and output structs, and
  preserve unchanged outputs when allocation or validation fails.
- Keep validation read-only: adapters must not mutate packages or trigger
  external package loading.
- Use `src/api/common/` for status mapping and owned string/diagnostic copies.
