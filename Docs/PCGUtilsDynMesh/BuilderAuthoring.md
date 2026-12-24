# Builder authoring checklist for PCG agents

Use for PCGKitchen graphs involving fitting, padding, placement, Boolean cutters, path details or reusable parts. [Worked examples and screenshots](ModelingWithBuilders.md).

## Before editing

Trace the [artist controls](../ArtistControls.md) first. Inspect Get Marker Data for the column's input bounds before editing Builder fitting. For the bottle, check the child spline's group and width extraction before changing the sweep. For fractures, inspect Apply Path Processors output before editing the control points.

1. Trace the requested part to its placement node. Record the target frame, local bounds, scale, current fitting, existing overrides and any legacy rerun setting. Inspect the installed node schema for actual pin and property names.
2. Identify what must stay fixed across edits. Examples include base thickness, groove count, bead diameter and other consumers of a shared subgraph.
3. Distinguish **shape** (source geometry), **fit** (how it occupies a target) and **layout** (where targets are). Edit the smallest branch that controls the request.

## Choose an operation

| Request | Edit | Preserve or check |
|---|---|---|
| Resize a whole column | Seed bounds into `DynMesh | Copy Builders` | Keep caps on separate branches with Z scale None |
| Reserve space below or above the shaft | `Builder | Refit` on the finished shaft, Padding Min Z or Padding Max Z | Copy unchanged components of each overridden vector. Positive insets, negative expands |
| Reuse the base at the top | Branch, flip around a horizontal axis, Refit Justify Z from Max to Same | Leave X/Y justification, scale and padding overrides off |
| Fit to another Builder explicitly | `Builder | Retarget` | Target belongs on Retarget. New Refit nodes use the placement target |
| Change the groove cross section | Optional detail Builder, cylinder fallback | Preserve path, count and shaft. Check actual intersection after substitution |
| Cut a detailed shaft | `DynMesh | Boolean` Subtract, shaft Builder InA, cutter Builder InB | Fit cutter to shaft, then fit result to seed. Keep Separate Operand Contributions off for Builders |
| Change a swept strand's thickness | `DynMesh | Extrude Along Path`, Mesh mode, Width and Height | Check Forward Axis and segment joins. Point extents alone may not drive these inputs |
| Resize bottle beads | Bounds of endpoint seeds feeding sphere Builder copies | Keep strand path, twist and circular array unchanged |

## Verify placement

- Convert existing geometry with `DynMesh | To Builder`. `Builder | To DynMesh` returns native geometry without fitting. Verify fitting on a placed result.
- Default placement fits the finished mesh. Preserve **Rerun Builder Chain (Legacy)** on existing graphs unless migration is requested. See [Refit behavior](BuilderRefitting.md).
- For each local axis, compute `span = max − min − paddingMin − paddingMax`. Flag nonpositive spans. With Individual / Fill the fitted length should equal that span at unit seed scale. Check X and Y separately for accidental oval sections.
- Test two target sizes and one off-center pivot. For the [column example](ModelingWithBuilders.md), heights 300 and 450 give shaft heights 260 and 410, with both end pieces 20 each. Compare protected geometry and placement in the relevant local frame.
- Test an optional input disconnected and connected. Check that the fallback disappears on connection. Inspect a placed mesh for seams, missing cuts and stretched detail. Report which checks ran and which remain unverified.
