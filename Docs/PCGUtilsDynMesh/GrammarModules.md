# Builders as grammar modules

Built 2026-12-20. Builders can be the modules of the engine's shape grammar nodes: `Subdivide Segment`, `Subdivide
Spline` and `Duplicate Cross Sections`. PCGKitchen writes the table those nodes read and places the right Builder on
each point they make. It adds no grammar code of its own.

| Node | In | Out |
|---|---|---|
| `Builder \| To Module Info` | Builders | one attribute set, a row per Builder |
| `Builder \| Set Module Info` | Builders | the same Builders, with the values in their `@Data` |
| `DynMesh \| Copy Builders`, Mode **Builder On Points** | points from a grammar node | DynMesh per point, plus the points that have no Builder |

The two Builder entries are one node (`Output`: Module Info or Builders).

## The usual graph

```text
Builders -> Builder | To Module Info -> Subdivide Segment (Modules Info pin) -> Copy Builders (Builder On Points) -> DynMesh
                                                                                     |
                                                                                     +-> No Builder -> Static Mesh Spawner
```

On the grammar node:

- Tick **Forward Attributes From Modules Info**, so every point carries its row, `Builder` path included. Forwarding only
  works while the symbol attribute is called `Symbol`.
- Under **Attribute Names for Module Info**, tick **Scalable**, or every module is fixed.
- Pick the same axis as the module table (Subdivide Spline always uses X).

## A row of the table

| Attribute (setting) | Type | Value |
|---|---|---|
| `Symbol` (Symbol Attribute Name) | Name | the Builder's `@Data.Symbol`, or `Symbol Prefix` + input index (`Builder0`) |
| `Size` (Size Attribute Name) | double | the Builder's length on the axis, see below |
| `Scalable` (Scalable Attribute Name) | bool | whether the module may stretch on the axis |
| `DebugColor` (Debug Color Attribute Name) | Vector4 | optional (`Output Debug Color`), a colour picked from the symbol |
| `Builder` (Builder Attribute Name) | Soft Object Path | the Builder, kept alive by the PCG component |

With several **Axes** ticked, each size and scalable attribute gets a suffix: `Size_X`, `Size_Z`, `Scalable_X`. Tell
the grammar node which one to read.

## Size and Scalable

For one Builder, with Size Source From Builder:

- **Size** = the Builder's mesh length on the axis, as authored + its fitting's Padding Min and Max on that axis + the
  node's Padding. Fitting takes the Builder's padding off the seed box, so the module needs it back.
- **Scalable** (From Fitting) is on when the axis is fitted with **Fill**. Min, Max and Average count as off, with a
  warning: they can leave the mesh shorter than its module.
- A size of 0 or less is an error naming the Builder: the engine's grammar would stop without saying why.
- A symbol with a space or any of `, : [ ] < > { } * +` is an error. Two Builders with one symbol: the first is kept, with a warning.

**Merged Builders** place each part by its own fitting, so each part is measured. `Merged Size` picks the module's size
from the parts: Longest (the default), Shortest, Average or First. Scalable is on when any part fills; with First, it is
the first part's. A process over a Merge (a Bevel after it) is measured by the Merge's parts. A part with no fitting of
its own (Retarget, Mirror Object) is measured whole and counted as not scalable, with a warning. To treat two merged
Builders differently, use two nodes and merge the attribute sets.

## Values a Builder carries

With **Preserve Module Info** on (the default), a Symbol, Size, Scalable or Debug Color already in the Builder's `@Data`
(under the names above) is used as it is, and only what is missing is worked out. No padding is added to a carried size.
So any attribute node can name or size a Builder, and `Builder | Set Module Info` can write the values once and travel
with the Builder. A merged Builder carries its first part's `@Data`.

A wrong type is an error naming the attribute: Symbol takes Name or String, Size a number, Scalable a Boolean or Integer,
Debug Color a Vector4 or Vector.

## Copy Builders: Builder On Points

The Builders pin goes away. Each point's `Builder` path (Builder Attribute Name, Soft Object Path or String) names its
Builder, which is placed on it as in Seed Points mode, with the same Output Mode choices.

- A point with an **empty path** goes, unchanged, to the **No Builder** pin. Put static mesh modules in the same grammar as
  extra rows with a mesh path attribute and no `Builder`, and send No Builder to a Static Mesh Spawner.
- A path that names no loaded Builder is an error giving the count and the first point.
- Choosing this mode in the editor switches **Seed Scale** to **Bounds Only**: the grammar gives a stretched module its
  minimum box and a scale, and Bounds Only fits filled axes to the scaled box while a part that does not fill (an end
  flange) keeps its length. Apply To Bounds would stretch it.
- The node is not cached in this mode: a path does not say whether the Builder behind it changed.

## How long a stored Builder lives

PCG metadata has no object reference. `To Module Info` therefore hands each Builder to an object owned by the PCG
component (`UPCGUtilsStoredBuilder`, kept by a managed resource) and writes its path. It lives until the component
generates again or is cleaned up, and is never saved, so use the points in the same generation. The path is named after
the Builder's content and the node, so an unchanged graph gives the same paths each time. For the same reason as Pack,
`To Module Info` is never cached; `Set Module Info` is.
