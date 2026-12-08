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

//--------------------------------------------------------------------------------------------------
inline NiTransform NiTransform::operator*(const NiTransform &xform) const
{
    NiTransform res;

    res.m_fScale = m_fScale * xform.m_fScale;
    res.m_Rotate = m_Rotate * xform.m_Rotate;
    TransformPoint(xform.m_Translate, res.m_Translate);

    return res;
}

//--------------------------------------------------------------------------------------------------
inline NiPoint3 NiTransform::operator*(const NiPoint3 &kPoint) const
{
    const float (*m)[3] = m_Rotate.m_pEntry;
    const float x = kPoint.x, y = kPoint.y, z = kPoint.z;
    return NiPoint3(
        (m[0][0] * x + m[0][1] * y + m[0][2] * z) * m_fScale + m_Translate.x,
        (m[1][0] * x + m[1][1] * y + m[1][2] * z) * m_fScale + m_Translate.y,
        (m[2][0] * x + m[2][1] * y + m[2][2] * z) * m_fScale + m_Translate.z);
}

//--------------------------------------------------------------------------------------------------
inline void NiTransform::TransformPoint(const NiPoint3& kIn, NiPoint3& kOut) const
{
    const float (*m)[3] = m_Rotate.m_pEntry;
    const float x = kIn.x, y = kIn.y, z = kIn.z;
    kOut.x = (m[0][0] * x + m[0][1] * y + m[0][2] * z) * m_fScale + m_Translate.x;
    kOut.y = (m[1][0] * x + m[1][1] * y + m[1][2] * z) * m_fScale + m_Translate.y;
    kOut.z = (m[2][0] * x + m[2][1] * y + m[2][2] * z) * m_fScale + m_Translate.z;
}
