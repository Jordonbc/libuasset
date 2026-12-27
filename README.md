# libuasset

`libuasset` is a standalone library for inspecting, validating and editing
uncooked Unreal Engine `.uasset` and `.umap` packages. It exposes a versioned
C11-compatible C ABI callable from C and C++, backed by a C++23 implementation. It does not
require an Unreal Engine installation or runtime.

## Supported packages

The library reads and rewrites single, self-contained, uncooked editor `.uasset`
and `.umap` packages in little-endian (`0x9E2A83C1`) and byte-swapped
(`0xC1832A9E`) byte order. Accepted versions are legacy `-9..-1` (with the
`0x000000F7` repair), UE4 object `214..522`, UE5 object `0`/absent or
`1000..1018`, and licensee `0`. New programmatic packages target UE 5.9
(`Legacy=-9`, `UE4=522`, `UE5=1018`, `Licensee=0`); rewrites of loaded packages
preserve stored versions and layout where verifiable.

Cooked/filtered packages, split cooked segments (`.uexp`, `.ubulk`, `.uptnl`),
containers (`.pak`, `.utoc`, `.ucas`), text archives (`.utxt`, `.utxtmap`),
unversioned or zero-version packages, legacy compression, positive
data-resource offsets, UE3 and other out-of-gate layouts are classified and
rejected before modification. Conversion is out of scope.

## Capabilities

- Parse package summaries, name/import/export tables, references, metadata,
  offset tables and package trailers.
- Look up objects by canonical path, resolve package indices, and build
  package-independent hard and soft dependency snapshots.
- Read immutable property snapshots, decode typed value trees, and apply
  verified edits to supported scalar, string, name and reference properties.
- Validate structurally and semantically (including opt-in `SavedHash` checks)
  with structured diagnostics and bounded error records.
- Reserialize loaded packages with preservation checks, or create and populate
  new programmatic packages in a canonical layout.
- Use specialised reader/writer APIs through advanced headers under
  `<libuasset/advanced/<domain>/` (package, property, schema, objects,
  blueprint, world, assets, validation). Unknown payloads, codecs and native
  schemas stay opaque unless a documented API decodes them.

## Build and integrate

Requires CMake 3.25+, Ninja, a C++23 compiler, a C11 compiler, and `just`.
Dependency acquisition is handled by CMake; see [third_party/README.md](third_party/README.md).

```sh
just build          # Debug library and CLI in bin/debug/
just build-all      # also build tests
just build-examples # stage locally under build/examples/ and build Examples/
just test           # build and run normal tests
```

Consumers install to a local prefix with CMake, then use:

```cmake
find_package(libuasset CONFIG REQUIRED)
target_link_libraries(my_target PRIVATE libuasset::libuasset)
```

Include the self-contained simple header `<libuasset/libuasset.h>` for the
ordinary semantic workflow, or feature-specific headers from
`<libuasset/advanced/...>` for detailed readers and edits. See
[Docs/Integration.md](Docs/Integration.md) for package config details,
static/shared targets and standalone examples.

## C11 usage

The simple API is a complete C11-compatible workflow: open, inspect metadata,
discover objects by canonical path, read and edit properties, validate, save to
a new file and reopen. Release owned strings, snapshots, trees and package
handles as shown.

#### C11 example: discover, lookup, resolve, edit, save and reopen

