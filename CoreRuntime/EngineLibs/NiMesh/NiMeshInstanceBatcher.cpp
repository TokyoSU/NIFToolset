// EMERGENT GAME TECHNOLOGIES PROPRIETARY INFORMATION
//
// This software is supplied under the terms of a license agreement or
// nondisclosure agreement with Emergent Game Technologies and may not
// be copied or disclosed except in accordance with the terms of that
// agreement.
//
//      Copyright (c) 1996-2009 Emergent Game Technologies.
//      All Rights Reserved.
//
// Emergent Game Technologies, Calabasas, CA 91302
// http://www.emergent.net

#include "NiMeshPCH.h"

#include <NiRenderer.h>
#include <NiSystemDesc.h>
#include <NiAlphaProperty.h>
#include <NiMaterialInstance.h>
#include "NiMesh.h"
#include "NiMeshHWInstance.h"
#include "NiInstancingUtilities.h"
#include "NiMeshInstanceBatcher.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <unordered_map>
#include <vector>

//------------------------------------------------------------------------------------------------
namespace
{

typedef std::uint64_t HashValue;
static const HashValue FNV_OFFSET = 14695981039346656037ull;
static const HashValue FNV_PRIME = 1099511628211ull;

//------------------------------------------------------------------------------------------------
inline void MixValue(HashValue& ulHash, HashValue ulValue)
{
    ulHash ^= ulValue;
    ulHash *= FNV_PRIME;
}

//------------------------------------------------------------------------------------------------
HashValue HashBytes(const void* pvData, size_t stSize)
{
    HashValue ulHash = FNV_OFFSET;
    const unsigned char* pucData = static_cast<const unsigned char*>(pvData);

    size_t stWords = stSize / sizeof(std::uint64_t);
    for (size_t st = 0; st < stWords; ++st)
    {
        std::uint64_t ulWord;
        std::memcpy(&ulWord, pucData + st * sizeof(ulWord), sizeof(ulWord));
        MixValue(ulHash, ulWord);
    }
    for (size_t st = stWords * sizeof(std::uint64_t); st < stSize; ++st)
        MixValue(ulHash, pucData[st]);

    return ulHash;
}

//------------------------------------------------------------------------------------------------
/// Read-locks a data stream for the lifetime of the object. Data() is NULL
/// when the stream could not be locked.
class ScopedStreamRead
{
public:
    explicit ScopedStreamRead(NiDataStream* pkStream) :
        m_pkStream(pkStream),
        m_pvData(NULL)
    {
        if (m_pkStream)
            m_pvData = m_pkStream->Lock(NiDataStream::LOCK_TOOL_READ);
    }

    ~ScopedStreamRead()
    {
        if (m_pkStream && m_pvData)
            m_pkStream->Unlock(NiDataStream::LOCK_TOOL_READ);
    }

    const void* Data() const { return m_pvData; }

private:
    ScopedStreamRead(const ScopedStreamRead&);
    ScopedStreamRead& operator=(const ScopedStreamRead&);

