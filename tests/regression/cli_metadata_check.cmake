if(NOT DEFINED CLI OR CLI STREQUAL "")
    message(FATAL_ERROR "CLI path was not provided (pass -DCLI=<path>)")
endif()
if(NOT EXISTS "${CLI}")
    message(FATAL_ERROR "CLI executable does not exist: ${CLI}")
endif()
if(NOT DEFINED BINARY_DIR OR BINARY_DIR STREQUAL "")
    message(FATAL_ERROR "BINARY_DIR was not provided")
endif()
if(NOT DEFINED INPUT_PACKAGE OR INPUT_PACKAGE STREQUAL "")
    message(FATAL_ERROR "INPUT_PACKAGE was not provided")
endif()

get_filename_component(work_dir "${BINARY_DIR}" ABSOLUTE)
get_filename_component(INPUT_PACKAGE "${INPUT_PACKAGE}" ABSOLUTE)
set(rich_umap "${work_dir}/unit.package.golden_packages.out/metadata_rich.umap")
set(rich_uasset "${work_dir}/unit.package.golden_packages.out/metadata_rich.uasset")
set(f1_package "${INPUT_PACKAGE}")
set(truncated_package "${work_dir}/unit.package.golden_packages.out/truncated.uasset")
set(unsupported_package "${work_dir}/unit.package.golden_packages.out/unsupported_version.uasset")
set(missing_package "${work_dir}/cli_metadata_check.missing.uasset")
set(invalid_package "${work_dir}/cli_metadata_check.invalid.uasset")
set(unicode_package "${work_dir}/metadata rich ü.umap")

foreach(required_file IN ITEMS "${rich_umap}" "${rich_uasset}" "${f1_package}" "${truncated_package}" "${unsupported_package}")
    if(NOT EXISTS "${required_file}")
        message(FATAL_ERROR "Required synthetic fixture does not exist: ${required_file}")
    endif()
endforeach()

file(REMOVE "${missing_package}" "${invalid_package}" "${unicode_package}")
file(COPY_FILE "${rich_umap}" "${unicode_package}")

function(require_contains variable_name needle label)
    string(FIND "${${variable_name}}" "${needle}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR
            "Expected ${label} to contain '${needle}'\nActual output:\n${${variable_name}}")
    endif()
endfunction()

function(require_not_contains variable_name needle label)
    string(FIND "${${variable_name}}" "${needle}" position)
    if(NOT position EQUAL -1)
        message(FATAL_ERROR
            "Expected ${label} NOT to contain '${needle}'\nActual output:\n${${variable_name}}")
    endif()
endfunction()

function(run_cli expected_result out_stdout out_stderr description)
    execute_process(
        COMMAND "${CLI}" ${ARGN}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr
    )
    if(NOT result EQUAL expected_result)
        message(FATAL_ERROR
            "Expected exit code ${expected_result} for ${description}, got '${result}'\n"
            "stdout:\n${stdout}\nstderr:\n${stderr}")
    endif()
    set(${out_stdout} "${stdout}" PARENT_SCOPE)
    set(${out_stderr} "${stderr}" PARENT_SCOPE)
endfunction()

function(json_get_value json_string out_var label)
    string(JSON actual ERROR_VARIABLE json_error GET "${json_string}" ${ARGN})
    if(json_error)
        message(FATAL_ERROR
            "Invalid JSON for ${label}: ${json_error}\nOutput:\n${json_string}")
    endif()
    set(${out_var} "${actual}" PARENT_SCOPE)
endfunction()

function(require_json_equal json_string expected label)
    json_get_value("${json_string}" actual "${label}" ${ARGN})
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR
            "Expected ${label} to be '${expected}', got '${actual}'\nOutput:\n${json_string}")
    endif()
endfunction()

function(require_json_true json_string label)
    json_get_value("${json_string}" actual "${label}" ${ARGN})
    if(NOT actual)
        message(FATAL_ERROR
            "Expected ${label} to be true, got '${actual}'\nOutput:\n${json_string}")
    endif()
endfunction()

function(require_json_false json_string label)
    json_get_value("${json_string}" actual "${label}" ${ARGN})
    if(actual)
        message(FATAL_ERROR
            "Expected ${label} to be false, got '${actual}'\nOutput:\n${json_string}")
    endif()
endfunction()

# --- Direct path invocation and info equivalence -------------------------

