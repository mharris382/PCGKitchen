// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"

class IDetailLayoutBuilder;
class UObject;

/**
 * Makes EditConditionHides work on a settings block drawn with ShowOnlyInnerProperties. The property editor puts such a
 * block's rows straight into the panel and never asks the block's own edit condition, so they stay on show when the block
 * does not apply (the Fitting rows of a shape node with Output DynMesh on).
 */
namespace PCGUtilsInnerRowVisibility
{
	/** Leaves out the rows of every such block whose edit condition is not met, and rebuilds the panel when that changes. */
	void Apply(IDetailLayoutBuilder& DetailBuilder);

	/**
	 * Evaluates an edit condition on an object: Flag, !Flag, Enum == EType::Value and Enum != EType::Value, joined by && and
	 * ||. Unset for anything else, and the rows then stay on show.
	 */
	PCGKITCHENEDITOR_API TOptional<bool> Evaluate(const UObject& Object, const FString& Condition);
}
