#include "NifView.h"
#include "Shaders.h"
#include "Guard.h"
#include <NiAmbientLight.h>
#include <NiCommonSemantics.h>
#include <NiControllerManager.h>
#include <NiSequenceData.h>
#include <NiDataStreamFactory.h>
#include <NiDirectionalLight.h>
#include <NiDrawSceneUtility.h>
#include <NiMesh.h>
#include <NiPick.h>
#include <NiSourceTexture.h>
#include <NiTimeController.h>
#include <NiVertexColorProperty.h>
#include <NiWireframeProperty.h>
#include <NiZBufferProperty.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>

bool CNifView::Create(HWND hWnd, unsigned int uiWidth, unsigned int uiHeight, std::string& kError)
{
	m_uiWidth = uiWidth;
	m_uiHeight = uiHeight;
	// Four samples a pixel, or one where the card refuses.
	for (const unsigned int uiMode : {(unsigned int)NiDX9Renderer::FBMODE_MULTISAMPLES_4, (unsigned int)NiDX9Renderer::FBMODE_DEFAULT})
	{
		m_spRenderer = NiDX9Renderer::Create(uiWidth, uiHeight, NiDX9Renderer::USE_NOFLAGS, hWnd, hWnd, D3DADAPTER_DEFAULT,
			NiDX9Renderer::DEVDESC_PURE, NiDX9Renderer::FBFMT_UNKNOWN, NiDX9Renderer::DSFMT_UNKNOWN,
			NiDX9Renderer::PRESENT_INTERVAL_ONE, NiDX9Renderer::SWAPEFFECT_DEFAULT, uiMode);
		if (m_spRenderer)
			break;
	}
	if (!m_spRenderer)
	{
		const char* pcError = NiRenderer::GetLastErrorString();
		kError = pcError ? pcError : "Direct3D 9";
		return false;
	}
	// The picking reads the vertices back. This scene is never saved, so its access may differ from the file.
	if (NiDataStreamFactory* pkFactory = NiDataStream::GetFactory())
		pkFactory->SetCallback(NiDataStreamFactory::ForceCPUReadAccessCallback);
	NiMesh::SetUsePreloading(false);			// the renderer would take the plain streams of the document for its own
	NiSourceTexture::SetUsePreloading(false);	// their files are looked for after the reading
	m_spCamera = NiNew NiCamera;
	m_pkCuller = NiNew NiMeshCullingProcess(&m_kVisible, nullptr);
	return true;
}

void CNifView::Shutdown()
{
	m_kObjects.clear();
	m_spScene = nullptr;
	m_spGrid = nullptr;
	m_spCamera = nullptr;
	NiDelete m_pkCuller;
	m_pkCuller = nullptr;
	m_kVisible.RemoveAll();
	m_spRenderer = nullptr;
}

void CNifView::Resize(unsigned int uiWidth, unsigned int uiHeight)
{
	if (!m_spRenderer || !uiWidth || !uiHeight || (uiWidth == m_uiWidth && uiHeight == m_uiHeight))
		return;
	m_uiWidth = uiWidth;
	m_uiHeight = uiHeight;
	m_spRenderer->Recreate(uiWidth, uiHeight);
}

void CNifView::Sync(const CNifDocument& kDocument, bool bNewFile)
{
	if (!bNewFile && !m_bStale && m_uiRevision == kDocument.GetRevision())
		return;
	m_uiRevision = kDocument.GetRevision();
	m_bStale = false;
	if (bNewFile)
	{
		m_kAnimation = nullptr;
		m_kModel = nullptr;
		m_kModelPath.clear();
	}
	m_kError.clear();
	if (!Guard([&] { ReadScene(kDocument); }, m_kError))
	{
		m_kObjects.clear();
		m_spScene = nullptr;
	}
	if (bNewFile)
	{
		m_fTime = 0.0f;
		m_iFramesToFocus = 3;	// a skinned mesh knows its bound once it has been drawn
	}
}

