#pragma once
#ifndef NIAUDIOFILE_H
#define NIAUDIOFILE_H

#include "NiAudioLibType.h"

// Decodes a sound file (wav, ogg, mp3, flac, opus...) to 16 bits PCM with libsndfile.
class NIAUDIO_ENTRY NiAudioFile
{
public:
    NiAudioFile() = default;
    ~NiAudioFile() { Close(); }
    NiAudioFile(const NiAudioFile&) = delete;
    NiAudioFile& operator=(const NiAudioFile&) = delete;

    // bMono mixes the channels into one: OpenAL places only mono sounds in 3D.
    bool Open(const char* pcFilename, bool bMono);
    void Close();
    bool IsOpen() const { return m_pvFile != nullptr; }

    // Returns the sample frames read, 0 at the end of the file.
    unsigned int Read(short* psFrames, unsigned int uiFrames);
    bool Seek(unsigned int uiFrame);

    unsigned int GetChannels() const { return m_uiOutChannels; }
    unsigned int GetSampleRate() const { return m_uiSampleRate; }
    unsigned int GetFrameCount() const { return m_uiFrames; }

private:
    void* m_pvFile = nullptr;
    unsigned int m_uiChannels = 0;
    unsigned int m_uiOutChannels = 0;
    unsigned int m_uiSampleRate = 0;
    unsigned int m_uiFrames = 0;
};

#endif
