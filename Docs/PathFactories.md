# Path primitives, Create Paths and path Builders

Implementation proposal for Opus · Unreal Engine 5.8 · PCGKitchen

## Start with the sword

A sword grip needs one continuous cord around an oval handle. The original VRMonkeyGolf Atelier graph places eleven separate rings. The example project prototype uses a 221-point helix. Replace that baked list with one editable recipe. An artist should be able to change the turn count, grip length or cord diameter without reauthoring a point list.

1. Make a Spiral factory. Set both radii equal, set a nonzero rise and expose Turns.
2. Feed it to Create Paths with one marker covering the grip between the collars. Fit X and Y independently to the ellipse and Z to the usable grip length. Include the cord diameter in the fit.
3. Inspect the centerline. Sweep a small circular YZ profile around it with DynMesh | Extrude Along Path. Use the existing dark grip finish.
4. Replace the spiral with a braid. Keep the target, material and sweep. Each strand needs its own ordered path, while all strands need one fit.
5. Try the same factory as a Builder. Refit that Builder to a second handle without changing the original.

This example defines success. A graph author can choose the path source independently of placement and independently of what gets built along it. A hand-drawn blade can still use a PCG spline. No conversion of existing spline components is required.

## Public graph contract

Proposed names below are new unless identified as existing. Follow the plugin's AGENTS.md, settings panel and input shorthand conventions. Keep the factory API independent of PCGEx.

| Node | Inputs | Outputs and behavior |
| --- | --- | --- |
| Path Factory \| Circle, Arc, Spiral, Image, etc. | Shape controls, path data, fitting and overrides | One immutable typed Factory recipe. No scene actor required. |
| Create Paths | Factories required, Targets optional point datasets | Paths, one ordered point dataset per path by default. Spline mode emits one spline per path. Use the existing point/spline output conventions and update pin types on mode changes. |
| Create Paths Along Path | Target Paths and Factories required | Distribute fitted copies along each target, optionally bending each copy around its interval. |
| Builder \| From Path Factory | Factories required, Profile or section Builder when demanded by the chosen operation | One ordinary reusable Builder per factory by default. Offer Fill and Sweep palette presets that set the actual mode. |

Use the same typed factory output for all three consumers. Allow several factories on the pin. Do not treat a recipe as point data. A factory may produce zero, one or many paths. Preserve factory input order, then target dataset and point order, then path order. For Create Paths only, no Targets connection means one identity placement in graph-local space, composed with the owner transform once. Connected empty Targets means zero results. For world-space targets use their transforms directly. Never join the end of one path to the beginning of another.

**First vertical slice.** Implement Circle and existing Spiral, Create Paths in point mode, fit to two differently sized markers, then run the existing sweep and DynMesh | To Builder nodes. Establish parity tests before adding the other presets. The final feature includes the direct Builder node, spline output, image paths and all families below.

## Share the implementation with components

- Start at `PCGKitchenComponents` and locate `ShapePathGenerator.h/.cpp`. Today `UShapePathGenerator` returns a single array of positions plus `IsClosedLoop()`. Keep the existing reflected subclasses, serialized property names and instanced component objects loadable. Add a multi-path generation entry point with a default adapter for the old single-array implementation. Move each formula into one shared evaluator callable by both wrappers. No hidden component spawning or component world queries inside the factory.
- Use a plain evaluated batch containing ordered records with `FPCGPathPoint` values, linear/curve mode, closure, stable source index, hole flag, optional parent contour, and resolved path data. Keep positions and frames local to the batch. Preserve spline point type and tangents when available. Keep the legacy single-path provider behavior for old components. Route new multi-path shapes through indexed provider enumeration.
- Put reflected, concrete shape settings on the PCG nodes. Use shared value structs or explicit adapters to the existing UObject properties. Mark every artist-facing shape control `PCG_Overridable`, including booleans, enums, resolution, start angle and image options where supported. Verify actual override pins. A metadata tag on an instanced UObject pointer alone is insufficient. Keep Rectangle Width, spiral rise and PathWidth/PathHeight distinct. Expose the common path settings and fitting controls too.
- Resolve overrides before snapshotting the recipe. Do not mutate a CDO, settings object or shared generator. Generate once per resolved recipe, then transform copies for targets. Include shape type, settings, path data, image revision, sampling, vectorization and fitting in dependency tracking. Bound work before allocation and respect cancellation. Keep UObject access and texture reads on supported threads.
- `PCGKitchenComponents` already depends on `PCGKitchenDynMesh` and `PCGKitchenTextures`. Put provider nodes and the bridge on the Components side or use a lower shared contract. Keep DynMesh free of a reverse dependency. Export reusable conversion helpers from their owning module if needed.

