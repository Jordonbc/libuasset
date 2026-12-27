#!/usr/bin/env bash
# Repository build workflow helpers invoked by justfile recipes.
# Development, intermediate and verification artefacts live under build/;
# final Debug/Release products live in bin/debug/ and bin/release/.
# Usage: build_workflows.sh <command> [arguments...]
# build [-r]
# build-all [-r]
# test [-r]
# sanitize <kind> <compiler>
# verify <configuration>  (shared|clang|extended|install)
# build-examples
# format
# clean <scope>
# build-size

set -euo pipefail

repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
exec 9>>"$repo/.just.lock"
flock -x 9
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

build_preset_for_args() {
if [ "$#" -eq 1 ] && [ "$1" = "-r" ]; then
printf '%s\n' release
else
printf '%s\n' default
fi
}

configure_and_build() {
local preset="$1"
shift
cd "$repo" || return 1
cmake --preset "$preset"
if [ "$#" -gt 0 ]; then
cmake --build --preset "$preset" --target "$@"
else
cmake --build --preset "$preset"
fi
}

run_build() {
local preset
preset="$(build_preset_for_args "$@")" || return 1
configure_and_build "$preset"
}

run_build_all() {
local preset
preset="$(build_preset_for_args "$@")" || return 1
configure_and_build "$preset" all build-tests
}

run_test() {
local preset test_preset
preset="$(build_preset_for_args "$@")" || return 1
if [ "$preset" = "release" ]; then
test_preset="release"
else
test_preset="normal"
fi
configure_and_build "$preset" all build-tests || return 1
ctest --preset "$test_preset"
}

