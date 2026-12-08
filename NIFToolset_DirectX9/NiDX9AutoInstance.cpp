// Precompiled Header
#include "NiD3DRendererPCH.h"

#include "NiDX9Renderer.h"
#include "NiDX9DataStream.h"
#include "NiDX9FragmentShader.h"
#include "NiDX9MeshMaterialBinding.h"
#include <NiCommonSemantics.h>
#include <NiDynamicEffectState.h>
#include <NiInstancingUtilities.h>
#include <NiLight.h>
#include <NiMesh.h>
#include <NiPropertyState.h>
#include <NiRenderObjectMaterialOption.h>
#include <NiSCMExtraData.h>
#include <NiStandardMaterial.h>
#include <NiTexturingProperty.h>
#include <NiTextureTransform.h>
#include <NiVisibleArray.h>

namespace
{
constexpr NiUInt32 MAX_INSTANCES = 128;

//------------------------------------------------------------------------------------------------
class NiDX9InstanceMesh final : public NiMesh
{
public:
    explicit NiDX9InstanceMesh(bool bInstanceUV) :
        m_bInstanceUV(bInstanceUV)
    {
    }
    bool HasInstanceBaseUV() const override
    {
        return m_bInstanceUV;
    }
    bool RequiresMaterialOption(const NiFixedString& kOption) const override
    {
        return kOption == NiRenderObjectMaterialOption::TRANSFORM_INSTANCED();
    }
private:
    bool m_bInstanceUV;
};

//------------------------------------------------------------------------------------------------
const NiTexturingProperty::Map* GetBaseMap(NiMesh& kMesh)
{
    const NiTexturingProperty* pkTexturing = kMesh.GetPropertyState()->GetTexturing();
    return pkTexturing ? pkTexturing->GetBaseMap() : NULL;
}

//------------------------------------------------------------------------------------------------
bool HasInstanceUV(NiMesh& kMesh)
{
    const NiTexturingProperty::Map* pkBaseMap = GetBaseMap(kMesh);
    return pkBaseMap && pkBaseMap->GetTextureTransform();
}

//------------------------------------------------------------------------------------------------
NiMesh* GetInstanceCandidate(NiRenderObject& kObject)
{
    if (kObject.GetRTTI() != &NiMesh::ms_RTTI)
        return NULL;
    NiMesh& kMesh = static_cast<NiMesh&>(kObject);
    const NiMaterial* pkMaterial = kMesh.GetActiveMaterial();
    if (!pkMaterial || pkMaterial->GetRTTI() != &NiStandardMaterial::ms_RTTI ||
        !kMesh.GetPropertyState() || kMesh.GetSubmeshCount() != 1 ||
        kMesh.GetInstanced() || kMesh.GetModifierCount() || kMesh.GetControllers() ||
        kMesh.GetInputDataIsFromStreamOut() || kMesh.GetWorldTransform().m_fScale <= 0)
        return NULL;
    NiDX9FragmentShader* pkOriginalShader = NiDynamicCast(NiDX9FragmentShader,
        kMesh.GetActiveMaterialInstance()->GetCachedShader());
    if (!pkOriginalShader || pkOriginalShader->GetRenderPassCount() != 1 ||
        kMesh.GetCurrentMaterialOutputStreamRefCount())
        return NULL;
    NiDynamicEffectState* pkEffects = kMesh.GetEffectState();
    if (pkEffects)
    {
        if (pkEffects->GetProjLightHeadPos() || pkEffects->GetProjShadowHeadPos() ||
            pkEffects->GetEnvironmentMap() || pkEffects->GetFogMap())
            return NULL;
        NiDynEffectStateIter kLightPos = pkEffects->GetLightHeadPos();
        while (kLightPos)
            if (pkEffects->GetNextLight(kLightPos)->GetShadowGenerator())
                return NULL;
    }
    const NiTexturingProperty* pkTexturing = kMesh.GetPropertyState()->GetTexturing();
    if (pkTexturing)
    {
        if (pkTexturing->GetRTTI() != &NiTexturingProperty::ms_RTTI || pkTexturing->GetShaderMapCount())
            return NULL;
        const NiTPrimitiveArray<NiTexturingProperty::Map*>& kMaps = pkTexturing->GetMaps();
        for (NiUInt32 uiIndex = 1; uiIndex < kMaps.GetSize(); ++uiIndex)
            if (kMaps.GetAt(uiIndex))
                return NULL;
        const NiTexturingProperty::Map* pkBaseMap = pkTexturing->GetBaseMap();
        if (pkBaseMap && (!pkBaseMap->GetTexture() || pkBaseMap->GetTextureIndex() >= 8))
            return NULL;
    }
    // The index stream is the USAGE_VERTEX_INDEX one: detecting it here replaces a
    // FindStreamRef(INDEX) semantic search over every stream and element.
    bool bHasIndexStream = false;
    const NiUInt32 uiStreamCount = kMesh.GetStreamRefCount();
    for (NiUInt32 uiIndex = 0; uiIndex < uiStreamCount; ++uiIndex)
    {
        NiDataStreamRef* pkStreamRef = kMesh.GetStreamRefAt(uiIndex);
        NiDataStream* pkStream = pkStreamRef ? pkStreamRef->GetDataStream() : NULL;
        if (!pkStream || pkStream->GetRTTI() != &NiDX9DataStream::ms_RTTI ||
            pkStreamRef->IsPerInstance() || !pkStreamRef->GetSubmeshRemapCount() ||
            pkStreamRef->GetRegionIndexForSubmesh(0) >= pkStream->GetRegionCount())
            return NULL;
        const NiDataStream::Usage eUsage = pkStream->GetUsage();
        if (eUsage == NiDataStream::USAGE_VERTEX_INDEX)
            bHasIndexStream = true;
        else if (eUsage != NiDataStream::USAGE_VERTEX)
            return NULL;
    }
    return bHasIndexStream ? &kMesh : NULL;
}

// Compare stream layout, regions and contents before sharing an indexed draw.
// Two different streams match when they share a static geometry identity: that interned key
// already covers size, stride, usage, element formats/offsets and bytes. Regions and semantic
// bindings are owned by the ref and are always compared.
//------------------------------------------------------------------------------------------------
bool HasMatchingGeometry(NiMesh& kFirst, NiMesh& kSecond, NiUInt32 uiCount)
{
    if (kFirst.GetPrimitiveType() != kSecond.GetPrimitiveType())
        return false;
    for (NiUInt32 uiIndex = 0; uiIndex < uiCount; ++uiIndex)
    {
        const NiDataStreamRef* pkFirstRef = kFirst.GetStreamRefAt(uiIndex);
        const NiDataStreamRef* pkSecondRef = kSecond.GetStreamRefAt(uiIndex);
        if (pkFirstRef == pkSecondRef)
            continue;
        const NiDataStream* pkFirstStream = pkFirstRef->GetDataStream();
        const NiDataStream* pkSecondStream = pkSecondRef->GetDataStream();
        if (pkFirstStream != pkSecondStream)
        {
            // Cached per stream revision, so this is a pointer compare after the first frame.
            const void* pvIdentity = static_cast<NiDX9DataStream*>(
                const_cast<NiDataStream*>(pkFirstStream))->GetStaticGeometryIdentity();
            if (!pvIdentity || pvIdentity != static_cast<NiDX9DataStream*>(
                const_cast<NiDataStream*>(pkSecondStream))->GetStaticGeometryIdentity())
                return false;
        }
        const NiDataStream::Region& kFirstRegion = pkFirstRef->GetRegionForSubmesh(0);
        const NiDataStream::Region& kSecondRegion = pkSecondRef->GetRegionForSubmesh(0);
        if (kFirstRegion.GetStartIndex() != kSecondRegion.GetStartIndex() ||
            kFirstRegion.GetRange() != kSecondRegion.GetRange() ||
            !pkFirstRef->HasSameSemantics(*pkSecondRef))
            return false;
    }
    return true;
}

// Pointer-only rejection used before the full candidate/state/geometry checks.
//------------------------------------------------------------------------------------------------
inline bool QuickReject(NiMesh& kFirst, NiRenderObject& kNext)
{
    if (kNext.GetRTTI() != &NiMesh::ms_RTTI)
        return true;
    NiMesh& kNextMesh = static_cast<NiMesh&>(kNext);
    if (kNextMesh.GetActiveMaterial() != kFirst.GetActiveMaterial() ||
        kNextMesh.GetStreamRefCount() != kFirst.GetStreamRefCount() ||
        kNextMesh.GetPrimitiveType() != kFirst.GetPrimitiveType())
        return true;

    // Neighbours of one shader bucket share the material, so the usual difference is the
    // geometry: compare the first stream (pointer, then cached identity) before the full
    // candidate checks. Same rule as HasMatchingGeometry, so nothing it accepts is lost.
    if (!kFirst.GetStreamRefCount())
        return false;
    const NiDataStreamRef* pkFirstRef = kFirst.GetStreamRefAt(0);
    const NiDataStreamRef* pkNextRef = kNextMesh.GetStreamRefAt(0);
    if (pkFirstRef == pkNextRef)
        return false;
    NiDataStream* pkFirstStream = pkFirstRef ? pkFirstRef->GetDataStream() : NULL;
    NiDataStream* pkNextStream = pkNextRef ? pkNextRef->GetDataStream() : NULL;
    if (pkFirstStream == pkNextStream)
        return false;
    if (!pkFirstStream || !pkNextStream ||
        pkFirstStream->GetRTTI() != &NiDX9DataStream::ms_RTTI ||
        pkNextStream->GetRTTI() != &NiDX9DataStream::ms_RTTI)
        return true;
    const void* pvIdentity =
        static_cast<NiDX9DataStream*>(pkFirstStream)->GetStaticGeometryIdentity();
    return !pvIdentity ||
        pvIdentity != static_cast<NiDX9DataStream*>(pkNextStream)->GetStaticGeometryIdentity();
}

// The proxy builds its own shader constant binding cache.
//------------------------------------------------------------------------------------------------
bool IsSourceExtra(NiExtraData* pkExtraData)
{
    return pkExtraData && pkExtraData->GetRTTI() != &NiSCMExtraData::ms_RTTI;
}

//------------------------------------------------------------------------------------------------
bool HasMatchingExtraData(NiMesh& kFirst, NiMesh& kSecond)
{
    NiUInt32 uiFirstExtraCount = 0;
    NiUInt32 uiSecondExtraCount = 0;
    for (NiUInt32 uiIndex = 0; uiIndex < kFirst.GetExtraDataSize(); ++uiIndex)
    {
        NiExtraData* pkExtraData = kFirst.GetExtraDataAt(uiIndex);
        if (!IsSourceExtra(pkExtraData))
            continue;
        ++uiFirstExtraCount;
        NiExtraData* pkOtherExtraData = kSecond.GetExtraData(pkExtraData->GetName());
        if (pkOtherExtraData != pkExtraData && (!pkOtherExtraData || pkOtherExtraData->GetRTTI() !=
            pkExtraData->GetRTTI() ||
            !pkExtraData->IsEqual(pkOtherExtraData)))
            return false;
    }
    for (NiUInt32 uiIndex = 0; uiIndex < kSecond.GetExtraDataSize(); ++uiIndex)
        if (IsSourceExtra(kSecond.GetExtraDataAt(uiIndex)))
            ++uiSecondExtraCount;
    return uiFirstExtraCount == uiSecondExtraCount;
}

//------------------------------------------------------------------------------------------------
bool HasMatchingRenderState(NiMesh& kFirst, NiMesh& kSecond)
{
    if (kFirst.GetActiveMaterial() != kSecond.GetActiveMaterial() ||
        kFirst.GetActiveMaterialInstance()->GetMaterialExtraData() !=
        kSecond.GetActiveMaterialInstance()->GetMaterialExtraData() ||
        (kFirst.GetEffectState() != kSecond.GetEffectState() &&
        (!kFirst.GetEffectState() || !kFirst.GetEffectState()->Equal(kSecond.GetEffectState()))) ||
        !HasMatchingExtraData(kFirst, kSecond))
        return false;
    NiPropertyState* pkFirstState = kFirst.GetPropertyState();
    NiPropertyState* pkSecondState = kSecond.GetPropertyState();
    if (pkFirstState == pkSecondState)
        return true;
    NiProperty* apkFirstProperties[NiProperty::MAX_TYPES];
    NiProperty* apkSecondProperties[NiProperty::MAX_TYPES];
    pkFirstState->GetProperties(apkFirstProperties);
    pkSecondState->GetProperties(apkSecondProperties);
    for (NiUInt32 uiIndex = 0; uiIndex < NiProperty::MAX_TYPES; ++uiIndex)
    {
        if (apkFirstProperties[uiIndex] == apkSecondProperties[uiIndex])
            continue;
        if (!apkFirstProperties[uiIndex] || !apkSecondProperties[uiIndex] ||
            apkFirstProperties[uiIndex]->GetRTTI() != apkSecondProperties[uiIndex]->GetRTTI())
            return false;
        if (uiIndex == NiProperty::TEXTURING)
        {
            NiTexturingProperty* pkFirstTexturing = pkFirstState->GetTexturing();
            NiTexturingProperty* pkSecondTexturing = pkSecondState->GetTexturing();
            const NiTexturingProperty::Map* pkFirstMap = GetBaseMap(kFirst);
            const NiTexturingProperty::Map* pkSecondMap = GetBaseMap(kSecond);
            if (pkFirstTexturing->GetApplyMode() != pkSecondTexturing->GetApplyMode() ||
                bool(pkFirstMap) != bool(pkSecondMap))
                return false;
            if (pkFirstMap && (pkFirstMap->GetTexture() != pkSecondMap->GetTexture() ||
                pkFirstMap->GetClampMode() != pkSecondMap->GetClampMode() ||
                pkFirstMap->GetFilterMode() != pkSecondMap->GetFilterMode() ||
                pkFirstMap->GetMaxAnisotropy() != pkSecondMap->GetMaxAnisotropy() ||
                pkFirstMap->GetTextureIndex() != pkSecondMap->GetTextureIndex() ||
                bool(pkFirstMap->GetTextureTransform()) != bool(pkSecondMap->GetTextureTransform())))
                return false;
        }
        else if (!apkFirstProperties[uiIndex]->IsEqual(apkSecondProperties[uiIndex]))
            return false;
    }
    return true;
}

//------------------------------------------------------------------------------------------------
NiMeshPtr CreateInstanceMesh(NiMesh& kSourceMesh, bool bInstanceUV)
{
    NiMeshPtr spMesh = NiNew NiDX9InstanceMesh(bInstanceUV);
    spMesh->SetSubmeshCount(1);
    spMesh->SetPrimitiveType(kSourceMesh.GetPrimitiveType());
    spMesh->SetModelBound(kSourceMesh.GetModelBound());
    for (NiUInt32 uiIndex = 0; uiIndex < kSourceMesh.GetExtraDataSize(); ++uiIndex)
    {
        NiExtraData* pkExtraData = kSourceMesh.GetExtraDataAt(uiIndex);
        if (IsSourceExtra(pkExtraData) && !spMesh->AddExtraData(pkExtraData))
            return NULL;
    }
    for (NiUInt32 uiIndex = 0; uiIndex < kSourceMesh.GetStreamRefCount(); ++uiIndex)
    {
        NiDataStreamRef* pkOriginalRef = kSourceMesh.GetStreamRefAt(uiIndex);
        NiDataStreamRef* pkStreamRef = spMesh->AddStreamRef(pkOriginalRef);
        pkStreamRef->BindRegionToSubmesh(0, pkOriginalRef->GetRegionIndexForSubmesh(0));
    }
    const NiUInt32 uiRowCount = bInstanceUV ? 5 : 3;
    NiDataStreamElementSet kElements;
    for (NiUInt32 uiIndex = 0; uiIndex < uiRowCount; ++uiIndex)
        kElements.AddElement(NiDataStreamElement::F_FLOAT32_4);
    NiDataStreamPtr spInstanceStream = NiDataStream::CreateDataStream(kElements, MAX_INSTANCES,
        NiDataStream::ACCESS_GPU_READ | NiDataStream::ACCESS_CPU_WRITE_VOLATILE,
        NiDataStream::USAGE_VERTEX);
    if (!spInstanceStream)
        return NULL;
    spInstanceStream->AddRegion(NiDataStream::Region(0, 0));
    NiDataStreamRef* pkStreamRef = spMesh->AddStreamRef();
    pkStreamRef->SetDataStream(spInstanceStream);
    pkStreamRef->SetPerInstance(true);
    for (NiUInt32 uiIndex = 0; uiIndex < uiRowCount; ++uiIndex)
        pkStreamRef->BindSemanticToElementDescAt(uiIndex, NiCommonSemantics::INSTANCETRANSFORMS(),
            uiIndex);
    pkStreamRef->BindRegionToSubmesh(0, 0u);
    spMesh->SetInstanced(true);
    spMesh->SetBaseInstanceStream(pkStreamRef);
    spMesh->SetVisibleInstanceStream(pkStreamRef);
    spMesh->UpdateCachedPrimitiveCount();
    const NiMaterialInstance* pkMaterialInstance = kSourceMesh.GetActiveMaterialInstance();
    if (!spMesh->ApplyAndSetActiveMaterial(pkMaterialInstance->GetMaterial(),
        pkMaterialInstance->GetMaterialExtraData()))
        return NULL;
    return spMesh;
}
}