void CNifView::ReadScene(const CNifDocument& kDocument)
{
	m_kObjects.clear();
	m_kMissing.clear();
	m_spScene = nullptr;
	m_fEndTime = 0.0f;
	if (!kDocument.IsOpen())
		return;
	// A .kf has nothing to show: its model takes its place.
	const bool bModel = m_kModel != nullptr;
	CNifStream kStream;
	unsigned int uiRead = 0;
	if (!kStream.LoadBytes(bModel ? *m_kModel : *kDocument.GetBytes(), uiRead))
	{
		m_kError = kStream.GetLastErrorMessage();
		return;
	}
	for (NiObject* pkObject : kStream.ListObjects())
		m_kObjects.push_back(pkObject);
	FindTextures(bModel ? m_kModelPath : kDocument.GetPath());
	const std::vector<NiObjectPtr> kObjects = m_kObjects;
	if (bModel)
		m_kObjects.clear();		// they are not the blocks of the document

	m_spScene = NiNew NiNode;
	NiAmbientLight* pkAmbient = NiNew NiAmbientLight;
	pkAmbient->SetAmbientColor(m_bLight ? NiColor(0.5f, 0.5f, 0.5f) : NiColor::WHITE);
	m_spScene->AttachChild(pkAmbient);
	m_spScene->AttachEffect(pkAmbient);
	NiDirectionalLight* pkSun = NiNew NiDirectionalLight;
	pkSun->SetAmbientColor(NiColor::BLACK);		// white in a new light: there would be no shade
	pkSun->SetDiffuseColor(m_bLight ? NiColor(0.6f, 0.6f, 0.58f) : NiColor::BLACK);
	pkSun->SetSpecularColor(m_bLight ? NiColor(0.4f, 0.4f, 0.4f) : NiColor::BLACK);
	pkSun->SetRotate(NiMatrix3(NiPoint3(-0.45f, -0.55f, -0.70f), NiPoint3(-0.44f, -0.54f, 0.71f), NiPoint3(-0.77f, 0.63f, 0.0f)));
	m_spScene->AttachChild(pkSun);
	m_spScene->AttachEffect(pkSun);
	for (unsigned int ui = 0; ui < kStream.GetObjectCount(); ++ui)
		if (NiAVObject* pkRoot = NiDynamicCast(NiAVObject, kStream.GetObjectAt(ui)))
			m_spScene->AttachChild(pkRoot);
	Prepare(m_spScene);
	NiTimeController::StartAnimations(m_spScene, 0.0f);
	for (NiObject* pkObject : kObjects)
		if (NiTimeController* pkController = NiDynamicCast(NiTimeController, pkObject))
			if (pkController->GetEndKeyTime() < 1.0e6f)
				m_fEndTime = (std::max)(m_fEndTime, pkController->GetEndKeyTime());
	for (unsigned int ui = 0; m_kAnimation && ui < kStream.GetObjectCount(); ++ui)
		if (NiAVObject* pkRoot = NiDynamicCast(NiAVObject, kStream.GetObjectAt(ui)))
		{
			StartSequence(pkRoot);
			break;
		}
	for (NiObject* pkObject : kObjects)
		if (NiRenderObject* pkDrawn = NiDynamicCast(NiRenderObject, pkObject))
			ReplaceMissingShader(pkDrawn);
	m_spScene->UpdateProperties();
	m_spScene->UpdateEffects();
	m_spScene->Update(m_fTime);
}

void CNifView::StartSequence(NiAVObject* pkRoot)
{
	CNifStream kStream;
	unsigned int uiRead = 0;
	if (!kStream.LoadBytes(*m_kAnimation, uiRead))
	{
		m_kError = kStream.GetLastErrorMessage();
		return;
	}
	int iSequence = 0;
	for (unsigned int ui = 0; ui < kStream.GetObjectCount(); ++ui)
	{
		NiSequenceData* pkSequence = NiDynamicCast(NiSequenceData, kStream.GetObjectAt(ui));
		if (!pkSequence || iSequence++ != m_iSequence)
			continue;
		NiControllerManager* pkManager = NiNew NiControllerManager(pkRoot);	// held by its target
		pkManager->AddSequenceData(pkSequence);
		pkManager->ActivateSequence(pkSequence);
		m_fEndTime = pkSequence->GetDurationDivFreq();
		return;
	}
}

