#ifndef NOMINMAX
    #define NOMINMAX
#endif
#include "NiVideoPlayer.h"

#include <NiAudioSystem.h>
#include <NiRenderer.h>

#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>

#pragma comment(lib, "mf.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")

using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

namespace
{
const size_t MAX_FRAMES = 4;            // decoded ahead, 8 MB each in 1080p
const double AUDIO_AHEAD = 0.5;         // seconds of sound decoded before the pictures
const double AUDIO_STALLED = 0.5;       // without progress of the sound, the computer is the clock
const double UNITS_PER_SECOND = 1e7;    // of Media Foundation
const DWORD VIDEO = (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM;
const DWORD AUDIO = (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM;
}

//--------------------------------------------------------------------------------------------------
// The file, used only by the decoding thread.
struct NiVideoPlayer::Decoder
{
    ComPtr<IMFSourceReader> m_spReader;
    UINT32 m_uiWidth = 0;
    UINT32 m_uiHeight = 0;
    LONG m_lStride = 0;
    double m_dFrameTime = 1.0 / 30.0;
    bool m_bAudio = false;
    UINT32 m_uiSampleRate = 0;
    UINT32 m_uiChannels = 0;

    bool Open(const wchar_t* pcPath);
    bool ReadVideoType();
    bool SetOutput(DWORD uiStream, const GUID& kMajor, const GUID& kSub);
    void CopyPicture(IMFSample* pkSample, std::vector<unsigned char>& kPixels,
        unsigned int uiWidth, unsigned int uiHeight) const;
};

//--------------------------------------------------------------------------------------------------
bool NiVideoPlayer::Decoder::SetOutput(DWORD uiStream, const GUID& kMajor, const GUID& kSub)
{
    ComPtr<IMFMediaType> spType;
    return SUCCEEDED(m_spReader->SetStreamSelection(uiStream, TRUE)) &&
        SUCCEEDED(MFCreateMediaType(&spType)) &&
        SUCCEEDED(spType->SetGUID(MF_MT_MAJOR_TYPE, kMajor)) &&
        SUCCEEDED(spType->SetGUID(MF_MT_SUBTYPE, kSub)) &&
        SUCCEEDED(m_spReader->SetCurrentMediaType(uiStream, NULL, spType.Get()));
}

//--------------------------------------------------------------------------------------------------
bool NiVideoPlayer::Decoder::ReadVideoType()
{
    ComPtr<IMFMediaType> spType;
    if (FAILED(m_spReader->GetCurrentMediaType(VIDEO, &spType)) ||
        FAILED(MFGetAttributeSize(spType.Get(), MF_MT_FRAME_SIZE, &m_uiWidth, &m_uiHeight)))
    {
        return false;
    }

    // Negative when the rows go from the bottom up.
    m_lStride = (LONG)MFGetAttributeUINT32(spType.Get(), MF_MT_DEFAULT_STRIDE, m_uiWidth * 4);

    UINT32 uiRate = 0, uiScale = 0;
    if (SUCCEEDED(MFGetAttributeRatio(spType.Get(), MF_MT_FRAME_RATE, &uiRate, &uiScale)) &&
        uiRate && uiScale)
    {
        m_dFrameTime = (double)uiScale / uiRate;
    }
    return m_uiWidth && m_uiHeight;
}

//--------------------------------------------------------------------------------------------------
bool NiVideoPlayer::Decoder::Open(const wchar_t* pcPath)
{
    // Converts the pictures of the decoder to RGB.
    ComPtr<IMFAttributes> spAttributes;
    if (FAILED(MFCreateAttributes(&spAttributes, 1)) ||
        FAILED(spAttributes->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE)) ||
        FAILED(MFCreateSourceReaderFromURL(pcPath, spAttributes.Get(), &m_spReader)))
    {
        return false;
    }

    m_spReader->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (!SetOutput(VIDEO, MFMediaType_Video, MFVideoFormat_RGB32) || !ReadVideoType())
        return false;

    ComPtr<IMFMediaType> spType;
    m_bAudio = SetOutput(AUDIO, MFMediaType_Audio, MFAudioFormat_PCM) &&
        SUCCEEDED(m_spReader->GetCurrentMediaType(AUDIO, &spType)) &&
        SUCCEEDED(spType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &m_uiSampleRate)) &&
        SUCCEEDED(spType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &m_uiChannels)) &&
        MFGetAttributeUINT32(spType.Get(), MF_MT_AUDIO_BITS_PER_SAMPLE, 0) == 16;
    if (!m_bAudio)
        m_spReader->SetStreamSelection(AUDIO, FALSE);
    return true;
}