//------------------------------------------------------------------------------------------------
struct NiDX9Renderer::AutoInstanceCache : public NiMemObject
{
    struct CacheEntry
    {
        NiMeshPtr m_spMesh;
        // Shader/binding pair already validated for this proxy. Held by smart pointer so
        // the addresses cannot be recycled while compared.
        NiShaderPtr m_spValidatedShader;
        NiDX9MeshMaterialBindingPtr m_spValidatedBinding;
        NiUInt32 m_uiLastFrame = 0;
        bool m_bInstanceUV = false;

        void Reset()
        {
            m_spMesh = NULL;
            m_spValidatedShader = NULL;
            m_spValidatedBinding = NULL;
        }
    };
    CacheEntry m_akEntries[64];
    NiVisibleArray m_kPending;
    NiVisibleArray m_kDraw;
    NiUInt32 m_uiLastSweep = 0;
    bool m_bActive = false;

    // Each hint is a slot index plus one. It never owns or dereferences a source mesh.
    NiUInt8 m_aucProxyHints[4096] = {};

    NiMesh* MatchProxy(CacheEntry& kEntry, NiMesh& kSourceMesh, bool bInstanceUV,
        const NiMaterial* pkMaterial, NiUInt32 uiMaterialExtra, NiUInt32 uiStreams,
        NiUInt32 uiFrame)
    {
        NiMesh* pkProxy = kEntry.m_spMesh;
        if (!pkProxy || kEntry.m_bInstanceUV != bInstanceUV ||
            pkProxy->GetActiveMaterial() != pkMaterial ||
            pkProxy->GetActiveMaterialInstance()->GetMaterialExtraData() != uiMaterialExtra ||
            pkProxy->GetStreamRefCount() != uiStreams + 1 ||
            !HasMatchingGeometry(*pkProxy, kSourceMesh, uiStreams) ||
            !HasMatchingExtraData(*pkProxy, kSourceMesh))
        {
            return NULL;
        }
        kEntry.m_uiLastFrame = uiFrame;
        return pkProxy;
    }

