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
//  NiFogProperty inline functions

//--------------------------------------------------------------------------------------------------
inline NiFogProperty::NiFogProperty()
{
    m_uFlags = 0;
    SetFog(false);
    m_fDepth = 1.0f;
    SetFogFunction(FOG_Z_LINEAR);
    m_kColor = NiColor::BLACK;
}

//--------------------------------------------------------------------------------------------------
inline void NiFogProperty::SetFog(bool bFog)
{
    SetBit(bFog, FOG_MASK);
}

//--------------------------------------------------------------------------------------------------
inline bool NiFogProperty::GetFog() const
{
    return ((m_uFlags & FOG_MASK) != 0);
}

//--------------------------------------------------------------------------------------------------
inline void NiFogProperty::SetFogFunction(FogFunction eFunc)
{
    SetField(NiInt32ToUInt16(eFunc), FOG_FUNC_MASK, FOG_FUNC_POS);
}

//--------------------------------------------------------------------------------------------------
inline NiFogProperty::FogFunction NiFogProperty::GetFogFunction() const
{
    return (FogFunction)((m_uFlags & FOG_FUNC_MASK) >> FOG_FUNC_POS);
}

//--------------------------------------------------------------------------------------------------
inline void NiFogProperty::SetFogColor(const NiColor& kColor)
{
    m_kColor = kColor;
}

//--------------------------------------------------------------------------------------------------
inline const NiColor& NiFogProperty::GetFogColor() const
{
    return m_kColor;
}

//--------------------------------------------------------------------------------------------------
inline void NiFogProperty::SetDepth(float fDepth)
{
    m_fDepth = (fDepth >= 0.0f ? fDepth : 0.0f);
}

//--------------------------------------------------------------------------------------------------
inline float NiFogProperty::GetDepth() const
{
    return m_fDepth;
}

//--------------------------------------------------------------------------------------------------
inline bool NiFogProperty::IsEqualFast(const NiFogProperty& kProp) const
{
    return &kProp == this || (!kProp.GetFog() && !((m_uFlags & FOG_MASK) != 0));
}

//--------------------------------------------------------------------------------------------------
inline int NiFogProperty::Type() const
{
    return NiProperty::FOG;
}

//--------------------------------------------------------------------------------------------------
inline int NiFogProperty::GetType()
{
    return NiProperty::FOG;
}

//--------------------------------------------------------------------------------------------------
inline NiFogProperty* NiFogProperty::GetDefault()
{
    return ms_spDefault;
}

//--------------------------------------------------------------------------------------------------