void CNifView::Play(const CBytes& kKf, int iSequence)
{
	m_kAnimation = kKf;
	m_iSequence = iSequence;
	m_fTime = 0.0f;
	m_bPlaying = true;
	m_bStale = true;
}

void CNifView::Stop()
{
	m_kAnimation = nullptr;
	m_fTime = 0.0f;
	m_bStale = true;
}

bool CNifView::SetModel(const std::string& kPath)
{
	std::vector<char> kData;
	if (!ReadBytes(kPath, kData))
		return false;
	m_kModel = std::make_shared<const std::vector<char>>(std::move(kData));
	m_kModelPath = kPath;
	m_bStale = true;
	m_iFramesToFocus = 3;
	return true;
}

// What the options of the view change on its copy.
void CNifView::Prepare(NiAVObject* pkObject)
{
	if (m_bHidden)
		pkObject->SetAppCulled(false);
	if (m_bWireframe && NiIsKindOf(NiRenderObject, pkObject))
	{
		pkObject->RemoveProperty(NiProperty::WIREFRAME);
		NiWireframeProperty* pkWireframe = NiNew NiWireframeProperty;
		pkWireframe->SetWireframe(true);
		pkObject->AttachProperty(pkWireframe);
	}
	if (NiNode* pkNode = NiDynamicCast(NiNode, pkObject))
		for (unsigned int ui = 0; ui < pkNode->GetArrayCount(); ++ui)
			if (NiAVObject* pkChild = pkNode->GetAt(ui))
				Prepare(pkChild);
}

// The files of the game say "name.tga" and have a name.dds in a texture folder beside the one of the models.
void CNifView::FindTextures(const std::string& kPath)
{
	namespace fs = std::filesystem;
	std::error_code kCode;
	std::vector<fs::path> kFolders;
	fs::path kFolder = fs::path(kPath).parent_path();
	for (int i = 0; i < 4 && !kFolder.empty(); ++i)
	{
		kFolders.push_back(kFolder);
		kFolders.push_back(kFolder / "texture");
		kFolders.push_back(kFolder / "textures");
		if (kFolder == kFolder.root_path())
			break;
		kFolder = kFolder.parent_path();
	}
	for (const std::string& kMore : m_kTextureFolders)
		kFolders.push_back(kMore);

	std::set<std::string> kMissing;
	for (NiObject* pkObject : m_kObjects)
	{
		NiSourceTexture* pkTexture = NiDynamicCast(NiSourceTexture, pkObject);
		if (!pkTexture || !pkTexture->GetFilename().Exists() || pkTexture->GetSourcePixelData())
			continue;
		const fs::path kName = (const char*)pkTexture->GetFilename();
		fs::path kFound;
		auto pfnTry = [&](const fs::path& kBase)
		{
			for (const char* pcExtension : {"", ".dds", ".tga", ".bmp", ".sgi"})
			{
				fs::path kTry = kBase;
				if (*pcExtension)
					kTry.replace_extension(pcExtension);
				if (fs::is_regular_file(kTry, kCode))
				{
					kFound = kTry;
					return true;
				}
			}
			return false;
		};
		if (!kName.is_absolute() || !pfnTry(kName))
			for (const fs::path& kIn : kFolders)
				if ((!kName.is_absolute() && pfnTry(kIn / kName)) || pfnTry(kIn / kName.filename()))
					break;
		if (kFound.empty())
			kMissing.insert(kName.string());
		else
			pkTexture->SetFilename(kFound.string().c_str());
	}
	m_kMissing.assign(kMissing.begin(), kMissing.end());
}

