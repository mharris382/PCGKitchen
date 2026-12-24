# Builder Assembly V1

Implementation brief for PCGKitchen on UE 5.8 · Draft for Opus

## What an artist should be able to do

Give a sword a crossguard, add a mirrored pair of skull ornaments, cut recesses and swap the gems. Turn an engraving off, reorder the cuts and replace the main graph without losing the layer settings. Reuse the same skull graph on a staff. A designer should be able to do all of that from the owning tool's Details panel.

The authoring tool supplies **where** a part belongs. A graph or graph instance supplies **what** it looks like. An assembly describes how to combine parts and who decides their appearance. A marker can place any compatible assembly.

**Finish V1 with working, reusable subgraphs, the C++ types, the editor customization, the Set Material upgrade and a tested example.** Keep the evaluator in PCG. Use C++ for reflected settings, editor UI, Set Material and narrowly scoped integration fixes if demonstrated necessary. No dedicated component, native assembly executor, custom scheduler or new cache in V1.

## 1. Scope and starting points

Work in the development plugin `Plugins/PCGUtils` (PCGKitchen). Its sibling `Plugins/PCGUtilsTests` hosts automation. The example project's plugin is a separate copy. Verify which binaries are actually loaded before claiming an editor test. Follow the project and plugin AGENTS files, module guidance, and the local settings and input shorthand conventions.

| Inspect first | Reason |
|---|---|
| `Source/PCGKitchen/Public/OverrideGraphs.h` and `Source/PCGKitchenEditor/Private/Customizations/PCGOverrideGraphCustomization.cpp` | Existing graph picker, handles and enable semantics. Reuse helpers where compatible. Avoid changing existing override graph behavior globally. |
| `Content/PCG/OverrideGraphs/ApplyPathProcessors.uasset` | Working graph interface dispatch through PCG loops. Inspect the actual pins, extraction and override wiring in the editor. |
| `Docs/PCGUtilsDynMesh/BuilderRefitting.md`, `BuilderAuthoring.md` and `PCGDynMeshRealizeBuilders.cpp` | Partial refit, fitting at placement, output modes and metadata precedence. |
| `Docs/PCGUtilsInputShorthands.md`, `Docs/Settings Panel Conventions.md` | Migration, pin labels and Details layout. |
| `PCGMaterial.h/.cpp`, `PCGDynMeshMaterialSelectionFactory.cpp`, `PCGGeometryCollectionSetMaterials.cpp`, `PCGDynMeshConstantPainter.cpp` | Existing selection behavior, material shorthand, asset handling and per-target attribute reads. |

First build a small vertical slice. Extract one named assembly with two layers from an actor. Dispatch a graph and a graph instance, skip a disabled layer and realize the result onto two differently sized markers. Verify layer order, object paths and metadata in PCG's inspector before expanding the UI. If nested extraction needs separate property paths, expose them in the adapter graph and keep the public assembly intact. Record the actual working attribute names, data types and pin names. Avoid assuming one recursive property read flattens every nested array.

## 2. Reflected data contract

Use exported `BlueprintType` USTRUCTs with `EditAnywhere, BlueprintReadWrite` fields and actionable tooltips. Suggested names below follow local conventions. Place runtime types in the lowest suitable module with the required dependencies. Check Build.cs before introducing references to Painter or editor modules. Prefer a graph interface for a painter recipe to avoid a circular dependency. Keep Slate and PropertyEditor entirely in PCGKitchenEditor.

| Type | Fields and defaults |
|---|---|
| `FPCGUtilsBuilderAssembly` | `bEnabled = true`, `Main` entry, ordered `TArray<FPCGUtilsBuilderLayer> Layers` (empty). |
| `FPCGUtilsBuilderEntry` | `bEnabled = true`, `TObjectPtr<UPCGGraphInterface> Graph` (null), fitting, transform, material and paint override groups. Accept PCG graphs and graph instances. |
| `FPCGUtilsBuilderLayer` | One entry plus `Operation = Separate` and `FitTarget = Marker`. Use the entry's enable flag as the layer checkbox. Avoid two toggles for one layer. |
| Optional groups | Each has its own enable flag, initially off. Switching off preserves authored values and bypasses that group's work. Use existing types and enums where they have the right meaning. |