run_cli(0 direct_out direct_err "direct rich package" "${rich_umap}")
require_contains(direct_out "Filename: metadata_rich.umap" "direct dashboard filename")
require_contains(direct_out "Path:" "direct dashboard path")
require_contains(direct_out "Package type: Map (.umap)" "direct dashboard package type")
require_contains(direct_out "Asset class: Blueprint" "direct dashboard asset class")
require_contains(direct_out "Asset summary: TestAsset (Blueprint) parent /Script/Engine.Actor"
    "direct dashboard asset summary")
require_contains(direct_out "File size: 2.11 KiB (2159 B)" "direct dashboard file size")
require_contains(direct_out "Header size: 1.98 KiB (2023 B)" "direct dashboard header size")
require_contains(direct_out "Saved engine version: 5.9.0-381232 +++UE5+Release-5.9"
    "direct dashboard saved engine version")
require_contains(direct_out "Compatible engine version: 5.8.1-360000 +++UE5+Release-5.8"
    "direct dashboard compatible engine version")
require_contains(direct_out "UE4 version: 522" "direct dashboard UE4 version")
require_contains(direct_out "UE5 version: 1018" "direct dashboard UE5 version")
require_contains(direct_out "Custom versions: 3" "direct dashboard custom version count")
require_contains(direct_out "Cooked: no" "direct dashboard cooked status")
require_contains(direct_out "Names: 24" "direct dashboard names")
require_contains(direct_out "Imports: 6" "direct dashboard imports")
require_contains(direct_out "Exports: 2" "direct dashboard exports")
require_contains(direct_out "Dependencies: 1" "direct dashboard dependencies")
require_contains(direct_out "Asset Registry: 2 tags" "direct dashboard registry tags")
require_contains(direct_out "Thumbnails: present (1)" "direct dashboard thumbnails")
require_contains(direct_out "Bulk data: absent" "direct dashboard bulk data")
require_contains(direct_out "Structural validation: OK" "direct dashboard validation")
require_contains(direct_out "Warnings: 0" "direct dashboard warnings")
require_contains(direct_out "Errors: 0" "direct dashboard errors")
require_not_contains(direct_out "375EC13C" "direct dashboard custom version listing")
require_not_contains(direct_out "AABBCCDD" "direct dashboard GUID listing")
require_not_contains(direct_out "1111111111111111111111111111111111111111"
    "direct dashboard hash listing")
require_not_contains(direct_out "TagA" "direct dashboard registry tag listing")
require_not_contains(direct_out "ValA" "direct dashboard registry tag value listing")
require_not_contains(direct_out "PKG_ContainsMap" "direct dashboard flag listing")

run_cli(0 info_out info_err "info rich package" info "${rich_umap}")
if(NOT direct_out STREQUAL info_out)
    message(FATAL_ERROR "Direct invocation and explicit info output differ for rich package")
endif()
if(NOT direct_err STREQUAL info_err)
    message(FATAL_ERROR "Direct invocation and explicit info stderr differ for rich package")
endif()

run_cli(0 uasset_direct direct_err "direct rich uasset" "${rich_uasset}")
require_contains(uasset_direct "Package type: Asset (.uasset)" "uasset package type")
run_cli(0 uasset_info info_err "info rich uasset" info "${rich_uasset}")
if(NOT uasset_direct STREQUAL uasset_info)
    message(FATAL_ERROR "Direct invocation and explicit info differ for rich uasset")
endif()

# --- Paths containing spaces and Unicode ---------------------------------

run_cli(0 unicode_direct unicode_err "direct unicode path" "${unicode_package}")
require_contains(unicode_direct "Filename: metadata rich ü.umap"
    "unicode path filename")
require_contains(unicode_direct "Path:" "unicode path display")
require_contains(unicode_direct "metadata rich ü.umap" "unicode path value")
run_cli(0 unicode_info unicode_err "info unicode path" info "${unicode_package}")
if(NOT unicode_direct STREQUAL unicode_info)
    message(FATAL_ERROR "Direct invocation and explicit info differ for unicode path")
endif()

# --- Absent optional metadata (F1 golden fixture) ------------------------