void CNifView::Advance(float fSeconds)
{
	if (!m_spScene)
		return;
	if (m_bPlaying)
		m_fTime += fSeconds;
	if (m_bPlaying && m_fEndTime > 0.0f && m_fTime >= m_fEndTime)
	{
		// The animations of a model repeat by themselves, each with its own length.
		if (!m_bLoop)
		{
			m_fTime = m_fEndTime;
			m_bPlaying = false;
		}
		else if (m_kAnimation)
			m_fTime = std::fmod(m_fTime, m_fEndTime);
	}
	if (!Guard([&] { m_spScene->Update(m_fTime); }, m_kError))
		m_spScene = nullptr;
}

void CNifView::SetView(EView eView)
{
	m_eView = eView;
	if (eView == VIEW_FREE)
	{
		m_fHeading = 0.7f;
		m_fPitch = 0.35f;
		return;
	}
	// The models of the game look towards -Y.
	m_fHeading = eView == VIEW_SIDE ? 0.0f : -NI_HALF_PI;
	m_fPitch = eView == VIEW_TOP ? NI_HALF_PI : 0.0f;
}

void CNifView::PlaceCamera()
{
	const float fWidth = (std::max)(1.0f, m_kArea.z - m_kArea.x), fHeight = (std::max)(1.0f, m_kArea.w - m_kArea.y);
	const float fTop = std::tan(0.4f);
	const float fRight = fTop * fWidth / fHeight;
	const float fFar = m_fDistance * 50.0f + 1000.0f;
	m_spCamera->SetMinNearPlaneDist(0.001f);
	m_spCamera->SetMaxFarNearRatio(1.0e6f);
	// Without perspective the sides are in units of the scene: the same size at the center in both.
	const float fSize = m_eView == VIEW_FREE ? 1.0f : m_fDistance;
	m_spCamera->SetViewFrustum(NiFrustum(-fRight * fSize, fRight * fSize, fTop * fSize, -fTop * fSize,
		(std::max)(m_fDistance * 0.01f, fFar * 2.0e-5f), fFar, m_eView != VIEW_FREE));
	m_spCamera->SetViewPort(NiRect<float>(m_kArea.x / m_uiWidth, m_kArea.z / m_uiWidth,
		1.0f - m_kArea.y / m_uiHeight, 1.0f - m_kArea.w / m_uiHeight));
	// Gamebryo has Z up; the columns of a camera are its direction, its up and its right.
	const NiPoint3 kDirection(-std::cos(m_fPitch) * std::cos(m_fHeading), -std::cos(m_fPitch) * std::sin(m_fHeading), -std::sin(m_fPitch));
	const NiPoint3 kRight(-std::sin(m_fHeading), std::cos(m_fHeading), 0.0f);
	const NiPoint3 kUp = kRight.Cross(kDirection);
	m_spCamera->SetRotate(NiMatrix3(kDirection, kUp, kRight));
	m_spCamera->SetTranslate(m_kCenter - kDirection * m_fDistance);
	m_spCamera->Update(0.0f);
}