    CacheEntry* FindOrCreateInstanceMesh(NiMesh& kSourceMesh, bool bInstanceUV, NiUInt32 uiFrame)
    {
        const size_t stAddress = reinterpret_cast<size_t>(&kSourceMesh);
        NiUInt8& ucHint = m_aucProxyHints[((stAddress >> 4) ^ (stAddress >> 16)) & 4095];
        const NiMaterial* pkMaterial = kSourceMesh.GetActiveMaterial();
        const NiUInt32 uiExtra = kSourceMesh.GetActiveMaterialInstance()->GetMaterialExtraData();
        const NiUInt32 uiStreams = kSourceMesh.GetStreamRefCount();
        if (ucHint)
        {
            CacheEntry& kHinted = m_akEntries[ucHint - 1];
            if (MatchProxy(kHinted, kSourceMesh, bInstanceUV, pkMaterial, uiExtra, uiStreams,
                uiFrame))
                return &kHinted;
        }

        NiUInt32 uiVictim = 0;
        for (NiUInt32 ui = 0; ui < 64; ++ui)
        {
            CacheEntry& kEntry = m_akEntries[ui];
            if (!kEntry.m_spMesh)
            {
                uiVictim = ui;
                continue;
            }
            if (ui + 1 != ucHint)
            {
                if (MatchProxy(kEntry, kSourceMesh, bInstanceUV, pkMaterial, uiExtra, uiStreams,
                    uiFrame))
                {
                    ucHint = static_cast<NiUInt8>(ui + 1);
                    return &kEntry;
                }
            }
            if (m_akEntries[uiVictim].m_spMesh &&
                uiFrame - kEntry.m_uiLastFrame > uiFrame - m_akEntries[uiVictim].m_uiLastFrame)
            {
                uiVictim = ui;
            }
        }
        CacheEntry& kVictim = m_akEntries[uiVictim];
        kVictim.Reset();
        kVictim.m_spMesh = CreateInstanceMesh(kSourceMesh, bInstanceUV);
        kVictim.m_bInstanceUV = bInstanceUV;
        kVictim.m_uiLastFrame = uiFrame;
        ucHint = kVictim.m_spMesh ? static_cast<NiUInt8>(uiVictim + 1) : 0;
        return kVictim.m_spMesh ? &kVictim : NULL;
    }

