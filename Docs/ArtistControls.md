# Choosing viewport controls for procedural models

Start with the edit an artist will make most often. A column needs to reach a ceiling. A bottle needs a silhouette. A crack needs a direction and a character. Each calls for a different control, even when the graph eventually consumes points in all three cases.

| Artist's edit | Control in the viewport | What the graph receives |
|---|---|---|
| Drag the top of a column | Blueprint vector widget driving a PCG Marker | A point with the new local bounds |
| Reshape the bottle and keep its metalwork fitted | PCG Spline and an optional PCG Child Spline | Two paths distinguished by Path Group |
| Roughen one fracture line | Path Processor on that spline | A graph reference that Apply Path Processors uses to reshape the path |

## Columns — give the graph a sized point

For a column tool, use the Blueprint Construction Script to turn the artist's height and radius controls into the space the column should occupy. The [Builder graph](PCGUtilsDynMesh/ModelingWithBuilders.md) can then work unchanged whether the points come from hand-placed markers or a procedural layout.

1. Add a **PCG Marker** at the column's foot. For this example, align its local axes with the actor and keep scale at one.
2. Expose instance-editable Blueprint vectors with **Show 3D Widget**. Put one handle above the foot and one to its side. In marker-local coordinates, read height H from the top handle's Z and radius R from the side handle's XY distance to the axis. Keep both positive.
3. In the Construction Script, set the marker's **Bounds Min** to `(-R, -R, 0)` and **Bounds Max** to `(R, R, H)`. For several markers, calculate each box in its own local space. The component transform places the box in the scene.
4. In PCG, connect the points from **Get Marker Data** to the seeds of **DynMesh | Copy Builders**. Let the shaft, base and capital each fit to that same box.

With R = 50 and H = 300, the full footprint is 100 × 100 cm. In the worked column, 8 cm of padding on each side leaves an 84 cm shaft diameter. Label the widget **Overall Radius** so the artist knows which dimension it controls.

**Check the handoff.** Drag the top handle and inspect the point coming out of Get Marker Data. Its upper Z should change while its lower Z stays at zero. If the point is right but the base stretches, check the base Builder's Z fitting. Recalculating height in the graph would give the tool two places to maintain the same rule.

## Bottles — draw the glass once

The bottle tool uses a **PCG Spline** for the glass profile. The metal handle needs to follow the body through the middle, with room for an independent foot and flourish. A **PCG Child Spline** lets the artist edit exactly those parts.

1. Draw the main profile from bottom to top. Give it a Path Group, for example 0.
2. Attach a PCG Child Spline to the main spline and give it a distinct group, for example 1. Set **Copy Spline Start Time** and **Copy Spline End Time** in the normalized 0–1 range. Try 0.15 and 0.85 to follow the middle portion. Use the child's Offset to stand the metal away from the glass if needed.
3. Alt-drag from the child's first point to add a foot. Alt-drag from its last point to shape the top. Repeat to add bends. **Free Start Point Count** and **Free Ending Point Count** track these editable points. The copied middle follows the source as the bottle changes.
4. Set **Path Width** on the child and enable width extraction on **Get PCG Path Data**. Split the returned datasets by `@Data.PathGroup` before combining any paths. Route the main group to the glass and the optional child group to the metalwork. Use the child's `@Data.PathWidth` to drive the handle thickness. For a round sweep, drive both cross-section dimensions together.
5. Keep the glass branch independent so the bottle still generates without a handle. See [repeating the finished ornament](PCGUtilsDynMesh/ModelingWithBuilders.md#reuse-the-idea-on-a-potion-bottle) for the bead, twist and array.

**Try three edits.** Widen the glass shoulder and watch the copied section follow. Reshape a free end and check that the glass stays put. Change Path Width on the child and check that only the metal thickens. The artist can select one component to edit both the handle's shape and its thickness.

## Shared path controls

PCG path components share the following controls. The table gives the default output names and extraction switches in the shared path settings. Existing graphs can override them. **The data domain tells you where an extracted value lives. The extraction switch determines whether it is written.**

| Component control | Default attribute | PCG type | Extract by default |
|---|---|---|---|
| Path Processor | `@Data.ProcessPathGraph` | Soft object path to a graph | Yes |
| Path Group | `@Data.PathGroup` | Int32 | Yes |
| Path Name | `@Data.PathName` | Name | No |
| Path Density | `@Data.PathDensity` | Float | No |
| Path Color | `@Data.PathColor` | Vector4 (RGBA) | No |
| Path Height | `@Data.PathHeight` | Float | No |
| Path Width | `@Data.PathWidth` | Float | No |

Keep a value on `@Data` when it describes the whole path. When downstream nodes need values on individual points, use the **Apply Path Attributes** subgraph (`Content/PCG/Paths/ApplyPathAttributes`). It can factor point scale Y into width and Z into height during the transfer. This lets an artist vary thickness along a path while keeping one overall width control. Check for a second scale multiplication downstream if the taper looks exaggerated.

## Fractures — draw the route and reuse the roughness

See [Tennis court cracks](TennisCourtFracture.md) for a four-pass example that brings a mesh-derived path into the same stream as the splines.

Assign a reusable noise graph such as the sample's *Noisify Path* to one spline's Path Processor. Leave the other spline's processor unset. Keep both control paths simple enough to redirect with a few edits.

![Two editable fracture paths with sparse white spline controls](PCGUtilsDynMesh/Images/FractureControls.png)

*The control points describe where the cuts travel. The artist can move a bend without redrawing the small irregularities.*

The component supplies a graph reference. Run **Apply Path Processors** (`Content/PCG/OverrideGraphs/ApplyPathProcessors`) before the fracture operation to obtain the processed geometry.

```text
Get PCG Path Data → Apply Path Processors → Fracture | Path → GC | Fracture
                              └──────────→ Subdivide → Selector | By Distance
```

![Purple angular crack and irregular cyan-yellow boundary beside the graph that processes both paths](PCGUtilsDynMesh/Images/FractureProcessors.png)

*The purple crack follows the unprocessed path. The irregular boundary between cyan and yellow follows the noisy path. Both the fracture and the distance selector start from the processed output, so the selection follows the actual cut.*

**Check the result** by toggling the processor on one component and inspecting the path immediately before Fracture | Path. If the cut stays straight, check that the graph reference was extracted and that the fracture reads the processed output. If only the selection misses, trace its branch back to the same output.
