// Precompiled Header
#include "NiAudioPCH.h"

#include "NiAudioFile.h"
#include <sndfile.h>
#include <algorithm>
#include <climits>
#include <cmath>

//--------------------------------------------------------------------------------------------------
bool NiAudioFile::Open(const char* pcFilename, bool bMono)
{
    Close();
    SF_INFO kInfo = {};
    SNDFILE* pkFile = sf_open(pcFilename, SFM_READ, &kInfo);
    if (!pkFile)
        return false;

    m_pvFile = pkFile;
    m_uiChannels = (unsigned int)kInfo.channels;
    m_uiOutChannels = bMono ? 1 : m_uiChannels;
    m_uiSampleRate = (unsigned int)kInfo.samplerate;
    m_uiFrames = (unsigned int)std::clamp<sf_count_t>(kInfo.frames, 0, UINT_MAX);
    return true;
}

//--------------------------------------------------------------------------------------------------
void NiAudioFile::Close()
{
    if (m_pvFile)
        sf_close((SNDFILE*)m_pvFile);
    m_pvFile = nullptr;
}

//--------------------------------------------------------------------------------------------------
unsigned int NiAudioFile::Read(short* psFrames, unsigned int uiFrames)
{
    if (!m_pvFile)
        return 0;

    // Read as float: libsndfile scales every format to [-1, 1] that way, and only that way.
    float afBlock[4096];
    const unsigned int uiBlock = 4096 / m_uiChannels;
    const unsigned int uiMix = m_uiChannels / m_uiOutChannels;
    unsigned int uiDone = 0;
    while (uiDone < uiFrames)
    {
        const sf_count_t iRead = sf_readf_float((SNDFILE*)m_pvFile, afBlock,
            std::min(uiBlock, uiFrames - uiDone));
        if (iRead <= 0)
            break;

        const unsigned int uiSamples = (unsigned int)iRead * m_uiOutChannels;
        const float* pfIn = afBlock;
        for (unsigned int i = 0; i < uiSamples; i++)
        {
            float fSample = 0.0f;
            for (unsigned int j = 0; j < uiMix; j++)
                fSample += *pfIn++;
            fSample *= 32768.0f / (float)uiMix;
            *psFrames++ = (short)std::lrintf(std::clamp(fSample, -32768.0f, 32767.0f));
        }
        uiDone += (unsigned int)iRead;
    }
    return uiDone;
}

//--------------------------------------------------------------------------------------------------
bool NiAudioFile::Seek(unsigned int uiFrame)
{
    return m_pvFile && sf_seek((SNDFILE*)m_pvFile, uiFrame, SEEK_SET) >= 0;
}

//--------------------------------------------------------------------------------------------------
