#!/usr/bin/env bash
# Repository build workflow helpers invoked by justfile recipes.
# Development, intermediate and verification artefacts live under build/;
# final Debug/Release products live in bin/debug/ and bin/release/.
# Usage: build_workflows.sh <command> [arguments...]
# sanitize <kind> <compiler>
# verify <configuration>  (shared|clang|extended|install)
# clean <scope>
# build-size

set -euo pipefail

repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
readonly final_products=(libuasset.a libuasset.so libuasset-cli)
readonly product_configurations=(debug release)
readonly legacy_product_configurations=(Debug)
readonly sanitizer_configurations=(asan ubsan combined gcc clang asan-gcc asan-clang ubsan-gcc ubsan-clang)
readonly development_configurations=(debug release shared clang extended install-consumer)
readonly verification_configurations=(shared clang extended install-consumer)

is_final_product_path() {
local path="$1" configuration product
for configuration in "${product_configurations[@]}" "${legacy_product_configurations[@]}"; do
for product in "${final_products[@]}"; do
if [ "$path" = "bin/$configuration/$product" ]; then
return 0
fi
done
done
for product in "${final_products[@]}"; do
if [ "$path" = "bin/$product" ]; then
return 0
fi
done
return 1
}

is_product_configuration_path() {
local path="$1" configuration
for configuration in "${product_configurations[@]}" "${legacy_product_configurations[@]}"; do
if [ "$path" = "bin/$configuration" ]; then
return 0
fi
done
return 1
}

is_development_path() {
local path="$1" name
for name in "${development_configurations[@]}"; do
if [ "$path" = "build/$name" ]; then
return 0
fi
done
return 1
}

is_sanitizer_path() {
local path="$1" name
for name in "${sanitizer_configurations[@]}"; do
if [ "$path" = "build/sanitizers/$name" ]; then
return 0
fi
done
return 1
}

run_sanitize() {
if [ "$#" -ne 2 ]; then
echo "usage: build_workflows.sh sanitize <kind> <compiler>" >&2
return 1
fi
local kind="$1" compiler="$2" dir flags
case "$kind" in asan|ubsan|both) ;; *) echo "unsupported sanitizer kind (expected asan, ubsan or both): $kind" >&2; return 1 ;; esac
case "$compiler" in default|gcc|clang) ;; *) echo "unsupported sanitizer compiler (expected default, gcc or clang): $compiler" >&2; return 1 ;; esac
if [ "$compiler" = "default" ]; then
if [ "$kind" = "both" ]; then dir="build/sanitizers/combined"; else dir="build/sanitizers/$kind"; fi
else
if [ "$kind" = "both" ]; then dir="build/sanitizers/$compiler"; else dir="build/sanitizers/$kind-$compiler"; fi
fi
case "$kind" in
asan) flags="address" ;;
ubsan) flags="undefined" ;;
both) flags="address,undefined" ;;
esac
cd "$repo" || return 1
local compiler_flags=()
if [ "$compiler" = "gcc" ]; then
compiler_flags=(-DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++)
elif [ "$compiler" = "clang" ]; then
compiler_flags=(-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++)
fi
cmake -S . -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
-DLIBUASSET_BUILD_PRODUCTS=OFF "-DLIBUASSET_SANITIZERS=$flags" \
"${compiler_flags[@]}"
cmake --build "$dir" --target all build-tests
cmake -E env RC_PARAMS="seed=123456789 max_success=100" ASAN_OPTIONS="detect_leaks=1" \
UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1" \
ctest --test-dir "$dir" --output-on-failure
}