```c
#include <libuasset/libuasset.h>

#include <stdio.h>
#include <string.h>

static void report(const char* what, const uasset_error* error) {
    if (error != NULL && error->code != UASSET_OK) {
        fprintf(stderr, "%s: %s (%s)\n", what, error->message, uasset_status_name(error->code));
    }
}

int main(int argc, char** argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: %s <input.uasset> <output.uasset>\n", argv[0]);
        return 2;
    }

    const char* export_path = "/Game/Example.Asset"; /* replace with your export */
    const char* property_name = "Label";             /* replace with a string property */
    const char* new_text = "EditedLabel";            /* same width or layout-preserving */
    uasset_open_options open_options;
    uasset_write_options write_options;
    uasset_error error = {0};
    uasset_package* package = NULL;
    uasset_package_metadata metadata = {0};
    uasset_string export_path_out = {0};
    uasset_property_snapshot* snapshot = NULL;
    uasset_value_tree* tree = NULL;
    uasset_property_query query = {0};
    uasset_lookup_result lookup = UASSET_LOOKUP_ABSENT;
    uint32_t export_index = 0, ordinal = 0, matches = 0;
    uint8_t found = 0;
    int result = 1;

    uasset_open_options_init(&open_options);
    uasset_write_options_init(&write_options);
    package = uasset_package_open_file(argv[1], &open_options, &error);
    if (package == NULL) {
        report("open input", &error);
        return 1;
    }

    metadata.struct_size = sizeof(metadata);
    if (uasset_package_get_metadata(package, &metadata, &error) != UASSET_OK) goto done;
    printf("package: %s (%u names, %u imports, %u exports)\n",
           metadata.package_name.data, metadata.name_count,
           metadata.import_count, metadata.export_count);
    uasset_string_release(&metadata.package_name);

    if (uasset_package_validate(package, 0, &error) != UASSET_OK) goto done;
    if (uasset_package_find_export_by_path(package, export_path, &found, &export_index,
                                           &error) != UASSET_OK) goto done;
    if (!found) {
        fprintf(stderr, "export not found: %s\n", export_path);
        goto done;
    }
    if (uasset_package_get_export_path(package, export_index, &export_path_out,
                                       &error) != UASSET_OK) goto done;
    printf("export[%u]: %s\n", (unsigned)export_index, export_path_out.data);
    uasset_string_release(&export_path_out);

    query.struct_size = sizeof(query);
    query.name = property_name;
    if (uasset_package_read_properties(package, export_index, &snapshot, &error) != UASSET_OK)
        goto done;
    if (uasset_property_snapshot_find(snapshot, &query, &lookup, &ordinal, &matches,
                                      &error) != UASSET_OK) goto done;
    if (lookup != UASSET_LOOKUP_FOUND) {
        fprintf(stderr, "property %s: %s (%u matches)\n", property_name,
                lookup == UASSET_LOOKUP_AMBIGUOUS ? "ambiguous" : "absent",
                (unsigned)matches);
        goto done;
    }

    uasset_property_edit edit = {0};
    edit.struct_size = sizeof(edit);
    edit.kind = UASSET_PROPERTY_EDIT_STRING;
    edit.text = new_text;
    if (uasset_property_snapshot_apply_edit(package, snapshot, ordinal, &edit,
                                            &error) != UASSET_OK) goto done;
    uasset_property_snapshot_release(snapshot);
    snapshot = NULL;

    if (uasset_package_validate(package, 0, &error) != UASSET_OK) goto done;
    if (uasset_package_write_file(package, argv[2], &write_options, &error) != UASSET_OK)
        goto done;
    uasset_package_release(package);
    package = NULL;

    package = uasset_package_open_file(argv[2], &open_options, &error);
    if (package == NULL) goto done;
    found = 0;
    export_index = 0;
    ordinal = 0;
    if (uasset_package_find_export_by_path(package, export_path, &found, &export_index,
                                           &error) != UASSET_OK) goto done;
    if (!found) {
        fprintf(stderr, "reopened export not found: %s\n", export_path);
        goto done;
    }
    if (uasset_package_read_properties(package, export_index, &snapshot, &error) != UASSET_OK)
        goto done;
    if (uasset_property_snapshot_find(snapshot, &query, &lookup, &ordinal, &matches,
                                      &error) != UASSET_OK) goto done;
    if (lookup != UASSET_LOOKUP_FOUND) {
        fprintf(stderr, "reopened property %s: %s (%u matches)\n", property_name,
                lookup == UASSET_LOOKUP_AMBIGUOUS ? "ambiguous" : "absent",
                (unsigned)matches);
        goto done;
    }
    if (uasset_property_snapshot_decode(package, snapshot, ordinal, &tree, &error) != UASSET_OK)
        goto done;
    uasset_string reopened = {0};
    if (uasset_value_tree_get_text(tree, 0, UASSET_VALUE_TEXT_STRING, &reopened,
                                   &error) != UASSET_OK) goto done;
    printf("reopened: %s\n", reopened.data);
    result = strcmp(reopened.data, new_text) == 0 ? 0 : 1;
    uasset_string_release(&reopened);

done:
    if (result != 0) report("workflow", &error);
    uasset_value_tree_release(tree);
    uasset_property_snapshot_release(snapshot);
    uasset_string_release(&metadata.package_name);
    uasset_string_release(&export_path_out);
    uasset_package_release(package);
    return result;
}
```

The example is compiled verbatim by the install-consumer test. Replace the
placeholder export path, property name and replacement text with values from
your package.

## Limitations and validation scope

- Only standalone uncooked editor packages are in scope; cooking, unsupported
  codecs, external package loading and Unreal Editor runtime interoperability
  are not provided.
- Unsupported layouts fail closed rather than being guessed; writes that could
  relocate unverifiable opaque bytes are refused unless explicitly opted in.
- Verification uses self-contained synthetic fixtures and known-answer format
  vectors; Unreal Editor interoperability has not been established.
- The development CLI is for manual testing; the installed C ABI is the
  supported consumer interface.

## Documentation and licence

[Getting started](Docs/GettingStarted.md) · [Building](Docs/Building.md) ·
[Integration](Docs/Integration.md) · [API conventions](Docs/APIConventions.md) ·
[Package compatibility](Docs/PackageCompatibility.md) · [Properties](Docs/Properties.md) ·
[Serialization](Docs/Serialization.md) · [Blueprints](Docs/Blueprints.md) ·
[Worlds](Docs/Worlds.md) · [Asset readers](Docs/AssetReaders.md) ·
[Validation](Docs/Validation.md) · [Examples](Examples/README.md) ·
[Implementation status](IMPLEMENTATION_STATUS.md) ·
[Public simple header](include/libuasset/libuasset.h) ·
[Advanced headers](include/libuasset/advanced/) · [License](LICENSE)

Licensed under the Mozilla Public License, Version 2.0 (MPL-2.0).
