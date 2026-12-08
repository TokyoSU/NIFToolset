#include "NiMainPCH.h"
#include "NiExtendedMaterial.h"
#include <NiCommonSemantics.h>
#include "NiExtendedMaterialNodeLibrary.h"
#include <NiMaterialNode.h>
#include <NiMaterialResource.h>
#include <NiMaterialConfigurator.h>
#include <NiShaderAttributeDesc.h>
#include <NiStandardPixelProgramDescriptor.h>
#include <NiStandardMaterialDescriptor.h>
#include <NiStandardMaterialNodeLibrary.h>
#include <NiTexturingProperty.h>
#include <NiFloatsExtraData.h>

NiImplementRTTI(NiExtendedMaterial, NiStandardMaterial, NiTypeMask::NiExtendedMaterial);



NiExtendedMaterial* NiExtendedMaterial::Create()
{
    NiMaterial* pkExisting = NiMaterial::GetMaterial("NiExtendedMaterial");

    if (pkExisting)
    {
        NiExtendedMaterial* pkExtended =
            NiDynamicCast(NiExtendedMaterial, pkExisting);

        if (pkExtended)
            return pkExtended;
    }

    NiExtendedMaterial* pkMaterial = NiNew NiExtendedMaterial(true);

    NiRenderer* pkRenderer = NiRenderer::GetRenderer();
    if (pkRenderer)
    {
        if (!pkMaterial->GetProgramCache(NiGPUProgram::PROGRAM_VERTEX) ||
            !pkMaterial->GetProgramCache(NiGPUProgram::PROGRAM_PIXEL))
        {
            pkRenderer->SetDefaultProgramCache(pkMaterial);
        }
    }

    return pkMaterial;
}

NiExtendedMaterial::NiExtendedMaterial(bool bAutoCreateCaches) : NiStandardMaterial(
        "NiExtendedMaterial",
        NiExtendedMaterialNodeLibrary::CreateMaterialNodeLibrary(),
        EXTENDED_VERTEX_VERSION,
        EXTENDED_GEOMETRY_VERSION,
        EXTENDED_PIXEL_VERSION,
        bAutoCreateCaches),
    m_bTerrainEnabled(false),
    m_uiTerrainLayerCount(0)
{
    for (NiUInt32 i = 0; i < MAX_TERRAIN_LAYERS; ++i)
    {
        m_akTerrainLayerData[i] = NiPoint4(
            16.0f,  // scale U
            16.0f,  // scale V
            1.0f,   // weight
            0.0f);  // invert alpha
    }
}

NiExtendedMaterial::~NiExtendedMaterial()
{
}

void NiExtendedMaterial::SetTerrainEnabled(bool bEnabled)
{
    if (m_bTerrainEnabled == bEnabled)
        return;

    m_bTerrainEnabled = bEnabled;

    // Only drop the NiShader objects. The GPU program caches must stay: they
    // hold the programs loaded from the .cache files on disk, and the terrain
    // state is already part of the program keys (USERDEFINED00 ->
    // DX9TERRAINSPLAT). Calling UnloadShaders() here cleared those caches, so
    // every launch recompiled the terrain shaders with D3DX and appended a
    // duplicate entry to the cache file.
    for (unsigned int ui = 0; ui < MATERIAL_HASH_BUCKET_COUNT; ui++)
        m_akShaderHashTable[ui].RemoveAll();
}

bool NiExtendedMaterial::GetTerrainEnabled() const
{
    return m_bTerrainEnabled;
}

void NiExtendedMaterial::SetTerrainTextureArray(NiSourceTexture* pkTexture)
{
    m_spTerrainTextureArray = pkTexture;
}

NiSourceTexture* NiExtendedMaterial::GetTerrainTextureArray() const
{
    return m_spTerrainTextureArray;
}

void NiExtendedMaterial::SetTerrainAlphaArray(NiSourceTexture* pkTexture)
{
    m_spTerrainAlphaArray = pkTexture;
}

