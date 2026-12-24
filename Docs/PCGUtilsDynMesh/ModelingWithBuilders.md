# Modeling with Builders

A **Builder** is a mesh that carries instructions for fitting it into a space. You design the shape once. Each time you use it, the target supplies a frame and bounds that tell it where to go and how much room it has.

Imagine a row of columns under a sloping roof. The shafts need different heights, but the stone bases should all be the same thickness. Give each column a point whose bounds reach from floor to roof. Send the same three Builders to every point. The shaft stretches, the base sits on the floor, and the capital meets the roof.

![Columns of different heights and widths inside white wireframe point bounds](Images/BuilderBounds.jpg)

*Read the white boxes as the available space. Look at the thickness of the bases as the boxes change height.*

## Try it with one point

For an artist-facing tool, [drive this point with Blueprint widgets and a PCG Marker](../ArtistControls.md). The same guide shows how to author the bottle's glass and metalwork with linked splines.

Use a point with unit scale and local bounds from `(-50, -50, 0)` to `(50, 50, 300)` in centimeters. Its center is 150 cm above its origin. This makes it easy to see what alignment to a face does.

1. Make a `Builder | Cylinder` for the shaft and a `Builder | Box` for the base. Give the box a native height of 20 cm. Keep **Output DynMesh** off.
2. Set **Scale To Fit** to **Individual** on each. Use the table below. Leave X and Y centered. For the shaft, center Z as well.
3. Branch the base through a DynMesh Transform that turns it upside down (180° around local X). Add `Builder | Refit` after the transform. Enable **Justification** and override only **Justify Z**. Set **From** to **Max** and **To** to **Same**. A plain box looks identical flipped. Try a stepped base to see the molding reverse.
4. Feed all three branches to `DynMesh | Copy Builders` with the point as the seed. Choose one mesh per seed to keep each column together.

| Part | Scale X / Y / Z | Padding Min | Padding Max | Z alignment | Expected Z range |
|---|---|---|---|---|---|
| Shaft | Fill / Fill / Fill | (8, 8, 20) | (8, 8, 20) | Center → Same | 20–280 |
| Base | Fill / Fill / None | (0, 0, 0) | (0, 0, 0) | Min → Same | 0–20 |
| Capital | Inherit base | Inherit | Inherit | Max → Same | 280–300 |

```text
Cylinder ──────────────────────────────────────┐
Box ──┬────────────────────────────────────────┼── Copy Builders
      └── Transform (flip) ── Refit (Z only) ──┘        ↑
                                                 seed points
```

**Try changing just the point's upper Z to 450.** The base stays at 0–20, the shaft reaches 430, and the capital occupies 430–450. If the base gets taller, check its Z scale mode. If the capital stays at the bottom, check which justification axis Refit overrides.

### How fitting makes this work

Fitting relates two frames. The source is the mesh in its own coordinates. The target might be a point box, a path segment or the bounds of the primary mesh in a Boolean. The scale and alignment controls follow PCGEx staging. PCGKitchen adds independent padding on the two ends of every axis.

- **Padding** changes the available box first. Positive values move a face inward. Negative values extend it outward. The lower corner becomes `Min + Padding Min` and the upper corner becomes `Max − Padding Max`. The shaft gets 84 cm across and 260 cm of height. Make the upper Z padding 35 to reserve more space at the top alone.
- **Scale To Fit** determines which dimensions follow that box. **Fill** stretches an axis to span it. **None** keeps the authored size. **Uniform** applies a common scale factor when proportions matter. Padding alone won't shrink a part on an unscaled axis.
- **Justification** chooses which source landmark lands on which target landmark. **Min → Same** puts the bottom on the bottom, even with a centered pivot. **Max → Same** hangs the capital from the top. These are local directions, so a rotated point can carry the whole assembly.

Keep each padded span positive. If the point is narrower in X than Y, independent Fill turns a round shaft into an ellipse. Use a square cross section when you want a circle.

## Add detail before fitting the shaft

![Five column shafts with wavy, straight and spiraling bands](Images/ColumnDetails.jpg)