    NiDataStream* m_pkStream;
    void* m_pvData;
};

//------------------------------------------------------------------------------------------------
typedef std::unordered_map<const NiDataStream*, HashValue> StreamHashCache;

/// Content hash of a data stream. Streams that cannot be read are hashed by
/// address, so they only ever match meshes that share the very same stream.
HashValue HashStream(NiDataStream* pkStream, StreamHashCache& kCache)
{
    StreamHashCache::iterator kFound = kCache.find(pkStream);
    if (kFound != kCache.end())
        return kFound->second;

    HashValue ulHash;
    ScopedStreamRead kRead(pkStream);
    if (kRead.Data())
    {
        ulHash = HashBytes(kRead.Data(), pkStream->GetSize());
    }
    else
    {
        ulHash = FNV_OFFSET;
        MixValue(ulHash, reinterpret_cast<std::uintptr_t>(pkStream));
    }

    kCache[pkStream] = ulHash;
    return ulHash;
}

//------------------------------------------------------------------------------------------------
bool StreamContentEqual(NiDataStream* pkA, NiDataStream* pkB)
{
    if (pkA == pkB)
        return true;
    if (!pkA || !pkB)
        return false;
    if (pkA->GetSize() != pkB->GetSize())
        return false;

    ScopedStreamRead kReadA(pkA);
    ScopedStreamRead kReadB(pkB);
    if (!kReadA.Data() || !kReadB.Data())
        return false;

    return std::memcmp(kReadA.Data(), kReadB.Data(), pkA->GetSize()) == 0;
}

//------------------------------------------------------------------------------------------------
bool MeshContentEqual(NiMesh* pkA, NiMesh* pkB)
{
    const NiUInt32 uiCount = pkA->GetStreamRefCount();
    if (uiCount != pkB->GetStreamRefCount())
        return false;

    for (NiUInt32 ui = 0; ui < uiCount; ++ui)
    {
        NiDataStreamRef* pkRefA = pkA->GetStreamRefAt(ui);
        NiDataStreamRef* pkRefB = pkB->GetStreamRefAt(ui);
        if (!pkRefA || !pkRefB)
            return false;

        if (!StreamContentEqual(pkRefA->GetDataStream(),
            pkRefB->GetDataStream()))
        {
            return false;
        }
    }

    return true;
}

//------------------------------------------------------------------------------------------------
bool ExtraDataEqual(NiMesh* pkA, NiMesh* pkB)
{
    if (pkA->GetExtraDataSize() != pkB->GetExtraDataSize())
        return false;

    for (unsigned short us = 0; us < pkA->GetExtraDataSize(); ++us)
    {
        NiExtraData* pkExtraA = pkA->GetExtraDataAt(us);
        NiExtraData* pkExtraB = pkB->GetExtraDataAt(us);
        if (!pkExtraA || !pkExtraB)
        {
            if (pkExtraA != pkExtraB)
                return false;
            continue;
        }
        if (!pkExtraA->IsEqual(pkExtraB))
            return false;
    }

    return true;
}

//------------------------------------------------------------------------------------------------
/// True when two meshes would produce exactly the same draw if they were
/// instances of one mesh (they may still differ in transform).
bool MeshesEquivalent(NiMesh* pkA, NiMesh* pkB)
{
    if (pkA->GetModelBound() != pkB->GetModelBound())
        return false;

    // Primitive type, submesh count, stream layout, materials, properties
    // and effect state. This does not compare vertex/index contents.
    if (!pkA->IsInstancable(pkB))
        return false;

    if (!ExtraDataEqual(pkA, pkB))
        return false;

    return MeshContentEqual(pkA, pkB);
}

//------------------------------------------------------------------------------------------------
HashValue ComputeMeshKey(NiMesh* pkMesh, StreamHashCache& kCache)
{
    HashValue ulHash = FNV_OFFSET;
    MixValue(ulHash, static_cast<HashValue>(pkMesh->GetPrimitiveType()));
    MixValue(ulHash, pkMesh->GetSubmeshCount());
    MixValue(ulHash, pkMesh->GetStreamRefCount());

    for (NiUInt32 ui = 0; ui < pkMesh->GetStreamRefCount(); ++ui)
    {
        NiDataStreamRef* pkRef = pkMesh->GetStreamRefAt(ui);
        NiDataStream* pkStream = pkRef ? pkRef->GetDataStream() : NULL;
        if (!pkStream)
        {
            MixValue(ulHash, 0);
            continue;
        }

        MixValue(ulHash, pkRef->IsPerInstance() ? 1 : 0);
        MixValue(ulHash, pkStream->GetSize());
        MixValue(ulHash, static_cast<HashValue>(pkStream->GetUsage()));
        MixValue(ulHash, pkStream->GetAccessMask());
        MixValue(ulHash, HashStream(pkStream, kCache));
    }

    const NiUInt32 uiMaterialCount = pkMesh->GetMaterialCount();
    MixValue(ulHash, uiMaterialCount);
    for (NiUInt32 ui = 0; ui < uiMaterialCount; ++ui)
    {
        const NiMaterialInstance* pkInstance = pkMesh->GetMaterialInstance(ui);
        const NiMaterial* pkMaterial =
            pkInstance ? pkInstance->GetMaterial() : NULL;
        if (!pkMaterial)
        {
            MixValue(ulHash, 0);
            continue;
        }
        const char* pcName = static_cast<const char*>(pkMaterial->GetName());
        if (pcName)
            MixValue(ulHash, HashBytes(pcName, std::strlen(pcName)));
    }

    NiPropertyState* pkState = pkMesh->GetPropertyState();
    if (pkState)
    {
        NiProperty* apkProps[NiProperty::MAX_TYPES];
        pkState->GetProperties(apkProps);
        HashValue ulMask = 0;
        for (NiUInt32 ui = 0; ui < NiProperty::MAX_TYPES; ++ui)
        {
            if (apkProps[ui])
                ulMask |= (HashValue(1) << ui);
        }
        MixValue(ulHash, ulMask);
    }

    return ulHash;
}

//------------------------------------------------------------------------------------------------
bool IsBatchable(NiMesh* pkMesh, const NiMeshInstanceBatcher::Settings& kSettings)
{
    // Exact class only: particle systems, terrain and other NiMesh
    // subclasses carry behaviour that instancing would drop.
    if (pkMesh->GetRTTI() != &NiMesh::ms_RTTI)
        return false;

    if (pkMesh->GetInstanced())
        return false;
    if (pkMesh->GetModifierCount() != 0)
        return false;
    if (pkMesh->GetControllers())
        return false;
    if (pkMesh->GetAppCulled())
        return false;
    if (pkMesh->GetSubmeshCount() != 1)
        return false;
    if (pkMesh->GetInputDataIsFromStreamOut())
        return false;
    if (!pkMesh->FindStreamRef(NiCommonSemantics::INDEX(), 0))
        return false;

    // NiMesh::IsInstancable dereferences the property state.
    NiPropertyState* pkState = pkMesh->GetPropertyState();
    if (!pkState)
        return false;

    {
        NiProperty* apkProps[NiProperty::MAX_TYPES];
        pkState->GetProperties(apkProps);
        for (NiUInt32 ui = 0; ui < NiProperty::MAX_TYPES; ++ui)
        {
            // Animated properties (color, alpha, UV controllers...) would
            // animate the shared master for every instance.
            if (apkProps[ui] && apkProps[ui]->GetControllers())
                return false;
        }

        NiAlphaProperty* pkAlpha = pkState->GetAlpha();
        if (pkAlpha && pkAlpha->GetAlphaBlending() &&
            !kSettings.m_bBatchAlphaBlended)
        {
            return false;
        }
    }

    return true;
}

//------------------------------------------------------------------------------------------------
struct Candidate
{
    NiMesh* m_pkMesh;
    NiNode* m_pkParent;
    NiUInt32 m_uiChildIndex;
    HashValue m_ulKey;
    std::array<std::int64_t, 3> m_aiCell;
};

typedef std::map<std::array<std::int64_t, 3>, std::vector<size_t> > CellMap;

struct Cluster
{
    NiMesh* m_pkRepresentative;
    CellMap m_kCells;
};

//------------------------------------------------------------------------------------------------
/// Builds one instanced mesh for the given candidates and swaps them for
/// instance nodes. Returns the number of meshes that were replaced.
NiUInt32 BuildInstancedMesh(NiNode* pkRoot,
    const std::vector<Candidate>& kCandidates,
    const std::vector<size_t>& kMembers)
{
    NiMesh* pkRepresentative = kCandidates[kMembers[0]].m_pkMesh;

    NiMeshPtr spMaster = NiDynamicCast(NiMesh, pkRepresentative->Clone());
    if (!spMaster)
        return 0;

    // The instance transforms are world transforms, so the master itself
    // sits at the origin.
    spMaster->SetTranslate(NiPoint3::ZERO);
    spMaster->SetRotate(NiMatrix3::IDENTITY);
    spMaster->SetScale(1.0f);

    // Transforms come from NiMeshHWInstance nodes, so no initial transforms
    // and no active instances yet. Per-instance culling is off: cells keep
    // groups small and the instanced mesh is culled as a whole.
    const NiUInt32 uiMax = static_cast<NiUInt32>(kMembers.size());
    if (!NiInstancingUtilities::EnableMeshInstancing(spMaster, uiMax, NULL,
        0, 65536, false, false, true))
    {
        return 0;
    }

    NiUInt32 uiReplaced = 0;
    for (size_t st = 0; st < kMembers.size(); ++st)
    {
        const Candidate& kCandidate = kCandidates[kMembers[st]];
        NiMesh* pkMesh = kCandidate.m_pkMesh;
        NiNode* pkParent = kCandidate.m_pkParent;

        // The scene must not have changed since the candidates were found.
        if (pkParent->GetAt(kCandidate.m_uiChildIndex) != pkMesh)
            continue;

        NiMeshHWInstancePtr spInstance = NiNew NiMeshHWInstance(spMaster);
        spInstance->SetName(pkMesh->GetName());
        spInstance->SetTranslate(pkMesh->GetTranslate());
        spInstance->SetRotate(pkMesh->GetRotate());
        spInstance->SetScale(pkMesh->GetScale());

        if (!NiInstancingUtilities::AddMeshInstance(spMaster, spInstance))
            continue;

        pkParent->SetAt(kCandidate.m_uiChildIndex, spInstance);
        ++uiReplaced;
    }

    if (uiReplaced == 0)
        return 0;

    pkRoot->AttachChild(spMaster);
    return uiReplaced;
}

} // anonymous namespace

