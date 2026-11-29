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

// Precompiled Header
#include "NiMeshPCH.h"

#include <NiAVObject.h>
#include <NiSystem.h>
#include <NiRenderObject.h>
#include "NiMesh.h"
#include "NiInstancingUtilities.h"
#include "NiInstancingMeshModifier.h"
#include <cstring>

NiImplementRTTI(NiMeshHWInstance, NiAVObject, NiTypeMask::NiMeshHWInstance);

//--------------------------------------------------------------------------------------------------
NiMeshHWInstance::NiMeshHWInstance(NiMesh* pkMesh) :
    m_bHasLastReportedWorld(false)
{
    SetAppCulled(true);

    m_pkMasterMesh = pkMesh;
    if (m_pkMasterMesh)
        m_pkMeshModifier = NiGetModifier(NiInstancingMeshModifier, pkMesh);
}

//--------------------------------------------------------------------------------------------------
NiMeshHWInstance::NiMeshHWInstance() :
    m_pkMasterMesh(NULL),
    m_pkMeshModifier(NULL),
    m_bHasLastReportedWorld(false)
{
   SetAppCulled(true);
}

//--------------------------------------------------------------------------------------------------
NiMeshHWInstance::~NiMeshHWInstance()
{
    NiInstancingUtilities::RemoveMeshInstance(m_pkMasterMesh, this);
    m_pkMasterMesh = 0;
}

//--------------------------------------------------------------------------------------------------
NiMesh* NiMeshHWInstance::GetMesh()
{
    return m_pkMasterMesh;
}

//--------------------------------------------------------------------------------------------------
void NiMeshHWInstance::SetMesh(NiMesh* pkMesh)
{
    m_pkMasterMesh = pkMesh;

    // A different modifier has not seen this transform yet.
    m_bHasLastReportedWorld = false;

    if (pkMesh)
        m_pkMeshModifier = NiGetModifier(NiInstancingMeshModifier, pkMesh);
    else
        m_pkMeshModifier = NULL;

}

//--------------------------------------------------------------------------------------------------
void NiMeshHWInstance::MarkModifierDirtyIfMoved()
{
    if (!m_pkMeshModifier)
        return;

    if (m_bHasLastReportedWorld &&
        memcmp(&m_kWorld, &m_kLastReportedWorld, sizeof(NiTransform)) == 0)
    {
        return;
    }

    m_kLastReportedWorld = m_kWorld;
    m_bHasLastReportedWorld = true;
    m_pkMeshModifier->MarkInstanceNodeTranformsDirty();
}

//--------------------------------------------------------------------------------------------------
void NiMeshHWInstance::UpdateWorldBound()
{
    if (m_pkMasterMesh)
        m_kWorldBound.Update(m_pkMasterMesh->GetModelBound(), m_kWorld);
}

//--------------------------------------------------------------------------------------------------
void NiMeshHWInstance::UpdateDownwardPass(NiUpdateProcess& kUpdate)
{
    NiAVObject::UpdateDownwardPass(kUpdate);

    MarkModifierDirtyIfMoved();
}

//--------------------------------------------------------------------------------------------------
void NiMeshHWInstance::UpdateSelectedDownwardPass(NiUpdateProcess& kUpdate)
{
    NiAVObject::UpdateSelectedDownwardPass(kUpdate);

    MarkModifierDirtyIfMoved();
}

//--------------------------------------------------------------------------------------------------
void NiMeshHWInstance::UpdateRigidDownwardPass(NiUpdateProcess& kUpdate)
{
    NiAVObject::UpdateRigidDownwardPass(kUpdate);

    MarkModifierDirtyIfMoved();
}

//--------------------------------------------------------------------------------------------------

//--------------------------------------------------------------------------------------------------
// cloning
//--------------------------------------------------------------------------------------------------
NiImplementCreateClone(NiMeshHWInstance);

//--------------------------------------------------------------------------------------------------
void NiMeshHWInstance::CopyMembers(NiMeshHWInstance* pkDest,
    NiCloningProcess& kCloning)
{
    NiAVObject::CopyMembers(pkDest, kCloning);
}