## Match Get PCG Path Data

Read `PCGGetPathData.cpp` (EmitPath and EmitThroughStack), `PCGUtilsComponentData.h/.cpp` and `UPCGUtilPathDataLibrary::GetPathDataFromSettings`. Extract the component-independent output writer. Use the same point and spline helpers, metadata domains, tags and defaults for equivalent settings. A synthetic path has no component owner to query. Never invent a component reference.

| Conventional @Data name | Type | Source and use |
| --- | --- | --- |
| ProcessPathGraph | FSoftObjectPath | Optional processor reference. Apply Path Processors executes it downstream. |
| PathGroup, PathName | int32, FName | Routing and optional label |
| PathDensity, PathColor | float, FVector4 | Authored values or existing density and color fallbacks |
| PathWidth, PathHeight | float, float | Full dimensions in cm. Independent enable flags govern envelope participation. |
| IsClosed | bool | Point-path topology. Also set native spline closure. |
| PathIndex, IsHole | int32, bool | Optional multi-path identity and contour role. Follow the existing single-path omission convention. |

Use `FPathComponentData` for authored values. Preserve the distinction between a value being enabled and the reader requesting extraction. Today the common writer checks extraction switches for width/height and reads the raw values. Do not silently change existing graphs to a new write policy. Offer an explicit factory output preset for enabled dimensions so a sweep can read them immediately. Verify both outcomes. Leave per-point promotion and optional scale multiplication to Apply Path Attributes. Do not run a processor twice.

Every attribute read or written by a new node needs an editable FName setting, default, expected type, meaning and required/optional status in Details. This includes closure, selectors and any optional provenance. The current literal IsClosed in the component reader is a compatibility default, not a naming pattern to copy. Adapt older FString name fields at the boundary. Preserve tags, target actor and applicable @Data. Keep target point attributes distinct from path point attributes. Offer explicit projection for target attributes and diagnose collisions. Preserve metadata when modifying existing data, including interpolation or nearest inheritance on inserted points.

## Fit the batch once

1. Evaluate all local points, then construct stable local frames with X tangent, Y width and Z height. Use parallel transport with a deterministic initial up fallback. Correct residual roll over closed loops. Suppress duplicate seam samples. Handle coincident neighbors before normalization. Preserve deliberate hard corners.
2. Union every path in the factory's local coordinate system, including holes and disconnected strands. For a centerline sample P with unit lateral Y and up Z, include the four corners `P ± Y*w/2 ± Z*h/2`. Disabled dimensions contribute zero. Include point scales once where applicable. Provide **Ignore Path Width and Height for Fitting** on the factory, default off. This flag changes bounds only. Account for curved spline extrema using the same evaluation tolerance as realization. This envelope describes a rectangular section, not arbitrary profile protrusions or miter joins.
3. Use the existing box fitting pipeline, including orientation, min/max padding, scale and alignment. Call it once per factory/target pair. Apply the result to every contour. Never independently recenter holes, braid strands or islands. Recompute tangents after nonuniform scale, orthonormalize frames and account for reflected handedness. Transform positions and tangent vectors differently.
4. For dimension-aware fitting carry effective lateral/up lengths through native point scale relative to the authored dimensions. Keep @Data values in authored units. Under nonuniform scale, project transformed section vectors onto the rebuilt frame and conservatively bound both half axes. A sheared section cannot be represented exactly by two scalars. Document this approximation and test it against the actual sweep. For centerline-only fitting keep authored section dimensions unchanged. Avoid a second width/height multiplication downstream.
5. Support the sword profile case explicitly. A local YZ section consumed as raw profile coordinates must not pick up actor translation. Provide an explicit local profile output option distinct from normal world path output. Test by moving the actor far from the origin.

### Flat dimensions are a first-class case

In `PCGKitchenCore/Private/Details/PCGUtilsFittingDetails.cpp`, ScaleToFitAxis already guards exact zero for Fill by retaining target scale. ScaleToFitAxes has `bIgnoreFlatAxes` for Min, Max and Avg, default false. With it off, a flat axis contributes ratio 1. With it on, aggregate ratios skip near-flat dimensions. Individual Fill still checks exact zero. Use the existing opt-in for paths and add tolerance-safe handling for individual Fill. Preserve legacy defaults elsewhere.