//--------------------------------------------------------------------------------------------------
void NiVideoPlayer::Decoder::CopyPicture(IMFSample* pkSample, std::vector<unsigned char>& kPixels,
    unsigned int uiWidth, unsigned int uiHeight) const
{
    kPixels.resize(size_t(uiWidth) * uiHeight * 4);

    // A 2D buffer knows where its top row is, which the type does not always tell.
    ComPtr<IMFMediaBuffer> spBuffer;
    ComPtr<IMF2DBuffer> sp2DBuffer;
    const BYTE* pucTop = NULL;
    LONG lPitch = m_lStride;
    size_t uiRows = std::min(uiHeight, m_uiHeight);
    BYTE* pucData = NULL;
    if (SUCCEEDED(pkSample->GetBufferByIndex(0, &spBuffer)) && SUCCEEDED(spBuffer.As(&sp2DBuffer)) &&
        SUCCEEDED(sp2DBuffer->Lock2D(&pucData, &lPitch)))
    {
        pucTop = pucData;
    }
    else
    {
        sp2DBuffer.Reset();
        spBuffer.Reset();
        DWORD uiLength = 0;
        if (FAILED(pkSample->ConvertToContiguousBuffer(&spBuffer)) ||
            FAILED(spBuffer->Lock(&pucData, NULL, &uiLength)))
        {
            return;
        }
        const size_t uiPitch = (size_t)std::abs(lPitch);
        if (uiLength < uiPitch * m_uiHeight)
            uiRows = 0;
        pucTop = lPitch < 0 ? pucData + uiPitch * (m_uiHeight - 1) : pucData;
    }

    const size_t uiColumns = std::min(uiWidth, m_uiWidth);
    for (size_t y = 0; y < uiRows; y++)
    {
        const BYTE* pucRow = pucTop + (ptrdiff_t)y * lPitch;
        unsigned char* pucDest = kPixels.data() + y * uiWidth * 4;
        // The fourth byte is not defined.
        for (size_t x = 0; x < uiColumns; x++)
        {
            unsigned int uiPixel;
            std::memcpy(&uiPixel, pucRow + x * 4, 4);
            uiPixel |= 0xff000000u;
            std::memcpy(pucDest + x * 4, &uiPixel, 4);
        }
    }
    if (sp2DBuffer)
        sp2DBuffer->Unlock2D();
    else
        spBuffer->Unlock();
}

//--------------------------------------------------------------------------------------------------
NiVideoPlayer::~NiVideoPlayer()
{
    Close();
}

//--------------------------------------------------------------------------------------------------
bool NiVideoPlayer::Open(const char* pcFilename)
{
    Close();

    // Media Foundation needs a full path.
    wchar_t awcName[MAX_PATH] = {}, awcPath[MAX_PATH] = {};
    if (!MultiByteToWideChar(CP_ACP, 0, pcFilename, -1, awcName, MAX_PATH) ||
        !GetFullPathNameW(awcName, MAX_PATH, awcPath, NULL))
    {
        m_kError = std::string("Bad name ") + pcFilename;
        return false;
    }

    m_kThread = std::thread(&NiVideoPlayer::DecodeThread, this, std::wstring(awcPath));
    {
        std::unique_lock kLock(m_kMutex);
        m_kWake.wait(kLock, [this] { return m_eThreadState != OPENING; });
    }
    if (m_eThreadState == FAILED)
    {
        Close();
        m_kError = std::string("Cannot open ") + pcFilename;
        return false;
    }

    if (NiRenderer::GetRenderer())
    {
        NiTexture::FormatPrefs kPrefs;
        kPrefs.m_ePixelLayout = NiTexture::FormatPrefs::TRUE_COLOR_32;
        kPrefs.m_eAlphaFmt = NiTexture::FormatPrefs::NONE;
        kPrefs.m_eMipMapped = NiTexture::FormatPrefs::NO;
        m_spTexture = NiDynamicTexture::Create(m_uiWidth, m_uiHeight, kPrefs);
        if (!m_spTexture)
        {
            Close();
            m_kError = std::string("Cannot create the texture of ") + pcFilename;
            return false;
        }
    }

    // Without sound device the film is silent.
    if (m_uiSampleRate && NiAudioSystem::GetAudioSystem())
    {
        m_spAudio = NiAudioSystem::GetAudioSystem()->CreateSource(NiAudioSource::TYPE_VIDEO);
        if (m_spAudio && !m_spAudio->PrepareStreamedAudio(m_uiSampleRate, m_uiChannels, false))
            m_spAudio = NULL;
        SetGain(m_fGain);
    }

    m_kError.clear();
    {
        std::lock_guard kLock(m_kMutex);
        m_eThreadState = DECODING;
    }
    m_kWake.notify_all();
    return true;
}

