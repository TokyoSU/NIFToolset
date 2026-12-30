// Precompiled Header
#include "NiAudioPCH.h"

#include "NiOpenALAudioSource.h"
#include "NiOpenALInclude.h"
#include <algorithm>
#include <cmath>

namespace
{
// Of a streamed file: a second ahead.
const size_t STREAM_BUFFERS = 4;
const unsigned int STREAM_BUFFERS_PER_SECOND = 4;
const unsigned int PUSH_SECONDS = 2;
}

//--------------------------------------------------------------------------------------------------
NiOpenALAudioSource::NiOpenALAudioSource(unsigned int uiType) :
    NiAudioSource(uiType)
{
}

//--------------------------------------------------------------------------------------------------
NiOpenALAudioSource::~NiOpenALAudioSource()
{
    Unload();
}

//--------------------------------------------------------------------------------------------------
int NiOpenALAudioSource::GetFormat(unsigned int uiChannels, bool bFloat)
{
    switch (uiChannels)
    {
    case 1: return bFloat ? AL_FORMAT_MONO_FLOAT32 : AL_FORMAT_MONO16;
    case 2: return bFloat ? AL_FORMAT_STEREO_FLOAT32 : AL_FORMAT_STEREO16;
    case 4: return bFloat ? AL_FORMAT_QUAD32 : AL_FORMAT_QUAD16;
    case 6: return bFloat ? AL_FORMAT_51CHN32 : AL_FORMAT_51CHN16;
    case 7: return bFloat ? AL_FORMAT_61CHN32 : AL_FORMAT_61CHN16;
    case 8: return bFloat ? AL_FORMAT_71CHN32 : AL_FORMAT_71CHN16;
    default: return 0;
    }
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::CreateALSource()
{
    m_pkSystem = (NiOpenALAudioSystem*)NiAudioSystem::GetAudioSystem();
    if (!m_pkSystem || !m_pkSystem->IsStarted())
        return false;

    alGetError();
    alGenSources(1, &m_uiSource);
    if (alGetError() == AL_NO_ERROR)
        return true;

    m_uiSource = 0;
    m_pkSystem->SetLastError("Too many sources");
    return false;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::Load()
{
    if (GetLoaded())
        return true;
    if (!m_pcFilename || !CreateALSource())
        return false;

    const bool bMono = GetType() == TYPE_3D;
    if (GetStreamed())
    {
        m_eKind = KIND_FILE;
        if (!m_kFile.Open(m_pcFilename, bMono) || !GetFormat(m_kFile.GetChannels(), false))
        {
            m_pkSystem->SetLastError("Cannot read ", m_pcFilename);
            Release();
            return false;
        }
        m_iFormat = GetFormat(m_kFile.GetChannels(), false);
        m_uiFrameSize = m_kFile.GetChannels() * (unsigned int)sizeof(short);
        m_uiSampleRate = m_kFile.GetSampleRate();
        m_kFree.resize(STREAM_BUFFERS);
        alGenBuffers((ALsizei)m_kFree.size(), m_kFree.data());
    }
    else
    {
        m_eKind = KIND_BUFFER;
        m_pkBuffer = m_pkSystem->AcquireBuffer(m_pcFilename, bMono);
        if (!m_pkBuffer)
        {
            Release();
            return false;
        }
        m_uiSampleRate = m_pkBuffer->m_uiSampleRate;
    }

    m_eState = LOADED;
    ApplyParameters();
    if (m_eKind == KIND_FILE)
        m_pkSystem->AddStream(this);

    // Only the metrics.
    NiAudioSource::Load();
    SetLoaded(true);
    return true;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::PrepareStreamedAudio(unsigned int uiSampleRate,
    unsigned int uiChannelCount, bool bFloatSamples)
{
    Unload();

    m_iFormat = GetFormat(uiChannelCount, bFloatSamples);
    if (GetType() != TYPE_VIDEO || !uiSampleRate || !m_iFormat || !CreateALSource())
        return false;

    m_eKind = KIND_PUSH;
    m_uiSampleRate = uiSampleRate;
    m_uiFrameSize = uiChannelCount * (bFloatSamples ? 4 : 2);
    m_eState = LOADED;
    ApplyParameters();
    m_pkSystem->AddStream(this);

    NIMETRICS_AUDIO_ADDTOLOADEDSOURCES(1);
    SetLoaded(true);
    return true;
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::Release()
{
    if (m_uiSource && IsStream())
    {
        m_pkSystem->RemoveStream(this);
        std::lock_guard kLock(m_pkSystem->GetStreamMutex());
        Flush();
        if (!m_kFree.empty())
            alDeleteBuffers((ALsizei)m_kFree.size(), m_kFree.data());
        m_kFree.clear();
    }
    m_kFile.Close();

    if (m_uiSource)
        alDeleteSources(1, &m_uiSource);
    m_uiSource = 0;

    if (m_pkBuffer)
        m_pkSystem->ReleaseBuffer(m_pkBuffer);
    m_pkBuffer = nullptr;
    m_eKind = KIND_BUFFER;
}

//--------------------------------------------------------------------------------------------------
// Streams
//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::Unqueue()
{
    // OpenAL stops a source that has nothing left to play, at the end or when the data comes late. It then
    // counts as played even the buffers queued later, unless the source is rewound first.
    ALint iState = AL_INITIAL;
    alGetSourcei(m_uiSource, AL_SOURCE_STATE, &iState);

    ALint iProcessed = 0;
    alGetSourcei(m_uiSource, AL_BUFFERS_PROCESSED, &iProcessed);
    while (iProcessed-- > 0 && !m_kQueued.empty())
    {
        ALuint uiBuffer = 0;
        alSourceUnqueueBuffers(m_uiSource, 1, &uiBuffer);
        m_ullPlayedFrames += m_kQueued.front().m_uiFrames;
        m_ullQueuedFrames -= m_kQueued.front().m_uiFrames;
        m_kFree.push_back(m_kQueued.front().m_uiBuffer);
        m_kQueued.pop_front();
    }
    if (iState == AL_STOPPED)
        alSourceRewind(m_uiSource);
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::Flush()
{
    alSourceRewind(m_uiSource);
    alSourcei(m_uiSource, AL_BUFFER, 0);
    for (const Queued& kQueued : m_kQueued)
        m_kFree.push_back(kQueued.m_uiBuffer);
    m_kQueued.clear();
    m_ullPlayedFrames = 0;
    m_ullQueuedFrames = 0;
    m_iLoopsDone = 0;
    m_bDataEnd = false;
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::Queue(const void* pvData, unsigned int uiBytes, unsigned int uiFrames)
{
    Unqueue();
    ALuint uiBuffer = 0;
    if (m_kFree.empty())
    {
        alGenBuffers(1, &uiBuffer);
    }
    else
    {
        uiBuffer = m_kFree.back();
        m_kFree.pop_back();
    }
    alBufferData(uiBuffer, m_iFormat, pvData, (ALsizei)uiBytes, (ALsizei)m_uiSampleRate);
    alSourceQueueBuffers(m_uiSource, 1, &uiBuffer);
    m_kQueued.push_back({ uiBuffer, uiFrames });
    m_ullQueuedFrames += uiFrames;
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::FillFromFile()
{
    const unsigned int uiChannels = m_kFile.GetChannels();
    const unsigned int uiWanted = m_uiSampleRate / STREAM_BUFFERS_PER_SECOND;
    while (!m_kFree.empty() && !m_bDataEnd)
    {
        m_kDecoded.resize(size_t(uiWanted) * uiChannels);
        unsigned int uiFrames = 0;
        bool bRewound = false;
        while (uiFrames < uiWanted)
        {
            const unsigned int uiRead = m_kFile.Read(
                m_kDecoded.data() + size_t(uiFrames) * uiChannels, uiWanted - uiFrames);
            uiFrames += uiRead;
            if (uiRead)
            {
                bRewound = false;
                continue;
            }
            // Nothing right after a rewind: the file cannot be read any more.
            const bool bAgain = m_iLoopCount == LOOP_INFINITE || m_iLoopsDone + 1 < m_iLoopCount;
            if (bRewound || !bAgain || !m_kFile.Seek(0))
            {
                m_bDataEnd = true;
                break;
            }
            m_iLoopsDone++;
            bRewound = true;
        }
        if (uiFrames)
            Queue(m_kDecoded.data(), uiFrames * m_uiFrameSize, uiFrames);
    }
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::UpdateStream()
{
    if (m_eState != PLAYING)
        return;

    Unqueue();
    if (m_eKind == KIND_FILE)
        FillFromFile();

    ALint iState = AL_STOPPED;
    alGetSourcei(m_uiSource, AL_SOURCE_STATE, &iState);
    if (iState == AL_PLAYING)
        return;

    if (!m_kQueued.empty())
        alSourcePlay(m_uiSource);
    else if (m_bDataEnd)
        m_eState = DONE;
}

//--------------------------------------------------------------------------------------------------
unsigned int NiOpenALAudioSource::PushAudioData(const void* pvBuffer, unsigned int uiByteCount)
{
    if (!pvBuffer || !GetLoaded() || m_eKind != KIND_PUSH)
        return 0;

    const unsigned int uiFrames = uiByteCount / m_uiFrameSize;
    if (!uiFrames)
        return 0;

    std::lock_guard kLock(m_pkSystem->GetStreamMutex());
    Unqueue();
    if (m_ullQueuedFrames >= (unsigned long long)m_uiSampleRate * PUSH_SECONDS)
        return 0;

    m_bDataEnd = false;
    Queue(pvBuffer, uiFrames * m_uiFrameSize, uiFrames);
    // Starts the source again after a lack of data.
    UpdateStream();
    return uiFrames * m_uiFrameSize;
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::EndAudioData()
{
    if (!GetLoaded() || m_eKind != KIND_PUSH)
        return;

    std::lock_guard kLock(m_pkSystem->GetStreamMutex());
    m_bDataEnd = true;
}

//--------------------------------------------------------------------------------------------------
// Playback
//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::StartBuffer()
{
    alSourceStop(m_uiSource);
    alSourcei(m_uiSource, AL_BUFFER, 0);
    alSourcei(m_uiSource, AL_LOOPING, m_iLoopCount == LOOP_INFINITE);
    // A given number of loops is the buffer queued as many times.
    if (m_iLoopCount > 1)
    {
        const std::vector<ALuint> kBuffers(m_iLoopCount, m_pkBuffer->m_uiBuffer);
        alSourceQueueBuffers(m_uiSource, m_iLoopCount, kBuffers.data());
    }
    else
    {
        alSourcei(m_uiSource, AL_BUFFER, (ALint)m_pkBuffer->m_uiBuffer);
    }

    // SetPlayTime() before Play().
    if (m_fPlayTime > 0.0f)
        alSourcef(m_uiSource, AL_SEC_OFFSET, m_fPlayTime);
    m_fPlayTime = 0.0f;
    alSourcePlay(m_uiSource);
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::Play()
{
    if (!GetLoaded())
        return false;

    if (!IsStream())
    {
        UpdateAudioData(0.0f);
        if (m_eState == PAUSED)
            alSourcePlay(m_uiSource);
        else
            StartBuffer();
        m_eState = PLAYING;
        return true;
    }

    UpdateAudioData(0.0f);
    std::lock_guard kLock(m_pkSystem->GetStreamMutex());
    if (m_eKind == KIND_FILE && (m_eState == PLAYING || m_eState == DONE))
    {
        Flush();
        m_kFile.Seek(0);
    }
    m_eState = PLAYING;
    UpdateStream();
    return true;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::Stop()
{
    if (!GetLoaded())
        return false;

    if (!IsStream())
    {
        alSourceStop(m_uiSource);
        m_eState = STOPPED;
        return true;
    }

    std::lock_guard kLock(m_pkSystem->GetStreamMutex());
    Flush();
    m_kFile.Seek(0);
    m_eState = STOPPED;
    return true;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::Pause()
{
    if (GetStatus() != PLAYING)
        return false;

    std::lock_guard kLock(m_pkSystem->GetStreamMutex());
    alSourcePause(m_uiSource);
    m_eState = PAUSED;
    return true;
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::Rewind()
{
    SetPlayTime(0.0f);
}

//--------------------------------------------------------------------------------------------------
NiAudioSource::Status NiOpenALAudioSource::GetStatus()
{
    if (!GetLoaded())
        return NOT_SET;

    if (IsStream())
    {
        std::lock_guard kLock(m_pkSystem->GetStreamMutex());
        return m_eState;
    }

    if (m_eState == PLAYING)
    {
        ALint iState = AL_STOPPED;
        alGetSourcei(m_uiSource, AL_SOURCE_STATE, &iState);
        if (iState == AL_STOPPED)
            m_eState = DONE;
    }
    return m_eState;
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::SetLoopCount(int iLoopCount)
{
    if (GetLoaded() && IsStream())
    {
        std::lock_guard kLock(m_pkSystem->GetStreamMutex());
        m_iLoopCount = iLoopCount;
        return;
    }

    m_iLoopCount = iLoopCount;
    if (GetLoaded())
        alSourcei(m_uiSource, AL_LOOPING, iLoopCount == LOOP_INFINITE);
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::SetPlayTime(float fTime)
{
    fTime = std::max(fTime, 0.0f);
    if (!GetLoaded() || m_eKind == KIND_PUSH)
    {
        m_fPlayTime = fTime;
        return false;
    }

    if (!IsStream())
    {
        const Status eStatus = GetStatus();
        if (eStatus == PLAYING || eStatus == PAUSED)
            alSourcef(m_uiSource, AL_SEC_OFFSET, fTime);
        else
            m_fPlayTime = fTime;
        return true;
    }

    std::lock_guard kLock(m_pkSystem->GetStreamMutex());
    const unsigned int uiFrame = (unsigned int)((double)fTime * m_uiSampleRate);
    if (!m_kFile.Seek(uiFrame))
        return false;
    Flush();
    m_ullPlayedFrames = uiFrame;
    if (m_eState == DONE)
        m_eState = STOPPED;
    UpdateStream();
    return true;
}

//--------------------------------------------------------------------------------------------------
double NiOpenALAudioSource::GetPlayedFrames()
{
    double dFrames = 0.0;
    if (IsStream())
    {
        // The offset counts from the first buffer still in the queue.
        Unqueue();
        dFrames = (double)m_ullPlayedFrames;
    }

    static const auto s_pfnGetSourcedv = alIsExtensionPresent("AL_SOFT_source_latency") ?
        (LPALGETSOURCEDVSOFT)alGetProcAddress("alGetSourcedvSOFT") : nullptr;
    ALdouble adOffset[2] = {};
    ALint iState = AL_STOPPED;
    alGetSourcei(m_uiSource, AL_SOURCE_STATE, &iState);
    if (s_pfnGetSourcedv)
    {
        s_pfnGetSourcedv(m_uiSource, AL_SEC_OFFSET_LATENCY_SOFT, adOffset);
    }
    else
    {
        ALfloat fOffset = 0.0f;
        alGetSourcef(m_uiSource, AL_SEC_OFFSET, &fOffset);
        adOffset[0] = fOffset;
    }
    dFrames += adOffset[0] * m_uiSampleRate;
    if (iState == AL_PLAYING)
        dFrames -= adOffset[1] * m_uiSampleRate;
    dFrames = std::max(dFrames, 0.0);

    const unsigned int uiLength = m_pkBuffer ? m_pkBuffer->m_uiFrames : m_kFile.GetFrameCount();
    if (m_iLoopCount != LOOP_SINGLE && m_eKind != KIND_PUSH && uiLength)
        dFrames = std::fmod(dFrames, (double)uiLength);
    return dFrames;
}

//--------------------------------------------------------------------------------------------------
float NiOpenALAudioSource::GetPlayTime()
{
    if (!GetLoaded())
        return m_fPlayTime;
    std::lock_guard kLock(m_pkSystem->GetStreamMutex());
    return (float)(GetPlayedFrames() / m_uiSampleRate);
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::GetPlayLength(float& fTime)
{
    if (!GetLoaded() || m_eKind == KIND_PUSH)
        return false;
    const unsigned int uiFrames = m_pkBuffer ? m_pkBuffer->m_uiFrames : m_kFile.GetFrameCount();
    fTime = (float)((double)uiFrames / m_uiSampleRate);
    return true;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::SetPlayPosition(unsigned int uiPos)
{
    m_uiPlayPosition = uiPos;
    return GetLoaded() && SetPlayTime((float)((double)uiPos / m_uiSampleRate));
}

//--------------------------------------------------------------------------------------------------
unsigned int NiOpenALAudioSource::GetPlayPosition()
{
    if (!GetLoaded())
        return m_uiPlayPosition;
    std::lock_guard kLock(m_pkSystem->GetStreamMutex());
    return (unsigned int)GetPlayedFrames();
}

//--------------------------------------------------------------------------------------------------
// Parameters
//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::ApplyGain()
{
    if (m_uiSource)
        alSourcef(m_uiSource, AL_GAIN, m_fGain * (1.0f - m_fOcclusionFactor));
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::ApplyParameters()
{
    if (!m_uiSource)
        return;

    ApplyGain();
    alSourcef(m_uiSource, AL_PITCH,
        m_lPlaybackRate > 0 ? (float)m_lPlaybackRate / (float)m_uiSampleRate : 1.0f);

    if (GetType() != TYPE_3D)
    {
        alSourcei(m_uiSource, AL_SOURCE_RELATIVE, AL_TRUE);
        alSourcef(m_uiSource, AL_ROLLOFF_FACTOR, 0.0f);
        return;
    }

    // Without distances it is heard everywhere.
    alSourcef(m_uiSource, AL_ROLLOFF_FACTOR, m_fMaxDistance > m_fMinDistance ? 1.0f : 0.0f);
    alSourcef(m_uiSource, AL_REFERENCE_DISTANCE, m_fMinDistance);
    alSourcef(m_uiSource, AL_MAX_DISTANCE, m_fMaxDistance);
    if (GetCone())
    {
        alSourcef(m_uiSource, AL_CONE_INNER_ANGLE, m_fConeAngle1Deg);
        alSourcef(m_uiSource, AL_CONE_OUTER_ANGLE, m_fConeAngle2Deg);
        alSourcef(m_uiSource, AL_CONE_OUTER_GAIN, m_fConeGain);
    }
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::UpdateAudioData(float fTime)
{
    // The fades.
    if (fTime > 0.0f)
        NiAudioSource::UpdateAudioData(fTime);

    if (!m_uiSource || GetType() != TYPE_3D)
        return;

    const NiPoint3 kPos = GetWorldTranslate();
    alSource3f(m_uiSource, AL_POSITION, kPos.x, kPos.y, kPos.z);
    alSource3f(m_uiSource, AL_VELOCITY, m_kLocalVelocity.x, m_kLocalVelocity.y, m_kLocalVelocity.z);
    if (GetCone())
    {
        NiPoint3 kDir, kUp;
        GetOrientation(kDir, kUp);
        alSource3f(m_uiSource, AL_DIRECTION, kDir.x, kDir.y, kDir.z);
    }
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::SetConeData(float fAngle1Deg, float fAngle2Deg, float fGain)
{
    NiAudioSource::SetConeData(fAngle1Deg, fAngle2Deg, fGain);
    ApplyParameters();
    return m_uiSource != 0;
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::GetConeData(float& fAngle1Deg, float& fAngle2Deg, float& fGain)
{
    NiAudioSource::GetConeData(fAngle1Deg, fAngle2Deg, fGain);
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::SetMinMaxDistance(float fMin, float fMax)
{
    fMin = std::max(fMin, 0.0f);
    NiAudioSource::SetMinMaxDistance(fMin, std::max(fMin, fMax));
    ApplyParameters();
    return m_uiSource != 0;
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::GetMinMaxDistance(float& fMin, float& fMax)
{
    NiAudioSource::GetMinMaxDistance(fMin, fMax);
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::SetGain(float fGain)
{
    m_fGain = std::clamp(fGain, 0.0f, 1.0f);
    ApplyGain();
    return m_uiSource != 0;
}

//--------------------------------------------------------------------------------------------------
float NiOpenALAudioSource::GetGain()
{
    return m_fGain;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::SetPlaybackRate(long lRate)
{
    m_lPlaybackRate = lRate;
    ApplyParameters();
    return m_uiSource != 0;
}

//--------------------------------------------------------------------------------------------------
long NiOpenALAudioSource::GetPlaybackRate()
{
    return m_lPlaybackRate > 0 ? m_lPlaybackRate : (long)m_uiSampleRate;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::SetRoomEffectLevel(float fLevel)
{
    m_fRoomEffectLevel = fLevel;
    return false;
}

//--------------------------------------------------------------------------------------------------
float NiOpenALAudioSource::GetRoomEffectLevel()
{
    return m_fRoomEffectLevel;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::SetOcclusionFactor(float fLevel)
{
    m_fOcclusionFactor = std::clamp(fLevel, 0.0f, 1.0f);
    ApplyGain();
    return m_uiSource != 0;
}

//--------------------------------------------------------------------------------------------------
float NiOpenALAudioSource::GetOcclusionFactor()
{
    return m_fOcclusionFactor;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSource::SetObstructionFactor(float fLevel)
{
    m_fObstructionFactor = fLevel;
    return false;
}

//--------------------------------------------------------------------------------------------------
float NiOpenALAudioSource::GetObstructionFactor()
{
    return m_fObstructionFactor;
}

//--------------------------------------------------------------------------------------------------
NiPoint3 NiOpenALAudioSource::GetPosition()
{
    return GetWorldTranslate();
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSource::GetOrientation(NiPoint3& kDir, NiPoint3& kUp)
{
    kDir = GetWorldRotate() * m_kDirection;
    kUp = GetWorldRotate() * m_kUp;
}

//--------------------------------------------------------------------------------------------------
// Cloning: the clone is not loaded.
//--------------------------------------------------------------------------------------------------
NiImplementCreateClone(NiOpenALAudioSource);

void NiOpenALAudioSource::CopyMembers(NiOpenALAudioSource* pkDest, NiCloningProcess& kCloning)
{
    NiAudioSource::CopyMembers(pkDest, kCloning);
}

//--------------------------------------------------------------------------------------------------
