# Painter — procedural masks and material variation

A pile of rock debris can share one mesh and material. Paint a tint variation across the mesh once, then let each instance choose limestone, basalt or a different palette. The painted pattern stays attached to the rock as you turn it over. The material decides what the values mean.

Painter grew out of a set of Blender scripts for authoring vertex masks. The same idea works anywhere a PCG operation needs a value at a position. **A Painter describes how to calculate a value. Its consumer decides what to do with it.**

## First mask — weather the bottom of a rock

Give the material a blend between a clean surface and a weathered surface. Read vertex red as the weathering weight, with 1 fully weathered. Keep the other channels available for other controls.

1. Add **Painter | Linear Gradient**. Choose mesh-local coordinates, Axis `(0,0,1)`, **Bounds Relative** origin and **Origin Alignment** Min. This puts zero at the lowest projection of the mesh along its local up axis, even if the pivot is halfway up.
2. Turn **Distances Relative To Bounds** off *after* choosing the origin. Set Start Offset to 0 and End Offset to 30 cm. Use linear falloff and enable **Invert**. The bottom is now 1, the middle of the band is 0.5 and everything 30 cm or more above the bottom is 0.
3. Connect the Painter to **DynMesh | Paint Vertex Color**, feed the rock into the mesh input and enable only R in **Write Channels**. Preview vertex red in the material before adding the other masks.
4. Try a taller rock. A 30 cm weathering band stays 30 cm tall in the selected space. For weathering that follows the proportions of the rock, use relative distances instead.

### Three useful gradient placements

Keep Bounds Relative, Min and the same axis. The table describes placement before inversion. Set both offsets explicitly when enabling them.

| Intent | Distances Relative To Bounds | Start / End Distance Relative | Use Absolute Distances As Offset | Start / End Offset (cm) |
|---|---|---|---|---|
| Bottom through the first 30 cm | Off | — | — | 0 / 30 |
| Middle half of the mesh | On | 0.25 / 0.75 | Off | — |
| From 1 m above the bottom to the top | On | 0 / 1 | On | 100 / 0 |

On a 400 cm mesh the last two ranges are 100–300 and 100–400 cm. Try the last recipe on a mesh taller than 100 cm so the endpoints remain distinct and ordered. For a tilted band, change the axis. The span is measured along that direction. **Radial Gradient** measures from a point and **Cylindrical Gradient** measures from a line, useful for a halo around a bolt or wear around a post.

## Build a material one channel at a time

Decide which values should vary across a triangle, which identify a surface, and which belong to the whole instance. Here is one possible channel layout.

| Input | Meaning | Example source |
|---|---|---|
| Vertex R | Weathering weight | Inverted linear gradient |
| Vertex G | Tint variation within a surface | Random Value By Mesh Island |
| Vertex B | Surface row code | Selection Switch with constant branches |
| Vertex A | Existing mask owned by another tool | Leave unwritten |
| Per Instance Custom Data | Palette or finish choice for this instance | Set when spawning and read in the material |

**Random Value By Mesh Island** gives each connected piece a stable value. A rock made of one connected island gets one value. Repeating that mesh repeats its baked colors. Use instance data for differences between copies, or add a spatial field for variation within one connected piece.

```text
Linear Gradient ──→ Blend (Multiply) ──→ R ┐
Bounds Brush ─────↗                        │
Random Value By Mesh Island ───────────→ G ├─ Painter | Combine → DynMesh | Paint Vertex Color
Selection Switch (surface constants) ──→ B ┘                      Write R, G, B
```

- **Blend** combines values at the same sample. Multiplying by a Bounds Brush confines weathering to the brushed area. Remove that multiplier for an uninterrupted band.
- **Selection Switch** picks one of two values or Painters based on a Selector. Chain switches for additional surface classes. **From Selection** supplies a simple membership mask.
- **Combine** packs separate scalar results into color channels. The consumer's **Write Channels** controls which existing channels may change. A selection on the write restricts *where* the write happens.

### Use two channels to address a color atlas

Suppose the material samples an atlas with eight rows. Assign metal, stone and wood logical codes 0/8, 1/8 and 2/8 in B. For a direct texture sample with eight equally spaced rows, decode B to a row and address its center. In this example G supplies U.

```text
row = clamp(round(B * 8), 0, 7)
V   = (row + 0.5) / 8
U   = saturate(G)
```

Metal samples V = 0.0625, stone 0.1875 and wood 0.3125. The illustrative codes above encode **row identity**. If your mesh already stores centered UVs, sample them directly. Use the actual sampled texture height when each curve occupies one texel row. A material function that expects a row index should receive the index instead.

Within the metal curve, reserve U ranges 0–0.2 for bronze, 0.2–0.4 for steel, 0.4–0.6 for silver and 0.6–0.8 for gold. A material parameter or per-instance value can choose a range. Remap the painted variation into that range, for example `U = lerp(0.41, 0.59, saturate(G))` for silver. Leave enough margin for the atlas resolution and filtering.

**Check the boundaries.** A continuous blend benefits from interpolation. A surface ID can produce an unintended third surface when interpolated across a triangle. Give each triangle one consistent code, splitting shared vertices where neighboring surfaces need distinct values. A UV seam alone may still share a painted vertex. Inspect the baked result at lower LODs and account for color quantization. Keep discrete codes out of blur and blend operations.

This approach can keep several surface treatments in one material slot. Draw cost still depends on mesh sections, rendering passes and shader work. Reordering rows or changing the encoding can invalidate painted values. Keep the mapping with the generator and regenerate affected meshes when it changes.

## Reuse a Painter without baking a mask

Try connecting the same gradient to two consumers. Paint red for material weathering and drive **DynMesh | Displace** in Painter mode with Center 0. The second branch uses the field directly. Changing the gradient moves both effects. If both need the original bounds, branch from the same input mesh before displacement.

| Consumer | What the field controls |
|---|---|
| DynMesh \| Paint Vertex Color | Vertex color channels on graph geometry |
| Paint Static Mesh Vertex Colors | Component override colors in the editor. The shared mesh asset stays unchanged. Nanite-rendered components are skipped |
| Point \| Paint | Point `$Color` or an attribute, useful before spawning |
| Selector \| By Painter | Membership determined by the sampled value |
| DynMesh \| Displace | Offset from the chosen scalar or color channel, Center and Magnitude |

Reuse shares the definition. Different consumers can evaluate it separately on different samples. Check target support for topology-dependent Painters. For implementation details see the [Painter API and target reference](PCGUtilsPainter.md).

## Checklist for agents

1. Read the material's existing channel mapping, row convention and instance inputs. Preserve unowned channels.
2. Decide whether the request concerns the field, where it is applied, or how a material decodes it. Edit the corresponding branch.
3. Test two mesh sizes, one known inside/outside selection pair and two instances of the same mesh. Inspect channels separately before judging the final material.
4. For atlas changes, verify the intended curve and U interval after regeneration. Check seams and lower LODs. Report which results were inspected in the editor.

[Design proposals for planar fitting and atlas selection](PainterProposals.md) describe possible extensions.
