# GC | Fracture and Fracture | Path performance

Status: built 2026-12-22. Phase 1 (parallel collections, parallel path building, cutting off the game thread) and the
opt-in cutter cache are compiled and covered by automation tests. Measured on a test fixture and on the samples'
`ONB_Fracture_Path` scene; see Results.

## What runs where

**GC | Fracture** works in three steps:

1. **Prepare**, on the thread PCG gave the node: validate settings, gather the fracture operations, copy each input
   collection (`CreateMutableCopy`), make sure every bone has an id and resolve each operation's selection. Nothing
   here is slow.
2. **Solve**: every operation, in priority order, on each collection. Each collection is independent, so with two or
   more they are solved at once (`ParallelFor`), one collection per job. Within one collection the operations stay in
   order, since each one cuts what the previous one made. Solving creates no UObject and logs nothing; anything to
   report is stored in the collection's slot.
3. **Publish**, back on the node's thread, in input order: stale-selection warnings, the "no operation succeeded" error,
   `PublishRevision`, bone attributes, the Result selector and the summary line. Output order, ids, tags and messages
   are the same as running the collections one after another; `PCGUtils.Fracture.Parallel.MatchesSerial` compares
   every bone, face count, material and bone attribute against the serial run.

**Off the game thread.** PCG's executor runs any node that is not main-thread-only on whichever thread is free, and
the game thread is often free, so a 2 s cut could stall the editor for 2 s. When GC | Fracture finds itself on the game
thread inside a graph execution, it launches the Solve as a task, pauses (`bIsPaused`) and returns. The game thread
goes on with other nodes and with the editor. When the task finishes it schedules the node to resume on the next
tick, and Publish runs then. Cancelling the graph sets a cancel flag that the solve checks between operations and waits
for the task, so nothing outlives the context. Only Prepare and Publish, both a few milliseconds, run on the game
thread.

**Fracture | Path** builds one closed channel per path, then joins them into one cutter and self-unions it. With four
or more paths the per-path parts are built at once; they are joined in path order, and any path error is logged in
path order, so the result and its messages match a serial build (`PCGUtils.Fracture.Parallel.PathCutter`). The join
and the self-union are one job and stay serial; on the sample they are most of the node's time.

## Switches

| Switch | Effect |
| --- | --- |
| GC \| Fracture **Disable Parallel** (Advanced) | Solves this node's collections one after another. Not overridable |
| `pcgutils.ParallelInputs 0` | The same for every node that honours it, Fracture \| Path's path building included |
| `pcgkitchen.Fracture.Background 0` | GC \| Fracture solves on the thread it was given, game thread included |
| `pcgkitchen.Fracture.Background 1` | Default. Solve as a task only when on the game thread inside a graph execution |
| `pcgkitchen.Fracture.Background 2` | Also outside a graph execution (tests; the caller must release the context) |
| Fracture \| Path **Cache Cutter** (Optimizations, advanced) | Keep and reuse the finished cutter. Off by default. Not overridable |

Serial comparison: `pcgutils.ParallelInputs 0` and `pcgkitchen.Fracture.Background 0` together give the old behaviour.

## Cache Cutter

With **Cache Cutter** on, Fracture | Path keeps its finished cutter (the combined mesh, the grout channels and the
per-path cutters, all immutable and shared) and reuses it while nothing that shapes it changed. The factory it outputs
is still a new object every run; only the meshes are shared.

The key is a 128-bit content hash of:

- every saved setting of the node, overrides applied, not the settings object's name or transient fields;
- the actor transform the paths are brought in with;
- the number of paths and, in order, each path: for point data every point's transform and metadata entry key plus the
  data's full content CRC (attributes included); for a spline its full content CRC; any other data its unique id.

So a path that changes anywhere, a middle point included, builds the cutter again, and so does reordering paths, any
width, depth or cross-section change, or moving the actor. Equal bounds or point counts never match on their own
(`PCGUtils.Fracture.Operations.Path.CutterCache` moves an interior point and keeps the bounds).

It lives in the DynMesh result cache (`Docs/PCGUtilsDynMesh/ResultCache.md`), under its one memory limit, so there is no
second budget to tune:

| Command | Effect |
| --- | --- |
| `pcgutils.DynMeshResultCache.MaxMegabytes` | Limit for everything the cache holds. Least recently used entries go first; lowering it drops what no longer fits at once; 0 stores nothing |
| `pcgutils.DynMeshResultCache.Enabled 0` | Nothing is looked up or stored, whatever the node settings |
| `pcgutils.DynMeshResultCache.Clear` | Drops everything |
| `pcgutils.DynMeshResultCache.LogStats` | Entries, size, peak size, reuses, builds, stores, drops |

An entry is counted at its full size: every vertex, triangle and edge array and every attribute layer of each mesh. It
is session-only and editor-only, holds no UObject, and is safe from a worker thread (the cache locks its bookkeeping,
never a build). Two runs that build the same key at once both build, and the second store replaces the first; both
results are identical, so either is correct.

Whole collections are not cached. A collection's identity (`StateId`) is new on every publish, so caching one would also
need every downstream node to stop treating it as new; see "Not done".

## Results

**Test fixture** (`PCGUtilsPerf.Fracture.PairedPath`: two 200 cm tiles, a 10-path Fracture | Path then a 24-site
Uniform Voronoi on each; 5 runs per mode, outputs identical in every run):

| Mode | Median wall | Node's own thread | Collections cutting at once |
| --- | --- | --- | --- |
| Serial | 1.37 s | 1.37 s | - |
| Parallel on the calling thread | 1.12 s | 1.12 s | 0.94 s |
| Parallel in the background | 1.16 s | 0.001 s | 0.93 s |

`PCGUtilsPerf.Fracture.PathCutterCache` (the same 10 paths): building the cutter 0.075 s, reusing it 0.001 s, after one
path moved 0.117 s (a full rebuild: the cutter is one mesh). 5 MB held.

**Sample scene** (`ONB_Fracture_Path` in an isolated copy of the samples project running these binaries, NullRHI,
`generate_local(True)` until the generated callback, nothing saved; 2026-12-22):

| Run | Median | Longest single frame (median) |
| --- | --- | --- |
| Serial (`ParallelInputs 0`, `Background 0`) | 33.3 s | 8.1 s |
| Default (parallel, background) | 31.5 s | 3.4 s |
| Default + Cache Cutter, unchanged | 23.6 s | 3.1 s |
| Default + Cache Cutter, downstream-only edit (GC To DynMesh) | 23.5 s | 2.7 s |
| Default + Cache Cutter, one Fracture \| Path node's width edited | 23.6 s | 2.9 s |

Cache after the run: 10 entries, 45 MB, 14 reuses, 10 builds.

The machine was busy that day: the plugin as installed in the samples (no change from this work) took 27.4 s on the
same scene, against 5.75 s in the 2026-12-21 investigation, for the same output (identical face counts). Compare rows
with each other, not with that baseline. In a trace, the cutter self-union took about 6 s per Fracture | Path node and
the engine mesh cuts 2-11 s each; both are engine code. Running several of those cuts at once (PCG already runs nodes
on the game thread and two workers) made each one slower, which is why parallelism gains little wall time on the scene
while it does on the fixture. What it reliably buys is the game thread: the longest frame drops from about 8 s to 3 s.

## Not done, and what would help next

- **The self-union of the path cutter** is the largest single cost on the sample and is one serial engine call
  (`FMeshSelfUnion`). Cache Cutter removes it when paths do not change. Unioning each path's channel only with the
  channels it overlaps would shrink it when they do.
- **The engine mesh cut** (`CutWithMesh` / `CutWithCellMeshes`) sets up two cells for a single cutter and loops surfaces
  serially, so one large collection cannot use many cores. Splitting a collection's target bones into independent
  groups and cutting the groups at once would, but needs care with bones that share a cutter surface.
- **Too many concurrent cuts.** PCG, parallel collections and the background solve can together start more large cuts
  than help. A shared limit on concurrent heavy cuts would likely beat both serial and unbounded.
- **Classifying pieces after a cut** (grout, density, bone attributes) runs per collection, in series inside it.
- **Native PCG caching misses everything upstream** in the sample: `Get Actor Data` logs a sanitized-tag warning and a
  node with a warning is never cached, and every GC publish has a new `StateId`, so one re-executed node makes every
  later GC node miss. Fixing the sample's tags (and its unlinked reroute) is a sample change.
- **Whole-collection caching** is deferred: it needs a content identity for collections that downstream nodes accept
  in place of `StateId`.
- **The remaining 3 s frame** on the sample is not a fracture node in background mode; a trace with Cache Cutter on
  would show which node it is.