NiSourceTexture* NiExtendedMaterial::GetTerrainAlphaArray() const
{
    return m_spTerrainAlphaArray;
}

void NiExtendedMaterial::SetTerrainLayerCount(NiUInt32 uiLayerCount)
{
    if (uiLayerCount > MAX_TERRAIN_LAYERS)
        uiLayerCount = MAX_TERRAIN_LAYERS;

    if (m_uiTerrainLayerCount == uiLayerCount)
        return;

    // The layer count is only sent as a uniform (TerrainInfo): it is not part
    // of the generated code, so no shader or GPU program has to be dropped.
    m_uiTerrainLayerCount = uiLayerCount;
}

NiUInt32 NiExtendedMaterial::GetTerrainLayerCount() const
{
    return m_uiTerrainLayerCount;
}

void NiExtendedMaterial::SetTerrainLayer(
    NiUInt32 uiLayer,
    float fScaleU,
    float fScaleV,
    float fWeight,
    bool bInvertAlpha)
{
    if (uiLayer >= MAX_TERRAIN_LAYERS)
        return;

    m_akTerrainLayerData[uiLayer] = NiPoint4(
        fScaleU,
        fScaleV,
        fWeight,
        bInvertAlpha ? 1.0f : 0.0f);
}

bool NiExtendedMaterial::GenerateDescriptor(
    const NiRenderObject* pkGeometry,
    const NiPropertyState* pkState,
    const NiDynamicEffectState* pkEffects,
    NiMaterialDescriptor& kMaterialDesc)
{
    if (!NiStandardMaterial::GenerateDescriptor(
        pkGeometry,
        pkState,
        pkEffects,
        kMaterialDesc))
    {
        return false;
    }

    NiStandardMaterialDescriptor* pkDesc =
        static_cast<NiStandardMaterialDescriptor*>(&kMaterialDesc);

    if (m_bTerrainEnabled)
    {
        pkDesc->SetUSERDEFINED00(1);
        const bool dx9 = NiRenderer::GetRenderer()->GetRendererID() == NiSystemDesc::RENDERER_DX9;
        pkDesc->SetBASEMAPCOUNT(dx9 ? 1 : 0);
        if (dx9)
        {
            if (!pkGeometry->ContainsData(NiCommonSemantics::TEXCOORD(), 0))
                return false;
            pkDesc->SetCUSTOMMAP00COUNT(0);
            pkDesc->SetCUSTOMMAP01COUNT(0);
            pkDesc->SetINPUTUVCOUNT(1);
            pkDesc->SetTextureUsage(0, 0, TEX_OUT_PASSTHRU);
        }
        pkDesc->SetDETAILMAPCOUNT(0);
        pkDesc->SetDARKMAPCOUNT(0);
        pkDesc->SetGLOWMAPCOUNT(0);
        pkDesc->SetAPPLYMODE(NiStandardMaterial::APPLY_MODULATE);
    }
    else
    {
        pkDesc->SetUSERDEFINED00(0);
    }

    return true;
}

