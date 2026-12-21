# AGENTS.md

## C++ constraints
- Never use `auto` in C++ code, with the sole exception of lambdas.

## Repo status
- Fresh scaffold: only `README.md`, `LICENSE`, and `.gitignore` exist. No source files, build config, tests, lint config, or CI yet.
- `.gitignore` is the only toolchain signal: it anticipates a C/C++ CMake project with vcpkg (`build/`, `cmake-build-*`, `vcpkg_installed/`, and CMake artifacts are ignored). Do not assume build/test commands exist — verify against actual project files before running any.
- Licensed under GPL-3.0 (`LICENSE`); preserve license obligations when adding code or dependencies.

## When project files are added
- Once `CMakeLists.txt`, tests, or formatters exist, replace the notes above with the verified configure/build/test/lint commands, including how to run a single test.
