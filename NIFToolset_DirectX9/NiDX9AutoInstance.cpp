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
#include <NiTimeController.h>
#include <NiVisibleArray.h>

#include <cstring>
#include <unordered_map>
#include <vector>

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


// Property, effect and extra data equality. The material is compared separately (key fields).
//------------------------------------------------------------------------------------------------
bool HasMatchingStates(NiMesh& kFirst, NiMesh& kSecond)
{
    if ((kFirst.GetEffectState() != kSecond.GetEffectState() &&
        (!kFirst.GetEffectState() || !kFirst.GetEffectState()->Equal(kSecond.GetEffectState()))) ||
        !HasMatchingExtraData(kFirst, kSecond))
        return false;
    NiPropertyState* pkFirstState = kFirst.GetPropertyState();
    NiPropertyState* pkSecondState = kSecond.GetPropertyState();
    if (pkFirstState == pkSecondState)
        return true;
    if (!pkFirstState || !pkSecondState)
        return false;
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

//------------------------------------------------------------------------------------------------
// Instancing keys
//
// A key stands for "everything that must be equal to share one instanced draw": geometry
// (stream identity, regions, semantics), material + extra data, property contents, effect
// state and extra data. It is built once per mesh (at its first draw, or when one of its inputs
// changes) and interned, so equivalent meshes from different NIF loads share one key. Each frame,
// a run is then a sequence of neighbours whose cached key slot is the same number.
//------------------------------------------------------------------------------------------------

// Serials are never reused, also across ClearAutoInstances, so a mesh cache that names a freed
// or recycled slot never matches it again.
NiUInt32 g_uiNextKeySerial = 0;

NiUInt32 NewKeySerial()
{
    if (++g_uiNextKeySerial == 0)
        ++g_uiNextKeySerial;
    return g_uiNextKeySerial;
}

//------------------------------------------------------------------------------------------------
inline void MixHash(NiUInt64& uiHash, NiUInt64 uiValue)
{
    uiHash ^= uiValue + 0x9e3779b97f4a7c15ull + (uiHash << 6) + (uiHash >> 2);
}

//------------------------------------------------------------------------------------------------
// Value used to compare one stream between two meshes: the interned geometry identity when the
// stream has one, otherwise the stream itself (only the very same stream then matches).
inline const void* GetStreamMatchValue(NiDataStream* pkStream)
{
    const void* pvIdentity = static_cast<NiDX9DataStream*>(pkStream)->GetStaticGeometryIdentity();
    return pvIdentity ? pvIdentity : pkStream;
}

//------------------------------------------------------------------------------------------------
// Fingerprint of the mesh's own geometry inputs: which refs, which streams, and the revision of
// static streams (bumped by every write). While it is unchanged, the geometry already validated
// against the key's signature is still valid, so the per-frame check is a few loads instead of a
// full HasMatchingGeometry (identities, regions, semantics). Region bindings are not covered: they
// are set at load time and never change on drawable meshes.
inline NiUInt64 ComputeGeometryStamp(NiMesh& kMesh, NiUInt32 uiCount)
{
    NiUInt64 uiStamp = uiCount;
    for (NiUInt32 uiIndex = 0; uiIndex < uiCount; ++uiIndex)
    {
        NiDataStreamRef* pkRef = kMesh.GetStreamRefAt(uiIndex);
        NiDataStream* pkStream = pkRef->GetDataStream();
        MixHash(uiStamp, reinterpret_cast<size_t>(pkRef));
        MixHash(uiStamp, reinterpret_cast<size_t>(pkStream));
        // Only static streams can be matched by content (geometry identity), so only their
        // writes invalidate the key. Mutable/volatile streams match by pointer alone: a shared,
        // rewritten-every-frame stream (morph output shared by clones) keeps its key.
        if (pkStream && (pkStream->GetAccessMask() & NiDataStream::ACCESS_CPU_WRITE_STATIC))
            MixHash(uiStamp, pkStream->GetRevisionID());
    }
    return uiStamp;
}

//------------------------------------------------------------------------------------------------
// Pre-filter only: equal meshes must give equal hashes; different meshes may collide.
NiUInt64 ComputeKeyHash(NiMesh& kMesh, bool bInstanceUV)
{
    NiUInt64 uiHash = 0;
    MixHash(uiHash, reinterpret_cast<size_t>(kMesh.GetActiveMaterial()));
    MixHash(uiHash, kMesh.GetActiveMaterialInstance()->GetMaterialExtraData());
    MixHash(uiHash, static_cast<NiUInt64>(kMesh.GetPrimitiveType()));
    MixHash(uiHash, bInstanceUV ? 1 : 0);
    const NiUInt32 uiStreamCount = kMesh.GetStreamRefCount();
    MixHash(uiHash, uiStreamCount);
    for (NiUInt32 uiIndex = 0; uiIndex < uiStreamCount; ++uiIndex)
    {
        NiDataStreamRef* pkRef = kMesh.GetStreamRefAt(uiIndex);
        const NiDataStream::Region& kRegion = pkRef->GetRegionForSubmesh(0);
        MixHash(uiHash, reinterpret_cast<size_t>(GetStreamMatchValue(pkRef->GetDataStream())));
        MixHash(uiHash, kRegion.GetStartIndex());
        MixHash(uiHash, kRegion.GetRange());
    }
    const NiTexturingProperty::Map* pkBaseMap = GetBaseMap(kMesh);
    MixHash(uiHash, reinterpret_cast<size_t>(pkBaseMap ? pkBaseMap->GetTexture() : NULL));
    NiProperty* apkProperties[NiProperty::MAX_TYPES];
    kMesh.GetPropertyState()->GetProperties(apkProperties);
    NiUInt64 uiMask = 0;
    for (NiUInt32 uiIndex = 0; uiIndex < NiProperty::MAX_TYPES; ++uiIndex)
        if (apkProperties[uiIndex])
            uiMask |= NiUInt64(1) << uiIndex;
    MixHash(uiHash, uiMask);
    return uiHash;
}

//------------------------------------------------------------------------------------------------
// A key only compares property contents when it is built, so a property whose controller changes
// it in place would make every instance draw with the first one's values. Texture transform
// controllers are the exception: the base map transform is sent per instance (bInstanceUV) and
// only its presence is part of the key.
bool HasStateAnimatingControllers(NiMesh& kMesh)
{
    NiProperty* apkProperties[NiProperty::MAX_TYPES];
    kMesh.GetPropertyState()->GetProperties(apkProperties);
    for (NiUInt32 uiIndex = 0; uiIndex < NiProperty::MAX_TYPES; ++uiIndex)
    {
        if (!apkProperties[uiIndex])
            continue;
        for (NiTimeController* pkController = apkProperties[uiIndex]->GetControllers();
            pkController; pkController = pkController->GetNext())
        {
            if (std::strcmp(pkController->GetRTTI()->GetName(),
                "NiTextureTransformController") != 0)
                return true;
        }
    }
    return false;
}

//------------------------------------------------------------------------------------------------
// Private mesh that holds the key's inputs (stream refs, states, extra data) by reference, so
// they stay alive and comparable. It is never drawn.
NiMeshPtr CreateKeySignature(NiMesh& kSourceMesh)
{
    NiMeshPtr spMesh = NiNew NiMesh();
    spMesh->SetSubmeshCount(1);
    spMesh->SetPrimitiveType(kSourceMesh.GetPrimitiveType());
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
    spMesh->SetPropertyState(kSourceMesh.GetPropertyState());
    spMesh->SetEffectState(kSourceMesh.GetEffectState());
    return spMesh;
}
}