**One named assembly per exposed part.** Examples are Hilt, Pommel, Guard, GuardDetail and Blade. The layers inside each part form the ordered array. Do not require an array of top-level assemblies, positional matching of marker datasets, a graph per combination or manual layer names. A tool can map a differently named property to a marker explicitly. Dynamic property lookup by marker name is optional and must be verified before relying on it.

### Per-entry overrides

- **Fitting** uses Refit Builder semantics. Allow independent overrides for scale-to-fit, justification, minimum padding and maximum padding. Preserve untouched fields, including orientation and authored local transforms. Enabling the group alone must not reset fitting. Keep the existing fitting rules for flat axes.
- **Transform** defaults to identity. Define it as an extra local adjustment after fitting, around the fitted part's pivot, in the target frame. Translation uses Unreal units and rotates with the marker. Preserve the authored local transform. Do not silently refit away the adjustment. Verify on a rotated, mirrored GuardDetail.
- **Material** supports Assign, Assign If Unassigned, Fill Empty Slots and Write Attribute. Disabled means inherit. Write Attribute stores a material soft object path under an editable dataset attribute (suggested `Material`) and leaves the material list alone.
- **Paint** supports Apply Painter and Write Attribute. Apply Painter uses an injected graph producing the existing Painter data and the existing vertex paint operation. Write Attribute publishes a typed scalar or color with an editable name (suggested `SurfaceID` or `Tint`) without repainting. A disabled group leaves existing vertex colors and attributes unchanged. Hide irrelevant controls per mode.
- Expose every named PCG attribute contract as an editable name or selector using existing conventions. Document type, domain, meaning and whether it is required in the active mode. Keep optional overrides opt-in. Reject invalid enabled configurations with the exact part, layer index, property, offending value and expected contract.

## 3. PCG execution and fitting

Build reusable **Resolve Builder** and **Assemble Builders** PCG subgraphs under the plugin's override graph content. Use readable named pins, a short graph description, purposeful comments and a left-to-right layout. Keep example-project references out of distributed plugin content.

**Resolve Builder** accepts one enabled entry, dispatches its graph interface using the existing path processor pattern, validates the Builder output and applies requested per-entry preparation. The minimal graph contract is one designated Builder output, using the existing part subgraphs' Out pin where possible. Preserve the chosen graph instance and its inherited parameters. Do not resolve it down to the base graph for execution. Emit builder data with fitting intact for independent placement. Keep one-to-many results in stable order.

**Assemble Builders** accepts the target marker data and the named assembly configuration. Use a PCG loop per independent target and a feedback loop over ordered layers. Keep the current main result and a separate output stream distinct. Return the composed main and separate pieces as individually addressable outputs to the root graph. Document native pin types and coordinate spaces. Keep reusable builders until target-dependent work requires realization. If returning a realized assembly wrapped as a builder, expose a clear placement contract so the caller never copies it onto the same target twice.

1. Gate the whole assembly before any child dispatch. A disabled assembly emits nothing. A disabled main allows independent layers. A disabled layer passes feedback through unchanged. Branch before graph execution so skipped work cannot issue warnings or affect seeds. An empty default assembly is inert. Diagnose an enabled missing graph in an otherwise configured entry and preserve valid feedback.
2. For each target, resolve the main and retain the original marker frame plus the fitted main's bounds before any layers. Each mirrored GuardDetail target owns its own accumulator. Keep transforms in a consistent frame and convert PCG world to actor-local geometry once.
3. Visit enabled layers in array order, using the chosen fit target. **Marker** uses the original point bounds and orientation throughout. **Main** uses the frozen fitted main frame. **Accumulated** uses the current composite immediately before this layer. A missing requested frame must produce a specific diagnostic and skip that layer. Never silently attach it at the world origin.
4. Fit each operand independently before boolean composition. Use the existing builder-aware boolean fitting path where it satisfies these rules. Otherwise realize operands in the same target frame first and disable any second automatic fit. This keeps a round gem round when a hilt stretches. Apply local adjustments and appearance while each operand is still addressable.
5. Return the main if present plus independent pieces in deterministic order. Preserve tags, metadata, target actor, materials and color overlays through existing operations. Do not require intermediate selector outputs. Preserve input metadata on modifications. Follow existing failure, cancellation and seed conventions.

