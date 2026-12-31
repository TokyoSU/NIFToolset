#pragma once
// A block to put elsewhere, with all that is under it: in the same file, in another, or in another window of the editor. It
// travels with its whole file, so that what it points to can be found there.
#include "NifDocument.h"
#include "NifRules.h"
#include <string>
#include <vector>
#include <windows.h>

struct SNifCopy
{
	CBytes m_kFile;
	unsigned int m_uiBlock = 0;
};

// Refused, with the reason, for a block that cannot live without its place.
bool CopyBlock(const CNifDocument& kDocument, int iBlock, SNifCopy& kCopy, std::string& kError);
// Under the block iTarget, or the nearest one above it that can take it. A property takes the place of the one of its type.
// kUndo: the name of the change. Returns the new block, -1 when it is refused.
int PasteBlock(CNifDocument& kDocument, int iTarget, const SNifCopy& kCopy, const std::string& kUndo, std::string& kError);

// The same block under another one, without a copy: what points to it still does. An object stays where it is in the scene.
bool MoveBlock(CNifDocument& kDocument, int iBlock, int iTarget, const std::string& kUndo, std::string& kError);

// The clipboard of Windows.
enum EClip
{
	CLIP_BLOCK,
	CLIP_MATERIAL,		// made by CopyMaterial
};
bool PutInClipboard(HWND hWnd, const SNifCopy& kCopy, EClip eClip = CLIP_BLOCK);
bool IsInClipboard(EClip eClip = CLIP_BLOCK);
bool GetFromClipboard(HWND hWnd, SNifCopy& kCopy, EClip eClip = CLIP_BLOCK);
