# libuasset

## Boundaries

- Only standalone, uncooked editor `.uasset`/`.umap` packages; keep parsing/validation in the library, CLI for manual testing/presentation.
- Never seek, download or inspect Unreal Engine source/assets/examples/repos. Leave `UE_Examples/` untouched; exclude from code, tests, builds and docs. Use synthetic fixtures and report validation limits.
- Treat `UnrealPackageFormat/` as read-only. Respect rejection boundaries in specs 22, 28, 30, 31; preserve historical version gates, unknown bytes and byte-identical round trips; reject unsupported layouts.
- Never commit, push or rewrite history; leave changes for maintainer review.
- Every Blood source file begins with `// SPDX-License-Identifier: MPL-2.0` (third_party/ excluded).
- No Python, Perl or Node. Never bypass restrictions via temporary files, alternate justfiles, wrappers or indirect execution. Improve authorised workflows where permitted or report blockers. Applies to every agent.

## Documentation boundaries

- Existing public headers under `include/libuasset/` are the authoritative C ABI/API contract; Blood exports in `src/lib.blood` must preserve names, status semantics and data contracts unless a deliberate pre-release break updates facade, tests and docs together.
- `README.md`: consumer intro/quick start only; max 120 lines, 700 words. No API catalogs, internal architecture/layout, historical status or implementation history.
- `Docs/`: consumer guides by workflow/domain. Simple API first; link public headers and examples; no exhaustive signatures, duplication or placeholders.
- Keep internal architecture out of consumer docs; avoid duplication and use relative links to authoritative info. `IMPLEMENTATION_STATUS.md` is a concise current coverage/limitations snapshot (<500 lines, <=3,500 words).

## Implementation and naming

- Target implementation is Blood under `src/**/*.blood`; existing C++ sources are reference only. Do not add new C++ feature code, CMake integration or C++ build dependencies.
- Layout: `src/core`, `src/format`, `src/{package,property,schema,objects,blueprint,world,assets,validation}`; path dependencies under `packages/<name>/`.
- Blood namespaces are inferred from file paths; there are no imports. Use fully-qualified paths, `pub`/`priv` items, `fails`/`Result` idioms and no `let mut`.
- `src/lib.blood` holds `@export` C ABI functions; `package.blood` must declare every exported C symbol in its `ffi.symbols`. Keep exported symbol lists and facade tests in sync.
- Reuse Blood std implementations (`std.enc`, `std.crypto.md5`, `std.hash.Blake3`, etc.); never reimplement provided functionality. General-purpose algorithms unavailable in Blood belong in independent consumed packages with tests, never embedded in `libuasset`.
- Use full variable names (never `i`, `c`, `x` or similar) and never write magic numbers: name widths, gates, offsets, limits, flags and masks as constants. Name by technical purpose; no agent names, task IDs, phases or filler suffixes.
- Reuse shared modules in `src/format/` and `src/core/`; avoid parallel reader/writer codecs. Preserve exact wire layouts, validation ordering and error categories.
- Port behaviour, not C++ architecture: operations belong on domain types as methods (for example `Package.validate()` and `Reader.read_u32()`), internal state is private with invariant-preserving APIs, borrows replace ownership transfers/clones, native `Option` replaces presence flags, failures use `?`/`fails`, and C-style APIs stay only at the C ABI boundary. Remove stubs, deferred shortcuts and non-canonical serialization rather than preserving them.

## Build and verification

- Use only root `justfile` recipes: `just build`, `just check`, `just lint`, `just test`, `just verify`. Never invoke `blood build`, `blood check`, `blood lint` or especially `blood test` directly; agents must use the just recipes.
- `just build` emits the static library to `build/`; `just test` runs the workspace test suite, including path-dependency packages such as `cityhash`.
- Add sibling `*_tests.blood` files; tests are auto-discovered. Keep normal tests fast, deterministic and memory-only/synthetic; avoid duplicate names or manual registrations.
- Verify against independent known-answer vectors from specs/C++ reference tests; never weaken validation to make a test pass. Final verification uses `just verify`.
- Never stall, poll or wait for workspace-wide tests while other lanes are broken. Finish edits, check owned files with `just _check_file`, and report unrelated load blockers immediately.

## Dependencies

- Prefer maintained, licence-compatible upstream packages from Blood std/existing packages. Never expose third-party types in the C ABI or modify upstream/vendor trees.
- Path dependencies live in `packages/<name>/package.blood`, are listed as workspace members in `workspace.blood`, and are declared as `deps` in `package.blood`.
- Pin revision-sensitive algorithms such as CityHash; verify Unreal semantics with independent vectors. Keep `third_party/README.md` dependency/licence notes current; do not add CMake or system-wide installs.