*Compare the path of each stripe with its cross section. You can change those two features independently.*

Build a cutter at a convenient working size. Let the shaft determine its final placement. This gives you two distinct fitting steps.

1. **Lay out the ornament.** Use a PCGEx circle generator to distribute detail points around the shaft. Set their extents after generation. The circle radius sets the distance from the column axis. The point extents control the size of each fitted detail. With Fill and no padding, a 3 cm radial extent gives a 6 cm diameter.
2. **Shape the run.** Rotate successive path points about the shaft axis as height increases for a spiral. Vary the angle with noise for a wavering groove. In [Extrude Along Path](ExtrudeAlongPath.md), use Mesh mode and connect the detail Builder to **Builder**. Match **Forward Axis** to the length of the detail. The node fits a copy per segment and welds neighboring sections. Check Width and Height here if the sweep differs from your point copies.
3. **Cut the shaft.** If the assembled cutter is DynMesh data, wrap it with `DynMesh | To Builder`. Feed the shaft Builder to **InA** and the cutter Builder to **InB** of `DynMesh | Boolean` in Subtract mode. The cutter fits against the primary mesh's bounds. Start centered with Fill on all axes. Adjust XY padding so the cutting solids straddle the shaft surface. A cutter entirely outside leaves no groove, and one entirely inside can leave a hidden cavity.
4. **Fit the detailed shaft into the column.** Put `Builder | Refit` after the Boolean. Apply the shaft padding from the table to this branch, then send it to Copy Builders alongside the base and capital. The grooves now travel with the shaft. Keep the end pieces separate until placement so they retain their thickness.

A taller final fit also stretches the pitch of an existing spiral. For a consistent pitch across very different heights, generate the path with a turn count based on usable shaft height before cutting. Fit a shape close to its intended proportions when fine detail matters.

### Make the cutter replaceable

Expose an optional **Detail Builder** input on the column subgraph. Use an internal cylinder when the pin is empty. When connected, route the supplied Builder through the same detail placement branch. Try a box, a star or a multipart ornament. Keep the placement rules in one place with Refit if callers should share them.

A useful first test is to swap a large star for a small cylinder while keeping the path fixed. Check the groove width, depth and orientation. Fitting matches bounds. A star's tips and a cylinder's curved sides can intersect the shaft differently even at the same width.

## Reuse the idea on a potion bottle

![Gold strands on a bottle with round tips, a visible guide path and control bounds](Images/BottleDetails.jpg)

*Follow one gold strand up to its round tip. That strand and its tip are the unit to repeat.*

Build one strand along the bottle profile. Fit a sphere Builder to a point at the end of the path. Adjust the endpoint bounds to size the bead independently of the strand. Combine the strand and bead, apply the twist, then use Array in Circle mode around the bottle axis. Changing the array count repeats the finished ornament. Changing the endpoint bounds edits every bead.

## Which node should I reach for?

| Intent | Node |
|---|---|
| Give an existing mesh fitting rules | `DynMesh | To Builder` |
| Change the fitting on just one branch | `Builder | Refit` |
| Fit to a specific second Builder | `Builder | Retarget` with its Target pin |
| Place several parts independently on the same points | `DynMesh | Copy Builders` |
| Fit several parts as one object | `DynMesh | Merge` before Refit |
| Take the mesh at its own size and discard fitting | `Builder | To DynMesh` |

**Refit needs a target to show a difference.** A seedless preview or To DynMesh can look unchanged. Inspect a placed copy. Refit replaces only enabled settings. Padding Min and Padding Max are each a full vector, so retain existing XY values when changing Z.

### A note on older graphs

Builders can retain the operations that made them. New Copy Builders and Extrude Along Path nodes fit the finished mesh. Older graphs with **Rerun Builder Chain (Legacy)** enabled can fit the starting shape first and repeat the operations per seed. A bevel applied after fitting can keep its authored width, while stretching a finished mesh can stretch the bevel too. Compare two differently sized seeds before changing an older graph.

See [refitting and older graphs](BuilderRefitting.md), [primitive settings](PrimitiveBuilder.md) and the [agent checklist](BuilderAuthoring.md).