| Operation | Effect on current main | With no current main |
|---|---|---|
| Separate (default) | Emit independently. Does not affect subsequent cuts or bounds. | Emit independently. |
| Union | Fuse into the current main. | Initialize from the first valid operand. |
| Subtract | Cut the current main using the layer. | Skip and diagnose the missing operand. |
| Intersect | Keep the overlap. | Skip and diagnose the missing operand. |

Separate is the copy-to-target behavior. The root can merge, union or retain those pieces. Avoid a redundant Append mode in V1. If a source graph returns several builders, preserve them individually for Separate. For the main or a boolean layer, form one operand from the fitted pieces before applying the operation, so Intersect sees the complete operand. Test disconnected pieces. Distinguish a valid empty boolean result from an invalid input. Never bring back geometry removed by a successful cut.

## 4. Details panel

Register and unregister scoped `IPropertyTypeCustomization` implementations with the existing PCGKitchenEditor registration code. Compose the same entry header for Main and Layers. Keep the native array, drag reorder, duplicate, insert, delete, reset, undo/redo, multi-edit and asset picker interactions. Use property handles and transactions. Test Blueprint class defaults and placed actor instances.

```text
▼ ☑ Guard
    ▸ ☑ ▏Swept Crossguard    │      [PCG_Guard_Swept       ▾]
    ▼ Layers (3)                                       +  🗑
      ▸ ☑ ▏Skull Mask        │ [∪▾] [PCG_Skull_Mask        ▾]
      ▸ ☑ ▏Eye Sockets       │ [−▾] [PCG_Eye_Cutter        ▾]
      ▾ ☑ ▏Brilliant Gem     │ [◇▾] [PCGI_Gem_Ruby         ▾]
             Fit Target       │ Marker
           ▸ ☐ Fitting
           ▸ ☑ Transform
           ▸ ☐ Material
           ▸ ☐ Paint
```

- Assembly header keeps the owning property's human-readable name and its enable checkbox. The Main and layer name columns begin with their enable checkbox, a subtle optional color strip (about 3 Slate units) and the effective graph title. Keep the native expander and array handles.
- Value column has an icon-only operation dropdown immediately left of the unlabelled, single-line graph interface picker. Main has just the picker. Reuse existing operation icons where suitable. The open menu shows icon, localized name, checked state and tooltip for each operation. Supply accessible text. Keep normal asset browsing, drag/drop, clear and use-selected actions.
- Use `UPCGGraphInterface::GetDisplayName()` and `GetColorOverride()` in editor code. Respect each instance's explicit title, color and description independently. Fall back through parent overrides, then a readable asset name. Empty title must not yield a blank row. No assigned graph shows “Unassigned Builder”. Omit the accent when unset. No tinting of the entire row. Avoid a separate serialized display name.
- Hovering the title shows effective title, graph description and asset path. Retain the native picker tooltip. Inspect UE 5.8 `PCGAssetHelpers.cpp` for description inheritance. The palette helper has different title rules and can omit unlisted assets. Prefer live values for loaded or unsaved assets. Handle nested instances, missing parents, mixed values and cycles. Refresh on graph swaps, override edits and undo without asset loads every Slate tick.
- Disabled entries stay visible and muted. Keep the enable checkbox interactive when its parent permits it. Expanded children show only settings absent from the header. Hide unused override controls, retain their values, and prevent duplicate property rows. Reordering moves the whole entry and preserves its settings.

