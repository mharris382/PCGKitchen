# Builder Assembly

A **Builder Assembly** is one part of a tool, described on the actor instead of in a graph: a main Builder graph, and a
stack of layers that are cut from it, fused to it, or built beside it. The actor holds the description; three shipped
PCG graphs turn it into meshes. V1, 2026-12-22. The specification it was built to is [BuilderAssemblyV1.md](../BuilderAssemblyV1.md).

A sword tool, for example, has five properties of type `FPCGUtilsBuilderAssembly` (Hilt, Guard, GuardDetail, Pommel,
Blade), and a marker for each: a point whose transform and bounds say where the part goes and how big it is.

## On the actor

Add a property per part:

```cpp
UPROPERTY(EditAnywhere, Category="Sword")
FPCGUtilsBuilderAssembly Guard;
```

In a Blueprint, add a variable of type **Builder Assembly**. In the Details panel a part is one row per entry:

- **Main**: a tick, the graph's title, and the graph picker. The title is the graph's own title override, or its asset
  name made readable. A graph with a color override shows that color as a strip beside the tick. Hover the title for
  the title, the graph's description and its path.
- **Layers**: the same row, with the operation in front of the picker (∪ Union, − Subtract, ∩ Intersect, ◇ Separate).
- Open an entry for its overrides. Each is a group with its own tick, and a group that is off shows nothing:
  **Fitting**, **Transform**, **Material**, **Paint**. A layer also has **Fit Target**.

An entry's graph may be a graph or a graph instance. An instance is run as the instance, so its parameter values are
used. Two entries may use the same asset with different overrides; the asset is never changed.

### What an entry's graph must do

Put one Builder on an output pin named `Out`. It may read an input pin named `In`, which is given the point the
Builder will be fitted to. Start from `/PCGKitchen/PCG/OverrideGraphs/Helpers/BuilderGraphInterface`, which has
exactly those two pins. A graph that gives nothing builds nothing, without an error.

A Painter graph (Paint, Apply Painter) puts one Painter on a pin named `Painter`: see
`Helpers/PainterGraphInterface`.

### Operations

| Operation | With a part built so far | With none |
| --- | --- | --- |
| Separate | Built beside it, on the `Separate` output. The part is not changed | The same |
| Union | Fused to the part | Becomes the part |
| Subtract | Cut from the part | Skipped, with a warning that names the layer |
| Intersect | The part is kept only where the layer overlaps it | Skipped, with a warning that names the layer |

Layers run in order, each on the result of the one before. A layer that is off is passed over and its graph does not
run. With **Main** off, or with no graph, the layers still run: a Union layer starts the part.

### Fit Target

What a layer's Builder is fitted to:

- **Marker**: the part's marker.
- **Main**: the bounds of the main entry once it is fitted and built. These do not change as layers are applied.
- **Accumulated**: the bounds of the part as it is when this layer runs.

Main and Accumulated bounds are measured along the marker's axes. If there is nothing to fit to (Main with the main
entry off, Accumulated before anything is built), the layer is skipped with a warning that names the layer and the
Fit Target.

### Overrides

- **Fitting** replaces the Builder's own fitting, one ticked group at a time: scale to fit, justification, padding.
  These are the settings of `Builder | Refit` ([BuilderRefitting.md](BuilderRefitting.md)).
- **Transform** moves, turns and scales the box the Builder is fitted to, in the marker's own axes. The offset is in
  marker units and is not scaled by the marker.
- **Material**, mode Assign: the material replaces whatever the graph assigned. Mode Write Attribute: the mesh is
  left alone and the material's path is written to `@Data.<Attribute Name>` (default `Material`), for the tool's graph
  to use or ignore.
