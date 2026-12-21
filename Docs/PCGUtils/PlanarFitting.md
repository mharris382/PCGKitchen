# Planar fitting

Planar fitting places a plane, or a pair of planes, along one axis of some reference geometry. Several nodes use the
same settings, so the same numbers put a gradient, a selection and a cut in the same place.

Builder fitting places a volume inside a volume. Bounds Placement places a whole frame. A plane needs less. Sliding an
infinite plane sideways changes nothing, so its axis and its distance along that axis are all that place it.

## The settings

| Setting | Meaning |
|---|---|
| **Axis** | The plane's normal. Any direction works, not only X, Y or Z. It does not need to be unit length, but it cannot be zero. |
| **Start Fraction** | Where the first plane sits, as a fraction of the reference along Axis. 0 is the low end and 1 is the high end. Values outside 0..1 are allowed. |
| **Start Offset** | cm added after the fraction. It is signed and never clamped. |
| **End Mode** | **Relative**: the end is placed like the start, from its own Fraction and Offset. **Fixed Length**: the end is Length cm past the start. |
| **End Fraction / End Offset** | Relative only. These work like Start's. |
| **End Length** | Fixed Length only. This is the distance from the start to the end in cm. Negative values run backwards. |

The reference is projected onto the normalized Axis `N`. Let `L` be its lowest projection and `H` its highest, so `S = H - L`. Then:

```
start        = L + Start.Fraction * S + Start.Offset
end relative = L + End.Fraction   * S + End.Offset
end fixed    = start + End.Length
```

A Relative end scales with the reference. A Fixed Length end keeps its thickness when the reference grows or the start
moves. A range whose end is below its start is kept as it is: a gradient runs backwards, and a slab is the same slab.

Nodes that place a single plane, such as Planar Cut and Fracture | Planar, show only Axis and Start.

## Where each node gets its reference

The fractions measure different geometry on different nodes. Each node uses whatever it actually has:

| Node | Setting | The reference |
|---|---|---|
| Painter \| Linear Gradient | Distances Relative To Bounds; End Mode | The mesh's vertices along Axis, measured from the gradient's origin. |
| Selector \| By Plane | Placement **Along Axis** | The positions of the points that stand for the tested elements (an edge's vertices, a box's centre), in world space. |
| DynMesh \| Planar Cut | Transform Mode **Along Axis** | The mesh's vertices, in the mesh's own coordinates. |
| DynMesh \| Plane Slice | Plane Source **Along Axis**, Axis Count | The mesh's vertices, in the mesh's own coordinates. |
| Fracture \| Planar | Transform Mode **Along Axis** | The bounding box of the collection. |
| Point \| Plane Layers | Range, Count | Each input point's box, in the point's frame (or in the world with World Axis). |

Box corners and vertices give different spans along a slanted axis. Take a mesh shaped like a ramp, with the axis
across the slope. Its box reaches past the mesh at two corners, so the box span is wider than the vertex span. This is
expected. Use the same kind of reference on both nodes when two of them must line up exactly.

Radial and Cylindrical gradients keep their own Radius controls. Planar fitting covers Linear gradients only.

## Errors

Each failure is reported on its own:

- **Axis is zero.** Axis must have a direction.
- **The reference is empty.** There are no vertices or no points to measure.
- **The range is collapsed.** Start and End resolve to the same distance. Plane Layers reports this only when Count is
  above 1. One plane at Start is valid. A collapsed range on Selector | By Plane selects what meets that one plane.
- **The End Length is 0.** Linear Gradient reports this for Fixed Length mode, where it would make a gradient with no length.

## Point | Plane Layers

`Point | Plane Layers` turns each input point into **Count** points, one per plane. The planes run from Start to End,
both included. Plane `i` sits at `start + (end - start) * i / (Count - 1)`. With one plane, it sits at Start.

Each output point:

- sits on the line through its box's centre, parallel to Axis;
- has Z as the plane normal and a stable X, so an unrotated plane faces up with X along world X;
- has bounds that are the box's slice in the plane's X and Y, with zero thickness;
- is a copy of its source point first. Density, colour, steepness and every attribute are kept, and a new seed is drawn.

The node writes these attributes. Each name can be changed in its own setting.

| Setting | Default name | Type | Written | Meaning |
|---|---|---|---|---|
| Plane Index Attribute | `PlaneIndex` | int32 | on by default | 0 for the plane at Start, then counting up. |
| Plane Fraction Attribute | `PlaneFraction` | double | on by default | `i / (Count - 1)`, from 0 to 1. |
| Plane Distance Attribute | `PlaneDistance` | double | off by default | How far the plane is along Axis from the low end of its box, in cm (60, 130, 200, 270 in the example below). |

**World Axis** is off by default. Then Axis is read in each point's own frame, so a rotated point gets rotated planes.
The point's scale is folded into its box, so offsets and lengths stay in cm. Turn World Axis on to read Axis in world
space and measure the box as it stands in the world.

### Layered rock walls

Four planes along local up, from 0.2 to 0.9, on a box from Z 0 to 300, land at Z 60, 130, 200 and 270. To build the
wall:

1. Start with one point per block, with its bounds set to the block.
2. Run `Point | Plane Layers`. Set Axis to (0, 0, 1), Start to 0.2, End to Relative 0.9, and Count to 4.
3. Optionally, tilt or jitter the planes with a Transform Points node, using `PlaneFraction` to vary the amount.
4. Connect the result to the Planes pin of `Fracture | Planar` in Explicit Transform mode, or to Slice Points on
   `DynMesh | Plane Slice` with Plane Source Points.

The same numbers on a Linear Gradient (Start 0.2, End 0.9, Distances Relative To Bounds) give 0 on the first layer and
1 on the last. On Selector | By Plane with Placement Along Axis, they select everything between the first and last
layer.

## For node authors

The shared code is in `PCGKitchenCore/Public/Details/PCGUtilsPlanarFitting.h`:

- the setting structs `FPCGUtilsPlanarPlacementDetails` (one plane) and `FPCGUtilsPlanarRangeDetails` (two);
- the maths in the `PCGUtilsPlanarFitting` namespace: `ProjectBox`, `ProjectPoints`, `ResolveDistance`,
  `ResolveRange`, `Interpolate`, `MakePlaneFrame`, and one validator per failure.

For a DynMesh, use `PCGUtilsDynMeshPlanarFitting::ResolvePlane` and `ResolvePlanes` in `PCGKitchenDynMeshCore`. They
measure vertices.

The caller supplies the reference interval. The shared code never chooses between box corners and vertices.

The tests are:

- `PCGUtils.PlanarFitting.Measure`: the maths, the rock example, fixed against relative, corners against vertices.
- `PCGUtils.PlanarFitting.PlaneLayers`: the node.
- `PCGUtils.PlanarFitting.Agreement`: a gradient, a selection and the cut planes agree on a translated, rotated block.
