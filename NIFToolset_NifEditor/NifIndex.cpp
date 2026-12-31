#include "NifIndex.h"
#include "NifFile.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>

namespace
{
	namespace fs = std::filesystem;

	constexpr size_t FIRST_BYTES = 64 << 10;

	bool HasExtension(const std::string& kText, std::initializer_list<const char*> kExtensions)
	{
		for (const char* pc : kExtensions)
			if (const size_t uiLength = strlen(pc); kText.size() > uiLength && !_stricmp(kText.c_str() + kText.size() - uiLength, pc))
				return true;
		return false;
	}

	bool ReadStart(const std::string& kPath, std::vector<char>& kData, size_t uiMost, bool& bAll)
	{
		std::ifstream kFile(kPath, std::ios::binary | std::ios::ate);
		if (!kFile)
			return false;
		const size_t uiSize = (size_t)kFile.tellg();
		bAll = uiSize <= uiMost;
		kData.resize((std::min)(uiSize, uiMost));
		kFile.seekg(0);
		return (bool)kFile.read(kData.data(), kData.size());
	}

	// Before 20.2.0.5 the texts are in the blocks, each behind its length.
	void FindTexts(const std::vector<char>& kData, std::set<std::string>& kTexts)
	{
		for (size_t i = 0; i + 4 < kData.size();)
		{
			unsigned int uiLength = 0;
			memcpy(&uiLength, &kData[i], sizeof(uiLength));
			bool bText = uiLength > 2 && uiLength < 260 && uiLength <= kData.size() - i - 4;
			for (size_t ui = 0; bText && ui < uiLength; ++ui)
				bText = (unsigned char)kData[i + 4 + ui] >= ' ';
			if (bText)
				kTexts.emplace(&kData[i + 4], uiLength);
			i += bText ? 4 + uiLength : 1;
		}
	}
}

bool IndexFile(SIndexed& kFile)
{
	std::vector<char> kData;
	bool bAll = false;
	SNifHeader kHeader;
	if (!ReadStart(kFile.m_kPath, kData, FIRST_BYTES, bAll))
		return false;
	bool bRead = ReadNifHeader(kData, kHeader);
	const bool bTable = kHeader.m_uiVersion >= NiStream::GetVersion(20, 2, 0, 5) && kHeader.m_uiVersion != NiStream::GetVersion(20, 3, 2, 3);
	if (!bAll && (!bRead || !bTable))
	{
		kHeader = {};
		if (!ReadStart(kFile.m_kPath, kData, SIZE_MAX, bAll))
			return false;
		bRead = ReadNifHeader(kData, kHeader);
	}
	if (!bRead)
		return false;
	std::set<std::string> kTexts(kHeader.m_kStrings.begin(), kHeader.m_kStrings.end());
	if (!bTable)
		FindTexts(kData, kTexts);
	for (const auto& [kType, iCount] : kHeader.m_kTypes)
	{
		kFile.m_kTypes.push_back(kType);
		if (!bTable)
			kTexts.erase(kType);		// found in the header
	}
	for (const std::string& kText : kTexts)
		if (!kText.empty())
			(HasExtension(kText, {".dds", ".tga", ".bmp", ".png", ".jpg", ".sgi", ".hdr", ".nif"}) ? kFile.m_kTextures : kFile.m_kOthers).push_back(kText);
	return true;
}

void CNifIndex::Start(const std::string& kFolder, bool bUnder)
{
	Stop();
	m_kFiles.clear();
	m_uiFound = m_uiDone = 0;
	m_bStop = m_bEnded = false;
	m_bStarted = true;
	m_kThread = std::thread([=, this] { Work(kFolder, bUnder); });
}

void CNifIndex::Stop()
{
	m_bStop = true;
	if (m_kThread.joinable())
		m_kThread.join();
	m_bStarted = false;
}

bool CNifIndex::IsReady()
{
	if (m_bEnded && m_kThread.joinable())
		m_kThread.join();
	return m_bStarted && m_bEnded;
}

void CNifIndex::Work(const std::string& kFolder, bool bUnder)
{
	const auto Take = [&](const fs::directory_entry& kEntry)
	{
		// The names that the functions of Gamebryo cannot open are left out.
		try
		{
			std::error_code kCode;
			SIndexed kFile;
			kFile.m_kPath = kEntry.path().string();
			if (!HasExtension(kFile.m_kPath, {".nif", ".kf"}) || !kEntry.is_regular_file(kCode))
				return;
			kFile.m_kName = kEntry.path().lexically_relative(kFolder).string();
			m_kFiles.push_back(std::move(kFile));
			++m_uiFound;
		}
		catch (const std::exception&)
		{
		}
	};
	std::error_code kCode;
	if (bUnder)
		for (fs::recursive_directory_iterator it(kFolder, fs::directory_options::skip_permission_denied, kCode);
			!kCode && !m_bStop && it != fs::recursive_directory_iterator(); it.increment(kCode))
			Take(*it);
	else
		for (fs::directory_iterator it(kFolder, kCode); !kCode && !m_bStop && it != fs::directory_iterator(); it.increment(kCode))
			Take(*it);
	std::sort(m_kFiles.begin(), m_kFiles.end(), [](const SIndexed& kA, const SIndexed& kB) { return _stricmp(kA.m_kName.c_str(), kB.m_kName.c_str()) < 0; });

	std::atomic<size_t> uiNext = 0;
	const auto Read = [&]
	{
		for (size_t ui = uiNext++; ui < m_kFiles.size() && !m_bStop; ui = uiNext++)
		{
			try
			{
				m_kFiles[ui].m_bRead = IndexFile(m_kFiles[ui]);
			}
			catch (const std::exception&)	// a broken file may ask for any size
			{
			}
			++m_uiDone;
		}
	};
	std::vector<std::thread> kOthers;
	for (int i = 0; i < 3; ++i)
		kOthers.emplace_back(Read);
	Read();
	for (std::thread& kThread : kOthers)
		kThread.join();
	m_bEnded = true;
}