//------------------------------------------------------------------------------------------------
NiMeshInstanceBatcher::Result NiMeshInstanceBatcher::Batch(NiNode* pkRoot,
    const Settings& kSettings)
{
    Result kResult;
    if (!pkRoot)
        return kResult;

    // Same capability rule as NiInstancingUtilities::EnableMeshInstancing.
    if (!NiSystemDesc::GetSystemDesc().GetToolMode())
    {
        if (!NiRenderer::GetRenderer() ||
            !(NiRenderer::GetRenderer()->GetFlags() &
            NiRenderer::CAPS_HARDWAREINSTANCING))
        {
            return kResult;
        }
    }

    const NiUInt32 uiMinGroup = NiMax(kSettings.m_uiMinGroupSize, 2u);
    const NiUInt32 uiMaxGroup =
        NiMax(kSettings.m_uiMaxInstancesPerMesh, uiMinGroup);

    // Only plain NiNode containers are traversed. Switch, LOD, billboard,
    // sort-adjust and similar nodes change what is drawn at run time, and
    // animated nodes are left alone.
    std::vector<Candidate> kCandidates;
    std::vector<NiNode*> kStack;

    if (pkRoot->GetRTTI() != &NiNode::ms_RTTI || pkRoot->GetControllers())
        return kResult;
    kStack.push_back(pkRoot);

    StreamHashCache kHashCache;
    while (!kStack.empty())
    {
        NiNode* pkNode = kStack.back();
        kStack.pop_back();

        const NiUInt32 uiChildCount = pkNode->GetArrayCount();
        for (NiUInt32 ui = 0; ui < uiChildCount; ++ui)
        {
            NiAVObject* pkChild = pkNode->GetAt(ui);
            if (!pkChild)
                continue;

            NiNode* pkChildNode = NiDynamicCast(NiNode, pkChild);
            if (pkChildNode)
            {
                if (pkChildNode->GetRTTI() == &NiNode::ms_RTTI &&
                    !pkChildNode->GetControllers() &&
                    !pkChildNode->GetAppCulled())
                {
                    kStack.push_back(pkChildNode);
                }
                continue;
            }

            NiMesh* pkMesh = NiDynamicCast(NiMesh, pkChild);
            if (!pkMesh)
                continue;

            ++kResult.m_uiMeshesScanned;
            if (!IsBatchable(pkMesh, kSettings))
                continue;

            Candidate kCandidate;
            kCandidate.m_pkMesh = pkMesh;
            kCandidate.m_pkParent = pkNode;
            kCandidate.m_uiChildIndex = ui;
            kCandidate.m_ulKey = ComputeMeshKey(pkMesh, kHashCache);
            kCandidate.m_aiCell.fill(0);
            if (kSettings.m_fCellSize > 0.0f)
            {
                const NiPoint3& kPos = pkMesh->GetWorldTransform().m_Translate;
                kCandidate.m_aiCell[0] = static_cast<std::int64_t>(
                    std::floor(kPos.x / kSettings.m_fCellSize));
                kCandidate.m_aiCell[1] = static_cast<std::int64_t>(
                    std::floor(kPos.y / kSettings.m_fCellSize));
                kCandidate.m_aiCell[2] = static_cast<std::int64_t>(
                    std::floor(kPos.z / kSettings.m_fCellSize));
            }
            kCandidates.push_back(kCandidate);
            ++kResult.m_uiMeshesEligible;
        }
    }

    // Cluster candidates: same hash bucket AND verified equivalent against
    // the cluster's first mesh (the hash is only a pre-filter).
    std::vector<Cluster> kClusters;
    std::unordered_map<HashValue, std::vector<size_t> > kBuckets;
    for (size_t st = 0; st < kCandidates.size(); ++st)
    {
        const Candidate& kCandidate = kCandidates[st];
        std::vector<size_t>& kBucket = kBuckets[kCandidate.m_ulKey];

        size_t stCluster = kClusters.size();
        for (size_t stIndex = 0; stIndex < kBucket.size(); ++stIndex)
        {
            Cluster& kExisting = kClusters[kBucket[stIndex]];
            if (MeshesEquivalent(kExisting.m_pkRepresentative,
                kCandidate.m_pkMesh))
            {
                stCluster = kBucket[stIndex];
                break;
            }
        }

        if (stCluster == kClusters.size())
        {
            Cluster kNew;
            kNew.m_pkRepresentative = kCandidate.m_pkMesh;
            kClusters.push_back(kNew);
            kBucket.push_back(stCluster);
        }

        kClusters[stCluster].m_kCells[kCandidate.m_aiCell].push_back(st);
    }

    // Build one instanced mesh per cell group (split at the size limit).
    for (size_t stCluster = 0; stCluster < kClusters.size(); ++stCluster)
    {
        CellMap& kCells = kClusters[stCluster].m_kCells;
        for (CellMap::iterator kCell = kCells.begin(); kCell != kCells.end();
            ++kCell)
        {
            const std::vector<size_t>& kAll = kCell->second;
            for (size_t stStart = 0; stStart < kAll.size();
                stStart += uiMaxGroup)
            {
                const size_t stEnd =
                    NiMin(stStart + static_cast<size_t>(uiMaxGroup),
                    kAll.size());
                if (stEnd - stStart < uiMinGroup)
                    continue;

                std::vector<size_t> kMembers(kAll.begin() + stStart,
                    kAll.begin() + stEnd);
                const NiUInt32 uiReplaced =
                    BuildInstancedMesh(pkRoot, kCandidates, kMembers);
                if (uiReplaced > 0)
                {
                    kResult.m_uiMeshesBatched += uiReplaced;
                    ++kResult.m_uiInstancedMeshesCreated;
                }
            }
        }
    }

    if (kSettings.m_bUpdateScene && kResult.m_uiInstancedMeshesCreated > 0)
    {
        pkRoot->UpdateProperties();
        pkRoot->UpdateEffects();
        pkRoot->Update(0.0f, false);
    }

    return kResult;
}

//------------------------------------------------------------------------------------------------
