#pragma once
// What the .nif and .kf files of a folder contain, to search in all of them: the types of their blocks, their textures and their
// other texts. Only the beginning of each file is read, by several threads, without Gamebryo.
#include <atomic>
#include <string>
#include <thread>
#include <vector>

struct SIndexed
{
	std::string m_kPath;
	std::string m_kName;		// from the folder of the search
	bool m_bRead = false;
	std::vector<std::string> m_kTypes;
	std::vector<std::string> m_kTextures;
	std::vector<std::string> m_kOthers;		// the names of the objects, of the shaders...
};

bool IndexFile(SIndexed& kFile);

class CNifIndex
{
public:
	~CNifIndex() { Stop(); }
	void Start(const std::string& kFolder, bool bUnder);
	void Stop();
	bool IsStarted() const { return m_bStarted; }
	// True from the time all is read.
	bool IsReady();
	const std::vector<SIndexed>& GetFiles() const { return m_kFiles; }	// only once it is ready
	size_t GetFound() const { return m_uiFound; }
	size_t GetDone() const { return m_uiDone; }

private:
	void Work(const std::string& kFolder, bool bUnder);

	std::thread m_kThread;
	std::atomic<bool> m_bStop = false, m_bEnded = false;
	std::atomic<size_t> m_uiFound = 0, m_uiDone = 0;
	std::vector<SIndexed> m_kFiles;
	bool m_bStarted = false;
};
