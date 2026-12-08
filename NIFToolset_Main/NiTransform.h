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
#ifndef NITRANSFORM_H
#define NITRANSFORM_H

#include "NiMatrix3.h"

class NIMAIN_ENTRY NiTransform : public NiMemObject
{
public:
    // NOTE: Variable declaration order effects assembly language code.
    // Do not change.
    NiMatrix3 m_Rotate = NiMatrix3::ZERO;
    NiPoint3 m_Translate = NiPoint3::ZERO;
    float m_fScale = 0.0f;

    void MakeIdentity();
    bool operator!=(const NiTransform &xform) const;
    NiTransform operator*(const NiTransform &xform) const;
    void Invert(NiTransform& kDest) const;
    inline NiPoint3 operator*(const NiPoint3 &kPoint) const;

    // kOut = m_fScale * (m_Rotate * kIn) + m_Translate, written component by
    // component. Same result as operator*, but without the efd::Point3
    // temporaries and the NiPoint3(const efd::Point3&) conversions that the
    // operator chain creates (one out-of-line call each in Debug).
    // kIn and kOut may be the same object.
    inline void TransformPoint(const NiPoint3& kIn, NiPoint3& kOut) const;
    static void Interpolate(
        float fAmount,
        const NiTransform& kStart,
        const NiTransform& kFinish,
        NiTransform& kOutput);

    // *** begin Emergent internal use only ***
#ifndef __SPU__
    // streaming
    void LoadBinary(NiStream& stream);
    void SaveBinary(NiStream& stream);
#endif
    // *** end Emergent internal use only ***
};

#include "NiTransform.inl"

#endif // NITRANSFORM_H