run_cli(0 f1_direct f1_err "direct f1 package" "${f1_package}")
require_contains(f1_direct "Filename: f1.uasset" "f1 dashboard filename")
require_contains(f1_direct "Asset class: not marked" "f1 dashboard asset class")
require_contains(f1_direct "Asset Registry: 0 tags" "f1 dashboard registry tags")
require_contains(f1_direct "Thumbnails: absent" "f1 dashboard thumbnails")
require_contains(f1_direct "Bulk data: absent" "f1 dashboard bulk data")
require_contains(f1_direct "Saved engine version: empty" "f1 dashboard saved engine version")
require_contains(f1_direct "Warnings: 1" "f1 dashboard warning count")
require_contains(f1_direct "Errors: 0" "f1 dashboard error count")
run_cli(0 f1_info f1_err "info f1 package" info "${f1_package}")
if(NOT f1_direct STREQUAL f1_info)
    message(FATAL_ERROR "Direct invocation and explicit info differ for f1")
endif()

# --- Verbose comprehensive output ----------------------------------------

run_cli(0 rich_verbose verbose_err "verbose rich package" "${rich_umap}" --verbose)
foreach(heading IN ITEMS
        "FILE INFORMATION" "PACKAGE INFORMATION" "VERSION INFORMATION"
        "ASSET INFORMATION" "PACKAGE STRUCTURE" "NAMES (24)" "IMPORTS (6)"
        "EXPORTS (2)" "PACKAGE METADATA" "SEARCHABLE NAMES" "GATHERABLE TEXT (1)"
        "IMPORT TYPE HIERARCHIES (1)" "OFFSET TABLE ROWS (0, nested=0)"
        "PRELOAD DEPENDENCIES (1)" "THUMBNAILS (1)" "WORLD TILE INFO"
        "PACKAGE TRAILER" "VALIDATION")
    require_contains(rich_verbose "${heading}" "verbose heading ${heading}")
endforeach()
require_contains(rich_verbose "AABBCCDD-1122-3344-5566-778899AABBCC" "verbose GUID")
require_contains(rich_verbose "1111111111111111111111111111111111111111" "verbose hash")
require_contains(rich_verbose "PKG_ContainsMap" "verbose decoded flags")
require_contains(rich_verbose "PKG_ContainsScript" "verbose decoded flags")
require_contains(rich_verbose "601D1886-AC64-4F84-AA16-D3DE0DEAC7D6" "verbose custom version key")
require_contains(rich_verbose "= 192" "verbose custom version value")
require_contains(rich_verbose "FFortniteMainBranchObjectVersion"
    "verbose registered custom version name")
require_contains(rich_verbose "Parent class: /Script/Engine.Actor" "verbose parent class")
require_contains(rich_verbose "Generated class: /Game/Test.TestAsset_C"
    "verbose generated class")
require_contains(rich_verbose "TagA = ValA" "verbose registry tag")
require_contains(rich_verbose "RootKey = RootVal" "verbose metadata root")
require_contains(rich_verbose "MetaTagKey = MetaVal" "verbose metadata object tag")
require_contains(rich_verbose "SearchableName" "verbose searchable name")
require_contains(rich_verbose "Flag = bool(yes)" "verbose gatherable metadata bool")
require_contains(rich_verbose "Name = string(\"Value\")" "verbose gatherable metadata string")
require_contains(rich_verbose "Nested = bool(no)" "verbose gatherable nested metadata")
require_contains(rich_verbose "Number = string(\"42\")" "verbose gatherable object metadata")
require_contains(rich_verbose "Info = string(\"InfoVal\")" "verbose context info metadata")
require_contains(rich_verbose "KeyMeta = bool(yes)" "verbose context key metadata")
require_contains(rich_verbose "type=TestAsset_C package=/Game/Test class=Blueprint class_package=/Script/Engine"
    "verbose import type hierarchy resource")
require_contains(rich_verbose "ImportUsedInGame words" "verbose registry bitset words")
require_contains(rich_verbose "0x0000002A" "verbose registry bitset value")
require_contains(rich_verbose "raw=2" "verbose preload dependency")
require_contains(rich_verbose "LayerA" "verbose world tile layer")
require_contains(rich_verbose "ParentTile" "verbose world tile parent")
require_contains(rich_verbose "present (version=2, entries=0)" "verbose trailer summary")
require_contains(rich_verbose "Sections (19)" "verbose sections")
require_contains(rich_verbose "offset=397" "verbose section offsets")
require_contains(rich_verbose "Serial offset: 2023" "verbose export offsets")
require_contains(rich_verbose "World tile info" "verbose world tile info")

run_cli(0 rich_verbose_info verbose_err "verbose info rich package" info "${rich_umap}" --verbose)
if(NOT rich_verbose STREQUAL rich_verbose_info)
    message(FATAL_ERROR "Direct --verbose and info --verbose output differ")