run_format() {
if [ "$#" -ne 0 ]; then
echo "usage: build_workflows.sh format" >&2
return 1
fi
cd "$repo" || return 1
find include src tools tests -type f \( -name '*.h' -o -name '*.cpp' -o -name '*.c' \) -exec clang-format -i {} +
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

run_build_examples() {
if [ "$#" -ne 0 ]; then
echo "usage: build_workflows.sh build-examples" >&2
return 1
fi
local root examples_dir producer prefix build_dir bin_dir
root="$(cd "$repo" && pwd -P)" || return 1
if [ ! -f "$root/CMakeLists.txt" ] || [ ! -f "$root/justfile" ]; then
echo "run from the libuasset repository root" >&2
return 1
fi
examples_dir="$root/build/examples"
producer="$examples_dir/library-build"
prefix="$examples_dir/install"
build_dir="$examples_dir/build"
bin_dir="$examples_dir/bin"
mkdir -p -- "$examples_dir" "$bin_dir" || return 1
cmake -S "$root" -B "$producer" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
-DBUILD_TESTING=OFF -DLIBUASSET_BUILD_PRODUCTS=OFF -DLIBUASSET_BUILD_CLI=OFF
cmake --build "$producer"
cmake --install "$producer" --prefix "$prefix"
cmake -S "$root/Examples" -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
-DCMAKE_PREFIX_PATH="$prefix" -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF \
-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF \
-DCMAKE_RUNTIME_OUTPUT_DIRECTORY="$bin_dir"
cmake --build "$build_dir"
}

decode_mount_path() {
local encoded="$1"
encoded="${encoded//\\040/ }"
encoded="${encoded//\\011/$'\t'}"
encoded="${encoded//\\012/$'\n'}"
encoded="${encoded//\\134/\\}"
printf '%s\n' "$encoded"
}

# Reject mounts overlapping a subtree or matching exact component paths.
validate_mount_overlap() {
local subtree="$1" candidate="" mount_data raw_mount mount_point
shift
if [ ! -r /proc/self/mountinfo ]; then
echo "refusing operation: cannot read mount information" >&2
return 1
fi
mount_data="$(awk '{print $5}' /proc/self/mountinfo)" || {
echo "refusing operation: cannot read mount information" >&2
return 1
}
if [ -z "$mount_data" ]; then
echo "refusing operation: empty mount information" >&2
return 1
fi
while IFS= read -r raw_mount || [ -n "$raw_mount" ]; do
[ -n "$raw_mount" ] || continue
mount_point="$(decode_mount_path "$raw_mount")" || return 1
[ -n "$mount_point" ] || continue
[ "$mount_point" = "/" ] && continue
if [ -n "$subtree" ] &&
   { [ "$mount_point" = "$subtree" ] || [[ "$mount_point" == "$subtree"/* ]]; }; then
echo "refusing operation: mount point $mount_point overlaps $subtree" >&2
return 1
fi
for candidate in "$@"; do
if [ "$mount_point" = "$candidate" ]; then
echo "refusing operation: mount point $mount_point overlaps $candidate" >&2
return 1
fi
done
done <<< "$mount_data"
return 0
}

# Shared device/mount boundary check for clean and install-owned trees.
validate_device_mount_bounds() {
local path="$1" label="$2" root_device="$3" device line="" devices
if [ -L "$path" ]; then
echo "refusing symlink: $label" >&2
return 1
fi
[ -e "$path" ] || return 0
if [ ! -d "$path" ]; then
echo "refusing non-directory: $label" >&2
return 1
fi
device="$(stat -c '%d' -- "$path")" || return 1
if [ "$device" != "$root_device" ]; then
echo "refusing $label on a different filesystem" >&2
return 1
fi
devices="$(find "$path" -xdev -mindepth 1 -printf '%D\n' 2>&1)" || {
echo "refusing to inspect $label" >&2
return 1
}
if [ -n "$devices" ]; then
while IFS= read -r line || [ -n "$line" ]; do
if [ "$line" != "$root_device" ]; then
echo "refusing nested filesystem under $label" >&2
return 1
fi
done <<< "$devices"
fi
validate_mount_overlap "$path"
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

# Reject paths containing another filesystem, mountpoint or bind mount.
validate_same_device_tree() {
local rel="$1" path="$root/$1"
if [ "$rel" = "bin" ] || is_product_configuration_path "$rel" ||
is_final_product_path "$rel" || is_development_path "$rel" ||
is_sanitizer_path "$rel" || [ "$rel" = "build" ] ||
[ "$rel" = "build/sanitizers" ]; then
:
else
echo "refusing to clean unexpected path: $rel" >&2
return 1
fi
validate_device_mount_bounds "$path" "$rel" "$root_device"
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

install_cleanup_root=""
install_cleanup_nonce=""
install_check_dir=""
install_repo_root=""
install_root_device=""

validate_install_components() {
local root="$1" root_device="$2" rel="$3" prefix="" part="" current="" device
local -a parts=() component_paths=()
case "$rel" in
build|build/install-consumer|build/install-consumer/check|build/install-consumer/check/producer|build/install-consumer/check/producer/products) ;;
*) echo "refusing to use unexpected install-consumer path: $rel" >&2; return 1 ;;
esac
IFS='/' read -r -a parts <<< "$rel"
for part in "${parts[@]}"; do
if [ -z "$prefix" ]; then prefix="$part"; else prefix="$prefix/$part"; fi
current="$root/$prefix"
if [ -L "$current" ]; then
echo "refusing to use symlinked install-consumer path: $prefix" >&2
return 1
fi
if [ -e "$current" ] && [ ! -d "$current" ]; then
echo "refusing to use non-directory install-consumer path: $prefix" >&2
return 1
fi
if [ ! -e "$current" ]; then continue; fi
device="$(stat -c '%d' -- "$current")" || return 1
if [ "$device" != "$root_device" ]; then
echo "refusing to use install-consumer path on another filesystem: $prefix" >&2
return 1
fi
component_paths+=("$current")
done
validate_mount_overlap "" "${component_paths[@]}"
}

validate_install_parent_chain() {
local root="$1" root_device="$2" target_path="$3" parent="$4" current device
local -a component_paths=()
current="$target_path"
while :; do
if [ -L "$current" ]; then
echo "refusing install-consumer operation on symlink: $current" >&2
return 1
fi
if [ -e "$current" ] && [ ! -d "$current" ]; then
echo "refusing install-consumer operation on non-directory: $current" >&2
return 1
fi
if [ -e "$current" ]; then
device="$(stat -c '%d' -- "$current")" || return 1
if [ "$device" != "$root_device" ]; then
echo "refusing install-consumer operation on another filesystem: $current" >&2
return 1
fi
fi
component_paths+=("$current")
[ "$current" = "$parent" ] && break
current="$(dirname -- "$current")"
if [ "$current" = "$root" ]; then
echo "refusing install-consumer operation outside check directory: $target_path" >&2
return 1
fi
done
validate_install_components "$root" "$root_device" "build/install-consumer/check" || return 1
validate_mount_overlap "" "${component_paths[@]}"
}

write_owner_marker() {
local marker="$1" tag="$2" nonce="$3" owner_pid="$4"
(set -C; printf '%s %s %s\n' "$tag" "$nonce" "$owner_pid" > "$marker")
}

validate_owner_marker() {
local marker="$1" expected_tag="$2" expected_nonce="${3:-}" expected_pid="${4:-}"
local tag="" nonce="" owner_pid=""
if [ ! -f "$marker" ] || [ -L "$marker" ]; then
echo "refusing unowned install-consumer marker: $marker" >&2
return 1
fi
read -r tag nonce owner_pid < "$marker" || {
echo "refusing unowned install-consumer marker: $marker" >&2
return 1
}
if [ "$tag" != "$expected_tag" ] || [ -z "$nonce" ] || [ -z "$owner_pid" ]; then
echo "refusing unowned install-consumer marker: $marker" >&2
return 1
fi
if [ -n "$expected_nonce" ] && [ "$nonce" != "$expected_nonce" ]; then
echo "refusing unowned install-consumer marker: $marker" >&2
return 1
fi
if [ -n "$expected_pid" ] && [ "$owner_pid" != "$expected_pid" ]; then
echo "refusing unowned install-consumer marker: $marker" >&2
return 1
fi
return 0
}

# FetchContent populates three relative license aliases inside the pinned BLAKE3
# source tree; they are read-only source aliases, not CMake or Ninja write paths.
validate_producer_safety() {
local producer="$1" producer_real="" rel="" rest="" type="" device="" link="" target="" expected_target="" resolved="" entries line=""
local -a links=()
if [ -L "$producer" ]; then
echo "refusing symlink install-consumer producer" >&2
return 1
fi
[ -e "$producer" ] || return 0
if [ ! -d "$producer" ]; then
echo "refusing non-directory install-consumer producer" >&2
return 1
fi
device="$(stat -c '%d' -- "$producer")" || return 1
if [ "$device" != "$install_root_device" ]; then
echo "refusing install-consumer producer on another filesystem" >&2
return 1
fi
entries="$(find "$producer" -xdev -mindepth 1 -printf '%y %D %P\n' 2>&1)" || {
echo "refusing to inspect install-consumer producer" >&2
return 1
}
while IFS= read -r line || [ -n "$line" ]; do
[ -n "$line" ] || continue
type="${line%% *}"
rest="${line#* }"
device="${rest%% *}"
rel="${rest#* }"
if [ "$device" != "$install_root_device" ]; then
echo "refusing nested filesystem under install-consumer producer" >&2
return 1
fi
if [ "$type" = "l" ]; then links+=("$rel"); fi
done <<< "$entries"
validate_mount_overlap "$producer" || return 1
[ "${#links[@]}" -gt 0 ] || return 0
producer_real="$(cd -- "$producer" && pwd -P)" || return 1
for rel in "${links[@]}"; do
case "$rel" in
_deps/blake3_src-src/b3sum/LICENSE_A2| \
_deps/blake3_src-src/b3sum/LICENSE_A2LLVM| \
_deps/blake3_src-src/b3sum/LICENSE_CC0)
expected_target="../${rel##*/}"
;;
*)
echo "refusing install-consumer producer symlink escape: $rel" >&2
return 1
;;
esac
link="$producer/$rel"
target="$(readlink -- "$link")" || return 1
if [ "$target" != "$expected_target" ]; then
echo "refusing install-consumer producer symlink target: $rel -> $target" >&2
return 1
fi
resolved="$(realpath -e -- "$link")" || {
echo "refusing install-consumer producer symlink target: $rel" >&2
return 1
}
if [ "$resolved" != "$producer_real" ] && [[ "$resolved" != "$producer_real"/* ]]; then
echo "refusing install-consumer producer symlink escape: $rel" >&2
return 1
fi
if [ ! -f "$resolved" ] || [ -L "$resolved" ]; then
echo "refusing install-consumer producer symlink target: $rel" >&2
return 1
fi
done
return 0
}

cleanup_install_consumer() {
local status="$1" cleanup_status=0 path identity_file
trap - EXIT INT TERM HUP
path="${install_cleanup_root:-}"
if [ -z "$path" ]; then exit "$status"; fi
case "$path" in
"$install_check_dir"/work.??????) ;;
*)
echo "refusing to clean unexpected install-consumer artifact: $path" >&2
cleanup_status=1
path=""
;;
esac
if [ -n "$path" ]; then
if [ ! -e "$path" ] && [ ! -L "$path" ]; then
exit "$status"
fi
validate_install_parent_chain "$install_repo_root" "$install_root_device" \
"$path" "$install_check_dir" || cleanup_status=1
identity_file="$path/.identity"
if ! validate_owner_marker "$identity_file" "libuasset-install-consumer-run" \
"$install_cleanup_nonce" "$$"; then
echo "refusing to clean unowned install-consumer root: $path" >&2
cleanup_status=1
fi
if [ "$cleanup_status" -eq 0 ]; then
if ! validate_device_mount_bounds "$path" "$(basename "$path")" "$install_root_device" ||
   ! rm -r -- "$path"; then
echo "failed to clean install-consumer temporary root: $path" >&2
cleanup_status=1
fi
fi
fi
if [ "$status" -ne 0 ]; then exit "$status"; fi
exit "$cleanup_status"
}

run_install_consumer() {
if [ "$#" -ne 0 ]; then
echo "usage: build_workflows.sh verify install" >&2
return 1
fi
local root dir check_dir producer products marker work_dir prefix downstream package root_device
root="$(cd "$repo" && pwd -P)" || return 1
if [ ! -f "$root/CMakeLists.txt" ] || [ ! -f "$root/justfile" ]; then
echo "run from the libuasset repository root" >&2
return 1
fi
root_device="$(stat -c '%d' -- "$root")" || return 1
dir="$root/build/install-consumer"
check_dir="$dir/check"
producer="$check_dir/producer"
products="$producer/products"
marker="$producer/.libuasset-install-consumer-owner"
package="$root/tests/install_consumer/package"
validate_install_components "$root" "$root_device" "build/install-consumer/check" || return 1
validate_device_mount_bounds "$check_dir" "build/install-consumer/check" "$root_device" || return 1
install_repo_root="$root"
install_check_dir="$check_dir"
install_root_device="$root_device"
trap 'cleanup_install_consumer "$?"' EXIT
trap 'cleanup_install_consumer 130' INT
trap 'cleanup_install_consumer 143' TERM
trap 'cleanup_install_consumer 129' HUP
mkdir -p -- "$check_dir" || return 1
# Invocation-owned temporary root with a nonce/identity for safe cleanup.
work_dir="$(mktemp -d "$check_dir/work.XXXXXX")" || return 1
install_cleanup_root="$work_dir"
install_cleanup_nonce="${work_dir##*/}"
validate_install_parent_chain "$root" "$root_device" "$work_dir" "$check_dir" || return 1
if ! write_owner_marker "$work_dir/.identity" "libuasset-install-consumer-run" \
"$install_cleanup_nonce" "$$"; then
echo "refusing to use unowned install-consumer temporary root: $work_dir" >&2
return 1
fi
prefix="$work_dir/prefix"
downstream="$work_dir/downstream"
mkdir -p -- "$prefix" "$downstream" || return 1
validate_install_parent_chain "$root" "$root_device" "$prefix" "$check_dir" || return 1
validate_install_parent_chain "$root" "$root_device" "$downstream" "$check_dir" || return 1
validate_device_mount_bounds "$work_dir" "install-consumer temporary root" "$root_device" || return 1
# Persistent incremental producer from the current source tree, built under the
# existing just lock (never recursively invokes the build recipe). Only a
# newly created producer receives the regular ownership marker; an existing
# producer must already carry that marker. Product outputs stay inside the
# owned producer tree rather than repository bin/.
if [ -e "$producer" ] || [ -L "$producer" ]; then
validate_install_components "$root" "$root_device" "build/install-consumer/check/producer" || return 1
validate_install_components "$root" "$root_device" "build/install-consumer/check/producer/products" || return 1
validate_producer_safety "$producer" || return 1
validate_owner_marker "$marker" "libuasset-install-consumer-producer" || return 1
else
mkdir -- "$producer" || return 1
if ! write_owner_marker "$marker" "libuasset-install-consumer-producer" \
"$install_cleanup_nonce" "$$"; then
echo "failed to mark new install-consumer producer" >&2
return 1
fi
fi
case "$products" in
"$producer"/*) ;;
*) echo "refusing external install-consumer product output: $products" >&2; return 1 ;;
esac
validate_install_components "$root" "$root_device" "build/install-consumer/check/producer/products" || return 1
validate_producer_safety "$producer" || return 1
cmake -S "$root" -B "$producer" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
-DBUILD_TESTING=OFF -DLIBUASSET_BUILD_PRODUCTS=ON \
-DLIBUASSET_BUILD_CLI=OFF \
-DLIBUASSET_PRODUCT_OUTPUT_DIR="$products"
validate_producer_safety "$producer" || return 1
cmake --build "$producer"
validate_producer_safety "$producer" || return 1
cmake --install "$producer" --prefix "$prefix"
validate_producer_safety "$producer" || return 1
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
-DLIBUASSET_REPO_ROOT="$root" \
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
build) run_build "$@" ;;
build-all) run_build_all "$@" ;;
test) run_test "$@" ;;
sanitize) run_sanitize "$@" ;;
verify) run_verify "$@" ;;
build-examples) run_build_examples "$@" ;;
format) run_format "$@" ;;
clean) run_clean "$@" ;;
build-size) run_build_size "$@" ;;
*) echo "usage: build_workflows.sh <build|build-all|test|sanitize|verify|build-examples|format|clean|build-size> [arguments...]" >&2; exit 1 ;;
esac
