#pragma once
// Reading and writing .nif and .kf files through NiStream, without the interface.
#include <NiMain.h>
#include <NiStream.h>
#include <map>
#include <string>
#include <vector>

// What the header of a file says, read without creating any object.
struct SNifHeader
{
	std::string m_kText;					// the first line of the file
	unsigned int m_uiVersion = 0;
	bool m_bLittleEndian = true;
	unsigned int m_uiUserVersion = 0;
	std::vector<std::string> m_kStrings;	// from 20.2.0.5
	unsigned int m_uiBlocks = 0;
	std::map<std::string, int> m_kTypes;	// class name -> number of blocks; empty before 5.0.0.1 and in 20.3.2.3 (hashed)
	std::vector<std::string> m_kBlockTypes;	// one per block, empty as above
	std::vector<unsigned int> m_kBlockSizes;	// from 20.2.0.5
	size_t m_uiFirstBlock = 0;				// where the blocks begin, when the sizes are known
	std::string VersionText() const;
};
bool ReadNifHeader(const std::vector<char>& kData, SNifHeader& kHeader);

// NiStream with its loaders and its counters in the open.
class CNifStream : public NiStream
{
public:
	static std::vector<std::string> GetClassNames();
	static NiObject* CreateByName(const char* pcName);

	bool LoadBytes(const std::vector<char>& kData, unsigned int& uiRead);
	// The objects read, in the order SaveBytes would write them.
	std::vector<NiObject*> ListObjects();
	bool SaveBytes(std::vector<char>& kData);

	// The blocks in the order of the file, after SaveBytes.
	struct SBlock
	{
		NiObject* m_pkObject;
		unsigned int m_uiSize;
		std::vector<unsigned int> m_kLinks;	// the blocks it points to, in the order they are written
	};
	std::vector<SBlock> m_kBlocks;

protected:
	bool SaveStream() override;
	void SaveLinkID(const NiObject* pkObject) override;

private:
	bool m_bBlocksDone = false;
};

bool ReadBytes(const std::string& kPath, std::vector<char>& kData);
// Nothing is left of the file when it fails.
bool WriteBytes(const std::string& kPath, const std::vector<char>& kData);
// Puts a file just written in the place of another, which is kept beside with the date in its name. When it fails the old
// file has not moved and the new one is deleted.
bool PutInPlace(const std::string& kNew, const std::string& kPath, std::string& kError, std::string& kBackup);
// The names of the sequences of a .kf, in their order; none when it cannot be read.
std::vector<std::string> ReadSequenceNames(const std::string& kPath);
// Reads every .nif and .kf under a folder, writes it, reads that and writes it again; the report lists what differs.
// Several processes can share the work: this one takes the files of its part.
int CheckFolder(const std::string& kFolder, const std::string& kReport, int iPart = 0, int iParts = 1);
