// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_BLUEPRINT_H
#define LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_BLUEPRINT_H

#include <array>

#include "public_export_manifest_types.h"

namespace public_export_manifest::blueprint_family {

/** Blueprint-family exports physically invoked under injected allocation failure. */
inline constexpr std::array<ExportClassification, 73> GSweptExports{{
    ExportClassification{"uasset_blueprint_classify_graph_node_export",
                         "classifies a graph/node export class with owned class path under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_classify_graph_node_class",
                         "classifies a graph/node class reference with owned class path under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_decode_user_pin_infos",
                         "decodes FUserPinInfo entries with owned names and pin types under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_encode_user_pin_infos",
                         "encodes FUserPinInfo entries into allocated bytes under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_user_pin_list_get",
                         "copies one FUserPinInfo with owned strings and pin type under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_encode_dynamic_cast_payload",
                         "allocates the DynamicCast PureState byte output under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_encode_dynamic_cast_payload_form",
                         "allocates the DynamicCast enum or legacy bool payload output under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_decode_node_native",
                         "decodes node Pins, class payload and opaque tail under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_decode_graph_reconstruction",
                         "decodes Blueprint graph role arrays and semantic graphs under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_encode_graph_reflected_payload",
                         "encodes reflected Blueprint graph role payloads through allocated "
                         "buffers under allocation failure"},
    ExportClassification{"uasset_blueprint_graph_reconstruction_get_info",
                         "copies reconstruction summary with owned class path under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_graph_reconstruction_get_ref",
                         "copies reconstruction role entry with owned class path under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_graph_reconstruction_get_graph",
                         "copies reconstruction graph metadata with owned class path under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_graph_get_class_info",
                         "copies graph classification class path string under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_node_native_get_info",
                         "copies node native summary with owned class path under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_node_native_get_user_pin",
                         "copies one native node user pin with owned strings under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_encode_node_payload",
                         "encodes a full node payload through allocated buffers under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_graph_network_get_pin_detail",
                         "copies full decoded pin detail with owned strings and lists under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_graph_network_get_node_class",
                         "copies node classification with owned class path string under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_decode_editor_tags",
                         "decodes FEditorTags bytes into an allocated snapshot under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_decode_sparse_class_data_from_native_schema",
                         "builds native schema fields and decodes sparse class data under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_decode_sparse_class_data_from_schema",
                         "builds schema fields and decodes sparse class data under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_encode_editor_tags",
                         "encodes FEditorTags entries into allocated output bytes under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_encode_sparse_class_data_from_native_schema",
                         "builds native schema fields and encodes sparse class data under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_encode_sparse_class_data_from_schema",
                         "builds schema fields and encodes sparse class data under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_encode_sparse_class_data_tail",
                         "encodes a sparse class data tail into allocated output bytes under "
                         "allocation failure"},
    ExportClassification{"uasset_animation_blueprint_get_target_skeleton",
                         "copies target-skeleton path text and decodes optional fields under "
                         "allocation failure"},
    ExportClassification{"uasset_animation_blueprint_read",
                         "decodes an animation Blueprint export and fills summary fields under "
                         "allocation failure"},
    ExportClassification{"uasset_animation_blueprint_read_auto",
                         "resolves package Blueprint format and decodes an animation Blueprint "
                         "export under allocation failure"},
    ExportClassification{"uasset_blueprint_decode_graph",
                         "allocates graph snapshot storage and decodes reflected tags under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_decode_graph_auto",
                         "resolves package Blueprint format and allocates a graph snapshot "
                         "under allocation failure"},
    ExportClassification{"uasset_blueprint_decode_graph_network",
                         "decodes a semantic graph network snapshot with nodes, pins and links "
                         "under allocation failure"},
    ExportClassification{"uasset_blueprint_decode_node_pins_auto_package",
                         "resolves package Blueprint format and decodes a node Pins array under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_decode_object_auto",
                         "resolves package Blueprint format and allocates a Blueprint object "
                         "snapshot under allocation failure"},
    ExportClassification{"uasset_blueprint_decode_node_pins_auto",
                         "locates and decodes a node Pins array into an owned pin list under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_decode_node_pins_explicit",
                         "decodes an explicit node Pins array into an owned pin list under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_decode_object",
                         "allocates Blueprint object storage and decodes variables, maps and "
                         "collections under allocation failure"},
    ExportClassification{"uasset_blueprint_decode_pin",
                         "allocates decoded pin text and nested pin fields under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_decode_pin_array",
                         "allocates a pin list and per-pin decoded fields under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_decode_pin_ref_array",
                         "allocates a pin reference list under allocation failure"},
    ExportClassification{"uasset_blueprint_decode_pin_type",
                         "allocates decoded pin type text under allocation failure"},
    ExportClassification{"uasset_blueprint_decode_variable",
                         "allocates variable snapshot storage and nested variable fields under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_graph_get_info",
                         "materializes reflected reference array children while counting nodes "
                         "and subgraphs under allocation failure"},
    ExportClassification{"uasset_blueprint_graph_network_get_pin",
                         "stages owned pin string copies through the shared C string helper "
                         "under allocation failure"},
    ExportClassification{"uasset_blueprint_graph_get_string",
                         "copies graph or node string field into an owned string under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_graph_ref_array_count",
                         "materializes reflected reference array entries before counting them "
                         "under allocation failure"},
    ExportClassification{"uasset_blueprint_graph_ref_array_get",
                         "materializes reflected reference array entries before indexing them "
                         "under allocation failure"},
    ExportClassification{"uasset_blueprint_object_field_array_count",
                         "materializes reflected array entries before counting them under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_object_get_name_int_map_entry",
                         "resolves a name-key map entry key into an owned string under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_object_get_string",
                         "copies a scalar string, name or enum-text field into an owned string "
                         "under allocation failure"},
    ExportClassification{"uasset_blueprint_object_get_text_collection_entry",
                         "resolves a text collection entry into an owned string under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_object_get_variable",
                         "copies a stored variable into an owned variable snapshot under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_object_name_int_map_count",
                         "materializes reflected map entries before counting them under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_object_ref_array_count",
                         "materializes reflected reference array entries before counting them "
                         "under allocation failure"},
    ExportClassification{"uasset_blueprint_object_ref_array_get",
                         "materializes reflected reference array entries before indexing them "
                         "under allocation failure"},
    ExportClassification{"uasset_blueprint_object_text_collection_count",
                         "collects active text entries into storage before counting them under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_pin_text_materialize",
                         "materializes pin FText fields into owned strings under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_validate_package_graphs",
                         "decodes supported exports, checks identities and allocates a validation "
                         "report under allocation failure"},
    ExportClassification{"uasset_blueprint_encode_pin",
                         "encodes a UEdGraphPin body into allocated bytes under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_encode_pin_array",
                         "encodes an optimized pin array into allocated bytes under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_encode_pin_ref",
                         "encodes a pin reference into allocated bytes under allocation failure"},
    ExportClassification{"uasset_blueprint_encode_pin_ref_array",
                         "encodes a pin reference array into allocated bytes under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_encode_pin_type",
                         "encodes a pin type into allocated bytes under allocation failure"},
    ExportClassification{"uasset_blueprint_encode_terminal_type",
                         "encodes a terminal type into allocated bytes under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_encode_graph_payload",
                         "composes a reflected Blueprint graph payload under allocation failure"},
    ExportClassification{"uasset_blueprint_rebuild_graph_payload",
                         "rebuilds a Blueprint graph payload through allocated buffers under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_pin_array_edit_links",
                         "decodes, edits and re-encodes Blueprint pin arrays under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_encode_native_object_payload",
                         "encodes native object payloads through allocated buffers under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_encode_variable_description",
                         "encodes a Blueprint variable description payload under allocation "
                         "failure"},
    ExportClassification{"uasset_blueprint_decode_kismet_opcodes",
                         "validates arguments and reports unsupported bytecode decoding under "
                         "allocation failure"},
    ExportClassification{"uasset_blueprint_regenerate_kismet_bytecode",
                         "validates export index and reports unsupported bytecode generation "
                         "under allocation failure"},
    ExportClassification{"uasset_blueprint_decode_bgc_sparse_class_data",
                         "validates export index and reports unsupported sparse-data decoding "
                         "under allocation failure"},
    ExportClassification{"uasset_blueprint_encode_bgc_sparse_class_data",
                         "validates export index and reports unsupported sparse-data encoding "
                         "under allocation failure"},
}};

/** Blueprint-family allocation-free suffix/prefix rules. */
inline constexpr std::array<ExportRule, 0> GAllocationFreeRules{};

/** Blueprint-family exact-name allocation-free exemptions. */
inline constexpr std::array<ExportClassification, 66> GExactAllocationFreeExports{{
    ExportClassification{"uasset_blueprint_node_payload_kind_for_class_path",
                         "maps a class path constant to a payload kind without allocating"},
    ExportClassification{"uasset_blueprint_user_pin_list_count",
                         "returns a stored count without allocating"},
    ExportClassification{"uasset_blueprint_user_pin_info_release",
                         "releases owned string and pin type buffers and zeroes caller storage"},
    ExportClassification{"uasset_blueprint_user_pin_list_release",
                         "releases an owned user pin list without allocating"},
    ExportClassification{"uasset_blueprint_decode_dynamic_cast_payload",
                         "reads one Fixed PureState byte into caller storage without allocating"},
    ExportClassification{"uasset_blueprint_decode_dynamic_cast_payload_form",
                         "reads an enum byte or legacy bool into caller storage without "
                         "allocating"},
    ExportClassification{"uasset_blueprint_node_native_pin_count",
                         "returns the decoded pin count without allocating"},
    ExportClassification{"uasset_blueprint_node_native_get_pin",
                         "returns a borrowed pin pointer without allocating"},
    ExportClassification{"uasset_blueprint_node_native_user_pin_count",
                         "returns the decoded user pin count without allocating"},
    ExportClassification{"uasset_blueprint_node_native_get_opaque_tail",
                         "returns a borrowed opaque tail span without allocating"},
    ExportClassification{"uasset_blueprint_graph_network_get_node_ref",
                         "reads one raw Nodes package reference without allocating"},
    ExportClassification{"uasset_blueprint_graph_network_get_reflected_info",
                         "copies cached graph reflected summary fields without allocating"},
    ExportClassification{"uasset_blueprint_graph_network_get_subgraph_ref",
                         "reads one raw SubGraphs package reference without allocating"},
    ExportClassification{"uasset_blueprint_graph_reconstruction_get_role",
                         "counts stored role entries into caller storage without allocating"},
    ExportClassification{"uasset_blueprint_graph_reconstruction_info_release",
                         "releases owned class path strings and zeroes caller storage"},
    ExportClassification{"uasset_blueprint_graph_ref_info_release",
                         "releases owned class path strings and zeroes caller storage"},
    ExportClassification{"uasset_blueprint_graph_reconstruction_graph_info_release",
                         "releases owned class path strings and zeroes caller storage"},
    ExportClassification{"uasset_blueprint_graph_reconstruction_release",
                         "releases an owned graph reconstruction snapshot without allocating"},
    ExportClassification{"uasset_blueprint_node_native_release",
                         "releases an owned node native snapshot without allocating"},
    ExportClassification{"uasset_blueprint_graph_network_get_pin_sub_link",
                         "copies one cached SubPins link record without allocating"},
    ExportClassification{"uasset_blueprint_graph_network_get_pin_parent_link",
                         "copies one cached ParentPin link record without allocating"},
    ExportClassification{"uasset_blueprint_graph_network_get_pin_reference_pass_through_link",
                         "copies one cached pass-through link record without allocating"},
    ExportClassification{"uasset_blueprint_editor_tags_get_entry",
                         "copies stored editor tag strings through the C string helper; no C++ "
                         "allocation point"},
    ExportClassification{"uasset_animation_blueprint_get_info",
                         "copies cached object and animation summary fields into caller storage"},
    ExportClassification{"uasset_blueprint_decode_pin_ref",
                         "reads a fixed pin reference header into caller storage without "
                         "allocating"},
    ExportClassification{"uasset_blueprint_graph_get_class_path",
                         "copies stored graph class path through the C string helper; no C++ "
                         "allocation point"},
    ExportClassification{"uasset_blueprint_graph_network_get_info",
                         "counts decoded node, pin and link state without allocating"},
    ExportClassification{"uasset_blueprint_graph_network_get_node",
                         "copies cached node entry fields without allocating"},
    ExportClassification{"uasset_blueprint_graph_network_get_pin_link",
                         "copies one cached link record without allocating"},
    ExportClassification{"uasset_blueprint_graph_pin_info_release",
                         "releases owned string buffers and zeroes caller storage"},
    ExportClassification{"uasset_blueprint_graph_network_release",
                         "releases an owned graph network snapshot without allocating"},
    ExportClassification{"uasset_blueprint_graph_get_raw_stream",
                         "returns a borrowed raw stream span without allocating"},
    ExportClassification{"uasset_blueprint_graph_get_tag",
                         "copies tag metadata and strings through the C string helper; no C++ "
                         "allocation point"},
    ExportClassification{"uasset_blueprint_graph_get_tag_raw",
                         "returns a borrowed raw tag span without allocating"},
    ExportClassification{"uasset_blueprint_graph_get_trailing_bytes",
                         "returns a borrowed trailing byte span without allocating"},
    ExportClassification{"uasset_blueprint_graph_validation_get_diagnostic",
                         "copies a cached diagnostic record without allocating"},
    ExportClassification{"uasset_blueprint_graph_validation_get_summary",
                         "copies cached scalar validation counters into caller storage"},
    ExportClassification{"uasset_blueprint_object_find_guid_by_name",
                         "compares stored map name text and copies scalar GUID bytes without "
                         "allocating"},
    ExportClassification{"uasset_blueprint_object_find_name_by_guid",
                         "copies a matched property name through the C string helper; no C++ "
                         "allocation point"},
    ExportClassification{"uasset_blueprint_object_get_anim_group",
                         "copies stored animation group name through the C string helper; no C++ "
                         "allocation point"},
    ExportClassification{"uasset_blueprint_object_get_bool",
                         "reads a decoded boolean value into caller storage without allocating"},
    ExportClassification{"uasset_blueprint_object_get_class_path",
                         "copies stored object class path through the C string helper; no C++ "
                         "allocation point"},
    ExportClassification{"uasset_blueprint_object_get_display_name",
                         "copies stored display-name strings through the C string helper; no C++ "
                         "allocation point"},
    ExportClassification{"uasset_blueprint_object_get_guid",
                         "reads a decoded GUID into caller storage without allocating"},
    ExportClassification{"uasset_blueprint_object_get_guid_map_entry",
                         "copies a stored GUID map entry name through the C string helper; no C++ "
                         "allocation point"},
    ExportClassification{"uasset_blueprint_object_get_i64",
                         "reads a decoded signed integer into caller storage without allocating"},
    ExportClassification{"uasset_blueprint_object_get_info",
                         "copies cached object summary fields into caller storage"},
    ExportClassification{"uasset_blueprint_object_get_property_id",
                         "copies a stored property-id entry name through the C string helper; no "
                         "C++ allocation point"},
    ExportClassification{"uasset_blueprint_object_get_ref",
                         "reads a decoded package reference into caller storage without "
                         "allocating"},
    ExportClassification{"uasset_blueprint_object_get_sparse_class_data_bytes",
                         "returns a borrowed sparse class data span without allocating"},
    ExportClassification{"uasset_blueprint_object_get_tag",
                         "copies tag metadata and strings through the C string helper; no C++ "
                         "allocation point"},
    ExportClassification{"uasset_blueprint_object_get_tag_raw",
                         "returns a borrowed raw tag span without allocating"},
    ExportClassification{"uasset_blueprint_object_get_trailing_bytes",
                         "returns a borrowed trailing byte span without allocating"},
    ExportClassification{"uasset_blueprint_object_get_u64",
                         "reads a decoded unsigned integer into caller storage without allocating"},
    ExportClassification{"uasset_blueprint_object_get_u8",
                         "reads a decoded byte value into caller storage without allocating"},
    ExportClassification{"uasset_blueprint_object_get_user_struct_data_value",
                         "returns a borrowed user-struct data span without allocating"},
    ExportClassification{"uasset_blueprint_object_validate_property_guids",
                         "compares stored name and GUID fields and fills counters without "
                         "allocating"},
    ExportClassification{"uasset_blueprint_pin_list_get",
                         "returns a borrowed pin pointer without allocating"},
    ExportClassification{"uasset_blueprint_pin_ref_list_get",
                         "reads a fixed pin reference record into caller storage without "
                         "allocating"},
    ExportClassification{"uasset_blueprint_variable_get_info",
                         "copies cached variable summary fields into caller storage"},
    ExportClassification{"uasset_blueprint_variable_get_metadata",
                         "copies stored metadata key and value through the C string helper; no "
                         "C++ allocation point"},
    ExportClassification{"uasset_blueprint_variable_get_pin_type",
                         "copies stored pin type strings through the C string helper; no C++ "
                         "allocation point"},
    ExportClassification{"uasset_blueprint_variable_get_raw",
                         "returns a borrowed raw nested stream span without allocating"},
    ExportClassification{"uasset_blueprint_variable_get_string",
                         "copies a stored variable string through the C string helper; no C++ "
                         "allocation point"},
    ExportClassification{"uasset_decode_context_to_blueprint_format",
                         "copies format fields and formats the missing-stream error on the stack "
                         "without allocating"},
    ExportClassification{"uasset_package_blueprint_format",
                         "resolves package decode context and format with a stack-formatted "
                         "missing-stream error without allocating"},
}};

} // namespace public_export_manifest::blueprint_family

#endif // LIBUASSET_TESTS_SUPPORT_PUBLIC_EXPORT_MANIFEST_BLUEPRINT_H
