#pragma once
// The shaders of an object, and the maps of a texturing property, those for a shader included.
#include <NiTexturingProperty.h>
#include <string>

class CFields;
class NiRenderObject;
class NiSourceTexture;

// From this number on, a map is one for a shader. NiFlipController counts them the same way.
constexpr int SHADER_MAPS = 1024;
constexpr int MOST_SHADER_MAPS = 8;

// An image inside the .nif goes away: Gamebryo would go on drawing it, whatever the name.
void SetTextureFile(NiSourceTexture* pkTexture, const std::string& kFile);
NiTexturingProperty::Map* MapAt(NiTexturingProperty* pkProperty, int iMap);
// The settings of the map that only some maps, or some filters, use.
void DrawAnisotropy(CFields& kFields, NiTexturingProperty::Map* pkMap);
void DrawBump(CFields& kFields, NiTexturingProperty::BumpMap* pkMap);
void DrawParallax(CFields& kFields, NiTexturingProperty::ParallaxMap* pkMap);
void DrawShaderMap(CFields& kFields, NiTexturingProperty::ShaderMap* pkMap);

// The name of the shader that draws the object.
std::string ShaderOf(NiRenderObject* pkObject);
// Added to those of the object when it is not one of them.
void UseShader(NiRenderObject* pkObject, const std::string& kName);
void RemoveShader(NiRenderObject* pkObject, unsigned int ui);
void DrawShaders(CFields& kFields, NiRenderObject* pkObject);
// Gives the standard shader to what asks for one that is not here: the 3D view would draw it wrong.
void ReplaceMissingShader(NiRenderObject* pkObject);
