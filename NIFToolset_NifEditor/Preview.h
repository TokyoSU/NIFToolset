#pragma once
// The textures of the file as small images in the windows. They are those of the 3D view, already found and loaded.
class CNifDocument;
class CNifView;
class NiObject;

namespace Preview
{
	// Both must stay until Stop, which goes before the end of the renderer.
	void Start(const CNifDocument* pkDocument, const CNifView* pkView);
	void Stop();
	// A square at the cursor for a texture of the document, larger under the mouse. Nothing when the file was not found.
	void Draw(const NiObject* pkTexture, float fSize);
	// The texture shown now by a map of a NiTexturingProperty, that an animation may change. Without the larger one.
	void DrawMap(const NiObject* pkProperty, unsigned int uiMap, float fSize);
	// The same for the line of a texture, in a tooltip.
	void DrawTooltip(const NiObject* pkTexture);
}
