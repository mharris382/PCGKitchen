# Path Shapes

A Path Shape is a path that has not been placed yet. A `Path Shape | ...` node describes the path (a circle, a spiral,
a braid); a second node decides where it goes; a third decides what is made of it. The three choices are separate, so
one spiral can be placed on points, repeated along a curve, and swept into a Builder, without being drawn three times.

This is the implementation of the proposal in [PathFactories.md](../PathFactories.md). The proposal calls the family
"Path Factories"; on nodes, pins and tooltips it is **Path Shape**, because "factory" is a code word that this plugin
keeps out of the interface (see [Authoring Names](../Authoring%20Names.md)).

```
Path Shape | Spiral ──┬─> Path | Create ───────────────> paths (points or splines)
                      ├─> Path | Create Along Path ────> paths, repeated along target paths
                      └─> Builder | Path Sweep / Fill ─> a Builder
```

## The shape nodes

Every node is in the palette under `Path Shape |`, has no input pin, and puts one Path Shape on its `Shape` pin. Every
shape control is a real property with its own override pin.

| Node | Paths | Notes |
|---|---|---|
| `Path Shape \| Circle` | 1 closed | Radius, Segments, Start Angle |
| `Path Shape \| Rectangle` | 1 closed | Width, Height, Points Per Side. Raise Points Per Side before bending |
| `Path Shape \| Regular Polygon` | 1 closed | Radius, Sides, Start Angle |
| `Path Shape \| Arc` | 1 open or closed | Arc, Is Closed Loop, Pie Slice |
| `Path Shape \| Star` | 1 closed | Outer Radius, Inner Radius, Points |
| `Path Shape \| Spiral` | 1 open | Archimedean. Equal radii and a Height make a helix; `Path Shape \| Helix` is that preset |
| `Path Shape \| Logarithmic Spiral` | 1 open | Radius grows by the same factor each turn. Start Radius must be above 0 |
| `Path Shape \| Spherical Spiral` | 1 open | Over a sphere of Start Radius, between two latitudes |
| `Path Shape \| Torus Spiral` | 1 open or closed | Round the tube of a torus; Close Loop joins it when the numbers allow |
| `Path Shape \| Torus Knot` | gcd(P, Q) closed | P times round the ring, Q round the tube. 2, 3 is a trefoil; 2, 4 is two linked loops |
| `Path Shape \| Braid` | Strands closed | Strands woven round a ring |
| `Path Shape \| Braid Straight` | Strands open | A flat plait along Z |
| `Path Shape \| Braid Helix` | Strands open | A plait wound round Z |
| `Path Shape \| Image` | 1 per boundary | Traces a texture; holes are marked. In the Textures module |

The four spirals are one node with a Mode, and the three braids one node with a Carrier; the palette entries set it.

The first six make exactly the points the Shape Path component's generators make, because the component now calls
the same functions (`PCGUtilsPathShapes`, in the PCGKitchen module). There is one implementation of each shape.

### What every shape carries

**Path Data** is the same block as on a path component: Path Name, Group, density, colour, and the two section sizes,
Path Width and Path Height. The section sizes say how big the thing swept along the path is (a cord's gauge). They are
not the size of the shape; a rectangle's Width is a shape control.

**Fitting** is the block every Builder has. It says how the shape is fitted to a target: to a point's bounds by
`Path | Create`, to a stretch of path by `Path | Create Along Path`. Scale To Fit is off by default, so a shape keeps
its authored size until asked to fit.

**Ignore Path Width and Height for Fitting** chooses between two fits that are easy to confuse:

- Off (default): the section is part of what is fitted. A circle of radius 50 with a 20 cm section has an envelope of
  radius 60; fitted to a 200 cm box, the outside of the cord touches the box and the centre line sits inside it. The
  fitted section size is carried in each point's Y and Z scale, which `DynMesh | Extrude Along Path` reads (Use Point
  Scale). `@Data` Path Width and Path Height stay in authored units.
