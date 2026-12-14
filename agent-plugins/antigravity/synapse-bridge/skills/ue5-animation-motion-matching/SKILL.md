---
name: ue5-animation-motion-matching
description: Create Animation Blueprints, AnimGraph State Machines, transitions, and Motion Matching PoseSearchSchema / PoseSearchDatabase pipelines via SynapseBridge.
---

# UE5 Animation Graph & Motion Matching Workflow

1. Call `asset_search` (`classFilter: Skeleton` or `AnimSequence`) and `mesh_inspect_skeletal` to confirm skeleton bones, sockets, and available animations.
2. Create or inspect the target `AnimBlueprint` using `anim_create_blueprint` / `anim_inspect`.
3. For State Machine workflows, call `anim_add_state_machine` with named `states`, `animationPath` bindings, and `transitions` (`crossfadeDuration`), adding a clear comment box.
4. For Motion Matching (`PoseSearch` plugin enabled), call `anim_setup_motion_matching` to create/populate `UPoseSearchSchema` and `UPoseSearchDatabase` and wire `AnimGraphNode_MotionMatching` + `AnimGraphNode_PoseSearchHistoryCollector` into `AnimGraph`.
5. Record created Animation assets in `memory_write`.
