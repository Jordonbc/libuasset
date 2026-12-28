// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_external_actor.h>

int main(void) {
    uasset_external_actor_inspection_info info = {0};
    uasset_external_actor_candidate_info candidate = {0};
    uasset_external_actor_inspection* inspection = NULL;
    uasset_error error = {0};
    info.struct_size = (uint32_t)sizeof(info);
    candidate.struct_size = (uint32_t)sizeof(candidate);
    info.package_state = (uint32_t)UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED;
    info.descriptor_state = (uint32_t)UASSET_EXTERNAL_ACTOR_DESCRIPTOR_ABSENT;
    info.actor_guid_agreement = (uint32_t)UASSET_EXTERNAL_ACTOR_GUID_ABSENT;
    info.level_association = (uint32_t)UASSET_EXTERNAL_ACTOR_LEVEL_ASSOCIATION_NOT_STORED;
    const uasset_status status =
        uasset_package_inspect_external_actor_package(NULL, NULL, NULL, &inspection, &error);
    uasset_external_actor_inspection_release(NULL);
    uasset_string package_name = {NULL, 0U};
    const uasset_status get_status =
        uasset_external_actor_inspection_get_package_name(NULL, &package_name, NULL);
    const uint32_t count = uasset_external_actor_inspection_unresolved_candidate_count(NULL);
    const uasset_status info_status = uasset_external_actor_inspection_get_info(NULL, &info, NULL);
    const uasset_status candidate_status =
        uasset_external_actor_inspection_get_unresolved_candidate(NULL, 0U, &candidate, NULL);
    const uasset_status identity_status =
        uasset_external_actor_inspection_get_actor_identity(NULL, NULL, NULL, NULL, NULL);
    const uasset_status evidence_status =
        uasset_external_actor_inspection_get_class_evidence(NULL, NULL, NULL, NULL, NULL);
    const uasset_status label_status =
        uasset_external_actor_inspection_get_actor_label(NULL, NULL, NULL);
    const uasset_status descriptor_status =
        uasset_external_actor_inspection_get_descriptor(NULL, NULL, NULL);
    const uasset_status fields_status =
        uasset_external_actor_inspection_get_actor_fields(NULL, NULL, NULL);
    return info_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   candidate_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   identity_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   evidence_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   label_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   descriptor_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   fields_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   status == UASSET_ERROR_INVALID_ARGUMENT &&
                   get_status == UASSET_ERROR_INVALID_ARGUMENT && count == 0U &&
                   inspection == NULL && info.struct_size == sizeof(info) &&
                   sizeof(uasset_external_actor_inspection_info) == 112U &&
                   candidate.struct_size == sizeof(candidate) &&
                   UASSET_EXTERNAL_ACTOR_PACKAGE_CONTRADICTORY !=
                       UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_OBJECT_PACKAGE &&
                   UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED !=
                       UASSET_EXTERNAL_ACTOR_DESCRIPTOR_UNAVAILABLE &&
                   UASSET_EXTERNAL_ACTOR_GUID_CONFLICT != UASSET_EXTERNAL_ACTOR_GUID_BOTH_AGREE
               ? 0
               : 1;
}