    struct RenderSequence
    {
        NiDX9Renderer& m_kRenderer;
        AutoInstanceCache& m_kCache;
        NiVisibleArray& m_kVisible;
        NiShader* m_pkBucketShader;
        NiUInt32 m_uiObjectCount;
        NiUInt32 m_uiFrame;
        // Last GetInstanceCandidate result. Only valid while nothing was rendered, because
        // draw callbacks may change the objects (see Render).
        NiUInt32 m_uiMemoIndex;
        NiMesh* m_pkMemoCandidate;

        NiMesh* GetCandidate(NiUInt32 uiIndex)
        {
            if (m_uiMemoIndex != uiIndex)
            {
                m_pkMemoCandidate = GetInstanceCandidate(GetObject(uiIndex));
                m_uiMemoIndex = uiIndex;
            }
            return m_pkMemoCandidate;
        }

        void InvalidateMemo()
        {
            m_uiMemoIndex = ~0u;
        }

        void Render()
        {
            NiUInt32 uiPendingBegin = 0;
            for (NiUInt32 uiIndex = 0; uiIndex + 1 < m_uiObjectCount; )
            {
                const NiUInt32 uiRunLength = GetRunLength(uiIndex);
                if (uiRunLength < 2)
                {
                    ++uiIndex;
                    continue;
                }
                if (uiPendingBegin != uiIndex)
                {
                    // Callbacks on earlier ordinary draws may modify the next run.
                    RenderOrdinaryRange(uiPendingBegin, uiIndex);
                    uiPendingBegin = uiIndex;
                    continue;
                }
                const bool bSubmitted = SubmitRun(uiIndex, uiRunLength);
                uiIndex += uiRunLength;
                if (bSubmitted)
                    uiPendingBegin = uiIndex;
            }
            RenderOrdinaryRange(uiPendingBegin, m_uiObjectCount);
        }

