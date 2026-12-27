# src/core

Foundational private utilities shared by all domains.

## Boundaries

- Own error taxonomy/results, versioning, numeric types, parse-limit defaults,
  hashing primitives, base64, and other dependency-free helpers.
- Depend only on the C++ standard library (and declared tiny private helpers);
  never include `format/`, `package/`, other domains, or `api/` headers.
- Keep helpers deterministic, bounds-aware, and portable across Linux and
  Windows. Do not hide platform-specific behaviour in shared primitives.
- Preserve stable error categories and public status mappings; do not add
  domain-specific policy or wire layout here.
- Pin or independently verify hash/checksum semantics against known-answer
  vectors when touching cryptographic or revision-sensitive primitives.
