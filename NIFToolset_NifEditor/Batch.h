#pragma once
// The same change to many files, without opening them in the editor.
#include "NifDocument.h"
#include "NifRules.h"
#include <filesystem>
#include <string>
#include <vector>

enum EBatch
{
	BATCH_TEXTURE,		// another file for a texture
	BATCH_ADD,			// a property to each mesh
	BATCH_REMOVE,		// the blocks of a type
};

struct SBatch
{
	EBatch m_eWork = BATCH_TEXTURE;
	std::string m_kFrom, m_kTo;		// a name without folder stands for the texture in any folder
	std::string m_kClass;
	CBytes m_kClip;					// the settings of the property to add, from CopyMaterial; or those of a new one
	bool m_bReplace = false;		// the meshes that have one already get it too
};
// The slots that BATCH_REMOVE empties.
constexpr ESlot BATCH_SLOTS[] = {SLOT_PROPERTY, SLOT_EXTRA_DATA, SLOT_CONTROLLER, SLOT_COLLISION};

// The number of changes made to the document, or -1. iKept: what was left because a sequence of the file plays it.
int ApplyBatch(CNifDocument& kDocument, const SBatch& kBatch, int& iKept, std::string& kError);

struct SBatchFile
{
	std::string m_kPath;
	std::string m_kName;
	int m_iChanges = 0;				// -1: failed
	int m_iKept = 0;
	std::string m_kText;			// why it failed or was left
	std::string m_kBackup;
	std::filesystem::file_time_type m_kWritten;
};

// Some files at each frame.
class CBatchRun
{
public:
	// bWrite: without it, the files are read and changed in memory only. kSkip: the file open with changes.
	void Start(const SBatch& kBatch, std::vector<SBatchFile> kFiles, bool bWrite, const std::string& kSkip);
	void Stop() { m_kFiles.resize(m_uiNext); }
	// Works for a few hundredths of a second. True when it has just ended.
	bool Step();
	bool IsRunning() const { return m_uiNext < m_kFiles.size(); }
	bool HasWritten() const { return m_bWrite; }
	size_t GetDone() const { return m_uiNext; }
	const std::vector<SBatchFile>& GetFiles() const { return m_kFiles; }
	// Files changed, changes, files that failed.
	int m_iFiles = 0, m_iChanges = 0, m_iFailed = 0, m_iKept = 0;

	// The files as they were before the last batch written, except those saved since. Returns how many came back.
	int Restore(int& iFailed);
	const std::vector<SBatchFile>& GetWritten() const { return m_kWritten; }

private:
	void Do(SBatchFile& kFile);

	SBatch m_kBatch;
	std::vector<SBatchFile> m_kFiles;
	std::vector<SBatchFile> m_kWritten;
	std::string m_kSkip;
	size_t m_uiNext = 0;
	bool m_bWrite = false;
};