run_verify() {
if [ "$#" -ne 1 ]; then
echo "usage: build_workflows.sh verify <configuration>" >&2
return 1
fi
local configuration="$1" dir
case "$configuration" in shared|clang|extended|install) ;; *) echo "expected shared, clang, extended or install: $configuration" >&2; return 1 ;; esac
if [ "$configuration" = "install" ]; then
run_install_consumer
return "$?"
fi
dir="build/$configuration"
cd "$repo" || return 1
local config_flags=()
if [ "$configuration" = "shared" ]; then
config_flags=(-DBUILD_SHARED_LIBS=ON)
elif [ "$configuration" = "clang" ]; then
config_flags=(-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DBUILD_SHARED_LIBS=OFF)
else
config_flags=(-DLIBUASSET_ENABLE_EXTENDED_TESTS=ON)
fi
cmake -S . -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
-DLIBUASSET_BUILD_PRODUCTS=OFF "${config_flags[@]}"
cmake --build "$dir" --target all build-tests
if [ "$configuration" = "extended" ]; then
ctest --preset extended
else
cmake -E env RC_PARAMS="seed=123456789 max_success=100" \
ctest --test-dir "$dir" --output-on-failure -LE extended
fi
}

run_clean() {
if [ "$#" -ne 1 ]; then
echo "usage: build_workflows.sh clean <scope>" >&2
return 1
fi
local scope="$1" root root_device
root="$(cd "$repo" && pwd -P)" || return 1
case "$(basename "$root")" in .git) echo "refusing to run inside a .git directory" >&2; return 1 ;; esac
if [ ! -f "$root/CMakeLists.txt" ] || [ ! -f "$root/justfile" ]; then
echo "run from the libuasset repository root" >&2
return 1
fi
case "$scope" in all|verify|sanitize) ;; *) echo "unsupported clean scope: $scope" >&2; return 1 ;; esac
if [ -L "$root/build" ]; then echo "refusing to clean: build is a symlink" >&2; return 1; fi
if [ -e "$root/build" ] && [ ! -d "$root/build" ]; then echo "refusing to clean: build is not a directory" >&2; return 1; fi
root_device="$(stat -c '%d' -- "$root")" || return 1
if [ ! -r /proc/self/mountinfo ]; then
echo "refusing to clean: cannot read mount information" >&2
return 1
fi

decode_mount_path() {
local encoded="$1"
encoded="${encoded//\\040/ }"
encoded="${encoded//\\011/$'\t'}"
encoded="${encoded//\\012/$'\n'}"
encoded="${encoded//\\134/\\}"
printf '%s\n' "$encoded"
}