//------------------------------------------------------------------------------------------------
struct NiDX9Renderer::AutoInstanceCache : public NiMemObject
{
    // Keys unused this many frames lose their proxy (and its instance vertex buffer).
    static constexpr NiUInt32 PROXY_IDLE_FRAMES = 120;
    // Keys unused this many frames are freed; their meshes rebuild a key if drawn again.
    static constexpr NiUInt32 KEY_IDLE_FRAMES = 1800;

    struct InstanceKey
    {
        // 0 when the slot is free.
        NiUInt32 m_uiSerial = 0;
        NiUInt64 m_uiHash = 0;
        // Holds the inputs the key was built from: stream refs, states, extra data.
        NiMeshPtr m_spSignature;
        NiMaterialPtr m_spMaterial;
        NiUInt32 m_uiMaterialExtra = 0;
        bool m_bInstanceUV = false;
        NiUInt32 m_uiLastFrame = 0;

        // Instanced proxy, created on the first submitted run.
        NiMeshPtr m_spProxy;
        // Shader/binding pair already validated for this proxy. Held by smart pointer so
        // the addresses cannot be recycled while compared.
        NiShaderPtr m_spValidatedShader;
        NiDX9MeshMaterialBindingPtr m_spValidatedBinding;
        // Set when the proxy or its shader could not be used; retried after a while.
        bool m_bRejected = false;
        NiUInt32 m_uiRejectedFrame = 0;

