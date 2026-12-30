#pragma once
#ifndef NIOPENALAUDIOSOURCE_H
#define NIOPENALAUDIOSOURCE_H

#include "NiAudioSource.h"
#include "NiAudioFile.h"
#include "NiOpenALAudioSystem.h"
#include <deque>
#include <vector>

// Three kinds of sources:
//  - by default the file is decoded once into a buffer shared by its sources, for the short sounds;
//  - SetStreamed(true) before Load() decodes it while it plays, for the music;
//  - PrepareStreamedAudio() on a TYPE_VIDEO source plays the PCM given to PushAudioData(), from any thread.
//
// Play() starts again a sound that is playing.
class NIAUDIO_ENTRY NiOpenALAudioSource : public NiAudioSource
{
    NiDeclareClone(NiOpenALAudioSource);

public:
    NiOpenALAudioSource(unsigned int uiType = TYPE_DEFAULT);
    virtual ~NiOpenALAudioSource();

    virtual bool Load() override;
    virtual bool PrepareStreamedAudio(unsigned int uiSampleRate, unsigned int uiChannelCount,
        bool bFloatSamples = true) override;
    // Returns 0 and takes nothing while two seconds are already waiting.
    virtual unsigned int PushAudioData(const void* pvBuffer, unsigned int uiByteCount) override;
    virtual void EndAudioData() override;

    virtual bool SetConeData(float fAngle1Deg, float fAngle2Deg, float fGain) override;
    virtual void GetConeData(float& fAngle1Deg, float& fAngle2Deg, float& fGain) override;
    virtual bool SetMinMaxDistance(float fMin, float fMax) override;
    virtual void GetMinMaxDistance(float& fMin, float& fMax) override;
    virtual bool SetGain(float fGain) override;
    virtual float GetGain() override;
    virtual bool SetPlaybackRate(long lRate) override;
    virtual long GetPlaybackRate() override;
    virtual void SetLoopCount(int iLoopCount) override;

    virtual bool Play() override;
    virtual bool Stop() override;
    virtual bool Pause() override;
    virtual void Rewind() override;
    // DONE at the end of the sound, STOPPED after Stop().
    virtual Status GetStatus() override;

    virtual bool SetPlayTime(float fTime) override;
    // What is heard now: without the latency of the device.
    virtual float GetPlayTime() override;
    virtual bool GetPlayLength(float& fTime) override;
    virtual bool SetPlayPosition(unsigned int uiPos) override;
    virtual unsigned int GetPlayPosition() override;

    virtual void UpdateAudioData(float fTime) override;

    // The occlusion lowers the gain. The obstruction and the room effect are only kept.
    virtual bool SetRoomEffectLevel(float fLevel) override;
    virtual float GetRoomEffectLevel() override;
    virtual bool SetOcclusionFactor(float fLevel) override;
    virtual float GetOcclusionFactor() override;
    virtual bool SetObstructionFactor(float fLevel) override;
    virtual float GetObstructionFactor() override;

    virtual NiPoint3 GetPosition() override;
    virtual void GetOrientation(NiPoint3& kDir, NiPoint3& kUp) override;

    // *** begin internal use only ***
    static int GetFormat(unsigned int uiChannels, bool bFloat);
    void UpdateStream();
    // *** end internal use only ***

protected:
    virtual void Release() override;

    bool CreateALSource();
    void ApplyParameters();
    void ApplyGain();
    bool IsStream() const { return m_eKind != KIND_BUFFER; }
    void StartBuffer();
    void Unqueue();
    void Flush();
    void FillFromFile();
    void Queue(const void* pvData, unsigned int uiBytes, unsigned int uiFrames);
    double GetPlayedFrames();

    enum Kind { KIND_BUFFER, KIND_FILE, KIND_PUSH };
    struct Queued { unsigned int m_uiBuffer; unsigned int m_uiFrames; };

    NiOpenALAudioSystem* m_pkSystem = nullptr;
    NiOpenALAudioSystem::Buffer* m_pkBuffer = nullptr;
    unsigned int m_uiSource = 0;
    unsigned int m_uiSampleRate = 0;
    Kind m_eKind = KIND_BUFFER;
    Status m_eState = LOADED;

    // The streams, under the mutex of the system.
    NiAudioFile m_kFile;
    std::deque<Queued> m_kQueued;
    std::vector<unsigned int> m_kFree;
    std::vector<short> m_kDecoded;
    unsigned long long m_ullPlayedFrames = 0;   // of the buffers already taken back
    unsigned long long m_ullQueuedFrames = 0;
    unsigned int m_uiFrameSize = 0;
    int m_iFormat = 0;
    int m_iLoopsDone = 0;
    bool m_bDataEnd = false;
};

#endif