- On: only the centre lines are fitted, and the section keeps its authored size. This is the fit for a cord of fixed
  gauge.

A shape that is flat (a circle has no Z) is never scaled on its flat axis and a flat axis never limits a uniform fit.

## Path | Create

Pins: `Shapes` (required), `Targets` (optional points). Output: `Paths`.

- Nothing connected to `Targets`: each shape is made once, as authored, at the owner actor. **Local Space Output**
  leaves it at the origin instead, for a path used as raw local coordinates (a sweep profile).
- Target points: each shape is made once per point and fitted to that point's bounds.
- `Targets` connected but empty: nothing is made.

A shape of several paths is fitted as one and comes out as several data, never joined. Output order is shape, then
target data, then point, then the shape's own path order.

**Output Mode** is Points (one `UPCGPointArrayData` per path) or Spline. **Orient Points Along Path** gives each point
its frame on the path (X along it), rebuilt after fitting.

Attributes written on each path, all with editable names under Output:

| Attribute | Domain, type | When |
|---|---|---|
| `IsClosed` | @Data Boolean | Always |
| `PathWidth`, `PathHeight` | @Data Float | Size Output = Enabled On The Shape (default): only when the shape enables them. As Extract Settings: as Get PCG Path Data |
| `PathName`, `Group`, density, colour | @Data | As the extract flags say |
| `PathIndex`, `IsHole` | @Data Integer32 / Boolean | Flag on, and the shape is several paths by nature |
| `ShapeIndex`, `TargetIndex`, `CopyIndex` | @Data Integer32 | Flag on |
| `ArriveTangent`, `LeaveTangent` | Point Vector | Curved point paths only (a curve-fitted image) |

These are the names and types Get PCG Path Data writes, through the same writer (`PCGUtilsPathWriter`), so a made
path and an authored one go through the same graph. **Copy Target Attributes** also copies the target point's own
attributes to the path's `@Data`; one that collides with a path value is skipped with a warning naming it.

## Path | Create Along Path

Pins: `Target Paths` (required; point paths or splines), `Shapes` (required). Output: `Paths`.

**Distribution**

- Fixed Count: Count copies, each given an equal stretch of the path.
- Fixed Distance: one copy every Distance. With **Fit Target Path Length** on (default) the path is shared out in the
  whole number of stretches nearest to Distance (1050 cm at 300 cm gives four of 262.5 cm). Off, every stretch is
  exactly Distance, centred, with the remainder split between the ends (three of 300 cm, 75 cm at each end), and a
  path shorter than Distance takes no copy.

Count and Distance are constants or `@Data` values read from each target path.

Each copy is fitted to a box over its stretch: X is the stretch's length, Y is the target width and Z the target
height. Width and height come from a per-point attribute on the target (read at the middle of the stretch), else
from its `@Data`, else from the node (default names `PathWidth`, `PathHeight`).

**Orientation** replaces the orientation in the shape's Fitting. The default (axis order X > Z > Y, rotation from Y
and Z) stands a flat shape upright in a wall that follows the path. **Fixed Z Up** is separate: copies keep world up
and only their heading follows the path.

**Allow Bending** bends each copy along its stretch instead of placing it whole. Bending moves only the points a
shape has; **Allow Subdivision** adds points where an edge crosses a corner of the target or strays from the curve
by more than Chord Tolerance. A bent flat shape is usually no longer flat: sweep it, do not fill it.

### How it runs

The node does everything that touches PCG data on the calling thread, then works on plain values:

1. Prepare (serial): shapes and target paths are read into value snapshots; splines are flattened to polylines.
2. Targets (parallel over targets): lengths, directions and frames of each target path.
3. Plan (serial): counts, prefix sums and the output slots, so order never depends on timing.
4. Placements (parallel over copies): each copy's fit.
5. Paths (parallel over every path of every copy): the transformed or bent points, written into its own slot.
6. Commit (serial): PCG data is made, in planned order.