endif()

run_cli(0 f1_verbose f1_err "verbose f1 package" "${f1_package}" --verbose)
require_contains(f1_verbose "hash-mismatch" "f1 verbose diagnostic category")
require_contains(f1_verbose "saved-hash" "f1 verbose diagnostic section")
require_contains(f1_verbose "all zero" "f1 verbose diagnostic message")

# --- Complete JSON output ------------------------------------------------

run_cli(0 rich_json json_err "json rich package" "${rich_umap}" --json)
require_json_equal("${rich_json}" "metadata_rich.umap" "json file.filename" file filename)
require_json_equal("${rich_json}" "2159" "json file.size_bytes" file size_bytes)
require_json_equal("${rich_json}" "0x9E2A83C1" "json file.signature" file signature)
require_json_equal("${rich_json}" "/Game/Test" "json package.name" package name)
require_json_equal("${rich_json}" "AABBCCDD-1122-3344-5566-778899AABBCC"
    "json package.persistent_guid" package persistent_guid)
require_json_equal("${rich_json}" "1111111111111111111111111111111111111111"
    "json package.saved_hash" package saved_hash)
require_json_equal("${rich_json}" "-9" "json version.legacy_file_version"
    version legacy_file_version)
require_json_equal("${rich_json}" "522" "json version.file_version_ue4"
    version file_version_ue4)
require_json_equal("${rich_json}" "1018" "json version.file_version_ue5"
    version file_version_ue5)
require_json_equal("${rich_json}" "5" "json saved engine major"
    version saved_engine_version major)
require_json_equal("${rich_json}" "+++UE5+Release-5.9" "json saved engine branch"
    version saved_engine_version branch)
require_json_equal("${rich_json}" "8" "json compatible engine minor"
    version compatible_engine_version minor)
require_json_equal("${rich_json}" "+++UE5+Release-5.8" "json compatible engine branch"
    version compatible_engine_version branch)
require_json_equal("${rich_json}" "3" "json custom version count"
    version custom_version_count)
require_json_equal("${rich_json}" "192" "json custom version value"
    version custom_versions 2 version)
require_json_equal("${rich_json}" "FFortniteMainBranchObjectVersion"
    "json custom version registered name"
    version custom_versions 2 registered_name)
string(JSON assets_length ERROR_VARIABLE assets_error LENGTH "${rich_json}" assets)
if(assets_error OR NOT assets_length EQUAL 1)
    message(FATAL_ERROR "Expected one asset in JSON, got '${assets_length}' (${assets_error})")
endif()
require_json_equal("${rich_json}" "TestAsset" "json asset name" assets 0 asset_name)
require_json_equal("${rich_json}" "Blueprint" "json asset class" assets 0 asset_class)
require_json_equal("${rich_json}" "/Script/Engine.Blueprint" "json asset class path"
    assets 0 asset_class_path)
require_json_equal("${rich_json}" "/Game/Test.TestAsset" "json asset object path"
    assets 0 object_path)
require_json_equal("${rich_json}" "/Script/Engine.Actor" "json asset parent class"
    assets 0 parent_class)
require_json_equal("${rich_json}" "/Game/Test.TestAsset_C" "json asset generated class"
    assets 0 generated_class)
require_json_equal("${rich_json}" "1" "json registry object count"
    asset_registry object_count)
require_json_equal("${rich_json}" "2" "json registry tag count" asset_registry tag_count)
require_json_equal("${rich_json}" "TagA" "json registry tag key"
    asset_registry objects 0 tags 0 key)
require_json_equal("${rich_json}" "ValA" "json registry tag value"
    asset_registry objects 0 tags 0 value)
require_json_equal("${rich_json}" "24" "json structure name_count"
    structure name_count)
require_json_equal("${rich_json}" "6" "json structure import_count"
    structure import_count)
require_json_equal("${rich_json}" "2" "json structure export_count"
    structure export_count)
require_json_equal("${rich_json}" "1" "json structure dependency count"
    structure dependency_entry_count)
require_json_equal("${rich_json}" "2" "json structure registry tag count"
    structure asset_registry_tag_count)
require_json_equal("${rich_json}" "1" "json structure thumbnail count"
    structure thumbnail_count)
require_json_true("${rich_json}" "json structure world tile present"
    structure world_tile_present)
require_json_true("${rich_json}" "json structure trailer present"
    structure has_package_trailer)
