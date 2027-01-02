# Project tasks for libuasset (Blood package).

lock := if os() == "windows" {
    "powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File scripts/with_lock.ps1"
} else {
    "sh scripts/with_lock.sh"
}

static_lib := if os() == "windows" { "build/libuasset.lib" } else { "build/libuasset.a" }

# Show available recipes.
default:
    @just --list

# Build the Blood library.
build:
    {{lock}} blood build libuasset --emit staticlib -o {{static_lib}}

# Type-check the Blood package.
check:
    blood check --all-errors

# Lint the Blood package.
lint:
    blood lint

_check_file path:
    blood check {{path}}

# Run the Blood test suite.
test:
    {{lock}} blood test

# Type-check, lint and run all tests.
verify: check lint test