The parallel passes use `ParallelFor` over the plain buffers, so one target path with a thousand copies spreads its
copies over worker threads; the plugin's `PCGUtilsParallelInputs::ForEach` was not used because it parallelises PCG
inputs (one job per input data) and runs serially when called off the game thread. The `pcgutils.ParallelInputs`
console variable still turns all of it off, as does **Disable Parallel** on the node. Runs under 2,048 points are not
dispatched. Serial and parallel runs give bit-identical output; `PCGUtils.Paths.Along.Parallel` checks that and reads
the dispatch counts from `PCGUtilsCreatePaths::GetLastAlongPathStats()`.

## Builder | Path Sweep and Builder | Path Fill

One node, two palette entries. Pin: `Shapes`. Output: one Builder per shape.

- Sweep runs an N-sided section along every path of the shape. The section size is the shape's enabled Path Width and
  Path Height, else Section Width and Section Height on the node.
- Fill fills the shape's closed paths, cuts its hole paths, and extrudes by the shape's enabled Path Height, else
  Thickness.

The mesh is made by `DynMesh | Extrude Along Path` and `DynMesh | Path To Mesh`: both elements now expose a `Run`
function that takes its settings as an argument, and this node calls it with paths it wrote itself. From there the
result is an ordinary Builder (a mesh leaf), so Fitting, Refit, Boolean, `DynMesh | Copy Builders` and the realization
nodes work on it unchanged. **Use Shape Fitting** fits by the shape node's Fitting instead of this node's.

## Examples in the sample project

Both are under `Content/KitchenTrial/` in the example project.

- `Sword/PCG_Atelier_Sword_PathShape` is a copy of `Sword/PCG_Atelier_Sword` in which the 221 typed helix points
  are replaced by three nodes: `Path Shape | Helix` (11 turns, 20 segments a turn, Ignore Path Size For Fitting on,
  Scale To Fit set to Fill on each axis), a one-point target whose bounds are the cord's centre line box
  (3.2 x 3.9 x 11.75 cm, centred at Z 11.405), and `Path | Create` with Orient Points Along Path off. The cord
  sweep is unchanged. Generated side by side, the cord and the whole sword have the same vertices as the original.
  The original graph is kept as the reference.
- `PathShapes/PCG_PathShapes_Showcase` has four short chains: a six-point star as a filled Builder placed on a
  seed, a trefoil Torus Knot as a swept Builder placed on a seed, eight rectangular window frames copied upright
  round a circle with `Path | Create Along Path` (the circle is itself a Path Shape placed with `Path | Create`),
  and a three-strand straight Braid fitted to a grip-sized box and swept.

## Deviations from the proposal

| Proposal | Built | Why |
|---|---|---|
| "Path Factory" in names | "Path Shape" | The plugin's naming rule keeps "factory" out of the interface |
| One `Create Paths` node name | `Path \| Create`, `Path \| Create Along Path` | Family-first titles, as every other node |
| `Builder \| From Path Shape` with presets | `Builder \| Path Sweep`, `Builder \| Path Fill` | Matches `Builder \| Box` and the other leaves |
| Shared maths beside the components | In the PCGKitchen module | Components is a removable authoring module; nothing may depend on it |
| `PCGUtilsParallelInputs` for the copies | `ParallelFor` over value snapshots | See How it runs |

## Limits

- Mirroring (a negative seed scale) is applied only when the orientation and Local Transform rotation are identity.
- The section carried in point scale after an uneven fit is the bounding size of the sheared section, not its exact
  shape.
- Bending drops curve tangents: a bent curve-fitted image path becomes straight segments between its points.
- `Path Shape | Image` fits its traced shapes; fitting the whole image rectangle is on `Path | From Image` only.
- The Shape Path component still makes one path per generator; torus knots and braids are nodes only.
- Messages from the mesh step of the Builder node carry the mesh node's name.
