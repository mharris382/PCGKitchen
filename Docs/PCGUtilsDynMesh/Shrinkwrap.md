# DynMesh | Shrinkwrap

Projects the vertices of a DynMesh onto another DynMesh. Only positions (and normals) change: topology, UVs, colors,
materials, PolyGroups, tags and attributes are the input's. Class `UPCGDynMeshShrinkwrapSettings`
(`Elements/Deform/PCGDynMeshShrinkwrap.h`), built 2026-12-23.

## Pins

| Pin | Meaning |
|---|---|
| In | The meshes to wrap, one output each. DynMesh or DynMesh Selection data. Builders are not taken: a Builder has no place in the actor until it is realised, so realise it first. |
| Target | Required. The DynMesh to wrap onto: one for every mesh, or exactly one per mesh, paired by index. |
| Selector | Optional. Only the selected vertices move. |
| Out | The wrapped meshes. |
| Boundary, Feathered | Bound Selectors, only when enabled (see Selection outputs). |

Both meshes are local to their own PCG target actor. When those differ, the target is brought into the wrapped mesh's
space first, so every distance below is in the wrapped mesh's units.

## Settings

| Setting | Default | Meaning |
|---|---|---|
| Mode | Nearest Point | **Nearest Point** of the target's surface; the first hit along the **Vertex Normal**; or the first hit along a **Fixed Direction**. |
| Direction, Direction Space | (0, 0, -1), DynMesh Local | Fixed Direction only. World goes through the target actor's transform. Zero is an error. |
| Side | Both | Vertex Normal and Fixed Direction: look forward, backward, or both ways and use the nearer hit. |
| Offset | 0 | Shorthand (`ShrinkwrapOffset`). Distance kept from the target along **its** surface normal: positive is outside. At a target edge or corner the normals around it are averaged, by angle. |
| Max Distance | 0 (no limit) | Shorthand (`ShrinkwrapMaxDistance`). A vertex whose place on the target is not nearer than this, along the projection and before Offset, stays where it is. |
| Strength | 1 | Shorthand (`ShrinkwrapStrength`), 0 to 1. How far each vertex goes towards its place. |
| Average Coincident Vertices, Coincident Tolerance | on, 0.01 | Vertex Normal only: vertices at one position share the average of their normals, so split vertices do not tear. The other modes send them to the same place anyway. |
| Recompute Normals | on | The whole mesh, or only around the selection. Hard edges are kept. |
| Selection Restoration | Hard | **Feathered**: the weight rises from 0 at the selection's border to 1 at Feather Distance inside it (smoothstep, raised to Feather Sharpness) and scales how far each vertex goes, Strength included. |

A vertex that finds nothing stays put without a message; only a mesh on which **no** vertex found the target warns.

Offset in Fixed Direction mode follows the target's surface, not Direction, so on a slope vertices also shift sideways by a
little. A target with split vertices has open edges there, and the offset then steps at those edges: weld it first
(DynMesh | Merge Verts).

## Selection outputs

| Pin | Selects | Native | Notes |
|---|---|---|---|
| Boundary | the border of the selected region: edges between it and the rest of the mesh | edges | Empty for a whole mesh. The mesh's own open edges are not included; the feather does not start there either. For a vertex or edge selection the region is the faces with all three corners selected. |
| Feathered | the vertices inside the feather, moved part of the way (weight above 0, below 1) | vertices | The row and the pin exist only while Selection Restoration is Feathered. The border's own vertices have weight 0 and are not included. Read as edges or faces: those touching such a vertex. |

Two layers are written on the result, only while an output needs them:

- **Region Layer Name** (None: `PCGUtils.Shrinkwrap.<node path>`): PolyGroup layer, 1 = a face of the selected region.
- **Feather Layer Name** (None: `PCGUtils.Shrinkwrap.Feather.<node path>`): vertex weight layer, the weight each vertex was
  blended with (0 stayed, 1 went all the way). Strength is not part of it.

The Feathered output is shared code for every node with a Selection Restoration: `MeshTarget/PCGUtilsFeatherSelectorOutput.h`
lists the steps to add it to a node. Shrinkwrap is its first user.

Tests: `PCGUtils.DynMesh.Shrinkwrap.*`.