bool NiExtendedMaterial::HandlePreLightTextureApplication(
    Context& kContext,
    NiStandardPixelProgramDescriptor* pkPixelDesc,
    NiMaterialResource*& pkWorldPos,
    NiMaterialResource*& pkWorldNormal,
    NiMaterialResource*& pkWorldBinormal,
    NiMaterialResource*& pkWorldTangent,
    NiMaterialResource*& pkWorldViewVector,
    NiMaterialResource*& pkTangentViewVector,
    NiMaterialResource*& pkMatDiffuseColor,
    NiMaterialResource*& pkMatSpecularColor,
    NiMaterialResource*& pkMatSpecularPower,
    NiMaterialResource*& pkMatGlossiness,
    NiMaterialResource*& pkMatAmbientColor,
    NiMaterialResource*& pkMatEmissiveColor,
    NiMaterialResource*& pkOpacityAccum,
    NiMaterialResource*& pkAmbientLightAccum,
    NiMaterialResource*& pkDiffuseLightAccum,
    NiMaterialResource*& pkSpecularLightAccum,
    NiMaterialResource*& pkDiffuseTexAccum,
    NiMaterialResource*& pkSpecularTexAccum,
    unsigned int& uiTexturesApplied,
    NiMaterialResource** apkUVSets,
    unsigned int uiNumStandardUVs,
    unsigned int uiNumTexEffectUVs)
{
    NiOutputDebugString("NiExtendedMaterial::HandlePreLightTextureApplication entered\n");
    if (!NiStandardMaterial::HandlePreLightTextureApplication(
        kContext,
        pkPixelDesc,
        pkWorldPos,
        pkWorldNormal,
        pkWorldBinormal,
        pkWorldTangent,
        pkWorldViewVector,
        pkTangentViewVector,
        pkMatDiffuseColor,
        pkMatSpecularColor,
        pkMatSpecularPower,
        pkMatGlossiness,
        pkMatAmbientColor,
        pkMatEmissiveColor,
        pkOpacityAccum,
        pkAmbientLightAccum,
        pkDiffuseLightAccum,
        pkSpecularLightAccum,
        pkDiffuseTexAccum,
        pkSpecularTexAccum,
        uiTexturesApplied,
        apkUVSets,
        uiNumStandardUVs,
        uiNumTexEffectUVs))
    {
        return false;
    }

    if (NiRenderer::GetRenderer()->GetRendererID() == NiSystemDesc::RENDERER_DX9)
        return true; // HandleBaseMap supplied the DX9 splat result to standard lighting.

    if (!m_bTerrainEnabled) {
        NiOutputDebugString("NiExtendedMaterial: terrain disabled\n");
        return true;
    }

    if (!apkUVSets || uiNumStandardUVs == 0 || !apkUVSets[0])
    {
        NiOutputDebugString("NiExtendedMaterial: missing UVSet0\n");
        return false;
    }

    NiMaterialNode* pkTerrainNode =
        GetAttachableNodeFromLibrary("TerrainSplatTextureArray");

    if (!pkTerrainNode)
    {
        NiOutputDebugString("NiExtendedMaterial: TerrainSplatTextureArray node not found\n");
        return false;
    }

    NiOutputDebugString("NiExtendedMaterial: TerrainSplatTextureArray node found\n");
    kContext.m_spConfigurator->AddNode(pkTerrainNode);

    NiMaterialResource* pkUV = apkUVSets[0];

    NiMaterialResource* pkDiffuseArray =
        AddTerrainTextureArrayResource(kContext, "DiffuseArray", 0);

    NiMaterialResource* pkAlphaArray =
        AddTerrainTextureArrayResource(kContext, "AlphaArray", 1);

    NiMaterialResource* pkDiffuseSampler =
        AddTerrainSamplerStateResource(kContext, "DiffuseArraySampler");

    NiMaterialResource* pkAlphaSampler =
        AddTerrainSamplerStateResource(kContext, "AlphaArraySampler");

    NiMaterialResource* pkTerrainInfo = AddOutputAttribute(
        kContext.m_spUniforms,
        "TerrainInfo",
        NiShaderAttributeDesc::ATTRIB_TYPE_POINT4);

    NiMaterialResource* pkLayerData = AddOutputAttribute(
        kContext.m_spUniforms,
        "TerrainLayerData",
        NiShaderAttributeDesc::ATTRIB_TYPE_POINT4,
        MAX_TERRAIN_LAYERS);

    if (!pkDiffuseArray || !pkAlphaArray ||
        !pkDiffuseSampler || !pkAlphaSampler ||
        !pkTerrainInfo || !pkLayerData)
    {
        return false;
    }

    bool bSuccess = true;

    bSuccess &= kContext.m_spConfigurator->AddBinding(
        pkUV,
        pkTerrainNode->GetInputResourceByVariableName("UV"));

    bSuccess &= kContext.m_spConfigurator->AddBinding(
        pkDiffuseArray,
        pkTerrainNode->GetInputResourceByVariableName("DiffuseArray"));

    bSuccess &= kContext.m_spConfigurator->AddBinding(
        pkAlphaArray,
        pkTerrainNode->GetInputResourceByVariableName("AlphaArray"));

    bSuccess &= kContext.m_spConfigurator->AddBinding(
        pkDiffuseSampler,
        pkTerrainNode->GetInputResourceByVariableName("DiffuseArraySampler"));

    bSuccess &= kContext.m_spConfigurator->AddBinding(
        pkAlphaSampler,
        pkTerrainNode->GetInputResourceByVariableName("AlphaArraySampler"));

    bSuccess &= kContext.m_spConfigurator->AddBinding(
        pkTerrainInfo,
        pkTerrainNode->GetInputResourceByVariableName("TerrainInfo"));

    bSuccess &= kContext.m_spConfigurator->AddBinding(
        pkLayerData,
        pkTerrainNode->GetInputResourceByVariableName("LayerData"));

    if (!bSuccess)
        return false;

    NiMaterialResource* pkTerrainColor =
        pkTerrainNode->GetOutputResourceByVariableName("ColorOut");

    if (!pkTerrainColor)
        return false;

    pkDiffuseTexAccum = pkTerrainColor;
    uiTexturesApplied += 2;

    NiOutputDebugString("NiExtendedMaterial: terrain diffuse override applied\n");
    return true;
}