## 5. DynMesh | Set Material

Keep `UPCGMaterialSettings`, its node identity, the existing process base, deferred Builder support, optional Selector, selection preservation and old pin wiring. The current implementation loads two soft pointers at operation capture. Currently Default Material is consulted only for the unselected region of a mesh arriving with an empty list. Preserve that behavior for existing graphs.

### Inputs and compatibility

- Change **Material** and **Default Material** to `FPCGUtilsInputShorthandMaterial` with editable attribute selectors. Suggested defaults are `@Data.Material` and `@Data.DefaultMaterial`. Accept the existing shorthand's Soft Object Path and String forms. Both support Constant and Attribute modes, including PCG overrides. Keep old constant pin labels `Material` and `DefaultMaterial`. Verify the corresponding attribute pins and path overrides.
- Introduce a PCG-overridable assignment mode defaulting to **Assign**. Preserve `MaterialSlot` and `bAssignToAllTriangles` for legacy whole-mesh Assign. Hide irrelevant controls for other modes. Keep existing deprecated pin remapping.
- Use a tested migration from both old `TSoftObjectPtr<UMaterialInterface>` fields to shorthand constants. Inspect the shorthand serializer. Do not assume scalar migration covers soft references. Prefer a targeted mismatched-tag reader if supported, otherwise use a new custom version and a compatible deprecated-property/PostLoad scheme preserving override labels. Prevent name collisions, double migration and overwriting newly saved values. Test a pre-change asset with two non-default values and wired overrides before and after resave. Update the shorthand upgrade log and affected C++ callers/tests.

### Assignment semantics

| Mode | No effective selection | Effective selection |
|---|---|---|
| Assign | Preserve current whole-mesh behavior including slot replacement and Assign To All Triangles. Material required. Default Material unused. | Keep current selection behavior, including Default Material for outside faces when the input list was empty. |
| Assign If Unassigned | If any valid material exists in the list, pass through unchanged. Otherwise apply the fallback to the entire mesh while preserving existing slot IDs. | Apply the same whole-mesh eligibility test, then restrict writes to selected triangles. |
| Fill Empty Slots | Fill null and missing referenced slots while preserving valid materials and existing triangle IDs. | Change only selected triangles without a valid assignment. Split or reuse a slot when a shared slot would affect unselected faces. |

For both fallback modes, **Default Material alone must work**. Use Default Material as the fallback source. Show that input prominently and hide the unused primary Material control in these modes. No selector required. Do not implicitly try the other field after an invalid configured attribute. The assembly adapter should wire its chosen material to the active input. A root graph can use the actor's default directly on the Default Material override pin.

Define an empty list, all-null list and out-of-range referenced IDs explicitly. An input with no material IDs uses logical slot zero. Treat a non-null engine default material as an explicit assignment. Handle invalid negative or unreasonable IDs defensively without allocating an unbounded array. Preserve empty selections, avoid creating attributes or changing identity on a no-op, and preserve valid sections, triangle groups, UVs, vertex colors, metadata, tags and active selections. Check eligibility before demanding a fallback value. Report the precise missing or invalid source only if a write is needed. Keep failure local to the offending dataset.

### Per-target resolution and execution safety

Read attributes from each actual invocation's mesh, including deferred builder evaluation. Resolve constants once where safe. Inspect the material selector and GC implementation for safe preloading. Prepare and retain required assets before worker execution. Never synchronously load assets or access the asset registry from parallel mesh bodies. If an attribute is visible only at deferred realization, implement a safe preparation or scheduling path and test it with initially unloaded materials. Do not silently use a different mesh's value. Verify cache keys or bypass unsafe reuse so changing the path, mode or seed metadata cannot replay stale material results.

## 6. Appearance ownership and metadata

