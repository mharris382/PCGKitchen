# DynMesh | To Bounds

Built 2026-12-19. Source: `Elements/Conversion/PCGDynMeshToBounds.*` in `PCGKitchenDynMesh`.

Bounding boxes of a mesh, as points. Each point sits at its box's centre, is turned as the box is, and carries the box
as its bounds at scale 1. One point data comes out per input, with the input's tags and @Data attributes.

Typical use: select the faces that look up, get one box per patch of them, filter the boxes by size or place, and give
the ones that are left to `Select | In Bounds` to refine the selection.

## Input

`In` takes DynMesh, DynMesh Selection or a Builder (built once as authored, at `Builder Space`). With a Selection or a
Selector, only the selected elements count; a Selector that selects nothing gives no boxes. **Use Bound Selector** (or the
`DynMesh | Bound Selector To Bounds` entry) takes the mesh and the rule from one bound Selector instead. The Selector may
be bound to a Builder.

For the pieces of a Geometry Collection use `GC | Bones To Points`, which already gives one point per piece with the
piece's bounds.

## Settings

| Setting | Default | Meaning |
| --- | --- | --- |
| `Bounds Per` | Island | **Island**: one box per island. **Whole**: one box around the mesh, or around everything selected. |
| `Islands By` | Connected | What divides touching triangles: **Connected** (nothing does), **Normal** (the surface bends by more than `Normal Angle`), **PolyGroup**, **UV** (a seam in the first UV channel) or **Material**. Triangles that share no edge are always separate. Vertex selections are joined along mesh edges and edge selections at shared vertices, whatever this says. |
| `Normal Angle` | 15 degrees | Between neighbouring triangles, so a smooth curve finer than this stays one island. |
| `Orientation` | Mesh | **Mesh**: along the mesh's axes. **World**: along the world's. **Surface**: Z along the island's average normal and X along its longer side, so the box lies flat on a sloped face. **Smallest**: the smallest box in any direction. A closed island has no average normal; Surface then uses the mesh's axes. |
| `Padding` | 0 | Added to both ends of each axis, in centimetres. The box of a flat island has no thickness: pad it before `Select \| In Bounds` if it should catch what lies just off the surface. |
| `Island Index Attribute` | `IslandIndex` | int32, in order of lowest element ID. |
| `Triangle Count Attribute` | `TriangleCount` | int32, 0 for vertex and edge selections. |
| `Area Attribute` | `Area` | double, square centimetres. |
| `Copy Data Attributes` | on | Copies the mesh's @Data onto the points' @Data. |

Set an attribute name to None to leave it out. Convert To Local Space (on) takes the boxes out to world space, as on the
other nodes that make points from a mesh.
