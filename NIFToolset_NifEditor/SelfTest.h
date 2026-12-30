#pragma once
#include <fstream>
#include <string>

class CEditor;

// Opens a copy of a file, adds to its blocks each class the rules allow, removes it and undoes, and saves: what was not
// touched must come back byte for byte. The report has a line for each failure. Returns their number.
int TestEdits(const std::string& kPath, const std::string& kReport);

// Imports a model to a .nif without its textures, and writes to the report where its nodes and its meshes are at each half
// second of each animation, as read back from the files.
int TestImport(const std::string& kModel, const std::string& kNif, const std::string& kReport);
// Replaces the first mesh of a copy of a .nif, and writes the same report with the animations of a .kfm.
int TestReplace(const std::string& kNif, const std::string& kModel, const std::string& kCopy, const std::string& kKfm, const std::string& kReport);

// Plays a file of commands in the window, a line at a time, without the mouse or the keyboard of the user:
//   click|right|double <x> <y>, drag <x> <y> <x2> <y2>, wheel <steps>, text <words>, key <letter or name>, ctrl <letter>,
//   select <block>, open <file>, wait <frames>, shot <file.png>, quit
class CScript
{
public:
	explicit CScript(const std::string& kPath) : m_kFile(kPath) {}
	// Before each frame. False when the script is over.
	bool Step(CEditor& kEditor);

private:
	std::ifstream m_kFile;
	std::string m_kCommand;
	int m_iFrame = 0;
	float m_af[4] = {};
	std::string m_kText;
};
