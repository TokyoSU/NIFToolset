#pragma once
// The collisions of Gamebryo: their settings, and their shapes as lines over the 3D view.
#include <imgui.h>
class CFields;
class CNifDocument;
class CNifView;
class NiCollisionData;

void DrawCollision(CFields& kFields, NiCollisionData* pkCollision);
// bAll: those of the whole file, otherwise only the one of the chosen block. In the clip rectangle of the view.
void DrawCollisionLines(ImDrawList* pkList, const CNifDocument& kDocument, const CNifView& kView, bool bAll, int iSelected);