        NiRenderObject& GetObject(NiUInt32 uiIndex)
        {
            return m_kVisible.GetAt(m_pkBucketShader ? uiIndex : m_uiObjectCount - 1 - uiIndex);
        }

        void RenderOrdinaryRange(NiUInt32 uiBegin, NiUInt32 uiEnd)
        {
            if (uiBegin == uiEnd)
                return;
            InvalidateMemo();
            if (!m_pkBucketShader)
            {
                for (NiUInt32 uiIndex = uiBegin; uiIndex < uiEnd; ++uiIndex)
                    GetObject(uiIndex).RenderImmediate(&m_kRenderer);
            }
            else if (uiBegin == 0 && uiEnd == m_uiObjectCount)
                m_pkBucketShader->RenderMeshes(&m_kVisible);
            else
            {
                m_kCache.m_kPending.RemoveAll();
                for (NiUInt32 uiIndex = uiBegin; uiIndex < uiEnd; ++uiIndex)
                    m_kCache.m_kPending.Add(GetObject(uiIndex));
                m_pkBucketShader->RenderMeshes(&m_kCache.m_kPending);
                m_kCache.m_kPending.RemoveAll();
            }
        }

        NiUInt32 GetRunLength(NiUInt32 uiIndex)
        {
            // Pointer-only rejection against the next object before the full candidate
            // checks: most neighbours differ by material, so most objects never pay for
            // GetInstanceCandidate.
            if (m_uiObjectCount - uiIndex < 2)
                return 1;
            NiRenderObject& kFirstObject = GetObject(uiIndex);
            if (kFirstObject.GetRTTI() != &NiMesh::ms_RTTI ||
                QuickReject(static_cast<NiMesh&>(kFirstObject), GetObject(uiIndex + 1)))
                return 1;

            NiMesh* pkFirstMesh = GetCandidate(uiIndex);
            NiUInt32 uiRunLength = 1;
            while (pkFirstMesh && uiRunLength < MAX_INSTANCES && uiRunLength < m_uiObjectCount - uiIndex)
            {
                const NiUInt32 uiNext = uiIndex + uiRunLength;
                // Cheapest tests first: most neighbours differ by material or stream count.
                if (QuickReject(*pkFirstMesh, GetObject(uiNext)))
                    break;
                NiMesh* pkNextMesh = GetCandidate(uiNext);
                if (!pkNextMesh ||
                    !HasMatchingGeometry(*pkFirstMesh, *pkNextMesh,
                        pkFirstMesh->GetStreamRefCount()) ||
                    !HasMatchingRenderState(*pkFirstMesh, *pkNextMesh))
                    break;
                ++uiRunLength;
            }
            return uiRunLength;
        }