// Lines in the scene, for the model to hide them and to be hidden by them. Their colours are mixed with the background
// instead of being transparent: a transparent line would be drawn after the model.
void CNifView::DrawGrid()
{
	const float fCell = std::pow(10.0f, std::floor(std::log10(m_fDistance * 0.5f)));
	if (!m_spGrid || memcmp(&m_kGridBackground, &m_kBackground, sizeof(m_kBackground)))
	{
		m_kGridBackground = m_kBackground;
		std::vector<NiPoint3> kPlaces;
		std::vector<NiColorA> kColors;
		auto pfnLine = [&](const NiPoint3& kFrom, const NiPoint3& kTo, const NiColor& kColor, float fPart)
		{
			const NiColorA kMixed(m_kBackground.x + (kColor.r - m_kBackground.x) * fPart, m_kBackground.y + (kColor.g - m_kBackground.y) * fPart,
				m_kBackground.z + (kColor.b - m_kBackground.z) * fPart, 1.0f);
			kPlaces.push_back(kFrom);
			kPlaces.push_back(kTo);
			kColors.insert(kColors.end(), 2, kMixed);
		};
		for (int i = -10; i <= 10; ++i)
		{
			pfnLine(NiPoint3((float)i, -10, 0), NiPoint3((float)i, 10, 0), i ? NiColor(1, 1, 1) : NiColor(0.35f, 0.8f, 0.35f), i ? 0.13f : 0.6f);
			pfnLine(NiPoint3(-10, (float)i, 0), NiPoint3(10, (float)i, 0), i ? NiColor(1, 1, 1) : NiColor(0.85f, 0.35f, 0.35f), i ? 0.13f : 0.6f);
		}
		const NiUInt8 uiAccess = NiDataStream::ACCESS_GPU_READ | NiDataStream::ACCESS_CPU_WRITE_STATIC;
		m_spGrid = NiNew NiMesh;
		m_spGrid->SetPrimitiveType(NiPrimitiveType::PRIMITIVE_LINES);
		m_spGrid->SetSubmeshCount(1);
		m_spGrid->AddStream(NiCommonSemantics::POSITION(), 0, NiDataStreamElement::F_FLOAT32_3, (NiUInt32)kPlaces.size(), uiAccess,
			NiDataStream::USAGE_VERTEX, kPlaces.data());
		m_spGrid->AddStream(NiCommonSemantics::COLOR(), 0, NiDataStreamElement::F_FLOAT32_4, (NiUInt32)kColors.size(), uiAccess,
			NiDataStream::USAGE_VERTEX, kColors.data());
		NiBound kBound;
		kBound.SetCenterAndRadius(NiPoint3::ZERO, 15.0f);
		m_spGrid->SetModelBound(kBound);
		NiVertexColorProperty* pkColors = NiNew NiVertexColorProperty;
		pkColors->SetSourceMode(NiVertexColorProperty::SOURCE_EMISSIVE);
		pkColors->SetLightingMode(NiVertexColorProperty::LIGHTING_E);
		m_spGrid->AttachProperty(pkColors);
		NiZBufferProperty* pkDepth = NiNew NiZBufferProperty;
		pkDepth->SetZBufferTest(true);
		pkDepth->SetZBufferWrite(true);
		m_spGrid->AttachProperty(pkDepth);
		m_spGrid->ApplyAndSetActiveMaterial(m_spRenderer->GetDefaultMaterial());
		m_spGrid->UpdateProperties();
		m_spGrid->UpdateEffects();
	}
	m_spGrid->SetScale(fCell);
	m_spGrid->Update(0.0f);
	NiDrawScene(m_spCamera, m_spGrid, *m_pkCuller);
}

void CNifView::Draw(const ImVec4& kArea)
{
	m_kArea = kArea;
	if (m_iFramesToFocus > 0 && m_iFramesToFocus--)
		Focus(-1);
	PlaceCamera();
	m_spRenderer->SetBackgroundColor(NiColor(m_kBackground.x, m_kBackground.y, m_kBackground.z));
	std::string kError;
	if (m_bGrid && !Guard([&] { DrawGrid(); }, kError))
		m_bGrid = false;
	if (m_spScene && !Guard([&] { NiDrawScene(m_spCamera, m_spScene, *m_pkCuller); }, m_kError))
		m_spScene = nullptr;
}

NiAVObject* CNifView::GetViewObject(int iBlock) const
{
	return iBlock >= 0 && iBlock < (int)m_kObjects.size() ? NiDynamicCast(NiAVObject, (NiObject*)m_kObjects[iBlock]) : nullptr;
}

NiBound CNifView::GetBound(NiAVObject* pkObject) const
{
	NiBound kBound = pkObject->GetWorldBound();
	if (kBound.GetRadius() <= 0.0f)
		kBound.SetCenterAndRadius(pkObject->GetWorldTranslate(), 0.0f);
	return kBound;
}

