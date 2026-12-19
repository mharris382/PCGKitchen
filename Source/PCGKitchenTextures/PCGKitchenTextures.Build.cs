// Copyright Max Harris

using UnrealBuildTool;

public class PCGKitchenTextures : ModuleRules
{
    public PCGKitchenTextures(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        // Textures as PCG inputs: greyscale image sampling (CPU texture source or GPU compute), image
        // vectorization, Path | From Image and Builder | Image. The Image Path component lives in PCGKitchenComponents,
        // above this module.
        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
                "CoreUObject",
                "Engine",
                "PCG",
                "PCGKitchen",
                "PCGKitchenCore",
                // Builder | Image is one of the primitive Builders.
                "GeometryScriptingCore",
                "PCGKitchenDynMesh"
            }
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "DynamicMesh",
                "GeometryAlgorithms",
                "GeometryCore",
                "GeometryFramework",
                "ImageCore",
                "RenderCore",
                "RHI",
                "PCGKitchenTexturesShaders"
            }
        );
    }
}