- Classify source spans at or below the fitting tolerance as flat **after** envelope expansion. Such axes contribute no aggregate ratio and cannot acquire thickness by scaling. Align the constant coordinate inside the padded bounds using the requested anchor. Do not replace a zero span by epsilon and divide by it.
- Example: centerline-only XY rectangle 100 × 50 × 0 into 300 × 200 × 80 at unit scale has valid ratios 3 and 4. Min = 3, Max = 4 and Avg = 3.5. Fill Z leaves it planar. Bottom, center and top on [0,80] place it at 0, 40 and 80. A line gets one valid ratio. No valid ratios means translation only, followed by path validity checks.
- A flat target is different. If a requested fill collapses a nonflat source, report it and reject degenerate output for that placement. Reject inverted padded bounds per axis. Preserve mirrored targets without using signed lengths as fit magnitudes.

## Create Paths Along Path

A tower needs four circular windows around its circumference. A second tower uses the same windows on a rising spiral. The artist wants the window centers to climb while every sill remains level. Support both with one node. Keep the ordinary point-target Create Paths node simple.

**Pins.** Target Paths first (required ordered point paths or splines), Factories second (required). Output Paths using the same point/spline writer as Create Paths. Each placement takes a whole factory batch. Fit its union once, then emit a separate dataset for each member. Four placements of a three-strand braid produce twelve paths per target. Preserve holes, closure, tags and source path data. Keep target sizing attributes separate from the source's output attributes. Expose optional target and copy indices as editable int32 @Data names. Use the shared attribute and validation rules above.

### Two distribution modes

Measure cumulative **3D arc length** in cm. Include the last-to-first segment exactly once for closed targets. Ignore zero-length segments when building the lookup. Evaluate splines by distance with a bounded error. Never allocate by control point count or normalized spline key. Let L be valid length. Resolve each factory independently on each target. Expose mode and its applicable controls as PCG overrides.

| Mode | Allocation |
| --- | --- |
| Fixed Count (default) | Count N ≥ 1. Divide L into N equal intervals of length S = L/N. |
| Fixed Distance | Distance D > 0 cm. Show Fit Target Path Length only here, default true. With it on, use N = max(1, floor(L/D + 0.5)), S = L/N. With it off, use N = floor(L/D), S = D. |

Proposed rounding and phase policy: snap ratios within floating-point tolerance of an integer before flooring. With fitting off, center the unused length around the run, leaving half at each end or sharing the remainder across the loop seam. A shorter-than-D target then produces zero complete intervals. With fitting on it produces one. For i in [0,N), start = (L − N×S)/2 + i×S and anchor = start + S/2. Never duplicate the seam. Reject invalid length, count or distance with indexed diagnostics. Check budgets before casting or allocating.

Build a target frame per interval. Its local X span is S, Y span is target PathWidth and Z span is target PathHeight, centered on the anchor. Resolve enabled per-point dimensions by interpolation at the anchor, otherwise use target @Data and then explicit node fallback dimensions. Expose names and units. Diagnose a missing usable dimension when the fit requires it. Keep this frame constant for the copy. Apply padding in target axes. **Distribution allocates space. Fitting determines stretch.** Only Fill on the corresponding remapped axis forces the motif to span that interval. Preserve other scale and alignment rules. Changing count must leave an unfitted motif's authored length intact.

### Reuse Orientation and separate it from target roll

Use the existing inline `FPCGUtilsFittingOrientation` on the element. See `PCGKitchenCore/Public/Details/PCGUtilsFittingDetails.h` and its private implementation. Reuse its validation, axis controls and `FPCGUtilsFittingDetails::ComputeLocalTransform`. Apply the node's orientation to a local copy of the factory fitting settings in place of its orientation for this operation. Preserve the rest. Do not mutate the factory, remap bounds twice or add a second axis picker.

Default for an upright XY motif with local +Z normal: `AxisOrder = XZY`, `RotationConstruction = YZ`. In the current GetRotation implementation, MakeFromYZ fixes source Y along target +Z and source Z along target +Y. The resulting source X points along target −X. This preserves handedness and keeps an arch upright. Test with an asymmetric mark. The target's +Y side depends on winding. For a counterclockwise XY circle viewed from +Z with Y = Z × X, +Y faces inward. Reverse the target to face outward. The default mapping alone cannot infer the outside of an arbitrary 3D curve. Identity XYZ/XY remains available.