        // Validation of the shader/binding chosen for the proxy. Result is cached per proxy.
        static bool ValidateInstanceShader(NiMesh* pkProxy, NiDX9FragmentShader* pkShader,
            NiDX9MeshMaterialBinding* pkBinding, bool bInstanceUV)
        {
            if (pkShader->GetRenderPassCount() != 1 || !pkBinding ||
                !pkBinding->GetD3DDeclaration() || !pkBinding->m_pkIndexStreamRef)
                return false;
            // A replacement shader can bind successfully while ignoring the instance stream.
            const NiTPrimitiveArray<NiUInt16>& kStreams = pkBinding->m_kStreamsToSet;
            bool bHasInstanceStream = false;
            const bool bValidStreamZero = kStreams.GetSize() &&
                !pkProxy->GetStreamRefAt(kStreams.GetAt(0))->IsPerInstance();
            for (NiUInt32 uiElement = 0; uiElement < kStreams.GetSize(); ++uiElement)
                if (pkProxy->GetStreamRefAt(kStreams.GetAt(uiElement))->IsPerInstance())
                    bHasInstanceStream = true;
            const NiSemanticAdapterTable& kSemantics = pkShader->GetSemanticAdapterTable();
            const NiFixedString& kInstanceTransforms = NiCommonSemantics::INSTANCETRANSFORMS();
            NiUInt32 uiInstanceRows = 0;
            for (NiUInt32 uiElement = 0; uiElement < kSemantics.GetNumAllocatedTableEntries();
                ++uiElement)
            {
                if (kSemantics.GetGenericSemanticName(uiElement) == kInstanceTransforms)
                {
                    const NiUInt32 uiRow = kSemantics.GetGenericSemanticIndex(uiElement);
                    if (uiRow < 5)
                        uiInstanceRows |= 1u << uiRow;
                }
            }
            return bValidStreamZero && bHasInstanceStream &&
                uiInstanceRows == (bInstanceUV ? 31u : 7u);
        }

