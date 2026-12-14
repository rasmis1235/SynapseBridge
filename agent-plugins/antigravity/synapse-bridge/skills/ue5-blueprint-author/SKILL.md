---
name: ue5-blueprint-author
description: Inspect Blueprints deeply (including collapsed graphs and macros), create variables/components/nodes, add descriptive graph comments, and compile safely via SynapseBridge.
---

# UE5 Blueprint Authoring & Deep Inspection

1. Call `memory_read` to inspect current shared project context.
2. Call `blueprint_inspect` on the target Blueprint (`includeSubgraphs: true`, `includeMacros: true`) to read variables, components, pins, collapsed `UK2Node_Composite` subgraphs, and `UK2Node_MacroInstance` graphs.
3. Author changes with `blueprint_modify`, passing `addVariables`, `addComponents`, `addNodes`, `setPinDefaults`, `connectPins`, and `addComments` (grouping created node `id`s cleanly inside `UEdGraphNode_Comment` boxes).
4. Verify returned `errors == 0`, then update shared memory with `memory_write`.