NiFragmentMaterial::ReturnCode NiExtendedMaterial::GenerateShaderDescArray(
    NiMaterialDescriptor* material, RenderPassDescriptor* passes, unsigned int maxPasses,
    unsigned int& count)
{
    ReturnCode result = NiStandardMaterial::GenerateShaderDescArray(material, passes, maxPasses, count);
    if (result == RC_SUCCESS && NiRenderer::GetRenderer()->GetRendererID() == NiSystemDesc::RENDERER_DX9)
    {
        // Ordinary base maps and atlas-based terrain require distinct disk-cache keys.
        for (unsigned int i = 0; i < count; ++i)
            static_cast<NiStandardPixelProgramDescriptor*>(passes[i].m_pkPixelDesc)->SetDX9TERRAINSPLAT(
                static_cast<NiStandardMaterialDescriptor*>(material)->GetUSERDEFINED00());
    }
    return result;
}

bool NiExtendedMaterial::HandleBaseMap(Context& context, NiMaterialResource* uv,
    NiMaterialResource*& diffuse, NiMaterialResource*& opacity, bool opacityOnly)
{
    if (!m_bTerrainEnabled || NiRenderer::GetRenderer()->GetRendererID() != NiSystemDesc::RENDERER_DX9)
        return NiStandardMaterial::HandleBaseMap(context, uv, diffuse, opacity, opacityOnly);
    if (opacityOnly)
        return true; // Terrain is opaque.
    auto* node = GetAttachableNodeFromLibrary("DX9TerrainSplat");
    if (!node || !uv)
        return false;
    context.m_spConfigurator->AddNode(node);
    if (!context.m_spConfigurator->AddBinding(uv, node->GetInputResourceByVariableName("UV")))
        return false;
    const char* names[] = { "DiffuseTiles", "AlphaTiles", "Parameters" };
    for (unsigned int i = 0; i < 3; ++i)
    {
        auto* sampler = InsertTextureSampler(context, "Shader", TEXTURE_SAMPLER_2D, i);
        if (!context.m_spConfigurator->AddBinding(sampler, node->GetInputResourceByVariableName(names[i])))
            return false;
    }
    diffuse = node->GetOutputResourceByVariableName("ColorOut");
    return true;
}

void NiExtendedMaterial::AddReplacementShaders()
{
	// No replacement shaders are added for this material.
}
