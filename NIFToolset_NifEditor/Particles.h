#pragma once
// The settings of the particles: an emitter, a force... alone, or all of those of a particle system together.
class CFields;
class NiInterpolator;
class NiObject;

void DrawParticles(CFields& kFields, NiObject* pkObject);
// The value, or the keys, of a curve of numbers or of yes and no. Nothing for the others.
void DrawCurve(CFields& kFields, const char* pcName, NiInterpolator* pkCurve);
