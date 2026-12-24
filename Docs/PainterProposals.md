# Design proposals — planar fitting and atlas selection

**Proposed API.** The shared settings, plane generator, atlas resolver and palette asset below are design ideas. For available controls see [Painter](Painter.md).

## Planar fitting

Builder fitting places a volume inside another volume. A linear gradient needs two distances along one direction. Moving an infinite plane sideways does not change which samples lie above it. Once the axis and distance are known, the artist has already positioned the plane.

Existing Bounds Placement uses per-axis alignment, padding and a local transform. Keep it for cases where the complete frame matters. Linear Gradient already supports relative distances and centimeter offsets. A shared resolver would let gradients, plane selectors, DynMesh cuts and slices, and GC planar fracture agree on the same distances.

### Proposed settings and evaluation

| Settings | Expose | Meaning |
|---|---|---|
| Start | Fraction, Offset (cm) | Fraction of projected span from the minimum, plus signed distance |
| End | Mode | Relative exposes Fraction and Offset (cm). Fixed Length exposes only Length (cm) |
| Planar range | Axis, Start, End | A directed interval. Single-plane tools expose Axis and Start alone |

Interpret a constant end as **length from the resolved start**. Moving a 30 cm band then preserves its thickness. An absolute position measured from the bottom is still expressible as relative fraction 0 plus an offset.

Normalize the nonzero axis N in the chosen coordinate space. Project the reference geometry onto N with a dot product. Let L and H be the minimum and maximum projections, and S = H − L.

```text
start        = L + Start.Fraction * S + Start.Offset
end relative = L + End.Fraction   * S + End.Offset
end fixed    = start + End.Length
```

The relative end stays anchored to the frame when Start moves. Use signed offsets without silently clamping them to the bounds. Report zero axes, invalid bounds and collapsed ranges separately. A one-plane operation needs no range check. Preserve existing reversed gradients during migration.

**Choose the reference deliberately.** Projecting the eight corners of a box gives its full span. Projecting actual mesh vertices gives a tighter span on many diagonal axes, as used by Linear Gradient. Let the caller supply the projection interval. Test both on a slanted mesh before migrating saved nodes. Radial and cylindrical falloff need a center or axis line and a radius, so keep their placement controls separate.

### First example — layered rocks

Generate four plane points along local up from 0.2 to 0.9, including both ends. On a box from Z = 0 to 300 cm their heights are **60, 130, 200 and 270 cm**. One point uses Start alone. For more than one, use `i / (count − 1)` as the interpolation fraction.

Place each origin on the line through the frame center parallel to N. Orient local Z along N and use a stable tangent for local X. The origin matters once the artist rotates individual points. Tilt the planes, jitter their height or remove a point, then supply world-space points to the existing planar fracture **Planes** input in Explicit mode. Check the remaining cuts before adding fracture noise.

First acceptance test: a gradient, a between-planes selection and two cut planes should agree at the same distances on a translated, rotated frame. Changing the reference size should preserve fixed length while scaling a relative interval.

## Atlas selection

### First step — Resolve Atlas V Selection

A compact conversion node could accept an **Atlas V Selector** and return a scalar for a Painter. Pick the atlas directly or retrieve it from a material texture parameter. Populate the curve dropdown from that atlas and store the selected curve reference. Recompute the coordinate on generation.

In UE 5.8, `UCurveLinearColorAtlas::GetCurvePosition` returns the curve's zero-based index as a float. For direct sampling of one texel row per curve, resolve `V = (index + 0.5) / textureHeight`. Use the sampled texture's actual height. The number of occupied curves can differ from its capacity. A material expecting an index needs a distinct output convention.

- Report a missing parameter, wrong texture type, missing curve and ambiguous duplicate separately. Check the lookup success flag because row zero is valid.
- Reordering rows requires regenerating and rebaking affected outputs. Test moving a curve from row 0 to row 3 with unchanged texture height, then changing height while keeping its row fixed.
- A material bound to a different atlas can invalidate the result. Show the resolved atlas, curve, index and V together for inspection.

### Second step — a palette data asset

Give each surface or finish a stable GUID, an editable lookup name, a curve and an optional U interval. A palette may also reference the material that samples it. Use GUIDs for saved selections within a palette. Use a semantic key such as `Metal` for substitution between independently authored palettes.

For example, resolve a mesh tag `Material:Metal` or a configured data-domain attribute to the local Metal entry. Resolve Silver within that row to U = 0.4–0.6. Remap a scalar Painter into that interval and pair it with the resolved V. Store the interval mapping separately from any future tool that actually packs several source curves into one curve.

Define precedence for explicit selection, data attribute and tag. Reject conflicting tags and missing keys with the dataset index. Expose configurable attribute names and document their expected types. Verify that renaming preserves a saved GUID selection and swapping palettes preserves a semantic selection even when the GUIDs differ.

Build the direct resolver first. Add the palette when a real asset needs either cross-palette substitution or named subranges. A flipbook may eventually share the identity lookup, but it needs its own frame-to-UV conversion.