//--------------------------------------------------------------------------------------------------
void NiMeshHWInstance::ProcessClone(NiCloningProcess& kCloning)
{
    NiAVObject::ProcessClone(kCloning);

    NiObject* pkClone = NULL;
    bool bCloned = kCloning.m_pkCloneMap->GetAt(this, pkClone);
    EE_ASSERT(bCloned && pkClone->IsKindOf(GetRTTI()));
    if (bCloned && pkClone->IsKindOf(GetRTTI()))
    {
        NiMeshHWInstance* pkMeshInstClone = (NiMeshHWInstance*)pkClone;

        // GetAt() may fail when the instance is cloned without its master
        // mesh/modifier (instances living in a different branch). In that
        // case pkClone would still point at this instance's own clone, which
        // must never be reinterpreted as an NiMesh or modifier. Leave the
        // clone detached instead; it can be attached with SetMesh() and
        // NiInstancingUtilities::AddMeshInstance().
        NiObject* pkMasterClone = NULL;
        if (m_pkMasterMesh &&
            kCloning.m_pkCloneMap->GetAt(m_pkMasterMesh, pkMasterClone) &&
            pkMasterClone)
        {
            pkMeshInstClone->m_pkMasterMesh = (NiMesh*)pkMasterClone;
        }
        else
        {
            pkMeshInstClone->m_pkMasterMesh = NULL;
        }

        NiObject* pkModifierClone = NULL;
        if (m_pkMeshModifier &&
            kCloning.m_pkCloneMap->GetAt(m_pkMeshModifier, pkModifierClone) &&
            pkModifierClone)
        {
            pkMeshInstClone->m_pkMeshModifier =
                (NiInstancingMeshModifier*)pkModifierClone;
        }
        else
        {
            pkMeshInstClone->m_pkMeshModifier = NULL;
        }
    }
}

//--------------------------------------------------------------------------------------------------

//--------------------------------------------------------------------------------------------------
// streaming
//--------------------------------------------------------------------------------------------------
NiImplementCreateObject(NiMeshHWInstance);

//--------------------------------------------------------------------------------------------------
void NiMeshHWInstance::LoadBinary(NiStream& kStream)
{
    NiAVObject::LoadBinary(kStream);

    kStream.ReadLinkID();   // m_pkMasterMesh
    kStream.ReadLinkID();   // m_pkMeshModifier
}

//--------------------------------------------------------------------------------------------------
void NiMeshHWInstance::LinkObject(NiStream& kStream)
{
    NiAVObject::LinkObject(kStream);

    m_pkMasterMesh = (NiMesh*)kStream.GetObjectFromLinkID();
    m_pkMeshModifier =
        (NiInstancingMeshModifier*)kStream.GetObjectFromLinkID();
}

//--------------------------------------------------------------------------------------------------
bool NiMeshHWInstance::RegisterStreamables(NiStream& kStream)
{
    if (!NiAVObject::RegisterStreamables(kStream))
        return false;

    return true;
}

//--------------------------------------------------------------------------------------------------
void NiMeshHWInstance::SaveBinary(NiStream& kStream)
{
    NiAVObject::SaveBinary(kStream);

    kStream.SaveLinkID(m_pkMasterMesh);
    kStream.SaveLinkID(m_pkMeshModifier);
}

//--------------------------------------------------------------------------------------------------
bool NiMeshHWInstance::IsEqual(NiObject* pkObject)
{
    if (!NiAVObject::IsEqual(pkObject))
        return false;

    return true;
}

//--------------------------------------------------------------------------------------------------
void NiMeshHWInstance::GetViewerStrings(NiViewerStringsArray* pkStrings)
{
    NiAVObject::GetViewerStrings(pkStrings);

    pkStrings->Add(NiGetViewerString(NiMeshHWInstance::ms_RTTI.GetName()));


    pkStrings->Add(NiGetViewerString("Master Mesh", m_pkMasterMesh));
    pkStrings->Add(NiGetViewerString("Instancing Mesh-modifier",
        m_pkMeshModifier));

}

//--------------------------------------------------------------------------------------------------

