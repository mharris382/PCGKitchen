#pragma once

#include "CoreMinimal.h"

struct FPCGDataTypeIdentifier;
struct FPCGPinProperties;
class UPCGPin;
class UPCGSettings;

/**
 * The small mesh glyph drawn next to the label of an input pin that takes both DynMesh data and Builders (the
 * polymorphic main input of a DynMesh operation, a Merge or To Points input, the Mesh pin of Bind). The socket keeps
 * its own icon; the glyph says "this pin also takes a Builder" and, once wired, which kind arrived.
 *
 * Editor presentation only: nothing here changes a pin's types, its connections or what the node runs. The brushes
 * are registered in FAppStyle by PCGKitchenEditor (SPCGEditorGraphNodePin reads extra pin icons from FAppStyle).
 */
namespace PCGUtilsDynMeshPinBadge
{
	/** What is wired into the pin, read from the incident edges' current types (never the pin's allowed types). */
	enum class EState : uint8
	{
		/** Nothing wired. Muted grey. */
		Unconnected,
		/** Only DynMesh or DynMesh Selection data. The DynMesh pin purple. */
		DynMesh,
		/** Only Builders. The Builder pin orange. */
		Builder,
		/** A mix, a GC, or an upstream pin whose type is still a union or Any. Neutral grey. */
		Mixed,
	};

	/** FAppStyle brush names, one tinted brush per state. */
	PCGKITCHENDYNMESH_API FName GetBrushName(EState State);
	PCGKITCHENDYNMESH_API TArray<FName> GetAllBrushNames();

	/** The brush tints (sRGB-correct linear colours). DynMesh and Builder match the pin colours PCG registers. */
	PCGKITCHENDYNMESH_API FLinearColor GetTint(EState State);

	/**
	 * True for a pin whose allowed types take DynMesh data and Builders and nothing but mesh-like geometry (DynMesh,
	 * DynMesh Selection, Builder, GC pieces). Excludes Builder-only pins (their socket is already the mesh glyph),
	 * Selector, Painter, point and Any pins.
	 */
	PCGKITCHENDYNMESH_API bool IsMeshOrBuilderPin(const FPCGPinProperties& Properties);

	/** The state for the union of the types wired into a pin; an invalid identifier means nothing is wired. */
	PCGKITCHENDYNMESH_API EState Classify(const FPCGDataTypeIdentifier& ConnectedTypes);

#if WITH_EDITOR
	/**
	 * The badge for an input pin of Settings' node: false for an output pin or a pin IsMeshOrBuilderPin rejects. Call
	 * from GetPinExtraIcon after the inherited behaviour (loop and feedback icons) declined the pin.
	 */
	PCGKITCHENDYNMESH_API bool GetExtraIcon(const UPCGSettings& Settings, const UPCGPin* Pin, FName& OutExtraIcon, FText& OutTooltip);
#endif
}
