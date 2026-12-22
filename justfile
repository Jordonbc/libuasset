# Project tasks for libuasset.

default: build

# Configure with the Ninja preset and build.
build:
    cmake --preset default
    cmake --build --preset default

# Run the normal (fast, deterministic) test suite.
test: build
    ctest --preset normal

# Format all C++ sources and headers with clang-format.
format:
    find include src tools tests -type f \( -name '*.h' -o -name '*.cpp' -o -name '*.c' \) -exec clang-format -i {} +
