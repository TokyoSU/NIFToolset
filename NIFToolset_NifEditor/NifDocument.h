#pragma once
#include "NifFile.h"
#include <NiAVObject.h>
#include <NiDataStream.h>
#include <NiMaterialLibrary.h>
#include <NiRenderObject.h>
#include <deque>
#include <functional>
#include <map>
#include <memory>

// Without the factory of the renderer the meshes get plain memory, and keep the access written in the file. They are
// not given the default material of the renderer either, and keep the name of a shader that is not here.
struct SPlainStreams
{
	NiDataStreamFactory* m_pkFactory = NiDataStream::GetFactory();
	bool m_bMaterial = NiRenderObject::GetStreamingAppliesDefaultMaterial();
	bool m_bNoShader = NiMaterialLibrary::GetCreateReturnsNullIfMissingFlag();
	SPlainStreams()
	{
		NiDataStream::SetFactory(nullptr);
		NiRenderObject::SetStreamingAppliesDefaultMaterial(false);
		NiMaterialLibrary::SetCreateReturnsNullIfMissingFlag(false);
	}
	~SPlainStreams()
	{
		NiDataStream::SetFactory(m_pkFactory);
		NiRenderObject::SetStreamingAppliesDefaultMaterial(m_bMaterial);
		NiMaterialLibrary::SetCreateReturnsNullIfMissingFlag(m_bNoShader);
	}
};

// An open file: its objects, kept with plain data streams that can always be read and written, and its bytes after each
// change. The 3D view reads those bytes, so what is seen is what will be saved.

using CBytes = std::shared_ptr<const std::vector<char>>;

struct SNifBlock
{
	NiObject* m_pkObject = nullptr;
	std::string m_kType;
	std::string m_kName;
	unsigned int m_uiSize = 0;
	int m_iParent = -1;					// the block that shows it in the tree
	std::vector<unsigned int> m_kLinks;
	std::vector<unsigned int> m_kChildren;	// the links whose m_iParent is this block
};

class CNifDocument
{
public:
	bool Open(const std::string& kPath, std::string& kError);
	// From memory: without a path nor a header.
	bool OpenBytes(const CBytes& kFile, std::string& kError);
	void New();
	// An existing file is kept beside, with the date in its name. An unchanged file is copied as it is.
	bool Save(const std::string& kPath, std::string& kError, std::string& kBackup);

	// Changes the objects, then writes them and reads them back. When this fails the document returns to what it was.
	// The changes with the same kMerge one after the other make a single step for Undo.
	bool Change(const std::string& kLabel, const std::function<bool(std::string&)>& pfnChange, std::string& kError,
		const std::string& kMerge = {});
	bool Undo();
	bool Redo();
	const char* UndoLabel() const { return m_kUndo.empty() ? nullptr : m_kUndo.back().m_kLabel.c_str(); }
	const char* RedoLabel() const { return m_kRedo.empty() ? nullptr : m_kRedo.back().m_kLabel.c_str(); }

	bool IsOpen() const { return m_kBytes != nullptr; }
	bool IsDirty() const { return m_kBytes != m_kSavedBytes; }
	const std::string& GetPath() const { return m_kPath; }
	const SNifHeader& GetHeader() const { return m_kHeader; }
	const CBytes& GetBytes() const { return m_kBytes; }
	// Changes with the bytes.
	unsigned int GetRevision() const { return m_uiRevision; }

	const std::vector<SNifBlock>& GetBlocks() const { return m_kBlocks; }
	int FindBlock(const NiObject* pkObject) const;
	std::vector<NiObjectPtr>& GetRoots() { return m_kRoots; }

private:
	struct SStep
	{
		std::string m_kLabel;
		std::string m_kMerge;
		CBytes m_kBytes;
	};

	bool Load(const std::vector<char>& kBytes, std::vector<NiObjectPtr>& kRoots, std::string& kError);
	bool Write(CBytes& kBytes, std::string& kError);
	void Restore(const CBytes& kBytes);
	void Adopt(const CBytes& kBytes);

	std::string m_kPath;
	SNifHeader m_kHeader;				// of the file on the disk
	std::vector<char> m_kOriginal;		// the file on the disk
	std::vector<NiObjectPtr> m_kRoots;
	std::vector<SNifBlock> m_kBlocks;
	std::map<const NiObject*, int> m_kIndices;
	std::vector<CNifStream::SBlock> m_kWritten;
	CBytes m_kBytes;
	CBytes m_kSavedBytes;
	std::deque<SStep> m_kUndo;
	std::deque<SStep> m_kRedo;
	unsigned int m_uiRevision = 0;
};
