#include "NiMainPCH.h"

#include "NiExtendedMaterialNodeLibrary.h"

#include <NiMaterialFragmentNode.h>
#include <NiMaterialNodeLibrary.h>
#include <NiMaterialResource.h>
#include <NiCodeBlock.h>
#include <NiStandardMaterialNodeLibrary.h>

static const char* TERRAIN_SPLAT_TEXTURE_ARRAY_HLSL = R"(
int layerCount = min((int)TerrainInfo.x, 32);

if (layerCount <= 0)
{
    ColorOut = float3(1.0f, 1.0f, 1.0f);
}
else
{
    uint alphaWidth;
    uint alphaHeight;
    uint alphaElements;

    AlphaArray.GetDimensions(alphaWidth, alphaHeight, alphaElements);

    float2 alphaTexel = 1.0f / float2(
        max((float)alphaWidth, 1.0f),
        max((float)alphaHeight, 1.0f));

    float alphaBlurRadius = max(TerrainInfo.y, 0.0f);
    float edgeSoftness = max(TerrainInfo.z, 0.001f);

    float4 baseData = LayerData[0];

    float3 color = DiffuseArray.Sample(
        DiffuseArraySampler,
        float3(frac(UV * baseData.xy), 0.0f)).rgb;

    [loop]
    for (int i = 1; i < 32; ++i)
    {
        if (i >= layerCount)
            break;

        float4 data = LayerData[i];
        float z = (float)i;

        float2 blurTexel = alphaTexel * alphaBlurRadius;

        float alpha = 0.0f;

        alpha += AlphaArray.Sample(AlphaArraySampler, float3(UV + blurTexel * float2(-1.0f, -1.0f), z)).r * 1.0f;
        alpha += AlphaArray.Sample(AlphaArraySampler, float3(UV + blurTexel * float2( 0.0f, -1.0f), z)).r * 2.0f;
        alpha += AlphaArray.Sample(AlphaArraySampler, float3(UV + blurTexel * float2( 1.0f, -1.0f), z)).r * 1.0f;

        alpha += AlphaArray.Sample(AlphaArraySampler, float3(UV + blurTexel * float2(-1.0f,  0.0f), z)).r * 2.0f;
        alpha += AlphaArray.Sample(AlphaArraySampler, float3(UV, z)).r * 4.0f;
        alpha += AlphaArray.Sample(AlphaArraySampler, float3(UV + blurTexel * float2( 1.0f,  0.0f), z)).r * 2.0f;

        alpha += AlphaArray.Sample(AlphaArraySampler, float3(UV + blurTexel * float2(-1.0f,  1.0f), z)).r * 1.0f;
        alpha += AlphaArray.Sample(AlphaArraySampler, float3(UV + blurTexel * float2( 0.0f,  1.0f), z)).r * 2.0f;
        alpha += AlphaArray.Sample(AlphaArraySampler, float3(UV + blurTexel * float2( 1.0f,  1.0f), z)).r * 1.0f;

        alpha /= 16.0f;

        if (data.w > 0.5f)
            alpha = 1.0f - alpha;

        alpha = smoothstep(
            0.5f - edgeSoftness,
            0.5f + edgeSoftness,
            alpha);

        float coverage = saturate(alpha * data.z);

        float3 layerColor = DiffuseArray.Sample(
            DiffuseArraySampler,
            float3(frac(UV * data.xy), z)).rgb;

        color = lerp(color, layerColor, coverage);
    }

    ColorOut = color;
}
)";

static void AddTerrainSplatTextureArrayNode(NiMaterialNodeLibrary* pkLib)
{
    NiMaterialFragmentNode* pkFrag = NiNew NiMaterialFragmentNode();

    pkFrag->SetType("Pixel");
    pkFrag->SetName("TerrainSplatTextureArray");
    pkFrag->SetDescription(
        "Samples terrain diffuse/alpha texture arrays and "
        "returns the final terrain diffuse color before standard lighting.");

    // float2 UV
    {
        NiMaterialResource* pkRes = NiNew NiMaterialResource();
        pkRes->SetType("float2");
        pkRes->SetSemantic("TexCoord");
        pkRes->SetVariable("UV");
        pkFrag->AddInputResource(pkRes);
    }

    // Texture2DArray DiffuseArray
    {
        NiMaterialResource* pkRes = NiNew NiMaterialResource();
        pkRes->SetType("Texture2DArray");
        pkRes->SetSemantic("DiffuseTexture");
        pkRes->SetVariable("DiffuseArray");
        pkFrag->AddInputResource(pkRes);
    }

	// SamplerState DiffuseSampler
	{
		NiMaterialResource* pkRes = NiNew NiMaterialResource();
		pkRes->SetType("SamplerState");
		pkRes->SetSemantic("DiffuseSampler");
		pkRes->SetVariable("DiffuseArraySampler");
		pkFrag->AddInputResource(pkRes);
	}

    // Texture2DArray AlphaArray
    {
        NiMaterialResource* pkRes = NiNew NiMaterialResource();
        pkRes->SetType("Texture2DArray");
        pkRes->SetSemantic("AlphaTexture");
        pkRes->SetVariable("AlphaArray");
        pkFrag->AddInputResource(pkRes);
    }

	// SamplerState AlphaSampler
	{
		NiMaterialResource* pkRes = NiNew NiMaterialResource();
		pkRes->SetType("SamplerState");
		pkRes->SetSemantic("AlphaSampler");
		pkRes->SetVariable("AlphaArraySampler");
		pkFrag->AddInputResource(pkRes);
	}

    // float4 TerrainInfo
    // x = layer count
    {
        NiMaterialResource* pkRes = NiNew NiMaterialResource();
        pkRes->SetType("float4");
        pkRes->SetVariable("TerrainInfo");
        pkFrag->AddInputResource(pkRes);
    }

    // float4 LayerData[32]
    // x = scale U
    // y = scale V
    // z = weight
    // w = invert alpha
    {
        NiMaterialResource* pkRes = NiNew NiMaterialResource();
        pkRes->SetType("float4");
        pkRes->SetVariable("LayerData");
        pkRes->SetCount(32);
        pkFrag->AddInputResource(pkRes);
    }

    // float3 ColorOut
    {
        NiMaterialResource* pkRes = NiNew NiMaterialResource();
        pkRes->SetType("float3");
        pkRes->SetSemantic("Color");
        pkRes->SetVariable("ColorOut");
        pkFrag->AddOutputResource(pkRes);
    }

    {
        NiCodeBlock* pkBlock = NiNew NiCodeBlock();
        pkBlock->SetLanguage("hlsl/Cg");
        pkBlock->SetPlatform("D3D11/D3D10");
        pkBlock->SetTarget("ps_4_0/ps_5_0");
        pkBlock->SetText(TERRAIN_SPLAT_TEXTURE_ARRAY_HLSL);
        pkFrag->AddCodeBlock(pkBlock);
    }

    pkLib->AddNode(pkFrag);
}

