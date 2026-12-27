# src/validation

Private validation-report and consistency-checking domain.

## Boundaries

- Own layered validation reports, alignment inspection, export-index checks,
  semantic consistency checks, soft-dependency checks, and their diagnostics.
- Validation is read-only over package state: do not mutate packages, perform
  external package loading, or repair data as a side effect.
- Dispatch to authoritative domain helpers for object/property/world/schema
  checks; do not duplicate their parsing or resolution logic.
- Keep report layer ordering, validation-mode policy, SavedHash handling, and
  `no_output` semantics consistent with the public validation contract.
- Keep private headers beside implementations and never include `api/` headers.