        bool SubmitRun(NiUInt32 uiIndex, NiUInt32 uiRunLength)
        {
            NiMesh* pkFirstMesh = static_cast<NiMesh*>(&GetObject(uiIndex));
            InvalidateMemo();
            const bool bInstanceUV = HasInstanceUV(*pkFirstMesh);
            CacheEntry* pkEntry = m_kCache.FindOrCreateInstanceMesh(*pkFirstMesh, bInstanceUV,
                m_uiFrame);
            if (!pkEntry)
            {
                return false;
            }
            NiMesh* pkProxy = pkEntry->m_spMesh;

            // Re-evaluating the material (NiStandardMaterial::IsShaderCurrent) every run was the
            // bulk of GetShaderAndVertexDecl_NoErrorShader. Only do it when the proxy's inputs
            // changed: other property/effect state, or the source itself flagged dirty (property
            // controller, new state...). The proxy holds the previous states by smart pointer, so
            // pointer equality cannot be an address reuse.
            bool bMaterialDirty = pkProxy->GetPropertyState() != pkFirstMesh->GetPropertyState() ||
                pkProxy->GetEffectState() != pkFirstMesh->GetEffectState();
            // The source's own shader is NOT re-evaluated here: only the proxy is drawn, so
            // evaluating both meant two GenerateDescriptor/IsShaderCurrent per run. An explicit
            // DIRTY is forwarded to the proxy once (ConsumeDirtyForProxy); the source stays DIRTY
            // and re-evaluates itself only if it is ever drawn on its own.
            const NiMaterialInstance* pkSourceInstance = pkFirstMesh->GetActiveMaterialInstance();
            if (pkSourceInstance->ConsumeDirtyForProxy() ||
                (!pkSourceInstance->IsMaterialUpdatePending(false) &&
                pkSourceInstance->IsMaterialUpdatePending(
                pkFirstMesh->GetMaterialNeedsUpdateDefault())))
            {
                bMaterialDirty = true;
            }
            if (bMaterialDirty)
            {
                pkProxy->SetPropertyState(pkFirstMesh->GetPropertyState());
                pkProxy->SetEffectState(pkFirstMesh->GetEffectState());
                pkProxy->SetMaterialNeedsUpdate(true);
            }
            NiDX9MeshMaterialBindingPtr spBinding;
            NiD3DShaderInterface* pkShaderInterface =
                m_kRenderer.GetShaderAndVertexDecl_NoErrorShader(pkProxy, spBinding);
            if (!pkShaderInterface || !spBinding || !spBinding->GetD3DDeclaration())
            {
                return false;
            }
            NiDX9FragmentShader* pkShader;
            if (pkEntry->m_spValidatedShader.data() == static_cast<NiShader*>(pkShaderInterface) &&
                pkEntry->m_spValidatedBinding.data() == spBinding.data())
            {
                pkShader = static_cast<NiDX9FragmentShader*>(pkShaderInterface);
            }
            else
            {
                pkEntry->m_spValidatedShader = NULL;
                pkEntry->m_spValidatedBinding = NULL;
                pkShader = NiDynamicCast(NiDX9FragmentShader, pkShaderInterface);
                if (!pkShader || !ValidateInstanceShader(pkProxy, pkShader, spBinding.data(),
                    bInstanceUV))
                {
                    return false;
                }
                pkEntry->m_spValidatedShader = pkShaderInterface;
                pkEntry->m_spValidatedBinding = spBinding;
            }
            NiDataStreamRef* pkStreamRef = pkProxy->GetVisibleInstanceStream();
            NiDataStream* pkStream = pkStreamRef->GetDataStream();
            NiPoint4* pkDest = static_cast<NiPoint4*>(pkStream->Lock(NiDataStream::LOCK_WRITE));
            if (!pkDest)
            {
                return false;
            }
            NiBound kWorldBound = pkFirstMesh->GetWorldBound();
            for (NiUInt32 uiElement = 0; uiElement < uiRunLength; ++uiElement)
            {
                NiMesh& kMesh = static_cast<NiMesh&>(GetObject(uiIndex + uiElement));
                NiInstancingUtilities::PackTransform(kMesh.GetWorldTransform(), pkDest);
                pkDest += 3;
                if (bInstanceUV)
                {
                    const NiMatrix3* pkMatrix = GetBaseMap(kMesh)->GetTextureTransform()->GetMatrix();
                    for (NiUInt32 uiRow = 0; uiRow < 2; ++uiRow)
                        *pkDest++ = NiPoint4(pkMatrix->GetEntry(uiRow, 0), pkMatrix->GetEntry(uiRow, 1),
                            pkMatrix->GetEntry(uiRow, 2), 0);
                }
                if (uiElement)
                    kWorldBound.Merge(&kMesh.GetWorldBound());
            }
            pkStream->Unlock(NiDataStream::LOCK_WRITE);
            pkStreamRef->GetRegionForSubmesh(0).SetRange(uiRunLength);
            pkProxy->SetWorldBound(kWorldBound);
            m_kCache.m_kDraw.Add(*pkProxy);
            pkShader->RenderMeshes(&m_kCache.m_kDraw);
            m_kCache.m_kDraw.RemoveAll();
            ++m_kRenderer.m_uiAutoInstanceBatches;
            m_kRenderer.m_uiAutoInstancesDrawn += uiRunLength;
            return true;
        }

    };
};

