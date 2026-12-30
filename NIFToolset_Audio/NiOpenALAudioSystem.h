#pragma once
#ifndef NIOPENALAUDIOSYSTEM_H
#define NIOPENALAUDIOSYSTEM_H

#include "NiAudioSystem.h"
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class NiOpenALAudioSource;

// NiAudioSystem on OpenAL Soft.
//
//    NiOpenALAudioSystem::Create();
//    NiAudioSystem::GetAudioSystem()->Startup(NULL);            // false without a sound device
//    NiAudioSystem::GetAudioSystem()->Update(fTime, true);      // each frame
//    NiOpenALAudioSystem::Destroy();                            // also done by NiAudioSDM
class NIAUDIO_ENTRY NiOpenALAudioSystem : public NiAudioSystem
{
public:
    static NiOpenALAudioSystem* Create();
    static void Destroy();

    virtual bool Startup(const char* pcDirectoryname) override;
    virtual void Shutdown() override;

    virtual NiAudioSource* CreateSource(unsigned int uiType = NiAudioSource::TYPE_DEFAULT) override;

    // By default OpenAL Soft follows the configuration of Windows.
    virtual SpeakerType GetSpeakerType() override;
    virtual bool SetSpeakerType(unsigned int uiType = TYPE_3D_2_SPEAKER) override;
    virtual bool SetBestSpeakerTypeAvailable() override;

    virtual char* GetLastError() override;
    virtual void Update(float fTime, bool bUpdateAll = false) override;
    virtual bool SetUnitsPerMeter(float fUnits) override;
    virtual bool SetMasterVolume(float fVolume) override;

    // Reverb is not implemented: the preset is only kept.
    virtual bool GetReverbAvailable() override;
    virtual bool SetCurrentRoomReverb(unsigned int uiPreset) override;
    virtual unsigned int GetCurrentRoomReverb() override;

    // *** begin internal use only ***
    struct Buffer
    {
        unsigned int m_uiBuffer = 0;
        unsigned int m_uiSampleRate = 0;
        unsigned int m_uiFrames = 0;
        int m_iUsers = 0;
    };

    bool IsStarted() const { return m_pvContext != nullptr; }
    void SetLastError(const char* pcError, const char* pcDetail = "");

    // The whole file decoded, shared by all its sources.
    Buffer* AcquireBuffer(const char* pcFilename, bool bMono);
    void ReleaseBuffer(Buffer* pkBuffer);

    // A thread feeds the streamed sources, so that they play on while the application loads.
    std::recursive_mutex& GetStreamMutex() { return m_kStreamMutex; }
    void AddStream(NiOpenALAudioSource* pkSource);
    void RemoveStream(NiOpenALAudioSource* pkSource);
    // *** end internal use only ***

protected:
    NiOpenALAudioSystem();
    virtual ~NiOpenALAudioSystem();

    void StreamThread();
    bool ResetDevice(int iOutputMode);

    void* m_pvDevice = nullptr;
    void* m_pvContext = nullptr;
    SpeakerType m_eSpeakerType = TYPE_3D_2_SPEAKER;
    unsigned int m_uiCurrentReverb = ENVIRONMENT_GENERIC;
    unsigned long long m_ullNextReopen = 0;
    char m_acLastError[256] = {};

    std::map<std::string, Buffer> m_kBuffers;

    std::thread m_kStreamThread;
    std::recursive_mutex m_kStreamMutex;
    std::condition_variable_any m_kStreamWake;
    std::vector<NiOpenALAudioSource*> m_kStreams;
    bool m_bStopStreams = false;
};

#endif
