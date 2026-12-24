# Cache Result

Status: built 2026-12-13. Compiled and covered by automation tests (`PCGUtils.DynMesh.ResultCache`). Not yet timed on a real graph.

## What it is

`Cache Result` is a setting under the **Optimizations** header of DynMesh process nodes. With it on, the node keeps its result and hands it out again while nothing the node reads has changed. The node then costs one hash of its input and one mesh copy, not its own work.

It is **off by default**. Turn it on for a slow node whose input rarely changes while you work on something after it. The typical case is a Remesh, Decimate or Subdivide straight after `Get Static Mesh Data`.

Leave it off for a fast node. Hashing the input takes one pass over the whole mesh, so on a transform or a material assignment the cache costs more than it saves. Each node with it on also holds one stored mesh per input.

## What is compared

A stored result is reused only when all of these are the same as when it was stored:

| Compared | How |
| --- | --- |
| The node's settings | Every saved setting, with override pins applied. Inline sub-objects (a Modifier stack) by content. Not the settings object's name or its transient `UID` (see below) |
| The mesh on the main input | By content: vertices, triangles, every attribute layer, which element IDs are in use, the material list |
| A selection on the main input | Its element type and its elements |
| The input's `@Data` attributes | Names, types and values, except the two mesh identity attributes |
| The input's tags | All of them |
| Everything on the node's other pins | Meshes and selections by content. Selectors, Builders, Painters, points and splines by their own content hash. Any other data type only matches the very same object |
| The PCG actor's transform | Mesh space is the actor's local space, so moving the actor rebuilds |
| The seed | Always |
| How many inputs the node has, and which one this is | An operation is told both |

A mesh that an upstream node built again is still a match when its content is the same. That is the point: `Get Static Mesh Data` hands over a new object on every run.

Settings are hashed as a saving archive, as a delta against the class defaults, skipping transient properties. Until
2026-12-22 the hash also read the settings object's own name (`UObject::Serialize` writes it for an archive that neither
loads nor saves) and `UPCGData::UID`, so a node whose overrides were connected, for which PCG makes a fresh copy of the
settings on every run, never found its result. `PCGUtils.Fracture.Operations.Path.CutterCacheSettingsHash` covers it.

## What is not compared

- **Anything the node reads that is not a setting and not on a pin.** A search of every PCGUtils module for level queries (traces, sweeps, overlaps, actor iteration, landscape) found none in a DynMesh process node; the only one is in `GC | Project Bones`, which is not a process node. A node that reads the level must return false from `SupportsResultCache()`.
- **The contents of an asset a setting points at.** The asset's path is compared, so pointing the setting at another asset rebuilds, and editing the asset itself does not.
- **The plugin's code.** After changing what a node's operation does, raise `PCGUtilsDynMeshProcessResultCache::FormatVersion` in `PCGUtilsDynMeshProcessBase.cpp`, or restart the editor: the cache is not saved to disk.

If a mesh looks wrong and a node before it has `Cache Result` on, run `pcgutils.DynMeshResultCache.Enabled 0` and regenerate. If the mesh changes, the cache reused something it should not have.

## What a reused result carries

The same things a built one does. The mesh and the operation's `@Data` writes come from the stored result. These are redone for the input the result is reused for:

- The mesh identity (`DynMeshID`, `DynMeshOpCount`), so points or a bound Selector made from the mesh earlier in this run still match it.
- Mesh Stats and other inline properties, and the output's tags.
- The Selected output, the named Selection Outputs and Output Selection Data.

Extra outputs (a second mesh pin, companion data) are stored and emitted again with the result.

## What is never stored

- A run that logged a warning or an error on the graph. The node runs again next time, so the message shows every time.
- A Builder input. A Builder is not built by the process node, so there is nothing to keep.
- A result larger than the whole memory limit.

## Other users of the same memory limit

