// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/ai_input_assets.h>

int main(void) {
    uasset_behavior_tree_fields_info tree = {0};
    uasset_blackboard_data_fields_info blackboard = {0};
    uasset_input_action_info action = {0};
    uasset_input_mapping_context_info context = {0};
    tree.struct_size = (uint32_t)sizeof(tree);
    blackboard.struct_size = (uint32_t)sizeof(blackboard);
    action.struct_size = (uint32_t)sizeof(action);
    context.struct_size = (uint32_t)sizeof(context);
    uasset_input_action_release(NULL);
    return tree.struct_size == sizeof(tree) && blackboard.struct_size == sizeof(blackboard) &&
                   action.struct_size == sizeof(action) && context.struct_size == sizeof(context)
               ? 0
               : 1;
}
