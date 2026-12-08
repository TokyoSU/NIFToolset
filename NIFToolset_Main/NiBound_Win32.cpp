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
#include "NiMainPCH.h"

#include "NiBound.h"
#include "NiMath.h"
#include "NiMatrix3.h"
#include "NiNode.h"
#include "NiPlane.h"
#include "NiPoint3.h"
#include <NiRTLib.h>

//--------------------------------------------------------------------------------------------------
void NiBound::Merge(const NiBound *pBound)
{
    // difference of this' and pBound's sphere center. Kept in plain floats:
    // the NiPoint3 operators go through efd::Point3 temporaries and
    // NiPoint3(const efd::Point3&) conversions, one call each in Debug.
    const NiPoint3& kOther = pBound->m_kCenter;
    const float fDx = m_kCenter.x - kOther.x;
    const float fDy = m_kCenter.y - kOther.y;
    const float fDz = m_kCenter.z - kOther.z;

    float fLengthSqr = fDx*fDx + fDy*fDy + fDz*fDz;
    float fDeltaRad = pBound->m_fRadius - m_fRadius;
    float fDeltaRadSqr = fDeltaRad*fDeltaRad;
    float fLength, fAlpha;

    if (fDeltaRad >= 0.0f)
    {
        if (fDeltaRadSqr >= fLengthSqr)
        {
            // pBound's sphere encloses this's sphere
            m_kCenter.x = kOther.x;
            m_kCenter.y = kOther.y;
            m_kCenter.z = kOther.z;
            m_fRadius = pBound->m_fRadius;
        }
        else
        {
            // this' sphere does not enclose pBound's sphere
            fLength = NiSqrt(fLengthSqr);
            if (fLength > ms_fTolerance)
            {
                fAlpha = (fLength - fDeltaRad)/(2.0f*fLength);
                m_kCenter.x = kOther.x + fAlpha*fDx;
                m_kCenter.y = kOther.y + fAlpha*fDy;
                m_kCenter.z = kOther.z + fAlpha*fDz;
            }
            m_fRadius = 0.5f*(pBound->m_fRadius+fLength+m_fRadius);
        }
    }
    else if (fDeltaRadSqr < fLengthSqr)
    {
        // this' sphere does not enclose pBound's sphere
        fLength = NiSqrt(fLengthSqr);
        if (fLength > ms_fTolerance)
        {
            fAlpha = (fLength - fDeltaRad)/(2.0f*fLength);
            m_kCenter.x = kOther.x + fAlpha*fDx;
            m_kCenter.y = kOther.y + fAlpha*fDy;
            m_kCenter.z = kOther.z + fAlpha*fDz;
        }
        m_fRadius = 0.5f*(pBound->m_fRadius+fLength+m_fRadius);
    }
    // else this's sphere encloses pBound's sphere
}

//--------------------------------------------------------------------------------------------------