`Fracture | Path` keeps its finished cutter here when its **Cache Cutter** setting is on (Optimizations, advanced, off by
default). It is not a DynMesh result but an immutable payload (the combined cutter, the grout channels and the per-path
cutters) counted at its full size under the same `MaxMegabytes`, dropped by the same `Clear`, and counted in the same
`LogStats` line. The key is every setting of the node, every path by content in order (point transforms, metadata entry
keys and the data's full content CRC; splines by content) and the actor transform. See `Docs/GCFracturePerformance.md`.

The cache takes a lock around its bookkeeping, so a node running on a worker thread can use it. Lowering `MaxMegabytes`
drops what no longer fits at once; `0` stores nothing. `LogStats` also reports the peak held since stats were reset.

## Which nodes have it

Every node that runs through the process base's own executor. The row is hidden on nodes whose element runs its own loop over the inputs:

- DynMesh | Boolean and the other two-operand nodes (`UPCGUtilsDynMeshOperandProcessBaseSettings`)
- DynMesh | Sample
- DynMesh | Selection To Paths
- DynMesh | Route Path, DynMesh | Trace Surface Path
- DynMesh | Apply Points By Vertex ID
- DynMesh | Project Points
- DynMesh | Separate Islands, DynMesh | Separate Selection

Boolean is the one worth adding next. It needs the same lookup and store placed in the operand executor.

## Console

| Command | Effect |
| --- | --- |
| `pcgutils.DynMeshResultCache.Enabled 0` | Every node runs every time, whatever its setting |
| `pcgutils.DynMeshResultCache.MaxMegabytes` | Memory limit for all stored results together. Default 1024. Least recently used results are dropped past it |
| `pcgutils.DynMeshResultCache.Clear` | Drops everything stored |
| `pcgutils.DynMeshResultCache.LogStats` | Logs how many results are held, their size, and the reuse counts |

`Log LogPCGUtilsDynMesh Verbose` adds one line per execution of a node with the setting on: how many inputs were reused and how many were stored.

## Limits to know about

- **It does not skip the nodes before it.** PCG runs nodes in order, so a node can only save its own work. In a chain of slow nodes, each one that should be skipped needs the setting on, and each holds a mesh.
- **A bound Selector on the Selector pin usually prevents reuse.** A bound Selector is tied to the mesh object it was made from, which is new on every run. The node still works; it just rebuilds.
- **The cache is dropped when the editor closes.** Results that could keep a level's objects alive are dropped when that level is unloaded.

## How it works

`FPCGUtilsDynMeshProcessBaseElement::ExecuteInternal` has three passes: prepare, execute, emit.

1. Before the prepare pass, everything that is the same for all inputs is hashed once.
2. In the prepare pass, each input adds itself to that hash to make its key. On a hit the slot is filled from the stored result (`PCGUtilsDynMeshProcessResultCache::Restore`) and marked so the execute pass skips it. The input mesh is not copied.
3. After the execute pass, each built result is copied into the cache (`Store`) before the emit pass writes the identity and properties onto it.
4. The emit pass is unchanged and treats both kinds of slot alike.

| Piece | File |
| --- | --- |
| `FPCGUtilsDynMeshHasher`: 128-bit content hash that is also an `FArchiveCrc32`, so every existing `AddToCrc` feeds it | `Public/Geometry/PCGUtilsDynMeshContentHash.h` |
| `FPCGUtilsDynMeshResultCache`: the store, its memory limit and console commands | `Public/Geometry/PCGUtilsDynMeshResultCache.h` |
| The setting, `SupportsResultCache()`, the lookup and the store | `Public/Elements/PCGUtilsDynMeshProcessBase.h`, `Private/Elements/PCGUtilsDynMeshProcessBase.cpp` |
| `PCGUtilsDynMeshIdentity::CopyFrom` | `Public/Data/PCGUtilsDynMeshIdentity.h` |

The engine's own PCG cache is not used. It keys DynMesh data by object, counts a mesh as almost no memory, and a hit runs no node code, so the mesh identity could not be brought up to date.

## Adding it to a node with its own executor

1. Hash the node and each input the way the base does (`FPCGUtilsDynMeshHasher`), including every pin the executor reads.
2. Look the key up before copying the input, and store after the operation and before anything is written onto the result that depends on the run (identity, properties).
3. Hand out copies only. A stored mesh is never emitted.
4. Remove the node's `SupportsResultCache()` override.
