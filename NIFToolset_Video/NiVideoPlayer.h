#pragma once
#ifndef NIVIDEOPLAYER_H
#define NIVIDEOPLAYER_H

#include <NiAudioSource.h>
#include <NiDynamicTexture.h>
#include <NiRefObject.h>
#include <NiSmartPointer.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

NiSmartPointer(NiVideoPlayer);

// Plays a film (mp4 with H.264 and AAC, and what else Media Foundation reads) into a texture.
//
// A thread decodes ahead. The sound goes to the NiAudioSystem and is the clock of the pictures: they follow
// it when the application slows down. Without sound or sound system the time of the computer is the clock.
//
//    NiVideoPlayerPtr spVideo = NiNew NiVideoPlayer;
//    if (spVideo->Open("Movies/Opening.mp4")) { ... spVideo->GetTexture() ...; spVideo->Play(); }
//    each frame: spVideo->Update(); if (spVideo->IsFinished()) ...
class NiVideoPlayer : public NiRefObject
{
public:
    NiVideoPlayer() = default;
    virtual ~NiVideoPlayer();

    // Waits until the file is open. The texture needs a renderer; without one only GetPixels() is filled.
    bool Open(const char* pcFilename);
    void Close();

    void Play();
    void Pause();
    // Goes back to the start.
    void Stop();
    bool Seek(double dTime);

    // Once per frame, in the thread of the renderer. Returns true when the picture has changed.
    bool Update();

    void SetLoop(bool bLoop) { m_bLoop = bLoop; }
    void SetGain(float fGain);

    bool IsPlaying() const { return m_bPlaying; }
    bool IsFinished() const { return m_bFinished; }
    bool HasSound() const { return m_spAudio != NULL; }

    // In seconds.
    double GetTime();
    double GetDuration() const { return m_dDuration; }

    unsigned int GetWidth() const { return m_uiWidth; }
    unsigned int GetHeight() const { return m_uiHeight; }
    NiDynamicTexture* GetTexture() const { return m_spTexture; }
    // The picture shown: B, G, R, 255, from the top row down, without padding. Empty before the first one.
    const std::vector<unsigned char>& GetPixels() const { return m_kShown.m_kPixels; }

    const char* GetLastError() const { return m_kError.c_str(); }

protected:
    struct Frame
    {
        double m_dTime = 0.0;
        std::vector<unsigned char> m_kPixels;
    };
    struct Decoder;

    void DecodeThread(std::wstring kPath);
    void Upload();

    NiDynamicTexturePtr m_spTexture;
    NiAudioSourcePtr m_spAudio;
    std::string m_kError;
    Frame m_kShown;
    float m_fGain = 1.0f;
    bool m_bLoop = false;
    bool m_bPlaying = false;
    bool m_bFinished = false;

    // The clock.
    double m_dClock = 0.0;
    double m_dLastAudio = -1.0;
    std::chrono::steady_clock::time_point m_kLastTick;
    std::chrono::steady_clock::time_point m_kLastAudioMove;

    // Set by the thread before Open() returns.
    unsigned int m_uiWidth = 0;
    unsigned int m_uiHeight = 0;
    double m_dDuration = 0.0;
    unsigned int m_uiSampleRate = 0;
    unsigned int m_uiChannels = 0;

    // Shared with the thread, under the mutex.
    enum ThreadState { OPENING, FAILED, OPENED, DECODING };
    std::thread m_kThread;
    std::mutex m_kMutex;
    std::condition_variable m_kWake;
    ThreadState m_eThreadState = OPENING;
    std::deque<Frame> m_kFrames;
    std::vector<std::vector<unsigned char>> m_kPool;
    double m_dSeek = -1.0;
    double m_dEnd = 0.0;            // of the last picture
    double m_dAudioStart = -1.0;    // the time in the film of the first sample given to the source
    bool m_bVideoEnd = false;
    bool m_bQuit = false;
};

#endif