require_json_equal("${rich_json}" "LayerA" "json world tile layer" world_tile layer_name)
require_json_equal("${rich_json}" "2" "json trailer version" trailer version)
require_json_true("${rich_json}" "json trailer present" trailer present)
require_json_equal("${rich_json}" "1" "json structure gatherable text count"
    structure gatherable_text_count)
require_json_equal("${rich_json}" "1" "json structure hierarchy count"
    structure import_type_hierarchy_count)
require_json_equal("${rich_json}" "1" "json structure preload loaded count"
    structure preload_dependency_loaded_count)
string(JSON gatherable_len ERROR_VARIABLE gatherable_error LENGTH "${rich_json}" gatherable_text)
if(gatherable_error OR NOT gatherable_len EQUAL 1)
    message(FATAL_ERROR "Expected one gatherable text entry in JSON, got '${gatherable_len}'")
endif()
require_json_equal("${rich_json}" "TestNS" "json gatherable namespace" gatherable_text 0 namespace)
require_json_equal("${rich_json}" "Hello %s" "json gatherable source"
    gatherable_text 0 source_string)
require_json_equal("${rich_json}" "4" "json gatherable source metadata count"
    gatherable_text 0 source_metadata_entry_count)
require_json_equal("${rich_json}" "object" "json gatherable source metadata type"
    gatherable_text 0 source_metadata type)
require_json_equal("${rich_json}" "List" "json gatherable nested key"
    gatherable_text 0 source_metadata entries 2 key)
require_json_equal("${rich_json}" "array" "json gatherable array type"
    gatherable_text 0 source_metadata entries 2 value type)
require_json_equal("${rich_json}" "Alpha" "json gatherable array value"
    gatherable_text 0 source_metadata entries 2 value values 0 value)
require_json_equal("${rich_json}" "Nested" "json gatherable array object key"
    gatherable_text 0 source_metadata entries 2 value values 1 entries 0 key)
require_json_false("${rich_json}" "json gatherable array object bool"
    gatherable_text 0 source_metadata entries 2 value values 1 entries 0 value value)
require_json_equal("${rich_json}" "42" "json gatherable nested object value"
    gatherable_text 0 source_metadata entries 3 value entries 0 value value)
require_json_equal("${rich_json}" "KeyA" "json gatherable context key"
    gatherable_text 0 contexts 0 key_name)
require_json_true("${rich_json}" "json gatherable context optional"
    gatherable_text 0 contexts 0 is_optional)
require_json_equal("${rich_json}" "InfoVal" "json gatherable context info metadata"
    gatherable_text 0 contexts 0 info_metadata entries 0 value value)
require_json_true("${rich_json}" "json gatherable context key metadata"
    gatherable_text 0 contexts 0 key_metadata entries 0 value value)
string(JSON hierarchy_len ERROR_VARIABLE hierarchy_error LENGTH
    "${rich_json}" import_type_hierarchies)
if(hierarchy_error OR NOT hierarchy_len EQUAL 1)
    message(FATAL_ERROR "Expected one import type hierarchy in JSON, got '${hierarchy_len}'")
endif()
require_json_equal("${rich_json}" "2" "json hierarchy package index"
    import_type_hierarchies 0 package_index)
require_json_equal("${rich_json}" "/Game/Test.TestAsset_C" "json hierarchy resolved path"
    import_type_hierarchies 0 resolved_path)
require_json_equal("${rich_json}" "TestAsset_C" "json hierarchy type name"
    import_type_hierarchies 0 super_types 0 type_name)
require_json_equal("${rich_json}" "/Game/Test" "json hierarchy package name"
    import_type_hierarchies 0 super_types 0 package_name)
require_json_equal("${rich_json}" "Blueprint" "json hierarchy class name"
    import_type_hierarchies 0 super_types 0 class_name)
require_json_equal("${rich_json}" "/Script/Engine" "json hierarchy class package"
    import_type_hierarchies 0 super_types 0 class_package_name)
require_json_equal("${rich_json}" "0" "json offset table row count"
    offset_table row_count)
require_json_equal("${rich_json}" "0" "json offset table nested count"
    offset_table nested_offset_count)
string(JSON preload_len ERROR_VARIABLE preload_error LENGTH "${rich_json}" preload_dependencies)
if(preload_error OR NOT preload_len EQUAL 1)
    message(FATAL_ERROR "Expected one preload dependency in JSON, got '${preload_len}'")
