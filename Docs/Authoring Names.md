# Authored path and marker names

`FPathComponentData.PathName` and `FPointComponentData.MarkerName` are editable, Blueprint-readable/writable
`FName` labels. They default to `None` and are independent of component object names, tags and numeric group IDs.
They are descriptive labels; several components may use the same name.

- On PCG Spline and Shape Path components, set **Path Data > Path Name**.
- On PCG Marker components, set **Point Data > Marker Name**.
- Provider implementations returning the shared path/point data structs can supply these names too.

The corresponding reader settings expose **Extract Path Name** and **Extract Marker Name**, both off by default,
with editable `FName` output attribute names defaulting to `PathName` and `MarkerName`. The attributes have PCG
**Name** type, not String type.

Path names are written to `@Data` on each output path, for both point and spline representations. Marker names
follow the reader's existing **Attribute Domain** setting: point elements by default, or `@Data` when selected.
The shared extraction settings also apply to Get PCG Point Data, Get PCG Spline Data and Get Shape Path Data.

For example, name a path `DisplayBoundary`, enable **Extract Path Name**, and filter datasets by
`@Data.PathName == DisplayBoundary`. Name a marker `DemoOrigin`, enable **Extract Marker Name**, and filter its
point attribute `MarkerName` (or `@Data.MarkerName` in Data mode). The component modifier stack carries the source
name into its copies; it does not generate unique names for each copy.

An authored `None` is emitted as a valid Name value when extraction is enabled. A missing output attribute name
produces a warning and skips that optional attribute. Existing attributes of a different type are preserved if
they collide with the requested name. Existing assets need no migration: the new labels default to `None`, and
the new extraction flags default to off.

## A pin per marker name

**Get Marker Data > Marker Name Pins** lists marker names; each adds an output pin of that name after Out. A marker
whose Marker Name equals one of them goes out on that pin, and every other marker, unnamed ones included, goes out
on Out. Names match exactly. An empty name, a repeated name and `Out` add no pin. A tool that reads a sword's
`Pommel`, `Blade`, `Hilt` and `Guard` markers can wire each straight from its own pin instead of filtering Out by
`MarkerName`. The list is not overridable, because a running graph cannot change its node's pins.

## Editor display

PCG Marker components draw their outline with **Marker > Editor > Line Thickness** (1 by default) and **Selected
Line Thickness** (2). With **Use Color Opacity For Lines** on (the default), the outline takes the alpha of Editor
Unselected Color / Editor Selected Color; off, it is opaque.

A PCG Spline (and Shape or Child spline) whose component **Visible** flag is off draws no curve, points or tangent
handles in the editor, even with its actor selected, as a hidden marker already did. A tool that accepts either a
spline or markers can hide whichever control it is not using, for example with `SetVisibility(false)` in its
construction script. The engine spline's **Draw Debug** still separately controls the curve shown when the actor is
not selected.