//--------------------------------------------------------------------------------------------------
void NiVideoPlayer::Close()
{
    if (m_kThread.joinable())
    {
        {
            std::lock_guard kLock(m_kMutex);
            m_bQuit = true;
        }
        m_kWake.notify_all();
        m_kThread.join();
    }

    if (m_spAudio)
        m_spAudio->Unload();
    m_spAudio = NULL;
    m_spTexture = NULL;
    m_kFrames.clear();
    m_kPool.clear();
    m_kShown = Frame();
    m_bPlaying = m_bFinished = false;
    m_dClock = 0.0;
    m_dLastAudio = -1.0;
    m_uiWidth = m_uiHeight = m_uiSampleRate = m_uiChannels = 0;
    m_dDuration = 0.0;
    m_eThreadState = OPENING;
    m_dSeek = m_dAudioStart = -1.0;
    m_dEnd = 0.0;
    m_bVideoEnd = m_bQuit = false;
}

//--------------------------------------------------------------------------------------------------
void NiVideoPlayer::DecodeThread(std::wstring kPath)
{
    const bool bCom = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    const bool bStarted = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    {
        Decoder kDecoder;
        const bool bOpen = bStarted && kDecoder.Open(kPath.c_str());

        std::unique_lock kLock(m_kMutex);
        if (bOpen)
        {
            m_uiWidth = kDecoder.m_uiWidth;
            m_uiHeight = kDecoder.m_uiHeight;
            m_uiSampleRate = kDecoder.m_uiSampleRate;
            m_uiChannels = kDecoder.m_uiChannels;
            if (!kDecoder.m_bAudio)
                m_uiSampleRate = m_uiChannels = 0;
            PROPVARIANT kDuration;
            PropVariantInit(&kDuration);
            if (SUCCEEDED(kDecoder.m_spReader->GetPresentationAttribute(
                (DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &kDuration)))
            {
                m_dDuration = (double)kDuration.uhVal.QuadPart / UNITS_PER_SECOND;
            }
            PropVariantClear(&kDuration);
        }
        m_eThreadState = bOpen ? OPENED : FAILED;
        m_kWake.notify_all();
        m_kWake.wait(kLock, [this] { return m_bQuit || m_eThreadState == DECODING; });

        // m_spAudio does not change until this thread has ended.
        NiAudioSource* pkAudio = m_spAudio;
        IMFSourceReader* pkReader = kDecoder.m_spReader.Get();
        if (!m_bQuit && !pkAudio)
            pkReader->SetStreamSelection(AUDIO, FALSE);

        std::vector<unsigned char> kSound;  // refused by the source, which has enough of it
        double dSoundEnd = 0.0;
        bool bSoundEnd = !pkAudio;
        while (!m_bQuit)
        {
            if (m_dSeek >= 0.0)
            {
                PROPVARIANT kPosition;
                PropVariantInit(&kPosition);
                kPosition.vt = VT_I8;
                kPosition.hVal.QuadPart = (LONGLONG)(m_dSeek * UNITS_PER_SECOND);
                pkReader->SetCurrentPosition(GUID_NULL, kPosition);
                if (pkAudio)
                    pkAudio->Stop();
                kSound.clear();
                for (Frame& kFrame : m_kFrames)
                    m_kPool.push_back(std::move(kFrame.m_kPixels));
                m_kFrames.clear();
                dSoundEnd = m_dEnd = m_dSeek;
                bSoundEnd = !pkAudio;
                m_bVideoEnd = false;
                m_dAudioStart = -1.0;
                m_dSeek = -1.0;
                m_kWake.notify_all();
            }

            if (!kSound.empty() &&
                pkAudio->PushAudioData(kSound.data(), (unsigned int)kSound.size()))
            {
                kSound.clear();
            }

            const bool bReadSound = !bSoundEnd && kSound.empty() &&
                (m_bVideoEnd || dSoundEnd < m_dEnd + AUDIO_AHEAD);
            if (!bReadSound && (m_bVideoEnd || m_kFrames.size() >= MAX_FRAMES))
            {
                // The application is stuck: go on without it, or the sound would run out too.
                if (m_dAudioStart >= 0.0 && pkAudio->GetStatus() == NiAudioSource::PLAYING)
                {
                    const double dHeard = m_dAudioStart + pkAudio->GetPlayTime();
                    while (m_kFrames.size() > 1 && m_kFrames[1].m_dTime <= dHeard)
                    {
                        m_kPool.push_back(std::move(m_kFrames.front().m_kPixels));
                        m_kFrames.pop_front();
                    }
                    if (!m_bVideoEnd && m_kFrames.size() < MAX_FRAMES)
                        continue;
                }

                // Woken by Update, or to offer the sound again.
                m_kWake.wait_for(kLock, std::chrono::milliseconds(20));
                continue;
            }

            Frame kFrame;
            if (!bReadSound && !m_kPool.empty())
            {
                kFrame.m_kPixels = std::move(m_kPool.back());
                m_kPool.pop_back();
            }

            kLock.unlock();
            DWORD uiFlags = 0;
            LONGLONG llTime = 0;
            ComPtr<IMFSample> spSample;
            const HRESULT hResult = pkReader->ReadSample(bReadSound ? AUDIO : VIDEO, 0, NULL,
                &uiFlags, &llTime, &spSample);
            const bool bEnd = FAILED(hResult) ||
                (uiFlags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR));
            const double dTime = (double)llTime / UNITS_PER_SECOND;
            if (!bReadSound && (uiFlags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED))
                kDecoder.ReadVideoType();
            if (spSample && !bReadSound)
                kDecoder.CopyPicture(spSample.Get(), kFrame.m_kPixels, m_uiWidth, m_uiHeight);
            if (spSample && bReadSound)
            {
                ComPtr<IMFMediaBuffer> spBuffer;
                BYTE* pucData = NULL;
                DWORD uiLength = 0;
                if (SUCCEEDED(spSample->ConvertToContiguousBuffer(&spBuffer)) &&
                    SUCCEEDED(spBuffer->Lock(&pucData, NULL, &uiLength)))
                {
                    kSound.assign(pucData, pucData + uiLength);
                    spBuffer->Unlock();
                }
            }
            kLock.lock();

            if (bReadSound)
            {
                if (!kSound.empty())
                {
                    if (m_dAudioStart < 0.0)
                        m_dAudioStart = std::max(dTime, 0.0);
                    dSoundEnd = dTime + (double)kSound.size() /
                        (2.0 * kDecoder.m_uiChannels * kDecoder.m_uiSampleRate);
                }
                if (bEnd)
                {
                    bSoundEnd = true;
                    pkAudio->EndAudioData();
                }
            }
            else
            {
                if (spSample)
                {
                    kFrame.m_dTime = dTime;
                    m_dEnd = dTime + kDecoder.m_dFrameTime;
                    m_kFrames.push_back(std::move(kFrame));
                }
                if (bEnd)
                    m_bVideoEnd = true;
            }
        }
    }
    if (bStarted)
        MFShutdown();
    if (bCom)
        CoUninitialize();
}

