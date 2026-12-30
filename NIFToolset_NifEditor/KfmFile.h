#pragma once
// A .kfm as plain data: the model, its sequences with their transitions, and the groups. NiKFMTool reads and writes it.
#include <string>
#include <utility>
#include <vector>

struct SKfmTransition
{
	unsigned int m_uiTo = 0;
	int m_iType = 0;					// NiKFMTool::TransitionType
	float m_fDuration = 0.0f;
	std::vector<std::pair<std::string, std::string>> m_kBlends;
	std::vector<std::pair<unsigned int, float>> m_kChain;
	bool operator==(const SKfmTransition&) const = default;
};

struct SKfmSequence
{
	unsigned int m_uiId = 0;
	std::string m_kFile;				// from the folder of the .kfm
	std::string m_kName;				// of the sequence in the file
	std::vector<SKfmTransition> m_kTransitions;
	bool operator==(const SKfmSequence&) const = default;
};

struct SKfmMember
{
	unsigned int m_uiId = 0;
	int m_iPriority = 0;
	float m_fWeight = 1.0f, m_fEaseIn = 0.0f, m_fEaseOut = 0.0f;
	unsigned int m_uiSynchronize = 0;
	bool m_bAdditive = false;
	bool operator==(const SKfmMember&) const = default;
};

struct SKfmGroup
{
	unsigned int m_uiId = 0;
	std::string m_kName;
	std::vector<SKfmMember> m_kMembers;
	bool operator==(const SKfmGroup&) const = default;
};

struct SKfm
{
	std::string m_kModel;				// from the folder of the .kfm
	std::string m_kRoot;
	int m_iSyncType = 0, m_iOtherType = 0;
	float m_fSyncDuration = 0.0f, m_fOtherDuration = 0.0f;
	std::vector<SKfmSequence> m_kSequences;	// by number
	std::vector<SKfmGroup> m_kGroups;
	bool operator==(const SKfm&) const = default;
};

// The files of the game only give the place of the sequence in its .kf, and the version NIFToolset writes only its name:
// the names are read in the .kf files here. kMissing: what could not be found.
bool LoadKfm(const std::string& kPath, SKfm& kKfm, std::vector<std::string>& kMissing, std::string& kError);
// Refused when a sequence has no name, for the game would not find it. An existing file is kept beside.
bool SaveKfm(const std::string& kPath, const SKfm& kKfm, std::string& kError, std::string& kBackup);
// The file of a sequence or of the model, from the folder of the .kfm.
std::string KfmPath(const std::string& kKfmPath, const std::string& kFile);
const char* KfmTransitionName(int iType);