endif()
require_json_equal("${rich_json}" "2" "json preload dependency"
    preload_dependencies 0)
require_json_equal("${rich_json}" "42" "json registry import words"
    asset_registry dependency import_used_in_game_words 0)
require_json_equal("${rich_json}" "1" "json registry soft package words"
    asset_registry dependency soft_package_used_in_game_words 0)
require_json_equal("${rich_json}" "ok" "json validation status" validation status)
require_json_true("${rich_json}" "json validation ok" validation ok)
require_json_equal("${rich_json}" "0" "json validation warning_count"
    validation warning_count)
require_json_equal("${rich_json}" "0" "json validation error_count" validation error_count)
require_json_equal("${rich_json}" "24" "json old flat name_count" name_count)
require_json_equal("${rich_json}" "6" "json old flat import_count" import_count)
require_json_equal("${rich_json}" "2" "json old flat export_count" export_count)
require_json_true("${rich_json}" "json old flat has_saved_hash" has_saved_hash)
string(JSON imports_len ERROR_VARIABLE imports_error LENGTH "${rich_json}" imports)
if(imports_error OR NOT imports_len EQUAL 6)
    message(FATAL_ERROR "Expected six imports in JSON, got '${imports_len}'")
endif()
string(JSON exports_len ERROR_VARIABLE exports_error LENGTH "${rich_json}" exports)
if(exports_error OR NOT exports_len EQUAL 2)
    message(FATAL_ERROR "Expected two exports in JSON, got '${exports_len}'")
endif()
string(JSON sections_len ERROR_VARIABLE sections_error LENGTH "${rich_json}" structure sections)
if(sections_error OR NOT sections_len EQUAL 19)
    message(FATAL_ERROR "Expected nineteen sections in JSON, got '${sections_len}'")
endif()

run_cli(0 rich_json_info json_err "json info rich package" info "${rich_umap}" --json)
if(NOT rich_json STREQUAL rich_json_info)
    message(FATAL_ERROR "Direct --json and info --json output differ")
endif()

run_cli(0 f1_json f1_err "json f1 package" "${f1_package}" --json)
require_json_equal("${f1_json}" "-9" "json f1 legacy version" legacy_file_version)
require_json_equal("${f1_json}" "6" "json f1 name_count" name_count)
require_json_equal("${f1_json}" "2" "json f1 import_count" import_count)
require_json_equal("${f1_json}" "1" "json f1 export_count" export_count)
require_json_equal("${f1_json}" "1" "json f1 warning count" validation warning_count)
require_json_equal("${f1_json}" "0" "json f1 error count" validation error_count)
require_json_equal("${f1_json}" "hash-mismatch"
    "json f1 diagnostic category" validation diagnostics 0 category)

# --- Missing, invalid, truncated and unsupported inputs ------------------

run_cli(1 missing_out missing_err "direct missing package" "${missing_package}")
require_contains(missing_err "error [" "missing package diagnostic")
require_contains(missing_err "io-error" "missing package category")

file(WRITE "${invalid_package}" "not a package")
run_cli(1 invalid_out invalid_err "direct invalid package" "${invalid_package}")
require_contains(invalid_err "error [" "invalid package diagnostic")
require_contains(invalid_err "malformed-structure" "invalid package category")

run_cli(1 truncated_out truncated_err "direct truncated package" "${truncated_package}")
require_contains(truncated_err "error [" "truncated package diagnostic")
require_contains(truncated_err "malformed-structure" "truncated package category")

run_cli(1 unsupported_out unsupported_err "direct unsupported package"
    "${unsupported_package}")
require_contains(unsupported_err "error [" "unsupported package diagnostic")
require_contains(unsupported_err "unsupported-version" "unsupported package category")

run_cli(1 missing_info_out missing_info_err "info missing package" info "${missing_package}")
require_contains(missing_info_err "error [" "info missing package diagnostic")
run_cli(1 invalid_info_out invalid_info_err "info invalid package" info "${invalid_package}")
require_contains(invalid_info_err "malformed-structure" "info invalid package category")

# --- Existing command compatibility --------------------------------------

run_cli(0 validate_out validate_err "validate rich package" validate "${rich_umap}")
require_contains(validate_out "validation: ok" "validate rich package")
run_cli(0 deps_out deps_err "dependencies rich package" dependencies --json "${rich_umap}")
require_contains(deps_out "\"export\":0" "dependencies JSON")

file(REMOVE "${missing_package}" "${invalid_package}" "${unicode_package}")