void CNifView::Focus(int iBlock)
{
	NiAVObject* pkObject = iBlock < 0 ? (NiAVObject*)m_spScene : GetViewObject(iBlock);
	if (!pkObject)
		return;
	const NiBound kBound = GetBound(pkObject);
	m_kCenter = kBound.GetCenter();
	if (kBound.GetRadius() > 0.0f)
		m_fDistance = kBound.GetRadius() / std::sin(0.4f);
}

void CNifView::Orbit(float fX, float fY)
{
	m_eView = VIEW_FREE;
	m_fHeading -= fX * 0.008f;
	m_fPitch = std::clamp(m_fPitch + fY * 0.008f, -1.55f, 1.55f);
}

void CNifView::Pan(float fX, float fY)
{
	const float fUnit = 2.0f * m_fDistance * std::tan(0.4f) / (std::max)(1.0f, m_kArea.w - m_kArea.y);
	m_kCenter += m_spCamera->GetWorldUpVector() * (fY * fUnit) - m_spCamera->GetWorldRightVector() * (fX * fUnit);
}

void CNifView::Zoom(float fSteps)
{
	m_fDistance = std::clamp(m_fDistance * std::pow(0.87f, fSteps), 0.001f, 1.0e6f);
}

int CNifView::Pick(float fX, float fY)
{
	int iBlock = -1;
	std::string kError;
	NiPoint3 kOrigin, kDirection;
	if (!m_spScene || !m_spCamera->WindowPointToRay((long)fX, (long)fY, kOrigin, kDirection))
		return -1;
	Guard([&]
	{
		NiPick::PickObjectPolicy* pkPolicy = NiNew SimpleSkinPickObjectPolicy;		// a skinned mesh by the bounds of its bones, the others by their triangles
		NiPick kPick;
		kPick.SetPickObjectPolicy(pkPolicy);
		kPick.SetIntersectType(NiPick::INTERSECT_TRIANGLE);
		kPick.SetFrontOnly(false);
		kPick.SetObserveAppCullFlag(true);
		kPick.SetTarget(m_spScene);
		if (!kPick.PickObjects(kOrigin, kDirection))
			return;
		const NiObject* pkHit = kPick.GetResults().GetAt(0)->GetAVObject();
		for (size_t ui = 0; ui < m_kObjects.size(); ++ui)
			if (m_kObjects[ui] == pkHit)
				iBlock = (int)ui;
	}, kError);
	return iBlock;
}

bool CNifView::Project(const NiPoint3& kPoint, ImVec2& kScreen) const
{
	float fX = 0.0f, fY = 0.0f;
	if ((kPoint - m_spCamera->GetWorldLocation()).Dot(m_spCamera->GetWorldDirection()) < m_spCamera->GetViewFrustum().m_fNear)
		return false;
	m_spCamera->WorldPtToScreenPt(kPoint, fX, fY);
	kScreen = ImVec2(fX * m_uiWidth, (1.0f - fY) * m_uiHeight);
	return true;
}

void CNifView::Line(ImDrawList* pkList, const NiPoint3& kFrom, const NiPoint3& kTo, ImU32 uiColor, float fWidth) const
{
	// Cut at the near plane.
	const NiPoint3& kEye = m_spCamera->GetWorldLocation();
	const NiPoint3 kDirection = m_spCamera->GetWorldDirection();
	const float fNear = m_spCamera->GetViewFrustum().m_fNear * 1.01f;
	NiPoint3 kA = kFrom, kB = kTo;
	const float fA = (kA - kEye).Dot(kDirection) - fNear, fB = (kB - kEye).Dot(kDirection) - fNear;
	if (fA < 0.0f && fB < 0.0f)
		return;
	if (fA < 0.0f)
		kA += (kB - kA) * (fA / (fA - fB));
	else if (fB < 0.0f)
		kB += (kA - kB) * (fB / (fB - fA));
	ImVec2 kStart, kEnd;
	if (Project(kA, kStart) && Project(kB, kEnd))
		pkList->AddLine(kStart, kEnd, uiColor, fWidth);
}

bool CNifView::IsOf(const CNifDocument& kDocument) const
{
	return !m_bStale && m_uiRevision == kDocument.GetRevision();
}