Build the target basis **before** this remap. Expose a separate **Fixed Z Up** checkbox, default off.

- Off follows the target's full 3D tangent X and continuous authored or transported up Z. Form Y = Z × X and re-orthogonalize. Precompute transport and closed seam correction once per target.
- On keeps the actual 3D anchor position, projects the tangent onto world XY for X, sets Z to world +Z and Y = Z × X. Ignore pitch, bank and authored roll. Near vertical, reuse the preceding valid horizontal heading in traversal order. Backfill leading vertical runs from the first valid heading. For an entirely vertical target use deterministic world +X and issue one diagnostic per target. Never derive a fallback from worker completion order.
- With bending enabled and Fixed Z Up on, follow target XY curvature over each interval while holding the baseline at that copy's anchor elevation. Preserve vertical offsets within the motif. This lets centers climb a spiral without tilting the sills. The 3D length still determines spacing. A vertical run may collapse a bent footprint. Detect this and report or fall back to rigid for that copy. Test this behavior separately from simply locking the frame's up vector.

### Allow bending explicitly

Default **Allow Bending** off for a shape-preserving placement. Rigid copies use the fitted frame at the midpoint. When enabled, express fitted points back in the unremapped target interval basis. For longitudinal coordinate x relative to the midpoint, evaluate the precomputed target at distance anchor + x. Place the point at that baseline plus y × lateral + z × up. Respect the Fixed Z Up rule above. Apply the owner transform once. Wrap closed distances. For open overhangs extrapolate along endpoint tangents instead of clamping several vertices to one endpoint.

Expose **Allow Subdivision** only for bending. Off keeps point count and order. On allows adding samples where target corners or curvature would otherwise turn a long edge into a chord. Split at crossed target breaks and refine by chord error and tangent angle with depth and point limits. Handle reversed edges, closed source seams and near-180° turns deterministically. Rebuild source tangents and frames after deformation. Interpolate metadata on new points per library rules. Preserve original contour identity. Warn on detectable foldovers rather than guaranteeing a valid solid. A bent window may be nonplanar. Use a sweep for its trim or cutter.

### Mandatory parallel execution

Do not implement a single outer parallel loop with all copies serial. Use independent, indexed ParallelFor work at both granularities. Prefer flat passes and barriers over nested fan-out.

1. **Prepare.** Resolve settings and references, snapshot immutable source batches and target samples, and validate budgets. Keep texture reads, graph/context access and UObject publication out of worker math.
2. **ParallelFor over targets.** One job per target path builds its own lengths, frames, vertical fallback headings, seam correction and placement counts. Sequential transport within one target is expected. Publish immutable lookup tables.
3. **Plan.** Prefix-sum counts in factory, target, copy order. Allocate job descriptors and result slots once. Reject overflow before multiplication or allocation. Compute any shared fit once per placement.
4. **ParallelFor over copied paths.** Flatten (factory, target, copy, member path) into independently schedulable jobs sharing the placement fit. Each worker samples read-only frame tables and fits, bends and refines one member into its own result slot. Single-target, many-copy graphs must fan out. No shared array append, metadata writes, mutable frame cursor or shared random stream.
5. **Commit.** After joining, honor cancellation and publish datasets and diagnostics in stable indexed order. Use per-job scratch storage. Avoid publishing half a contour batch on failure. Poll cancellation during long refinement loops.

Check `PCGKitchenCore/Public/Helpers/PCGUtilsParallelInputs.h`. Its `PCGUtilsParallelInputs::ForEach` uses unbalanced ParallelFor but a top-level call from a PCG worker can run serially. For plain value buffers use an explicit UE ParallelFor in each pass, gated by `IsEnabledGlobally()`, applicable node settings, workload and cancellation, or use the helper with a verified eligible launch context. Honor `pcgutils.ParallelInputs=0`. Never call context NewObject_AnyThread concurrently. Keep emission serial. Instrument actual dispatch per pass in tests. A helper call alone does not prove fan-out.

### Acceptance cases for this node

