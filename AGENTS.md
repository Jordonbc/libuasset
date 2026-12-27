# libuasset

## Boundaries

- Work on standalone, uncooked editor `.uasset` and `.umap` packages only; keep
  parsing/validation in the library, CLI for manual testing/presentation.
- Never seek, download or inspect Unreal Engine source/assets/examples/repos. Leave
  `UE_Examples/` untouched; exclude from code, tests, builds and docs. Use synthetic
  fixtures and report validation limits.
- Treat `UnrealPackageFormat/` as read-only. Respect rejection boundaries in specs 22, 28,
  30, 31; preserve historical version gates, unknown bytes and byte-identical unchanged
  round trips; reject unsupported layouts.
- Never commit, push or rewrite history; leave changes for maintainer review.
- Every non-third-party source file begins with `// SPDX-License-Identifier: MPL-2.0` (third_party/ excluded).
- No Python, Perl or Node. Never bypass restrictions via temporary files, alternate
  justfiles, wrappers or indirect execution. Improve authorised workflows where
  permitted or report the blocker. Applies to every agent.

## Documentation boundaries

- Public headers are authoritative API contracts.
- `README.md`: consumer intro/quick start only; max 120 lines, 700 words. No API catalogs,
  internal architecture/layout, historical status, verification logs or implementation history.
- `Docs/`: consumer guides by workflow/domain (GettingStarted, Building, Integration,
  PackageCompatibility, Properties, Serialization, Blueprints, Worlds, AssetReaders,
  Validation, APIConventions). Simple API first; link public headers, `Examples/`; no
  exhaustive signatures/contracts, duplication or placeholders.
- `Examples/`: small standalone compilable C11/C++23 programs using only the installed
  public API; own `Examples/CMakeLists.txt`, built by `just build-examples`; excluded
  from default build/tests. No third-party deps, in-place input modification; SPDX
  MPL-2.0 first source line required.
- `IMPLEMENTATION_STATUS.md`: coverage/limitations snapshot only; keep current
  from verified recounts only; <500 lines, <=3,500 words.
- `AGENTS.md`: development instructions and documentation maintenance rules.
- Avoid duplication; use relative links to authoritative info. Keep internal
  architecture out of consumer docs (`README.md`, `Docs/`); maintain
  architecture/seams only in maintainer-facing material. Keep
  `third_party/README.md` dependency snapshot current. Do not create `docs/ARCHITECTURE.md`.

## Public API layers

- Public C ABI C11-compatible, internals C++23. Support Linux/Windows, static/shared;
  never expose third-party types.
- `include/libuasset/libuasset.h` sole simple API: self-contained (only standard C
  headers), <=1000 physical lines including comments/whitespace, full ordinary semantic
  workflow without raw table/payload APIs. No second simple header, transitive docs
  hiding, formatting compression or quality cuts.
- Advanced/low-level APIs under `include/libuasset/advanced/<domain>/` for `package`,
  `property`, `schema`, `objects`, `blueprint`, `world`, `assets`, `validation`. Each
  public header self-contained, includes `<libuasset/libuasset.h>` directly, uses
  `UASSET_API` and `uasset_*` names.
- Review declarations for necessity: no format details, implementation types, internal
  helpers or Unreal wire concepts in simple API. Both public layers call one private
  C++ implementation; never duplicate codec/package behaviour.
- Pre-release API/ABI breaks need concrete engineering benefit; update tests, docs and
  CLI callers directly; no compatibility aliases or duplicate APIs. Only maintainer
  may change `UASSET_ABI_VERSION`/`UASSET_PACKAGE_INFO_VERSION` (1).

## Private implementation and naming

- Layout: `src/api/{simple,advanced/<domain>,common}/`, `src/core/`, `src/format/`,
  `src/{package,property,schema,objects,blueprint,world,assets,validation}/` (private C++);
  `src/api/common/` holds shared C ABI conversion/error helpers only.
- Direction: public API adapter -> private domain -> `core`/`format`. Private domains
  include `src/api/common/` only for callback/error bridging, never `src/api/{simple,advanced}/`
  headers; cross-domain deps use declared private headers. Headers beside implementations,
  no `.hpp`; install only `include/libuasset/`.
- `auto` only for lambdas; name numeric constants; prefix globals with `G`. Doxygen must
  be multi-line, use full tags (`@param`, `@return`, etc.), never shorthands like `@p`, and
  omit `@brief`; snake_case files, `uasset_*` C symbols, `libuasset::` PascalCase C++ types,
  `c_api_detail` only for C boundary helpers.
- Name by technical purpose; no agent names, task IDs, phases or filler suffixes. Organise
  by responsibility, not line targets; consolidate fragments, redundant interfaces/wrappers.

## Build and verification

- Build only via root `justfile`. `just build` excludes tests; `just build-all` compiles
  them; `just test` builds/runs normal tests. Append `-r` for Release.
- `just build-examples` stages the library locally under `build/examples/`, builds all
  `Examples/` into `build/examples/` via CMake/Ninja + exported CMake target; excluded from
  default build/tests; no per-example recipes; never system-wide.
- Only final libraries and statically linked CLI in `bin/{debug,release}/`; tests,
  intermediates, verification outputs in `build/`.
- Use `just verify shared|clang|extended|install`, `just sanitize [asan|ubsan|both]
  [default|gcc|clang]`, `just format`; `just verify install` uses local prefix
  `build/install-consumer/`, never system-wide. Cleanup recipes need explicit approval;
  `just clean-verify` removes verification dirs; `just build-size` reports storage.
- After `just build-all`, use `./build/debug/libuasset-tests --list` or pass a test name.
  CTest for fixture-dependent cases; direct runs honour `RC_PARAMS`, presets override.
- Auto-discover ordinary sources/tests as `tests/<label>/<domain>/<name>_tests.cpp`/`.c`;
  avoid duplicate names/manual registrations; one test executable/configuration. ABI
  tests in `tests/{c,cpp}/<domain>/`; C public-header checks in
  `tests/c/public_headers/<domain>/`; CLI contract scripts in `tests/{integration,regression}`
  need the CLI; fixtures in `tests/support/<domain>/`.
- Avoid `assert` (disabled in Release). One standalone RapidCheck `rc::check` per
  property/model/extended test; normal tests fast/deterministic; slow cases labeled
  `extended`. Keep fixtures/test deps out of production targets.

## Dependencies

- Prefer maintained, licence-compatible upstream algorithms behind private wrappers;
  never expose third-party types in ABI, modify upstream sources or vendor trees. Integrate
  in `third_party/<name>/CMakeLists.txt`, preferring compatible system packages then
  commit-pinned FetchContent; always pin revision-sensitive algorithms like CityHash.
  Preserve offline builds with populated deps, disable upstream extras, avoid leaking
  flags/include paths. Verify Unreal semantics with independent known-answer vectors;
  record pins, licences, exceptions and custom-algorithm justification in `third_party/README.md`.
