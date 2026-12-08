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

#include "NiMainPCH.h"
#include "NiCullingProcess.h"

NiImplementRootRTTI(NiCullingProcess, NiTypeMask::NiCullingProcess);

//--------------------------------------------------------------------------------------------------
NiCullingProcess::NiCullingProcess(NiVisibleArray* pkVisibleSet,
    NiSPWorkflowManager* pkWorkflowManager)
    :
    m_bUseVirtualAppend(false),
    m_kFrustum(0.0f,0.0f,0.0f,0.0f,0.0f,0.0f,false),
    m_bSubmitModifiers(true)
{
    m_pkVisibleSet = pkVisibleSet;
    m_pkWorkflowManager = pkWorkflowManager;
    m_pkCamera = 0;
    m_pkLODCamera = 0;
}

//--------------------------------------------------------------------------------------------------
NiCullingProcess::NiCullingProcess(NiVisibleArray* pkVisibleSet,
    NiSPWorkflowManager* pkWorkflowManager, bool bUseVirtualAppend)
    :
    m_bUseVirtualAppend(bUseVirtualAppend),
    m_kFrustum(0.0f,0.0f,0.0f,0.0f,0.0f,0.0f,false),
    m_bSubmitModifiers(true)
{
    m_pkVisibleSet = pkVisibleSet;
    m_pkWorkflowManager = pkWorkflowManager;
    m_pkCamera = 0;
    m_pkLODCamera = 0;
}

//--------------------------------------------------------------------------------------------------
NiCullingProcess::~NiCullingProcess()
{
}

//--------------------------------------------------------------------------------------------------
void NiCullingProcess::Cull(const NiCamera* pkCamera, NiAVObject* pkScene,
        NiVisibleArray* pkVisibleSet)
{
    PreProcess();

    Process(pkCamera, pkScene, pkVisibleSet);

    PostProcess();
}

//--------------------------------------------------------------------------------------------------
void NiCullingProcess::Cull(const NiCamera* pkCamera,
    NiTPointerList<NiAVObject*>* pkSceneList, NiVisibleArray* pkVisibleSet)
{
    PreProcess();

    Process(pkCamera, pkSceneList, pkVisibleSet);

    PostProcess();
}

//--------------------------------------------------------------------------------------------------
void NiCullingProcess::Process(const NiCamera* pkCamera, NiAVObject* pkScene,
        NiVisibleArray* pkVisibleSet)
{
    EE_ASSERT(pkCamera && pkScene);
    if (!pkCamera || !pkScene)
        return;

    m_pkCamera = pkCamera;
    SetFrustum(m_pkCamera->GetViewFrustum());

    NiVisibleArray* pkSaveVisibleSet = NULL;
    if (pkVisibleSet)
    {
        pkSaveVisibleSet = m_pkVisibleSet;
        m_pkVisibleSet = pkVisibleSet;
    }

    EE_ASSERT(m_pkVisibleSet);
    if (m_pkVisibleSet && pkScene)
        pkScene->Cull(*this);

    if (pkVisibleSet)
        m_pkVisibleSet = pkSaveVisibleSet;

    m_pkCamera = 0;
    m_pkLODCamera = 0;
}

//--------------------------------------------------------------------------------------------------
void NiCullingProcess::Process(const NiCamera* pkCamera,
    NiTPointerList<NiAVObject*>* pkSceneList, NiVisibleArray* pkVisibleSet)
{
    EE_ASSERT(pkCamera && pkSceneList);
    if (!pkCamera || !pkSceneList)
        return;

    m_pkCamera = pkCamera;
    SetFrustum(m_pkCamera->GetViewFrustum());

    NiVisibleArray* pkSaveVisibleSet = NULL;
    if (pkVisibleSet)
    {
        pkSaveVisibleSet = m_pkVisibleSet;
        m_pkVisibleSet = pkVisibleSet;
    }

    EE_ASSERT(m_pkVisibleSet);
    if (m_pkVisibleSet)
    {
        NiTListIterator kIter = pkSceneList->GetHeadPos();
        while (kIter)
        {
            NiAVObject* pkScene = pkSceneList->GetNext(kIter);
            if (pkScene)
                pkScene->Cull(*this);
        }
    }

    if (pkVisibleSet)
        m_pkVisibleSet = pkSaveVisibleSet;

    m_pkCamera = 0;
    m_pkLODCamera = 0;
}

//--------------------------------------------------------------------------------------------------
void NiCullingProcess::Process(NiAVObject* pkObject)
{
    // Hot path: called for every non app-culled object of the scene graph,
    // every frame. Same result as the stock Gamebryo loop, but the bound and
    // the planes are read once into locals and the plane test is written
    // inline, so a Debug build does not pay ~8 out-of-line accessor calls
    // (IsPlaneActive, GetWorldBound, WhichSide, Distance, operator*...) per
    // plane and per object.
    const unsigned int uiSaveActive = m_kPlanes.GetActivePlaneState();
    if (uiSaveActive == 0)
    {
        pkObject->MarkCulledVisible();
        pkObject->OnVisible(*this);
        return;
    }

    const NiBound& kBound = pkObject->GetWorldBound();
    const NiPoint3& kCenter = kBound.GetCenter();
    const float fCx = kCenter.x;
    const float fCy = kCenter.y;
    const float fCz = kCenter.z;
    const float fRadius = kBound.GetRadius();

    const NiPlane* pkPlanes = &m_kPlanes.GetPlane(0);
    unsigned int uiActive = uiSaveActive;

    for (unsigned int i = 0; i < NiFrustumPlanes::MAX_PLANES; i++)
    {
        const unsigned int uiBit = 1u << i;
        if ((uiActive & uiBit) == 0)
            continue;

        const NiPlane& kPlane = pkPlanes[i];
        const NiPoint3& kNormal = kPlane.GetNormal();
        const float fDistance = kNormal.x * fCx + kNormal.y * fCy +
            kNormal.z * fCz - kPlane.GetConstant();

        // Fully on the negative side of a plane: not visible. Nothing was
        // written to m_kPlanes yet, so there is no state to restore.
        if (fDistance <= -fRadius)
            return;

        // Fully on the positive side: children do not need this plane.
        if (fDistance >= fRadius)
            uiActive &= ~uiBit;
    }

    m_kPlanes.SetActivePlaneState(uiActive);
    pkObject->MarkCulledVisible();
    pkObject->OnVisible(*this);
    m_kPlanes.SetActivePlaneState(uiSaveActive);
}

//--------------------------------------------------------------------------------------------------
void NiCullingProcess::SetFrustum(const NiFrustum& kFrustum)
{
    EE_ASSERT(m_pkCamera);
    if (!m_pkCamera)
        return;

    m_kFrustum = kFrustum;

    // Do not use the version of Set that takes an NiCamera, as we need to
    // supply our own frustum.  Instead, we use the versions that takes a
    // transform and an external frustum
    m_kPlanes.Set(m_kFrustum, m_pkCamera->GetWorldTransform());

    m_kPlanes.EnableAllPlanes();
}

//--------------------------------------------------------------------------------------------------
