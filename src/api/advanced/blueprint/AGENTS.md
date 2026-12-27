# src/api/advanced/blueprint

Advanced C ABI adapters for Blueprint, Kismet, graph, pin, variable, and
Blueprint object APIs.

## Boundaries

- Perform C argument validation and struct/handle conversion, then call private
  `blueprint/` functions; do not duplicate pin, graph, or Kismet wire logic here.
- Keep shared Blueprint adapter conversion helpers private in this directory
  with `c_api_blueprint_*` names and headers beside their implementations.
- Respect package/domain validity and ownership rules when converting arrays,
  text, GUIDs, and object references; never expose private types in the ABI.
- Ensure graph mutations are routed through the domain's transactional edit path
  and map failures through `src/api/common/`.