# Reject paths containing another filesystem, mountpoint or bind mount.
validate_same_device_tree() {
local rel="$1" path="$root/$1" device
if [ "$rel" = "bin" ] || is_product_configuration_path "$rel" ||
is_final_product_path "$rel" || is_development_path "$rel" ||
is_sanitizer_path "$rel" || [ "$rel" = "build" ] ||
[ "$rel" = "build/sanitizers" ]; then
:
else
echo "refusing to clean unexpected path: $rel" >&2
return 1
fi
[ -e "$path" ] || return 0
device="$(stat -c '%d' -- "$path")" || return 1
if [ "$device" != "$root_device" ]; then
echo "refusing to clean: $rel is on a different filesystem" >&2
return 1
fi
if [ -d "$path" ]; then
local devices line
devices="$(find "$path" -xdev -mindepth 1 -printf '%D\n' 2>&1)" || {
echo "refusing to clean: cannot inspect $rel" >&2
return 1
}
if [ -n "$devices" ]; then
while IFS= read -r line || [ -n "$line" ]; do
if [ "$line" != "$root_device" ]; then
echo "refusing to clean: nested filesystem under $rel" >&2
return 1
fi
done <<< "$devices"
fi
fi
local mount_data raw_mount mount_point
mount_data="$(awk '{print $5}' /proc/self/mountinfo)" || {
echo "refusing to clean: cannot read mount information" >&2
return 1
}
if [ -z "$mount_data" ]; then
echo "refusing to clean: empty mount information" >&2
return 1
fi
while IFS= read -r raw_mount || [ -n "$raw_mount" ]; do
[ -n "$raw_mount" ] || continue
mount_point="$(decode_mount_path "$raw_mount")" || return 1
if [ -z "$mount_point" ] || [ "$mount_point" = "/" ]; then
continue
fi
if [ "$mount_point" = "$path" ] || [[ "$mount_point" == "$path"/* ]]; then
echo "refusing to clean: mount point $mount_point overlaps $rel" >&2
return 1
fi
done <<< "$mount_data"
return 0
}

# Validate a container directory before inspecting or emptying it.
validate_container() {
local rel="$1" path="$root/$1"
if [ "$rel" != "build" ] && [ "$rel" != "build/sanitizers" ] &&
   [ "$rel" != "bin" ] && ! is_product_configuration_path "$rel"; then
echo "refusing to clean unexpected path: $rel" >&2
return 1
fi
if [ -L "$path" ]; then echo "refusing to clean symlink: $rel" >&2; return 1; fi
if [ -e "$path" ] && [ ! -d "$path" ]; then echo "refusing to clean non-directory: $rel" >&2; return 1; fi
validate_same_device_tree "$rel" || return 1
return 0
}

# Validate a recognized configuration directory and its parent container.
validate_target() {
local rel="$1" path="$root/$1"
if ! is_development_path "$rel" && ! is_sanitizer_path "$rel"; then
echo "refusing to clean unexpected path: $rel" >&2
return 1
fi
validate_container "$(dirname "$rel")" || return 1
if [ -L "$path" ]; then echo "refusing to clean symlink: $rel" >&2; return 1; fi
if [ -e "$path" ] && [ ! -d "$path" ]; then echo "refusing to clean non-directory: $rel" >&2; return 1; fi
validate_same_device_tree "$rel" || return 1
return 0
}

# Validate one recognized final product without touching other bin/ files.
validate_product() {
local rel="$1" path="$root/$1"
if ! is_final_product_path "$rel"; then
echo "refusing to clean unexpected path: $rel" >&2
return 1
fi
if [ "${rel%/*}" = "bin" ]; then
validate_container "bin" || return 1
else
validate_container "${rel%/*}" || return 1
fi
if [ -L "$path" ]; then echo "refusing to clean symlink: $rel" >&2; return 1; fi
if [ -e "$path" ] && [ ! -f "$path" ]; then
echo "refusing to clean non-regular product: $rel" >&2
return 1
fi
validate_same_device_tree "$rel" || return 1
return 0
}

remove_product() {
local rel="$1"
validate_product "$rel" || return 1
if [ -f "$root/$rel" ]; then
rm -- "$root/$rel"
fi
}

remove_target() {
local rel="$1"
validate_target "$rel" || return 1
if [ -d "$root/$rel" ]; then
rm -r -- "$root/$rel"
fi
}

remove_empty_container() {
local rel="$1" path="$root/$1"
validate_container "$rel" || return 1
if [ -d "$path" ]; then
rmdir -- "$path" 2>/dev/null || true
fi
}

# Validate every recognized target before deleting anything.
local name
for name in "${sanitizer_configurations[@]}"; do
validate_target "build/sanitizers/$name" || return 1
done
if [ "$scope" = "all" ]; then
for name in "${development_configurations[@]}"; do
validate_target "build/$name" || return 1
done
validate_container "bin" || return 1
for name in "${product_configurations[@]}" "${legacy_product_configurations[@]}"; do
validate_container "bin/$name" || return 1
for product in "${final_products[@]}"; do
validate_product "bin/$name/$product" || return 1
done
done
for product in "${final_products[@]}"; do
validate_product "bin/$product" || return 1
done
elif [ "$scope" = "verify" ]; then
for name in "${verification_configurations[@]}"; do
validate_target "build/$name" || return 1
done
fi

for name in "${sanitizer_configurations[@]}"; do
remove_target "build/sanitizers/$name"
done
if [ "$scope" = "all" ]; then
for name in "${development_configurations[@]}"; do
remove_target "build/$name"
done
for name in "${product_configurations[@]}" "${legacy_product_configurations[@]}"; do
for product in "${final_products[@]}"; do
remove_product "bin/$name/$product"
done
remove_empty_container "bin/$name"
done
for product in "${final_products[@]}"; do
remove_product "bin/$product"
done
elif [ "$scope" = "verify" ]; then
for name in "${verification_configurations[@]}"; do
remove_target "build/$name"
done
fi
remove_empty_container "build/sanitizers"
if [ "$scope" = "all" ]; then
remove_empty_container "build"
remove_empty_container "bin"
fi
}

run_install_consumer() {
if [ "$#" -ne 0 ]; then
echo "usage: build_workflows.sh verify install" >&2
return 1
fi
local root dir run_dir producer prefix downstream package
root="$(cd "$repo" && pwd -P)" || return 1
if [ ! -f "$root/CMakeLists.txt" ] || [ ! -f "$root/justfile" ]; then
echo "run from the libuasset repository root" >&2
return 1
fi
dir="$root/build/install-consumer"
if [ -L "$dir" ]; then
echo "refusing to use symlinked build/install-consumer" >&2
return 1
fi
mkdir -p "$dir"
# Unique run directory under the managed build root: no deletion or cleanup.
run_dir="$(mktemp -d "$dir/run.XXXXXX")" || return 1
producer="$run_dir/producer"
prefix="$run_dir/prefix"
downstream="$run_dir/downstream"
package="$root/tests/install_consumer/package"
mkdir -p "$prefix" "$downstream"
# Fresh dedicated producer from the current source tree, built under the
# existing just lock (never recursively invokes the build recipe).
cmake -S "$root" -B "$producer" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
-DBUILD_TESTING=OFF -DLIBUASSET_BUILD_PRODUCTS=ON \
-DLIBUASSET_BUILD_CLI=OFF
cmake --build "$producer"
cmake --install "$producer" --prefix "$prefix"
if find "$prefix" -type l | grep -q .; then
echo "installed prefix contains symlinks" >&2
return 1
fi
local source_compiler source_cxx_compiler source_make_program
source_compiler="$(awk -F= '$1 ~ /^CMAKE_C_COMPILER:/ {print $2; exit}' "$producer/CMakeCache.txt")"
source_cxx_compiler="$(awk -F= '$1 ~ /^CMAKE_CXX_COMPILER:/ {print $2; exit}' "$producer/CMakeCache.txt")"
source_make_program="$(awk -F= '$1 ~ /^CMAKE_MAKE_PROGRAM:/ {print $2; exit}' "$producer/CMakeCache.txt")"
local variant expected_type expected_variant build_dir
for variant in canonical variant; do
expected_type=STATIC_LIBRARY
expected_variant=""
if [ "$variant" = "variant" ]; then
expected_variant=libuasset_shared
fi
build_dir="$downstream/$variant"
cmake -S "$package" -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
-DCMAKE_C_COMPILER="${source_compiler:-cc}" \
-DCMAKE_CXX_COMPILER="${source_cxx_compiler:-c++}" \
-DCMAKE_MAKE_PROGRAM="${source_make_program:-ninja}" \
-DLIBUASSET_INSTALL_PREFIX="$prefix" \
-DLIBUASSET_EXPECTED_TYPE="$expected_type" \
-DLIBUASSET_EXPECTED_VARIANT="$expected_variant"
cmake --build "$build_dir"
ctest --test-dir "$build_dir" --output-on-failure
if [ "$variant" = "canonical" ]; then
echo "install-consumer: canonical libuasset::libuasset (${expected_type}) headers+link+run passed"
else
echo "install-consumer: variant libuasset::${expected_variant} headers+link+run passed"
fi
done
}
run_build_size() {
if [ "$#" -ne 0 ]; then
echo "usage: build_workflows.sh build-size" >&2
return 1
fi
local root path rel status=0 apparent allocated
root="$(cd "$repo" && pwd -P)" || return 1
if [ ! -f "$root/CMakeLists.txt" ] || [ ! -f "$root/justfile" ]; then
echo "run from the libuasset repository root" >&2
return 1
fi
local -a targets=()
local name
for name in "${development_configurations[@]}"; do
targets+=("build/$name")
done
for name in "${sanitizer_configurations[@]}"; do
targets+=("build/sanitizers/$name")
done
echo "path	apparent	allocated"
for rel in "${targets[@]}"; do
path="$root/$rel"
if [ -e "$path" ] || [ -L "$path" ]; then
if [ -d "$path" ] && [ ! -L "$path" ]; then
apparent="$(du -sh --apparent-size -- "$path" | awk '{print $1}')" || status=1
allocated="$(du -sh -- "$path" | awk '{print $1}')" || status=1
echo "$rel	$apparent	$allocated"
else
echo "skipping non-directory or symlink: $rel" >&2
fi
else
echo "missing: $rel"
fi
done
echo "--- development build total ---"
if [ -d "$root/build" ] && [ ! -L "$root/build" ]; then
apparent="$(du -sh --apparent-size -- "$root/build" | awk '{print $1}')" || status=1
allocated="$(du -sh -- "$root/build" | awk '{print $1}')" || status=1
echo "build	$apparent	$allocated"
else
echo "missing: build"
fi
local -a bin_paths=()
for name in "${product_configurations[@]}"; do
local -a configuration_paths=()
for product in "${final_products[@]}"; do
rel="bin/$name/$product"
path="$root/$rel"
if [ -f "$path" ] && [ ! -L "$path" ]; then
apparent="$(du -sh --apparent-size -- "$path" | awk '{print $1}')" || status=1
allocated="$(du -sh -- "$path" | awk '{print $1}')" || status=1
echo "$rel	$apparent	$allocated"
configuration_paths+=("$path")
bin_paths+=("$path")
elif [ -L "$path" ]; then
echo "skipping symlink: $rel" >&2
else
echo "missing: $rel"
fi
done
if [ "${#configuration_paths[@]}" -gt 0 ]; then
apparent="$(du -ch --apparent-size -- "${configuration_paths[@]}" | awk 'END {print $1}')" || status=1
allocated="$(du -ch -- "${configuration_paths[@]}" | awk 'END {print $1}')" || status=1
echo "bin/$name	$apparent	$allocated"
else
echo "missing: recognized $name products in bin/$name"
fi
done
echo "--- final distributable total ---"
if [ "${#bin_paths[@]}" -gt 0 ]; then
apparent="$(du -ch --apparent-size -- "${bin_paths[@]}" | awk 'END {print $1}')" || status=1
allocated="$(du -ch -- "${bin_paths[@]}" | awk 'END {print $1}')" || status=1
echo "bin	$apparent	$allocated"
else
echo "missing: recognized final products in bin"
fi
echo "--- combined total ---"
local -a combined_paths=()
if [ -d "$root/build" ] && [ ! -L "$root/build" ]; then
combined_paths+=("$root/build")
fi
for path in "${bin_paths[@]}"; do
combined_paths+=("$path")
done
if [ "${#combined_paths[@]}" -gt 0 ]; then
apparent="$(du -ch --apparent-size -- "${combined_paths[@]}" | awk 'END {print $1}')" || status=1
allocated="$(du -ch -- "${combined_paths[@]}" | awk 'END {print $1}')" || status=1
echo "combined	$apparent	$allocated"
else
echo "missing: build and bin"
fi
return "$status"
}

command="${1:-}"
if [ "$#" -gt 0 ]; then shift; fi
case "$command" in
sanitize) run_sanitize "$@" ;;
verify) run_verify "$@" ;;
clean) run_clean "$@" ;;
build-size) run_build_size "$@" ;;
*) echo "usage: build_workflows.sh <sanitize|verify|clean|build-size> [arguments...]" >&2; exit 1 ;;
esac
