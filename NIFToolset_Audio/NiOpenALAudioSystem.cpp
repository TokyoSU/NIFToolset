// Precompiled Header
#include "NiAudioPCH.h"

#include "NiOpenALAudioSystem.h"
#include "NiOpenALAudioListener.h"
#include "NiOpenALAudioSource.h"
#include "NiOpenALInclude.h"
#include "NiAudioFile.h"
#include <algorithm>
#include <chrono>

// What the static OpenAL Soft and libsndfile (mpg123) need of Windows; vcpkg links the libraries themselves.
#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "winmm.lib")

namespace
{
// 256 by default, which a scene full of sources can go past.
const ALCint MONO_SOURCES = 1024;
// AL_STOP_SOURCES_ON_DISCONNECT_SOFT, missing from the headers while its extension is a draft.
const ALenum STOP_SOURCES_ON_DISCONNECT = 0x19AB;
}

//--------------------------------------------------------------------------------------------------
NiOpenALAudioSystem* NiOpenALAudioSystem::Create()
{
    if (!ms_pAudioSystem)
    {
        ms_pAudioSystem = NiNew NiOpenALAudioSystem;
        ms_pAudioSystem->IncRefCount();
    }
    return (NiOpenALAudioSystem*)ms_pAudioSystem;
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSystem::Destroy()
{
    if (!ms_pAudioSystem)
        return;

    ms_pAudioSystem->Shutdown();
    NiAudioSystem* pkSystem = ms_pAudioSystem;
    ms_pAudioSystem = NULL;
    pkSystem->DecRefCount();
}

//--------------------------------------------------------------------------------------------------
NiOpenALAudioSystem::NiOpenALAudioSystem()
{
    m_spListener = NiNew NiOpenALAudioListener;
}

//--------------------------------------------------------------------------------------------------
NiOpenALAudioSystem::~NiOpenALAudioSystem()
{
    Shutdown();
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSystem::Startup(const char*)
{
    if (IsStarted())
        return true;

    ALCdevice* pkDevice = alcOpenDevice(NULL);
    if (!pkDevice)
    {
        SetLastError("No sound device");
        return false;
    }

    const ALCint aiAttributes[] = { ALC_MONO_SOURCES, MONO_SOURCES, 0 };
    ALCcontext* pkContext = alcCreateContext(pkDevice, aiAttributes);
    if (!pkContext || !alcMakeContextCurrent(pkContext))
    {
        SetLastError("Cannot create the OpenAL context");
        if (pkContext)
            alcDestroyContext(pkContext);
        alcCloseDevice(pkDevice);
        return false;
    }

    m_pvDevice = pkDevice;
    m_pvContext = pkContext;

    // Full volume up to the minimum distance, silence from the maximum one.
    alDistanceModel(AL_LINEAR_DISTANCE_CLAMPED);
    // The sources wait for the device to come back, see Update.
    if (alIsExtensionPresent("AL_SOFTX_hold_on_disconnect"))
        alDisable(STOP_SOURCES_ON_DISCONNECT);
    alGetError();

    SetUnitsPerMeter(m_fUnitsPerMeter);
    SetMasterVolume(m_fMasterVolume);
    m_spListener->Startup();

    m_bStopStreams = false;
    m_kStreamThread = std::thread(&NiOpenALAudioSystem::StreamThread, this);
    return true;
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSystem::Shutdown()
{
    if (!IsStarted())
        return;

    // Unloads the sources.
    NiAudioSystem::Shutdown();

    {
        std::lock_guard kLock(m_kStreamMutex);
        m_bStopStreams = true;
    }
    m_kStreamWake.notify_all();
    m_kStreamThread.join();

    alcMakeContextCurrent(NULL);
    alcDestroyContext((ALCcontext*)m_pvContext);
    alcCloseDevice((ALCdevice*)m_pvDevice);
    m_pvContext = nullptr;
    m_pvDevice = nullptr;
}

//--------------------------------------------------------------------------------------------------
NiAudioSource* NiOpenALAudioSystem::CreateSource(unsigned int uiType)
{
    return NiNew NiOpenALAudioSource(uiType);
}

//--------------------------------------------------------------------------------------------------
NiAudioSystem::SpeakerType NiOpenALAudioSystem::GetSpeakerType()
{
    return m_eSpeakerType;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSystem::ResetDevice(int iOutputMode)
{
    ALCdevice* pkDevice = (ALCdevice*)m_pvDevice;
    if (!pkDevice || !alcIsExtensionPresent(pkDevice, "ALC_SOFT_HRTF") ||
        !alcIsExtensionPresent(pkDevice, "ALC_SOFT_output_mode"))
    {
        return false;
    }

    const auto pfnReset =
        (LPALCRESETDEVICESOFT)alcGetProcAddress(pkDevice, "alcResetDeviceSOFT");
    const ALCint aiAttributes[] = { ALC_MONO_SOURCES, MONO_SOURCES,
        ALC_OUTPUT_MODE_SOFT, iOutputMode, 0 };
    return pfnReset && pfnReset(pkDevice, aiAttributes) != ALC_FALSE;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSystem::SetSpeakerType(unsigned int uiType)
{
    static const int s_aiModes[TYPE_3D_SPEAKER_TYPE_COUNT] = { ALC_STEREO_BASIC_SOFT,
        ALC_STEREO_HRTF_SOFT, ALC_SURROUND_5_1_SOFT, ALC_QUAD_SOFT, ALC_SURROUND_5_1_SOFT,
        ALC_SURROUND_7_1_SOFT };
    if (uiType >= TYPE_3D_SPEAKER_TYPE_COUNT || !ResetDevice(s_aiModes[uiType]))
        return false;

    m_eSpeakerType = (SpeakerType)uiType;
    return true;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSystem::SetBestSpeakerTypeAvailable()
{
    if (!ResetDevice(ALC_ANY_SOFT))
        return false;

    ALCint iMode = ALC_ANY_SOFT;
    alcGetIntegerv((ALCdevice*)m_pvDevice, ALC_OUTPUT_MODE_SOFT, 1, &iMode);
    switch (iMode)
    {
    case ALC_STEREO_HRTF_SOFT: m_eSpeakerType = TYPE_3D_HEADPHONE; break;
    case ALC_QUAD_SOFT: m_eSpeakerType = TYPE_3D_4_SPEAKER; break;
    case ALC_SURROUND_5_1_SOFT:
    case ALC_SURROUND_6_1_SOFT: m_eSpeakerType = TYPE_3D_5_1_SPEAKER; break;
    case ALC_SURROUND_7_1_SOFT: m_eSpeakerType = TYPE_3D_7_1_SPEAKER; break;
    default: m_eSpeakerType = TYPE_3D_2_SPEAKER; break;
    }
    return true;
}

//--------------------------------------------------------------------------------------------------
char* NiOpenALAudioSystem::GetLastError()
{
    return m_acLastError;
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSystem::SetLastError(const char* pcError, const char* pcDetail)
{
    NiSprintf(m_acLastError, sizeof(m_acLastError), "%s%.200s", pcError, pcDetail);
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSystem::Update(float fTime, bool bUpdateAll)
{
    if (!IsStarted())
        return;

    // The device was unplugged: go on with the new default one, tried once per second.
    ALCdevice* pkDevice = (ALCdevice*)m_pvDevice;
    ALCint iConnected = ALC_TRUE;
    alcGetIntegerv(pkDevice, ALC_CONNECTED, 1, &iConnected);
    if (!iConnected && GetTickCount64() >= m_ullNextReopen)
    {
        m_ullNextReopen = GetTickCount64() + 1000;
        const auto pfnReopen =
            (LPALCREOPENDEVICESOFT)alcGetProcAddress(pkDevice, "alcReopenDeviceSOFT");
        const ALCint aiAttributes[] = { ALC_MONO_SOURCES, MONO_SOURCES, 0 };
        if (pfnReopen)
            pfnReopen(pkDevice, NULL, aiAttributes);
    }

    NiAudioSystem::Update(fTime, bUpdateAll);
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSystem::SetUnitsPerMeter(float fUnits)
{
    if (!NiAudioSystem::SetUnitsPerMeter(fUnits))
        return false;

    // Only the Doppler effect depends on it: the distances are in the units of the application.
    if (IsStarted())
        alSpeedOfSound(343.3f * m_fUnitsPerMeter);
    return true;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSystem::SetMasterVolume(float fVolume)
{
    if (!NiAudioSystem::SetMasterVolume(fVolume))
        return false;

    if (IsStarted())
        alListenerf(AL_GAIN, m_fMasterVolume);
    return true;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSystem::GetReverbAvailable()
{
    return false;
}

//--------------------------------------------------------------------------------------------------
bool NiOpenALAudioSystem::SetCurrentRoomReverb(unsigned int uiPreset)
{
    if (uiPreset < ENVIRONMENT_COUNT)
        m_uiCurrentReverb = uiPreset;
    return false;
}

//--------------------------------------------------------------------------------------------------
unsigned int NiOpenALAudioSystem::GetCurrentRoomReverb()
{
    return m_uiCurrentReverb;
}

//--------------------------------------------------------------------------------------------------
NiOpenALAudioSystem::Buffer* NiOpenALAudioSystem::AcquireBuffer(const char* pcFilename, bool bMono)
{
    const std::string kKey = (bMono ? "1" : "0") + std::string(pcFilename);
    const auto kFound = m_kBuffers.find(kKey);
    if (kFound != m_kBuffers.end())
    {
        kFound->second.m_iUsers++;
        return &kFound->second;
    }

    NiAudioFile kFile;
    if (!kFile.Open(pcFilename, bMono))
    {
        SetLastError("Cannot read ", pcFilename);
        return nullptr;
    }

    // The length given by a file can be wrong: read up to the end.
    const unsigned int uiChannels = kFile.GetChannels();
    std::vector<short> kSamples;
    unsigned int uiFrames = 0;
    unsigned int uiBlock = std::clamp(kFile.GetFrameCount(), 4096u, 1u << 22) + 1;
    for (;;)
    {
        kSamples.resize(size_t(uiFrames + uiBlock) * uiChannels);
        const unsigned int uiRead =
            kFile.Read(kSamples.data() + size_t(uiFrames) * uiChannels, uiBlock);
        uiFrames += uiRead;
        if (uiRead < uiBlock)
            break;
        uiBlock = 1u << 16;
    }

    const int iFormat = NiOpenALAudioSource::GetFormat(uiChannels, false);
    Buffer kBuffer;
    alGetError();
    alGenBuffers(1, &kBuffer.m_uiBuffer);
    if (iFormat && uiFrames)
    {
        alBufferData(kBuffer.m_uiBuffer, iFormat, kSamples.data(),
            ALsizei(size_t(uiFrames) * uiChannels * sizeof(short)), (ALsizei)kFile.GetSampleRate());
    }
    if (!iFormat || !uiFrames || alGetError() != AL_NO_ERROR)
    {
        alDeleteBuffers(1, &kBuffer.m_uiBuffer);
        SetLastError("Cannot use the samples of ", pcFilename);
        return nullptr;
    }

    kBuffer.m_uiSampleRate = kFile.GetSampleRate();
    kBuffer.m_uiFrames = uiFrames;
    kBuffer.m_iUsers = 1;
    return &(m_kBuffers[kKey] = kBuffer);
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSystem::ReleaseBuffer(Buffer* pkBuffer)
{
    if (--pkBuffer->m_iUsers > 0)
        return;

    alDeleteBuffers(1, &pkBuffer->m_uiBuffer);
    std::erase_if(m_kBuffers, [&](const auto& kPair) { return &kPair.second == pkBuffer; });
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSystem::AddStream(NiOpenALAudioSource* pkSource)
{
    {
        std::lock_guard kLock(m_kStreamMutex);
        m_kStreams.push_back(pkSource);
    }
    m_kStreamWake.notify_all();
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSystem::RemoveStream(NiOpenALAudioSource* pkSource)
{
    std::lock_guard kLock(m_kStreamMutex);
    std::erase(m_kStreams, pkSource);
}

//--------------------------------------------------------------------------------------------------
void NiOpenALAudioSystem::StreamThread()
{
    std::unique_lock kLock(m_kStreamMutex);
    while (!m_bStopStreams)
    {
        for (NiOpenALAudioSource* pkSource : m_kStreams)
            pkSource->UpdateStream();

        if (m_kStreams.empty())
            m_kStreamWake.wait(kLock);
        else
            m_kStreamWake.wait_for(kLock, std::chrono::milliseconds(30));
    }
}

//--------------------------------------------------------------------------------------------------