//--------------------------------------------------------------------------------------------------
void NiVideoPlayer::Play()
{
    if (m_eThreadState != DECODING || m_bPlaying)
        return;
    if (m_bFinished)
        Seek(0.0);

    m_bPlaying = true;
    m_kLastTick = m_kLastAudioMove = Clock::now();
    if (m_spAudio)
        m_spAudio->Play();
}

//--------------------------------------------------------------------------------------------------
void NiVideoPlayer::Pause()
{
    if (!m_bPlaying)
        return;

    GetTime();
    m_bPlaying = false;
    if (m_spAudio)
        m_spAudio->Pause();
}

//--------------------------------------------------------------------------------------------------
void NiVideoPlayer::Stop()
{
    m_bPlaying = false;
    Seek(0.0);
}

//--------------------------------------------------------------------------------------------------
bool NiVideoPlayer::Seek(double dTime)
{
    if (m_eThreadState != DECODING)
        return false;

    dTime = std::max(dTime, 0.0);
    {
        // The thread also empties the source of the sound.
        std::unique_lock kLock(m_kMutex);
        m_dSeek = dTime;
        m_kWake.notify_all();
        m_kWake.wait(kLock, [this] { return m_dSeek < 0.0; });
    }
    m_dClock = dTime;
    m_dLastAudio = -1.0;
    m_bFinished = false;
    m_kLastTick = m_kLastAudioMove = Clock::now();
    if (m_bPlaying && m_spAudio)
        m_spAudio->Play();
    return true;
}