//------------------------------------------------------------------------------------------------
void NiDX9Renderer::ClearAutoInstances()
{
    NiDelete m_pkAutoInstanceCache;
    m_pkAutoInstanceCache = NULL;
}

//------------------------------------------------------------------------------------------------
void NiDX9Renderer::RenderVisibleSequence(NiVisibleArray& kVisible, NiShader* pkBucketShader)
{
    const NiUInt32 uiObjectCount = kVisible.GetCount();
    if (!m_bAutoInstancingEnabled || m_bDeviceLost || uiObjectCount < 2 ||
        (m_pkAutoInstanceCache && m_pkAutoInstanceCache->m_bActive) ||
        !(GetFlags() & CAPS_HARDWAREINSTANCING))
    {
        NiRenderer::RenderVisibleSequence(kVisible, pkBucketShader);
        return;
    }
    if (!m_pkAutoInstanceCache)
        m_pkAutoInstanceCache = NiNew AutoInstanceCache();
    AutoInstanceCache& kCache = *m_pkAutoInstanceCache;
    struct ActiveSequence
    {
        bool& m_bActive;
        explicit ActiveSequence(bool& bActive) :
            m_bActive(bActive)
        {
            m_bActive = true;
        }
        ~ActiveSequence()
        {
            m_bActive = false;
        }
    } kActiveSequence(kCache.m_bActive);
    const NiUInt32 uiFrame = GetFrameID();
    if (uiFrame - kCache.m_uiLastSweep >= 120)
    {
        for (AutoInstanceCache::CacheEntry& kEntry : kCache.m_akEntries)
            if (uiFrame - kEntry.m_uiLastFrame >= 120)
                kEntry.Reset();
        kCache.m_uiLastSweep = uiFrame;
    }
    AutoInstanceCache::RenderSequence kSequence = { *this, kCache, kVisible, pkBucketShader,
        uiObjectCount, uiFrame, ~0u, NULL };
    kSequence.Render();
}