        void Reject(NiUInt32 uiFrame)
        {
            ReleaseProxy();
            m_bRejected = true;
            m_uiRejectedFrame = uiFrame;
        }
        void ReleaseProxy()
        {
            m_spProxy = NULL;
            m_spValidatedShader = NULL;
            m_spValidatedBinding = NULL;
        }
        void Free()
        {
            ReleaseProxy();
            m_uiSerial = 0;
            m_spSignature = NULL;
            m_spMaterial = NULL;
            m_bRejected = false;
        }
    };

    // Slot 0 is never used: a mesh cache slot of 0 means "cannot be instanced".
    std::vector<InstanceKey> m_kKeys = std::vector<InstanceKey>(1);
    std::vector<NiUInt32> m_kFreeSlots;
    std::unordered_multimap<NiUInt64, NiUInt32> m_kKeysByHash;
    NiVisibleArray m_kPending;
    NiVisibleArray m_kDraw;
    NiUInt32 m_uiLastSweep = 0;
    bool m_bActive = false;

    //--------------------------------------------------------------------------------------------
    // Returns the mesh's key slot, 0 when it cannot be instanced. After the first frame this is
    // a handful of pointer compares, plus the geometry check against the key's signature.
    NiUInt32 ResolveKey(NiRenderObject& kObject, NiUInt32 uiFrame)
    {
        if (kObject.GetRTTI() != &NiMesh::ms_RTTI)
            return 0;
        NiMesh& kMesh = static_cast<NiMesh&>(kObject);
        const NiMaterial* pkMaterial = kMesh.GetActiveMaterial();
        // Inputs that can change without any state pointer changing: checked every frame.
        if (!pkMaterial || kMesh.GetInstanced() || kMesh.GetModifierCount() ||
            kMesh.GetControllers() || kMesh.GetWorldTransform().m_fScale <= 0)
            return 0;
        const NiMaterialInstance* pkInstance = kMesh.GetActiveMaterialInstance();
        NiMesh::AutoInstanceKeyCache& kCache = kMesh.GetAutoInstanceKeyCache();
        if (kCache.m_bValid &&
            kCache.m_spPropertyState.data() == kMesh.GetPropertyState() &&
            kCache.m_spEffectState.data() == kMesh.GetEffectState() &&
            kCache.m_pvMaterial == pkMaterial &&
            kCache.m_uiMaterialExtraData == pkInstance->GetMaterialExtraData() &&
            kCache.m_pvShader == pkInstance->GetCachedShader() &&
            kCache.m_uiStreamCount == kMesh.GetStreamRefCount() &&
            kCache.m_uiExtraDataCount == kMesh.GetExtraDataSize())
        {
            if (!kCache.m_uiSlot)
                return 0;
            if (kCache.m_uiSlot < m_kKeys.size())
            {
                InstanceKey& kKey = m_kKeys[kCache.m_uiSlot];
                // Streams can be swapped or rewritten in place: the geometry stamp catches both
                // (ref/stream pointers and revisions) without re-running HasMatchingGeometry.
                if (kKey.m_uiSerial == kCache.m_uiSerial &&
                    kCache.m_uiGeometryStamp ==
                    ComputeGeometryStamp(kMesh, kCache.m_uiStreamCount))
                {
                    kKey.m_uiLastFrame = uiFrame;
                    return kCache.m_uiSlot;
                }
            }
        }
        return RebuildKey(kMesh, kCache, uiFrame);
    }