//--------------------------------------------------------------------------------------------------
double NiVideoPlayer::GetTime()
{
    if (!m_bPlaying)
        return m_dClock;

    const Clock::time_point kNow = Clock::now();
    const double dElapsed = std::chrono::duration<double>(kNow - m_kLastTick).count();
    m_kLastTick = kNow;

    if (m_spAudio && m_spAudio->GetStatus() == NiAudioSource::PLAYING)
    {
        double dStart;
        {
            std::lock_guard kLock(m_kMutex);
            dStart = m_dAudioStart;
        }
        const double dAudio = m_spAudio->GetPlayTime();
        if (dAudio != m_dLastAudio)
        {
            m_dLastAudio = dAudio;
            m_kLastAudioMove = kNow;
        }
        if (std::chrono::duration<double>(kNow - m_kLastAudioMove).count() < AUDIO_STALLED)
        {
            // Never back: the latency of the device is an estimate.
            if (dStart >= 0.0)
                m_dClock = std::max(m_dClock, dStart + dAudio);
            return m_dClock;
        }
    }

    m_dClock += dElapsed;
    return m_dClock;
}

//--------------------------------------------------------------------------------------------------
bool NiVideoPlayer::Update()
{
    if (m_eThreadState != DECODING)
        return false;

    const double dTime = GetTime();
    bool bChanged = false, bEnd = false;
    {
        std::lock_guard kLock(m_kMutex);
        // The late pictures are skipped.
        while (!m_kFrames.empty() && m_kFrames.front().m_dTime <= dTime)
        {
            if (!m_kShown.m_kPixels.empty())
                m_kPool.push_back(std::move(m_kShown.m_kPixels));
            m_kShown = std::move(m_kFrames.front());
            m_kFrames.pop_front();
            bChanged = true;
        }
        bEnd = m_bVideoEnd && m_kFrames.empty() && dTime >= m_dEnd;
    }
    if (bChanged)
    {
        m_kWake.notify_all();
        Upload();
    }

    // The sound can be longer than the pictures.
    if (m_bPlaying && bEnd && (!m_spAudio || m_spAudio->GetStatus() != NiAudioSource::PLAYING))
    {
        if (m_bLoop)
        {
            Seek(0.0);
        }
        else
        {
            m_bPlaying = false;
            m_bFinished = true;
        }
    }
    return bChanged;
}

//--------------------------------------------------------------------------------------------------
void NiVideoPlayer::Upload()
{
    if (!m_spTexture)
        return;

    int iPitch = 0;
    unsigned char* pucDest = (unsigned char*)m_spTexture->Lock(iPitch);
    if (!pucDest)
        return;

    // Direct3D 9 gives B, G, R, X; other renderers can give R, G, B, A.
    const NiTexture::RendererData* pkData = m_spTexture->GetRendererData();
    const NiPixelFormat* pkFormat = pkData ? pkData->GetPixelFormat() : NULL;
    const bool bRedFirst = pkFormat && pkFormat->GetMask(NiPixelFormat::COMP_RED) == 0xff;
    const size_t uiRow = size_t(m_uiWidth) * 4;
    const unsigned char* pucSource = m_kShown.m_kPixels.data();
    for (unsigned int y = 0; y < m_uiHeight; y++, pucSource += uiRow, pucDest += iPitch)
    {
        std::memcpy(pucDest, pucSource, uiRow);
        if (bRedFirst)
        {
            for (size_t x = 0; x < uiRow; x += 4)
                std::swap(pucDest[x], pucDest[x + 2]);
        }
    }
    m_spTexture->UnLock();
}

//--------------------------------------------------------------------------------------------------
void NiVideoPlayer::SetGain(float fGain)
{
    m_fGain = fGain;
    if (m_spAudio)
        m_spAudio->SetGain(fGain);
}

//--------------------------------------------------------------------------------------------------