// Parameters is a 64-texel point-sampled float texture. Storing the layer
// vectors here permits dynamic indexing in ps_3_0 without unrolling 32 layers.
static void AddDX9TerrainNode(NiMaterialNodeLibrary* library)
{
    auto* node = NiNew NiMaterialFragmentNode;
    node->SetName("DX9TerrainSplat");
    node->SetType("Pixel");
    const char* names[] = { "UV", "DiffuseTiles", "AlphaTiles", "Parameters", "ColorOut" };
    for (unsigned int i = 0; i < 5; ++i)
    {
        auto* resource = NiNew NiMaterialResource;
        resource->SetType(i == 0 ? "float2" : i == 4 ? "float3" : "sampler2D");
        resource->SetVariable(names[i]);
        if (i == 4)
            node->AddOutputResource(resource);
        else
            node->AddInputResource(resource);
    }
    auto* block = NiNew NiCodeBlock;
    block->SetLanguage("hlsl/Cg");
    block->SetPlatform("DX9");
    block->SetTarget("ps_3_0");
    block->SetText(R"(
float4 info = tex2Dlod(Parameters, float4(0.5/64,0.5,0,0));
float4 d = tex2Dlod(Parameters, float4(1.5/64,0.5,0,0));
float4 a = tex2Dlod(Parameters, float4(2.5/64,0.5,0,0));
float2 dx = ddx(UV), dy = ddy(UV);
ColorOut = float3(1,1,1);
[loop] for (int i = 0; i < (int)info.x; ++i)
{
    float4 layer = tex2Dlod(Parameters,float4((i+3.5)/64,0.5,0,0));
    if (i > 0 && layer.z <= 0) continue;
    float2 tile = float2(fmod((float)i,d.x),floor(i/d.x));
    float2 ddxUV = dx*layer.xy, ddyUV = dy*layer.xy;
    float2 inset = min(0.5, max(d.zw, max(abs(ddxUV),abs(ddyUV)))*0.5);
    float2 localUV = UV * layer.xy;
    float2 sampleUV = clamp(frac(localUV), inset, 1-inset);
    float2 gradientScale = 1.0 / d.xy;
    if (info.w > 0.5)
    {
        // Sample the central period of a 2x2 copy. The half-period shift
        // preserves the original texture phase, including for negative UVs.
        sampleUV = (frac(localUV - 0.5) + 0.5) * 0.5;
        gradientScale *= 0.5;
    }
    else if (d.x == 1 && d.y == 1)
    {
        sampleUV = localUV; // A standalone diffuse texture uses hardware wrap.
    }
    float3 col = tex2Dgrad(DiffuseTiles, (tile + sampleUV)/d.xy,
        ddxUV * gradientScale, ddyUV * gradientScale).rgb;
    if (i == 0) { ColorOut = col; continue; }
    float2 atile = float2(fmod((float)i,a.x),floor(i/a.x));
    float alpha = 0;
    float2 ai = min(0.5,max(a.zw,max(abs(dx),abs(dy)))*0.5);
    [unroll] for (int y=-1;y<=1;++y)
    [unroll] for (int x=-1;x<=1;++x)
    {
        float2 coord = clamp(UV + float2(x,y)*a.zw*info.y,ai,1-ai);
        alpha += tex2Dgrad(AlphaTiles,(atile+coord)/a.xy,dx/a.xy,dy/a.xy).r
            *((2-abs(x))*(2-abs(y)) / 16.0);
    }
    if (layer.w > 0.5) alpha = 1-alpha;
    ColorOut = lerp(ColorOut,col,saturate(layer.z*smoothstep(0.5-info.z,0.5+info.z,alpha)));
}
)");
    node->AddCodeBlock(block);
    library->AddNode(node);
}

NiMaterialNodeLibrary* NiExtendedMaterialNodeLibrary::CreateMaterialNodeLibrary()
{
    NiMaterialNodeLibrary* pkLib =
        NiStandardMaterialNodeLibrary::CreateMaterialNodeLibrary();

    AddTerrainSplatTextureArrayNode(pkLib);
    AddDX9TerrainNode(pkLib);

    return pkLib;
}