    //--------------------------------------------------------------------------------------------
    NiUInt32 RebuildKey(NiMesh& kMesh, NiMesh::AutoInstanceKeyCache& kCache, NiUInt32 uiFrame)
    {
        const NiMaterialInstance* pkInstance = kMesh.GetActiveMaterialInstance();
        kCache.m_spPropertyState = kMesh.GetPropertyState();
        kCache.m_spEffectState = kMesh.GetEffectState();
        kCache.m_pvMaterial = kMesh.GetActiveMaterial();
        kCache.m_uiMaterialExtraData = pkInstance->GetMaterialExtraData();
        kCache.m_pvShader = pkInstance->GetCachedShader();
        kCache.m_uiStreamCount = kMesh.GetStreamRefCount();
        kCache.m_uiExtraDataCount = kMesh.GetExtraDataSize();
        kCache.m_uiGeometryStamp = 0;
        kCache.m_uiSlot = 0;
        kCache.m_uiSerial = 0;
        kCache.m_bValid = true;

        if (!GetInstanceCandidate(kMesh) || HasStateAnimatingControllers(kMesh))
            return 0;
        // Candidates have non-null DX9 streams (GetInstanceCandidate), so the stamp is valid.
        kCache.m_uiGeometryStamp = ComputeGeometryStamp(kMesh, kCache.m_uiStreamCount);

        const bool bInstanceUV = HasInstanceUV(kMesh);
        const NiUInt64 uiHash = ComputeKeyHash(kMesh, bInstanceUV);
        auto kRange = m_kKeysByHash.equal_range(uiHash);
        for (auto kIter = kRange.first; kIter != kRange.second; ++kIter)
        {
            InstanceKey& kKey = m_kKeys[kIter->second];
            NiMesh& kSignature = *kKey.m_spSignature;
            if (static_cast<const void*>(kKey.m_spMaterial.data()) != kCache.m_pvMaterial ||
                kKey.m_uiMaterialExtra != kCache.m_uiMaterialExtraData ||
                kKey.m_bInstanceUV != bInstanceUV ||
                kSignature.GetPrimitiveType() != kMesh.GetPrimitiveType() ||
                kSignature.GetStreamRefCount() != kCache.m_uiStreamCount ||
                !HasMatchingGeometry(kSignature, kMesh, kCache.m_uiStreamCount) ||
                !HasMatchingStates(kSignature, kMesh))
                continue;
            kKey.m_uiLastFrame = uiFrame;
            kCache.m_uiSlot = kIter->second;
            kCache.m_uiSerial = kKey.m_uiSerial;
            return kCache.m_uiSlot;
        }

        NiMeshPtr spSignature = CreateKeySignature(kMesh);
        if (!spSignature)
            return 0;
        NiUInt32 uiSlot;
        if (!m_kFreeSlots.empty())
        {
            uiSlot = m_kFreeSlots.back();
            m_kFreeSlots.pop_back();
        }
        else
        {
            uiSlot = static_cast<NiUInt32>(m_kKeys.size());
            m_kKeys.emplace_back();
        }
        InstanceKey& kKey = m_kKeys[uiSlot];
        kKey.m_uiSerial = NewKeySerial();
        kKey.m_uiHash = uiHash;
        kKey.m_spSignature = spSignature;
        kKey.m_spMaterial = const_cast<NiMaterial*>(kMesh.GetActiveMaterial());
        kKey.m_uiMaterialExtra = kCache.m_uiMaterialExtraData;
        kKey.m_bInstanceUV = bInstanceUV;
        kKey.m_uiLastFrame = uiFrame;
        m_kKeysByHash.emplace(uiHash, uiSlot);
        kCache.m_uiSlot = uiSlot;
        kCache.m_uiSerial = kKey.m_uiSerial;
        return uiSlot;
    }

    //--------------------------------------------------------------------------------------------
    void Sweep(NiUInt32 uiFrame)
    {
        for (NiUInt32 uiSlot = 1; uiSlot < m_kKeys.size(); ++uiSlot)
        {
            InstanceKey& kKey = m_kKeys[uiSlot];
            if (!kKey.m_uiSerial)
                continue;
            const NiUInt32 uiIdle = uiFrame - kKey.m_uiLastFrame;
            if (uiIdle >= KEY_IDLE_FRAMES)
            {
                auto kRange = m_kKeysByHash.equal_range(kKey.m_uiHash);
                for (auto kIter = kRange.first; kIter != kRange.second; ++kIter)
                {
                    if (kIter->second == uiSlot)
                    {
                        m_kKeysByHash.erase(kIter);
                        break;
                    }
                }
                kKey.Free();
                m_kFreeSlots.push_back(uiSlot);
            }
            else if (uiIdle >= PROXY_IDLE_FRAMES)
            {
                kKey.ReleaseProxy();
            }
        }
        m_uiLastSweep = uiFrame;
    }

