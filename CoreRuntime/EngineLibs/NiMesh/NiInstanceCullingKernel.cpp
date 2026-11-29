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

#include "NiInstanceCullingKernel.h"
#include <NiUniversalTypes.h>
#include <NiPoint4.h>
#include <NiPoint3.h>
#include <NiPlane.h>
#include <NiBound.h>
#include <NiTransform.h>

#ifdef  __SPU__
#include <cell/atomic.h>
#endif

//--------------------------------------------------------------------------------------------------
NiSPBeginKernelImpl(NiInstanceCullingKernel)
{

#ifdef __SPU__
    NiPoint4* pkOutVerts = kWorkload.GetOutput<NiPoint4>(0);
#else
    NiPoint4* pkDummyOutData = kWorkload.GetOutput<NiPoint4>(1);
#endif

    NiPoint4* pfInTrans = kWorkload.GetInput<NiPoint4>(0);
    NiBound* pkModelBound = kWorkload.GetInput<NiBound>(1);
    NiPlane* pkPlanes = kWorkload.GetInput<NiPlane>(2);
    float* afScale = kWorkload.GetInput<float>(4);

    bool bVisible = false;
    NiUInt32 uiVisibleCount = 0;

    NiUInt32 uiBlockCount = kWorkload.GetBlockCount();

    // The packed instance transform stores the rotation columns with the
    // uniform scale already folded in (see NiInstancingUtilities::
    // PackTransform), and the translation in the W components. The world
    // bound center is therefore simply (packedRotation * modelCenter) + t,
    // and the radius is modelRadius * scale. This is mathematically the same
    // as dividing the matrix by the scale and calling NiBound::Update(), but
    // avoids a 3x3 matrix scale and the temporary NiBound/NiTransform per
    // instance.
    const NiPoint3 kModelCenter = pkModelBound->GetCenter();
    const float fModelRadius = pkModelBound->GetRadius();

    for (NiUInt32 uiBlock = 0; uiBlock < uiBlockCount; uiBlock++)
    {
        bVisible = true;

        const NiPoint4& kRow0 = pfInTrans[uiBlock * 3];
        const NiPoint4& kRow1 = pfInTrans[(uiBlock * 3) + 1];
        const NiPoint4& kRow2 = pfInTrans[(uiBlock * 3) + 2];

        const NiPoint3 kCenter(
            kRow0.X() * kModelCenter.x + kRow1.X() * kModelCenter.y +
                kRow2.X() * kModelCenter.z + kRow0.W(),
            kRow0.Y() * kModelCenter.x + kRow1.Y() * kModelCenter.y +
                kRow2.Y() * kModelCenter.z + kRow1.W(),
            kRow0.Z() * kModelCenter.x + kRow1.Z() * kModelCenter.y +
                kRow2.Z() * kModelCenter.z + kRow2.W());
        const float fRadius = afScale[uiBlock] * fModelRadius;

        // Perform visibility culling
        for (NiUInt32 uiPlane = 0; uiPlane < 6; uiPlane++)
        {
            if (pkPlanes[uiPlane].Distance(kCenter) <= -fRadius)
            {
                bVisible = false;
                break;
            }
        }


        if (bVisible)
        {
#ifdef __SPU__
            pkOutVerts[ uiVisibleCount * 3] =
                pfInTrans[uiBlock * 3];
            pkOutVerts[(uiVisibleCount * 3) + 1] =
                pfInTrans[(uiBlock * 3) + 1];
            pkOutVerts[(uiVisibleCount * 3) + 2] =
                pfInTrans[(uiBlock * 3) + 2];
#else
            pkDummyOutData[ uiVisibleCount * 3] =
                pfInTrans[uiBlock * 3];
            pkDummyOutData[(uiVisibleCount * 3) + 1] =
                pfInTrans[(uiBlock * 3) + 1];
            pkDummyOutData[(uiVisibleCount * 3) + 2] =
                pfInTrans[(uiBlock * 3) + 2];
#endif
            uiVisibleCount++;
        }

    }


#ifdef __SPU__
    EE_ALIGN_CLASS_BEGIN(128) NiUInt32 TempBuff[128/sizeof(uint32_t)] EE_ALIGN_CLASS_END(128);
    NiUInt32 uiOldVisCount =
        cellAtomicAdd32(TempBuff,
            (uint64_t)(kWorkload.m_pkInputsOutputs[3].m_uiBaseAddress),
            uiVisibleCount);

    // Control what data will be DMA transfered back to main memory.
    // This only works because the stride is a multiple of 16, otherwise
    // padding would have to be taken into account.
    kWorkload.m_pkInputsOutputs[kWorkload.m_uiInputCount].m_uiDataOffset =
        uiOldVisCount *
        kWorkload.m_pkInputsOutputs[kWorkload.m_uiInputCount].m_uiStride;
    kWorkload.m_uiBlockCount = uiVisibleCount;
#endif


#ifdef _XENON
    // InterlockedExchangeAdd does not create a memory barrier on 360. So
    // we manually insert one via the light weight sync.
    __lwsync();
#endif

#if defined(WIN32) || defined(_XENON)
    NiUInt32 uiOldVisCount =
        InterlockedExchangeAdd((LONG*)kWorkload.GetInputBase<NiUInt32>(3),
        uiVisibleCount);

    // Manually copy over the visible transforms into the correct indicies in
    // the output array.
    NiPoint4* pkOutData = kWorkload.GetOutputBase<NiPoint4>(0) +
        (uiOldVisCount * 3);
    NiMemcpy(pkOutData, pkDummyOutData, sizeof(NiPoint4) * 3 * uiVisibleCount);
#endif

}
NiSPEndKernelImpl(NiInstanceCullingKernel)

