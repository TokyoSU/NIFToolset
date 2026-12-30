// Precompiled Header
#include "NiAudioPCH.h"

#include "NiOpenALAudioListener.h"
#include "NiOpenALInclude.h"

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioListener::Startup()
{
    UpdateAudioData();
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioListener::SetDirectionVector(const NiPoint3& kDir)
{
    m_kDirection = kDir;
    UpdateAudioData();
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioListener::SetUpVector(const NiPoint3& kUp)
{
    m_kUp = kUp;
    UpdateAudioData();
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioListener::Update()
{
    UpdateWorldData();
    UpdateAudioData();
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioListener::UpdateAudioData()
{
    if (!alcGetCurrentContext())
        return;

    const NiPoint3 kPos = GetWorldTranslate();
    NiPoint3 kDir, kUp;
    GetOrientation(kDir, kUp);
    const ALfloat afOrientation[6] = { kDir.x, kDir.y, kDir.z, kUp.x, kUp.y, kUp.z };
    alListener3f(AL_POSITION, kPos.x, kPos.y, kPos.z);
    alListener3f(AL_VELOCITY, m_kLocalVelocity.x, m_kLocalVelocity.y, m_kLocalVelocity.z);
    alListenerfv(AL_ORIENTATION, afOrientation);
}

//--------------------------------------------------------------------------------------------------
NiPoint3 NiOpenALAudioListener::GetPosition()
{
    return GetWorldTranslate();
}

//--------------------------------------------------------------------------------------------------
NiPoint3 NiOpenALAudioListener::GetVelocity()
{
    return m_kLocalVelocity;
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioListener::GetOrientation(NiPoint3& kDir, NiPoint3& kUp)
{
    kDir = GetWorldRotate() * m_kDirection;
    kUp = GetWorldRotate() * m_kUp;
}

//--------------------------------------------------------------------------------------------------
