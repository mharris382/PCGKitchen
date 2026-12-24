# Path fracture on a tennis court

![Two green slabs with winding fractures, broken edges and damage around white posts](Images/PathFracture/Slabs.png)

Look closely at the white posts. The damage at their feet and the long cracks across the slabs enter the same fracture graph. An artist drew the long cracks with splines. The graph derived another path from a cylinder mesh. Once those paths carry the same controls, the rest of the graph can treat them alike.

## What the photograph suggests

<img src="Images/PathFracture/Court.jpg" width="420" alt="A narrow crack beside a tennis court fence meets a wider, debris-filled gap near the post footing">

Follow the narrow split beside the fence. It changes direction several times before it meets a wider opening with small fragments and exposed ground. Most of the pavement remains intact.

That suggests two separate decisions. **Where does the crack travel?** Draw or derive a path. **Which pieces should break up further?** Keep track of the material cut out along that path and fracture those pieces again. A fine Voronoi fracture over the whole slab would also break up the broad, intact surfaces.

## Bring two path sources into one graph

```text
PCG splines → Get PCG Path Data ───────────────────────────┐
                                                          ├─ Gather → Apply Path Processors → Fracture | Path
Cylinder → extract path → set width, height and processor ─┘
```

1. Start with the splines. Use **Get PCG Path Data** with point output and enable extraction of width, height and the processor graph. Keep enough control points to describe the major turns. A [path processor](ArtistControls.md#fractures--draw-the-route-and-reuse-the-roughness) can add smaller irregularities.
2. Extract an ordered path from the cylinder mesh. Put it in the same world space as the spline-derived points. Set the three attributes below on its data domain. Give the post its own dimensions and processor as needed.
3. **Gather** the datasets, keeping each path separate. Concatenating their points into one path could draw an unwanted cut between the post and a distant crack.
4. Run **Apply Path Processors** once on the gathered stream. Inspect its output before connecting **Fracture | Path**. Check that the post path still surrounds the cylinder and that each crack retains its own dimensions.

| Shared field | Type | How to use it |
|---|---|---|
| `@Data.PathWidth` | Float | Full channel width in cm |
| `@Data.PathHeight` | Float | Use as cut depth in cm when height represents penetration |
| `@Data.ProcessPathGraph` | Soft object path | Graph reference read by Apply Path Processors |

**Wire the dimensions explicitly.** For point paths, switch Width and Depth to attribute input and select the matching fields above. The fracture node's suggested names are `CutWidth` and `CutDepth`. Simply adding Path Width and Path Height to a dataset does not bind them. Use positive dimensions. For a closed path around a post, choose **Boundary** for a channel around the rim. **Filled** cuts out the enclosed area and ignores Width.

## Let the first cut select the next one

The demo uses four fracture passes. The key handoff runs from the path cut to the following Voronoi pass. A GC bone represents a piece here, and the **Bones** domain can carry ordinary PCG attributes on those pieces. The next pass can ask which pieces came from the cut, even along a winding or intersecting channel.

The following is one way to reproduce that handoff. The attribute names are editable.

1. On **Fracture | Path**, enable **Inside Cutter** under Bone Attributes. Give it a distinct Boolean name such as `CourtChannel`. Run the operation through **GC | Fracture** and retain the cut pieces for the next pass.
2. On the resulting GC, use **GC | Select | Attribute Compare** to select pieces where `CourtChannel` is true. Inspect the selection. It should trace the channels and leave the surrounding slab unselected.
3. Feed that GC and the selection to the next **GC | Fracture**, with a Voronoi operation on its Fracture input. Change the Voronoi site density and check that only the channel pieces subdivide.
4. When a pass produces grout, use **GC | Select | Grout** and **GC | Prune** to remove it if an open gap is desired. To distinguish grout from different passes, enable **Is Grout** on each relevant operation and give each output its own name. Select the desired flag before pruning.

For a particular crack, enable **Path Index**. It records the zero-based order on the Paths pin. A connected cut at a crossing takes the earliest contributing index. Enable **Is Intersection** to identify those shared pieces. Recheck indices after reordering the gathered inputs.

## Review the result

- **Move a spline bend.** The local breakup should follow the new route. If the entire slab fragments, inspect the selection entering the Voronoi pass.
- **Change the cylinder radius and regenerate its path.** The damage around the post should move with it without edits to the common fracture branch.
- **Look down into the cut.** The demo keeps the green exterior distinct from the pale exposed faces through four passes. Check the source material slots and the internal material ID if the surfaces become indistinguishable.

The artist controls the route with a small number of edits. The graph spends its extra fracture detail on the pieces those edits identify. See the [fracture designer guide](PCGUtilsFractureDesignerGuide.md) for the surrounding GC workflow.
