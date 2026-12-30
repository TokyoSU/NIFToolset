#pragma once
#ifndef NIOPENALAUDIOLISTENER_H
#define NIOPENALAUDIOLISTENER_H

#include "NiAudioListener.h"

// The direction and up vectors are in the space of the listener, turned by its world rotation.
class NIAUDIO_ENTRY NiOpenALAudioListener : public NiAudioListener
{
public:
    virtual void Startup() override;
    virtual void SetDirectionVector(const NiPoint3& kDir) override;
    virtual void SetUpVector(const NiPoint3& kUp) override;
    virtual void Update() override;
    virtual void UpdateAudioData() override;
    virtual NiPoint3 GetPosition() override;
    virtual NiPoint3 GetVelocity() override;
    virtual void GetOrientation(NiPoint3& kDir, NiPoint3& kUp) override;
};

#endif