- Four circles on a closed circle yield four separate windows at quarter-turn spacing. Use an asymmetric arch to verify vertical orientation and both windings. Switch longitudinal Fill off and double Count. Only spacing should halve.
- L = 1050 cm, D = 300 cm is the rounding tie. Fit Target Path Length enabled gives four 262.5 cm intervals. Disabled gives three 300 cm intervals with 75 cm at each end. Also test L = 1000, D = 300 (three fitted versus three exact), D > L, an exact multiple, open endpoints and a closed seam.
- On a rising helix compare Follow and Fixed Z Up. Verify identical anchor positions, level sills for locked copies, continuous headings through a vertical segment and preserved point count with subdivision off. A bent rectangle should gain intermediate points only when allowed.
- Exercise many targets × one copy, one target × many copies and many targets × many multi-path copies. Compare serial and parallel outputs for order, topology, metadata and coordinates, including repeated runs, invalid targets and cancellation. Record actual target and copy dispatches, worker participation on a multicore run and timings for each pass. Include the single-target stress case in the handoff.

## Primitive catalog

Use the [Blender Extra Objects manual](https://docs.blender.org/manual/en/2.81/addons/add_curve/extra_objects.html) as feature inspiration. Implement the following mathematical definitions independently. These are PCGKitchen controls, with no promise of Blender parameter parity.

### Preserve today's shapes

Provide Circle, Rectangle, Regular Polygon, Arc, Star and Spiral factories. Preserve winding, sample order, closure and all existing shape controls. Include points per side, arc chord versus pie closure, clockwise direction and fractional turns. In `USpiralGenerator::GeneratePoints`, radius and height already interpolate linearly with normalized angle. This is the Archimedean preset. Equal radii with nonzero height give a helix. Keep the existing Spiral class and serialized defaults, including its segment rounding.

For Image, reuse `UImagePathComponent::RebuildPaths`, `PCGUtilsImageSampling::SampleTexture`, `PCGUtilsImagePaths::ComputeTraceKey` and the vectorization settings through shared helpers. Route the same pixel-to-local mapping, origin, contour classification, simplification and winding through both entry points. Preserve all islands, open traces and holes. Cache the trace independently of target placement. Check source pixel availability in cooked builds. If the source cannot be sampled, use a supported cached representation or report the texture and missing data explicitly. Do not silently return a blank success.

### Extend spiral and knot families

For new formulas use t in [0,1], angle a = start + direction × 2π × turns × t. UI angles are degrees. Evaluate in radians and cm. Open curves sample both endpoints. Closed curves sample [0,1) and set closure once. New modes need explicit resolution, phase, winding, scale and finite parameter checks. Provide stable palette choices that actually set each mode.

| Preset | Local evaluation and topology |
| --- | --- |
| Archimedean | r = lerp(r0,r1,t). Return (r cos a, r sin a, rise × t). Preserve the existing open seam. |
| Logarithmic | Same XYZ expression with r = exp(lerp(log r0, log r1,t)). Require positive endpoint radii. Allow inward spirals. |
| Spherical | Latitude b interpolates from start to end within ±90°. Return R × (cos b cos a, cos b sin a, sin b). Open pole-to-pole preset. Avoid a repeated pole. |
| Torus spiral | Major angle a, minor angle b = phase + 2π × wraps × t. Return ((R + r cos b) cos a, (R + r cos b) sin a, r sin b). Allow partial turns. Close only when requested and both phases meet. |
| Torus Knot Plus | Use the torus formula with integer p major turns, q minor turns, independent phase, handedness and vertical scale. Require R > r > 0 and positive p,q. For d = gcd(p,q), emit d closed components, each with p/d and q/d turns. Add 2πk/p to the minor phase for component k in [0,d). (2,3) is a trefoil. (2,4) gives two linked loops. |
| Braid Knot | Start with a closed circular carrier. For strand j of N, set b = 2π × (cycles × t + j/N) + phase. Offset the carrier radially by A cos b and vertically by B sin(2b). For odd N this yields alternating crossings. Use odd N ≥ 3, integer cycles ≥ 1 and positive A,B with A < carrier radius. Even N would overlap at crossings with this formula. Offer an open straight carrier for grip braids. Emit distinct strands, not a concatenated polyline. |

For an open grip braid use a shared helix carrier and transport the two offsets along its normal and binormal. This preserves the wrap when changing strand count. A braid here is an interwoven assembly. Do not claim a single connected mathematical knot for every setting. Validate positive minimum separation at crossings for the chosen thickness or warn of intersections. A closed curve needs at least three distinct points. An open path needs two. Bound the total sample count across strands, windings and targets with checked arithmetic.

## Direct Builder integration

Two existing operations already do the expensive work. Keep both as independently usable nodes. Expose their shared implementation to the bridge without constructing a temporary PCG graph or faking an execution context.

| Mode | Existing implementation | Required behavior |
| --- | --- | --- |
| Fill | `PCGDynMeshPathToMesh.h/.cpp` | Fill a closed planar outline with optional solid extrusion. Partition contours per factory and outer island, map IsHole to the existing hole-tag mechanism, and preserve nested islands. Reject open or nonplanar contours with a useful diagnostic. |
| Sweep | `PCGDynMeshExtrudeAlongPath.h/.cpp` | Support open and closed 3D paths. Reuse Profile and Mesh section sources, cap, corner, tangent, point-scale, seam and orientation options. Offer a generated circular section by default. No profile needed to turn a knot into a cord. |

Produce the factory's local mesh once. Assemble its parts in one frame with correct material indices, no implicit Boolean union. Use `PCGUtilsDynMeshSourceBuilder::Make` in `PCGDynMeshSourcePrimitive.h` for the ordinary mesh-backed Builder. Transfer fitting settings and retain the factory recipe and conversion dependencies when supporting regeneration. Never retain transient actor state. If using a snapshot, label it as such and invalidate it when any input changes. Verify Refit, Realize Builders, Boolean and an optional Builder subgraph input with no downstream type changes.

**There are two distinct fitting operations.** Create Paths fits a batch before a sweep. The direct Builder fits the finished mesh at realization. Never do both implicitly. A nonuniformly scaled finished cord can flatten. For fixed gauge, fit centerlines first with dimensions ignored, then sweep in final units. Document this distinction beside the controls. For identity placement, the direct Builder and the equivalent explicit graph should agree on topology, bounds, material slots and holes.

## Delivery and acceptance

1. Record golden outputs from current components before refactoring. Compare the six legacy shapes and an image with two islands and a hole. Check positions, frame axes, count, winding, closure, point type, tags and @Data with matching extraction settings. Load existing component assets without resaving.
2. Exercise actual PCG overrides for radius, segments, turns, direction, closure, texture settings and width. Confirm cache invalidation and that two simultaneous uses cannot mutate one another. Show example Details tooltips and inspect the resulting pins.
3. Run two factories emitting 1 and 3 paths over two targets. Expect 8 datasets, or 4 unconnected, or 0 with connected empty targets. Verify distinct path boundaries and stable order. Vary actor translation, rotation, scale, padding, near-zero axes, mirrored frames and a line. Test the numerical rectangle above. Check finite frames and closed seams.
4. Feed an authored spline and a generated path through the same Apply Path Processors and Fracture | Path chain. Exercise custom attribute names. Confirm that an unprocessed path remains valid and that changing the processor affects only the intended stream.
5. Check logarithmic midpoint radius, spherical radius, partial torus endpoints, trefoil and link counts, braid crossings, image holes and seam normals. Test invalid and excessive inputs. Report node, factory index, target dataset/point, path and offending property/value where applicable. Keep unrelated valid placements.
6. Compare explicit and direct Builder routes. Test cap and hole geometry, two different Refit placements, independence of original siblings, material retention and regeneration after changing turns. Confirm no double application of target or owner transforms.
7. Put automation in sibling `Plugins/PCGUtilsTests` per plugin policy. Build the 5.8 editor, run the new and related regressions, inspect logs, then verify the example project against the rebuilt plugin. Report exact commands, results and remaining limitations. Keep the public sample and Fab package free of test code.

### First sample to hand back

Open `/Game/KitchenTrial/Sword/PCG_Atelier_Sword` in the example project. The reference coil uses 11 turns, 20 segments per turn, local radii 1.6 and 1.95 cm, Z from 5.53 to 17.28 cm, and a 0.42 cm octagonal cord. For exact centerline parity use centerline-only fitting with a 3.2 × 3.9 × 11.75 cm target centered at Z 11.405. For envelope fitting enlarge the target to include the gauge. Check the join under both collars. Keep the blade spline, guard, pommel and grip material independent. Show a second variant swapping the factory for a braid and a third using a closed star factory as a filled Builder for a guard ornament.