bool CNifView::GetRay(const ImVec2& kScreen, NiPoint3& kFrom, NiPoint3& kDirection) const
{
	const NiFrustum& kSides = m_spCamera->GetViewFrustum();
	const float fX = (kScreen.x - m_kArea.x) / (std::max)(1.0f, m_kArea.z - m_kArea.x), fY = (kScreen.y - m_kArea.y) / (std::max)(1.0f, m_kArea.w - m_kArea.y);
	const NiPoint3 kAcross = m_spCamera->GetWorldRightVector() * (kSides.m_fLeft + (kSides.m_fRight - kSides.m_fLeft) * fX) +
		m_spCamera->GetWorldUpVector() * (kSides.m_fTop + (kSides.m_fBottom - kSides.m_fTop) * fY);
	kFrom = m_spCamera->GetWorldLocation();
	kDirection = m_spCamera->GetWorldDirection();
	if (kSides.m_bOrtho)
		kFrom += kAcross;
	else
		kDirection += kAcross;
	kDirection.Unitize();
	return true;
}

float CNifView::UnitsByPixel(const NiPoint3& kPoint) const
{
	const NiFrustum& kSides = m_spCamera->GetViewFrustum();
	const float fBy = (kSides.m_fTop - kSides.m_fBottom) / (std::max)(1.0f, m_kArea.w - m_kArea.y);
	return kSides.m_bOrtho ? fBy : fBy * (std::max)(0.0f, (kPoint - m_spCamera->GetWorldLocation()).Dot(m_spCamera->GetWorldDirection()));
}

void CNifView::DrawOverlay(ImDrawList* pkList, int iSelected)
{
	if (!m_spScene)
		return;
	pkList->PushClipRect(ImVec2(m_kArea.x, m_kArea.y), ImVec2(m_kArea.z, m_kArea.w));
	if (m_bBones)
		for (NiObject* pkObject : m_kObjects)
			if (NiNode* pkNode = NiDynamicCast(NiNode, pkObject); pkNode && pkNode->GetParent() && pkNode->GetParent() != m_spScene)
				Line(pkList, pkNode->GetParent()->GetWorldTranslate(), pkNode->GetWorldTranslate(), IM_COL32(255, 210, 90, 200), 1.5f);
	if (NiAVObject* pkObject = GetViewObject(iSelected))
	{
		const NiBound kBound = GetBound(pkObject);
		const NiPoint3& kC = kBound.GetCenter();
		const float fR = kBound.GetRadius();
		// The sphere Gamebryo culls it with, as three circles.
		for (int iAxis = 0; fR > 0.0f && iAxis < 3; ++iAxis)
			for (int i = 0; i < 48; ++i)
			{
				const float f0 = i * NI_TWO_PI / 48.0f, f1 = (i + 1) * NI_TWO_PI / 48.0f;
				NiPoint3 k0(0, 0, 0), k1(0, 0, 0);
				k0[iAxis] = std::cos(f0) * fR; k0[(iAxis + 1) % 3] = std::sin(f0) * fR;
				k1[iAxis] = std::cos(f1) * fR; k1[(iAxis + 1) % 3] = std::sin(f1) * fR;
				Line(pkList, kC + k0, kC + k1, IM_COL32(90, 170, 255, 150));
			}
		const NiPoint3& kOrigin = pkObject->GetWorldTranslate();
		const float fAxis = m_fDistance * 0.12f;
		const ImU32 auiColors[] = {IM_COL32(240, 80, 80, 255), IM_COL32(100, 220, 100, 255), IM_COL32(90, 140, 255, 255)};
		for (int iAxis = 0; m_bAxes && iAxis < 3; ++iAxis)
		{
			NiPoint3 kAxis;
			pkObject->GetWorldRotate().GetCol(iAxis, kAxis);
			Line(pkList, kOrigin, kOrigin + kAxis * fAxis, auiColors[iAxis], 2.5f);
		}
	}
	pkList->PopClipRect();
}