- **Paint**, mode Apply Painter: the Painter graph paints the mesh's vertex colors. Mode Write Attribute: a number
  (`Double`) or a color (`Vector4`) is written to `@Data.<Attribute Name>` (default `SurfaceID`).
  Mode Set Vertex Color (2026-12-23): the ticked channels (Red, Green, Blue, Alpha) of every vertex are set to one
  number, or to one color's value for each channel. It is a Constant Painter without a Painter graph, for masks such
  as "this whole piece is surface 0.25 in green". A hand-built graph reads it from the row as `bSetVertexColor`,
  `PaintVertexColor` (`Vector4`) and `bPaintRed` / `bPaintGreen` / `bPaintBlue` / `bPaintAlpha`, and feeds them to a
  `Painter | Constant` node set to Color (pins `Color`, `bRed`, `bGreen`, `bBlue`, `bAlpha`).

Material and Paint are applied to each piece when it is built, before it is combined with anything. `@Data`
attributes written on a piece do not survive a Boolean: a part with Union, Subtract or Intersect layers comes out
without them, so write attributes on parts that have only Separate layers, or on the Separate layers themselves.

## Thumbnails

A graph that gives a Builder can show that Builder as its asset thumbnail (2026-12-23), in the Content Browser, in
asset pickers, and as the small picture beside the picker on each entry row.

- **One graph or several:** select PCG Graphs or Graph Instances in the Content Browser, right-click,
  **Update Builder Thumbnail**.
- **Every graph a part uses:** the refresh button at the right of the part's header row. It updates Main's graph and
  each layer's, including entries that are switched off.

Each graph is run once on a throwaway actor. The Builder on its `Out` pin is built the way the Builder preview in the
graph editor builds it (Project Settings > PCG Kitchen > Builder Preview), and a picture of the mesh is stored in the
graph asset. A DynMesh on the pin is drawn as it is. If the graph has an `In` pin it is given one point at the origin
whose bounds are **Builder Preview Seed Size**. A graph instance gets its own picture, made with its own parameter
values.

- The picture is a snapshot. Update it again after changing the graph.
- Updating marks the graph asset dirty. Save it to keep the picture.
- A graph that cannot be drawn keeps the thumbnail it had, and a notification gives the reason: no output pin of
  that name, nothing on the pin, data that is neither a Builder nor a DynMesh, a Builder that fails to build, a mesh
  with no triangles. A graph that reads its actor or its level has nothing to read on the throwaway actor.
- The pin names are project settings: **Builder Thumbnail Output Pin** (default `Out`, required) and
  **Builder Thumbnail Input Pin** (default `In`, optional).

Tests: `PCGUtils.BuilderThumbnails.*`. Run with a renderer (`-RenderOffscreen` instead of `-nullrhi`) they make and
check a real picture; without one they check everything up to the drawing.

## In the graph

```text
your markers for the part ──────────────► Targets ┐
Builder | Get Assembly (Property Name) ─► Main    ├─ Assemble Builders ─► Main, Separate
                                       └► Layers  ┘
```

1. **Builder | Get Assembly** reads the property named in **Property Name** from the actor that owns the PCG
   component. A dotted name reaches into a struct or a component (`Parts.Guard`, `MyComponent.Guard`). It gives the
   main entry as one attribute row on `Main`, and one attribute set per layer that will run on `Layers`. Every mistake
   in the assembly is reported here, one message each, naming the part, the entry and the property
   (`Guard: Layers[2]: Material.Material is not set, …`). The entry or override group at fault is left out and the rest
   of the part still builds.
2. **Assemble Builders** (`/PCGKitchen/PCG/OverrideGraphs/AssembleBuilders`, a subgraph node) builds the part once per
   point on `Targets`.

| Pin | Direction | Holds |
| --- | --- | --- |
| `Targets` | in, required | Points. One part is built per point, in the point's own frame: its position and rotation place the part, its bounds and scale size it |
| `Main` | in | The `Main` output of Builder \| Get Assembly |
| `Layers` | in | The `Layers` output of Builder \| Get Assembly |
| `Main` | out | One DynMesh per target: the main entry with its Union, Subtract and Intersect layers applied |
| `Separate` | out | One DynMesh per Separate layer per target |

