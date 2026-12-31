#pragma once
// The widgets that change a value, and the names of the choices of Gamebryo.
#include "Lang.h"
#include "NifProperties.h"
#include <NiColor.h>
#include <NiFixedString.h>
#include <imgui.h>
#include <imgui_stdlib.h>
#include <optional>
#include <string>

inline const char* const ALPHA_MODES[] = {"Un", "Zéro", "Couleur source", "1 - couleur source", "Couleur dessous", "1 - couleur dessous",
	"Alpha source", "1 - alpha source", "Alpha dessous", "1 - alpha dessous", "Alpha source saturé"};
inline const char* const TESTS[] = {"Toujours", "Plus petit", "Égal", "Plus petit ou égal", "Plus grand", "Différent",
	"Plus grand ou égal", "Jamais"};
inline const char* const STENCIL_TESTS[] = {"Jamais", "Plus petit", "Égal", "Plus petit ou égal", "Plus grand", "Différent",
	"Plus grand ou égal", "Toujours"};
inline const char* const STENCIL_ACTIONS[] = {"Garder", "Zéro", "Remplacer", "Incrémenter", "Décrémenter", "Inverser"};
inline const char* const DRAW_MODES[] = {"Face avant (ou les deux)", "Face avant", "Face arrière", "Les deux faces"};
inline const char* const VERTEX_SOURCES[] = {"Ignorées", "Émission", "Ambiante et diffuse"};
inline const char* const LIGHTING_MODES[] = {"Émission seule", "Émission, ambiante et diffuse"};
inline const char* const FOG_MODES[] = {"Selon Z", "Selon la distance", "Alpha des sommets"};
inline const char* const APPLY_MODES[] = {"Remplacer", "Décalque", "Moduler"};
inline const char* const CLAMP_MODES[] = {"Bord / bord", "Bord / répété", "Répété / bord", "Répété / répété"};
inline const char* const FILTER_MODES[] = {"Aucun", "Bilinéaire", "Trilinéaire", "Aucun, mip proche", "Aucun, mip lissé",
	"Bilinéaire, mip proche", "Anisotrope"};
inline const char* const CYCLE_MODES[] = {"Boucle", "Aller-retour", "Une fois"};

// Draws the widgets of one object; what the user does with them becomes the change to make once all is drawn.
class CFields
{
public:
	CFields(std::optional<SPropertyChange>& kChange, const void* pkObject) : m_kChange(kChange), m_pkObject(pkObject) {}

	template <class T, class SETTER>
	void Done(bool bEdited, const char* pcLabel, const T& kValue, SETTER pfnSet)
	{
		// One step for Undo while the same widget is held.
		static unsigned int s_uiHold = 0;
		if (ImGui::IsItemActivated())
			++s_uiHold;
		if (bEdited)
			m_kChange = SPropertyChange{pcLabel, std::string(pcLabel) + std::to_string((size_t)m_pkObject) + "/" + std::to_string(s_uiHold),
				[kValue, pfnSet] { pfnSet(kValue); }};
	}
	template <class SETTER>
	void Bool(const char* pcLabel, bool bValue, SETTER pfnSet)
	{
		const bool bEdited = ImGui::Checkbox(pcLabel, &bValue);
		Done(bEdited, pcLabel, bValue, pfnSet);
	}
	// Without limits, AlwaysClamp would hold the value where it is.
	template <class SETTER>
	void Float(const char* pcLabel, float fValue, SETTER pfnSet, float fSpeed = 0.01f, float fMin = 0.0f, float fMax = 0.0f)
	{
		const bool bEdited = ImGui::DragFloat(pcLabel, &fValue, fSpeed, fMin, fMax, "%.4f", fMin < fMax ? ImGuiSliderFlags_AlwaysClamp : 0);
		Done(bEdited, pcLabel, fValue, pfnSet);
	}
	template <class SETTER>
	void Int(const char* pcLabel, int iValue, SETTER pfnSet, int iMin = 0, int iMax = 0)
	{
		const bool bEdited = ImGui::DragInt(pcLabel, &iValue, 0.2f, iMin, iMax, "%d", iMin < iMax ? ImGuiSliderFlags_AlwaysClamp : 0);
		Done(bEdited, pcLabel, iValue, pfnSet);
	}
	// Bits: written in hexadecimal.
	template <class SETTER>
	void Bits(const char* pcLabel, unsigned int uiValue, SETTER pfnSet)
	{
		ImGui::InputScalar(pcLabel, ImGuiDataType_U32, &uiValue, nullptr, nullptr, "%08X", ImGuiInputTextFlags_CharsHexadecimal);
		const bool bEdited = ImGui::IsItemDeactivatedAfterEdit();
		Done(bEdited, pcLabel, uiValue, pfnSet);
	}
	template <class SETTER>
	void Color(const char* pcLabel, const NiColor& kValue, SETTER pfnSet)
	{
		float afColor[] = {kValue.r, kValue.g, kValue.b};
		const bool bEdited = ImGui::ColorEdit3(pcLabel, afColor, ImGuiColorEditFlags_Float);
		Done(bEdited, pcLabel, NiColor(afColor[0], afColor[1], afColor[2]), pfnSet);
	}
	template <class SETTER>
	void Text(const char* pcLabel, const NiFixedString& kValue, SETTER pfnSet)
	{
		std::string kText = kValue.Exists() ? (const char*)kValue : "";
		// Written when the user leaves the field, not at each letter.
		ImGui::InputText(pcLabel, &kText);
		const bool bEdited = ImGui::IsItemDeactivatedAfterEdit();
		Done(bEdited, pcLabel, kText, pfnSet);
	}
	template <size_t N, class SETTER>
	void Choice(const char* pcLabel, int iValue, const char* const (&apcNames)[N], SETTER pfnSet)
	{
		const char* apcShown[N];
		for (size_t ui = 0; ui < N; ++ui)
			apcShown[ui] = Tr(apcNames[ui]);
		const bool bEdited = ImGui::Combo(pcLabel, &iValue, apcShown, (int)N);
		Done(bEdited, pcLabel, iValue, pfnSet);
	}

private:
	std::optional<SPropertyChange>& m_kChange;
	const void* m_pkObject;
};
