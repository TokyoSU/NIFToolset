#pragma once
// What the editor keeps from one time to the next, in a small file beside it: a line for each value, "name=value".
#include <string>
#include <vector>

class CSettings
{
public:
	// Without a file: the language of Windows, and nothing else.
	void Load(const std::string& kFile);
	// Says it in a notification when the file cannot be written.
	void Save() const;

	// The last ones first, 12 at most.
	const std::vector<std::string>& GetRecent() const { return m_kRecent; }
	void AddRecent(const std::string& kPath);
	void RemoveRecent(const std::string& kPath);
	// The places of the windows, beside its own file.
	std::string GetLayoutFile() const { return m_kFile.substr(0, m_kFile.rfind('.')) + "-8.ini"; }
	std::string m_kFolder;		// shown in the list of the models

private:
	std::string m_kFile;
	std::vector<std::string> m_kRecent;
};