Two mirrored markers are two points on `Targets`, the second turned 180°. Each gets its own copy, and a layer's
Transform offset is along that marker's own axes, so the copies stay mirrored.

After Assemble Builders, a tool usually ends with its own default, which never replaces a material a part already
has: `DynMesh | Set Material`, mode **Assign If Unassigned**, with the tool's Default Material and no Selector.

### The other two graphs

Assemble Builders is made of these, and they can be used on their own:

- **Resolve Builder** (`…/OverrideGraphs/ResolveBuilder`): pins `Entry` (one row) and `In` in, `Builder` out. Runs the
  entry's graph and applies its Fitting override. The Builder is not placed: copy it onto a point with
  `DynMesh | Copy Builders`.
- **Apply Builder Appearance** (`…/OverrideGraphs/ApplyBuilderAppearance`): pins `Mesh` and `Entry` in, `Mesh` out.
  Applies the entry's Material and Paint overrides to a built mesh.

The loops are in `…/OverrideGraphs/Helpers` (`Loop_AssembleTarget`, `Loop_AssembleLayer`).

## Coordinate spaces

Each target is assembled in its own frame: the marker at the origin, unrotated, with its bounds and scale. Fitting,
Fit Target bounds, the Transform override and the Booleans all happen there. The finished meshes are then placed once,
at the marker's position and rotation. Nothing inside is placed in world space and moved afterwards, which is why a
rotated actor or a turned marker cannot be applied twice. `Builder | Target Frame` is the node that splits a target
into those two halves (`Local` and `Placement`).

## Attribute names

Every attribute Builder | Get Assembly writes has its name as a setting on the node (**Attribute Names**), with a
tooltip giving its type and meaning. **The three shipped graphs read the default names.** Change a name on the node
only when the rows feed your own graph. The Fitting and Transform columns are named after the override pins of
`Builder | Refit` and `Transform Points`, because the rows are wired to those nodes' `Overrides` pins as they are.
So when Refit's padding and Justify From/To settings moved into Refit Settings (2026-12-23), the default names of those
columns followed: `RefitSettings/PaddingMin/Padding`, `RefitSettings/PaddingMin/bEnabled` (and Max) and
`RefitSettings/Justification/JustifyX/From` and so on. A graph of your own that reads the old names (`PaddingMin`,
`bOverridePaddingMin`, `Justification/JustifyX/From`) needs the new ones, or the old ones typed into **Attribute Names**.

## Changing the shipped graphs

The seven graphs are generated, not hand-made, so that their wiring is reviewable as code. The generator is in the
tests plugin: `PCGUtilsTests/Source/PCGKitchenEditorTests/Private/Tests/PCGUtilsBuilderAssemblyGraphAuthoring.cpp`.
To regenerate, delete the seven assets and run the automation test `PCGUtils.BuilderAssembly.Authoring.SaveSubgraphs`
with `-PCGKitchenAuthorBuilderAssembly` on the command line. Without that switch the test does nothing. A graph
edited by hand is overwritten by the next regeneration, so change the generator.

## Limits in V1

- A marker with a negative scale is not supported as a mirror. Mirror by rotating the marker.
- The Transform override's offset is not scaled by the marker.
- Missing-target and missing-part warnings come from a Print String node inside the layer loop, so the log line is
  prefixed with that node's name. The text itself names the part, layer and property.
- No per-entry graph parameter overrides. An entry that needs different parameters uses a graph instance asset.
  (`UPCGUtilsBuilderAssemblyLibrary::GetEffectiveGraph` is the single place this will change.)

## Tests

`PCGUtils.BuilderAssembly.*` in the PCGUtilsTests plugin: `Fixture.Sword` runs the saved graphs on a PCG component for
a five-part sword on a moved and rotated actor and measures every result in the actor's space; `Validation`,
`GetAssembly`, `HelperNodes` and `Details` cover the parts that need no graph.