Support both self-contained graphs and root-directed styling. In direct mode the entry's explicit Assign overrides graph materials. In inherited mode preserve authored materials. Apply the root fallback last to each still-separate part. In Write Attribute mode leave actual appearance alone until the consumer opts in. For booleans, resolve any per-piece surface or mask required by the final geometry before collapsing the operands. Do not promise that one merged dataset can store one distinct scalar per former part.

```text
Builder @Data.Material or @Data.SurfaceID
    → Copy Builders / Per Builder Per Seed
    → optional Set Material / Assign from @Data.Material
    → optional Paint Vertex Color / Constant Painter from @Data.SurfaceID
    → Set Material / Assign If Unassigned from tool Default Material
    → combine when ready
```

Route only datasets with an explicit material attribute through the optional Assign step. Use an editable presence test or branch. Keep the root default separate so it cannot overwrite the builder's authored Material attribute. `PCGDynMeshRealizeBuilders.cpp` inherits the first contributing built mesh's dataset attributes, then applies unambiguous seed dataset attributes on top. Seed names win collisions. Point attributes are not automatically promoted. Test mixed outputs before merge, including a marker name collision and two mirrored targets. Verify the actual result after a boolean or union rather than assuming overlay preservation.

## 7. V2 boundary

Keep the selected asset as the durable graph reference. Centralize the effective graph lookup used by dispatch, validation and the picker. In V1 it returns the chosen interface unchanged. Keep the child layout extensible for a future **Graph Parameters** group. Support two entries referencing the same asset with independent V1 overrides. Never mutate that shared asset.

In V2 investigate an owned, instanced `UPCGGraphInstance` per entry. UE 5.8 `PCGComponent.h`, `PCGSubgraph.h`, `PCGGraph.h` and `PCGInstancedPropertyBagOverrideDetails.cpp` are the reference. PCG's override UI expects a graph instance owner. Prototype actor versus component ownership, nested array duplication, undo, Blueprint reconstruction, save/reload, parent parameter changes and runtime graph dispatch before choosing an approach. Asset paths alone may not identify local subobjects. Do not allocate local instances, store raw override bags, add speculative serialized IDs or implement preset promotion in V1.

## 8. Acceptance and handoff

1. **Integration fixture.** In an isolated test asset use Hilt, Guard, two mirrored GuardDetail datasets, Pommel and Blade. Compare with the saved SwordBakerTool in the example project. Keep the Blueprint's bounds and transforms authoritative. Check the guard span in its actual frame. The optional closed spline blade remains a separate outline path. No sword-specific code in the framework. Preserve existing user graphs, Blueprints and maps. Avoid dependencies on game or example assets in plugin content.
2. **Composition.** Exercise a graph instance, two copies with different overrides, disabled assembly/main/middle layer, separate-only output, multiple builders, overlapping and disjoint boolean inputs, order reversal, missing operand, empty output and all three fit targets. Confirm disabled graphs do not execute. Rotate the actor and verify asymmetric bounds, mirrored details, preserved proportions and no double transforms.
3. **Appearance.** Test legacy Assign with and without selection, both fallback modes without a selector, mixed valid/null slots, missing and shared slots, empty selection, two meshes with distinct material paths, missing and malformed paths, initially unloaded assets, a deferred Builder and a painter scalar/color round trip. Check original inputs remain unmodified. Compare material paths and per-triangle IDs, not just output slot counts.
4. **Editor.** Check narrow panels, multi-edit, drag reorder, duplicating entries, reset, undo/redo, metadata inheritance, disabled state, graph swap and save/reopen. Capture a collapsed stack and one expanded layer. Verify overrides do not leak between actors or instances.
5. **Delivery.** Build the affected UE 5.8 target and run focused `PCGUtils.*` automation in sibling `PCGUtilsTests`. Read the log results. Check a non-editor build for editor dependencies and a full unity build where applicable. Open the saved subgraphs in a fresh editor and run the fixture through them. Provide asset paths, actual pin/attribute contracts, screenshots, commands, measured results, limitations and separately listed unverified items. Document the public workflow and update the plugin documentation index. Preserve unrelated changes. No commit, push, packaging or publishing requested.