    struct RenderSequence
    {
        NiDX9Renderer& m_kRenderer;
        AutoInstanceCache& m_kCache;
        NiVisibleArray& m_kVisible;
        NiShader* m_pkBucketShader;
        NiUInt32 m_uiObjectCount;
        NiUInt32 m_uiFrame;
        // Last ResolveKey result. Only valid while nothing was rendered, because draw
        // callbacks may change the objects (see Render).
        NiUInt32 m_uiMemoIndex;
        NiUInt32 m_uiMemoSlot;

        NiUInt32 GetKeySlot(NiUInt32 uiIndex)
        {
            if (m_uiMemoIndex != uiIndex)
            {
                m_uiMemoSlot = m_kCache.ResolveKey(GetObject(uiIndex), m_uiFrame);
                m_uiMemoIndex = uiIndex;
            }
            return m_uiMemoSlot;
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
                NiUInt32 uiSlot = 0;
                const NiUInt32 uiRunLength = GetRunLength(uiIndex, uiSlot);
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
                const bool bSubmitted = SubmitRun(uiIndex, uiRunLength, uiSlot);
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

        // Neighbours are instanced together when they resolve to the same key slot.
        NiUInt32 GetRunLength(NiUInt32 uiIndex, NiUInt32& uiSlot)
        {
            uiSlot = GetKeySlot(uiIndex);
            if (!uiSlot)
                return 1;
            InstanceKey& kKey = m_kCache.m_kKeys[uiSlot];
            if (kKey.m_bRejected)
            {
                if (m_uiFrame - kKey.m_uiRejectedFrame < PROXY_IDLE_FRAMES)
                    return 1;
                kKey.m_bRejected = false;
            }
            NiUInt32 uiRunLength = 1;
            while (uiRunLength < MAX_INSTANCES && uiRunLength < m_uiObjectCount - uiIndex &&
                GetKeySlot(uiIndex + uiRunLength) == uiSlot)
            {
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

        bool SubmitRun(NiUInt32 uiIndex, NiUInt32 uiRunLength, NiUInt32 uiSlot)
        {
            NiMesh* pkFirstMesh = static_cast<NiMesh*>(&GetObject(uiIndex));
            InvalidateMemo();
            // m_kKeys does not grow while a run is submitted (no ResolveKey in here).
            InstanceKey* pkEntry = &m_kCache.m_kKeys[uiSlot];
            const bool bInstanceUV = pkEntry->m_bInstanceUV;
            if (!pkEntry->m_spProxy)
            {
                pkEntry->m_spProxy = CreateInstanceMesh(*pkFirstMesh, bInstanceUV);
                if (!pkEntry->m_spProxy)
                {
                    pkEntry->Reject(m_uiFrame);
                    return false;
                }
            }
            NiMesh* pkProxy = pkEntry->m_spProxy;
            NiMesh* pkSignature = pkEntry->m_spSignature;

            // Every member of the key has the same property and effect contents as the
            // signature, so the proxy draws with the signature's states. They never change,
            // so the material (NiStandardMaterial::IsShaderCurrent) is only re-evaluated once
            // per proxy, or when a source flags an explicit DIRTY. The proxy holds the states
            // by smart pointer, so pointer equality cannot be an address reuse.
            bool bMaterialDirty = pkProxy->GetPropertyState() != pkSignature->GetPropertyState() ||
                pkProxy->GetEffectState() != pkSignature->GetEffectState();
            // The source's own shader is NOT re-evaluated here: only the proxy is drawn. An
            // explicit DIRTY is forwarded to the proxy once (ConsumeDirtyForProxy); the source
            // stays DIRTY and re-evaluates itself only if it is ever drawn on its own.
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
                pkProxy->SetPropertyState(pkSignature->GetPropertyState());
                pkProxy->SetEffectState(pkSignature->GetEffectState());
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
                    // The material picked a shader that cannot draw instances: stop trying
                    // for a while instead of evaluating it again every frame.
                    pkEntry->Reject(m_uiFrame);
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
    if (uiFrame - kCache.m_uiLastSweep >= AutoInstanceCache::PROXY_IDLE_FRAMES)
        kCache.Sweep(uiFrame);
    AutoInstanceCache::RenderSequence kSequence = { *this, kCache, kVisible, pkBucketShader,
        uiObjectCount, uiFrame, ~0u, 0 };
    kSequence.Render();
}