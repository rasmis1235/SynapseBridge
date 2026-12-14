---
name: ue5-map-and-mesh-audit
description: Inspect Unreal Engine World/Map actors, World Partition streaming state, StaticMesh Nanite/LOD/collision settings, and SkeletalMesh bones/sockets/materials via SynapseBridge.
---

# UE5 Map, StaticMesh & SkeletalMesh Audit Workflow

1. Call `world_inspect` (`classFilter`, `labelFilter`, `tagFilter`) to review level actors, transforms, components, lights, and streaming levels.
2. Spawn, move, tag, or clean up level actors safely using `world_spawn_actor`, `world_edit_actor`, and `world_delete_actor` (every edit is wrapped in an Editor undo transaction).
3. Inspect and adjust geometry budgets with `mesh_inspect_static` / `mesh_edit_static` (Nanite, LightMapResolution, CollisionTraceFlag, materials) and `mesh_inspect_skeletal` / `mesh_edit_skeletal` (PhysicsAsset, sockets, materials).
4. For any other reflected `UObject` / `UDataAsset` property, use `asset_get_properties` and `asset_set_property`.
