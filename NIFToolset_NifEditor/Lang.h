#pragma once
// The language of the editor, as in the DatabaseEditor: the texts are written in French in the code, and Tr gives them in the
// chosen language, or as they are when they have no translation. Not for what is compared or saved in the files.
#include <string>

enum ELanguage
{
	LANGUAGE_FRENCH,
	LANGUAGE_ENGLISH,
};

ELanguage Language();
void SetLanguage(ELanguage eLanguage);
// The one kept beside the program, or the one of Windows the first time.
void LoadLanguage(const std::string& kFile);
bool SaveLanguage(const std::string& kFile);

// The text stays valid until the end of the program.
const char* Tr(const char* pcFrench);
// The name of a window: it keeps its place in all the languages.
std::string Title(const char* pcFrench);
