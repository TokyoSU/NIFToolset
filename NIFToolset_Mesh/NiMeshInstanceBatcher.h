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

#pragma once
#ifndef NIMESHINSTANCEBATCHER_H
#define NIMESHINSTANCEBATCHER_H

#include <NiMemObject.h>
#include <NiNode.h>
#include "NiMeshLibType.h"

class NiMesh;

/**
    Scene post-process that turns many separate, identical NiMesh objects
    into hardware-instanced meshes.

    Meshes that come from separate NIF loads (or separate branches of one
    scene) normally each cost one draw call even when they have exactly the
    same geometry, material and properties. Batch() finds such groups and
    replaces every member with an NiMeshHWInstance node, in the same place in
    the scene graph and with the same local transform, that feeds one shared
    instanced NiMesh. The instanced mesh is attached to the root that was
    passed in.

    Only meshes that are safe to merge are touched: plain NiMesh objects with
    no modifiers, no controllers, one submesh and an index stream, living
    under plain NiNode parents (no switch/LOD/billboard/sort nodes, no
    controllers, not app-culled). Alpha blended meshes are skipped unless
    requested, because merging them changes their sort order.

    Known limitations of merging: every instance of a group shares the
    effect (light) state and visibility of the group's first mesh, and
    toggling AppCulled on an ancestor later does not hide the instance.
    Use it for static or transform-animated scenery, not for objects whose
    visibility is toggled at run time.

    The scene should have been updated once before calling Batch() so that
    effect states are valid. By default Batch() updates the scene again
    afterwards.
*/
class NIMESH_ENTRY NiMeshInstanceBatcher : public NiMemObject
{
public:
    struct Settings
    {
        Settings() :
            m_uiMinGroupSize(2),
            m_uiMaxInstancesPerMesh(4096),
            m_fCellSize(0.0f),
            m_bBatchAlphaBlended(false),
            m_bUpdateScene(true)
        {
        }

        /// Smallest number of identical meshes worth merging.
        NiUInt32 m_uiMinGroupSize;

        /// Upper bound of instances per instanced mesh. Larger groups are
        /// split into several instanced meshes.
        NiUInt32 m_uiMaxInstancesPerMesh;

        /// When greater than zero, identical meshes are additionally grouped
        /// by a world-space grid of this size, so that each instanced mesh
        /// covers a small area and normal frustum culling of the instanced
        /// mesh stays effective. When zero, all identical meshes go into one
        /// group (up to m_uiMaxInstancesPerMesh) and are drawn together
        /// whenever any of them is visible.
        float m_fCellSize;

        /// Also merge meshes whose NiAlphaProperty enables blending.
        bool m_bBatchAlphaBlended;

        /// Call UpdateProperties/UpdateEffects/Update on the root afterwards.
        bool m_bUpdateScene;
    };

    struct Result
    {
        Result() :
            m_uiMeshesScanned(0),
            m_uiMeshesEligible(0),
            m_uiMeshesBatched(0),
            m_uiInstancedMeshesCreated(0)
        {
        }

        /// NiMesh objects found under the root.
        NiUInt32 m_uiMeshesScanned;
        /// Meshes that passed the safety checks.
        NiUInt32 m_uiMeshesEligible;
        /// Meshes replaced by instance nodes.
        NiUInt32 m_uiMeshesBatched;
        /// Instanced meshes created (draw calls these meshes now cost).
        NiUInt32 m_uiInstancedMeshesCreated;
    };

    /// Batch identical meshes below pkRoot. See the class description.
    static Result Batch(NiNode* pkRoot, const Settings& kSettings = Settings());
};

#endif // NIMESHINSTANCEBATCHER_H
