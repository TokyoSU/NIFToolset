#include "NiDX12Shader.h"

#include <windows.h>
#include <d3d9.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>

// The slots between the vertices and the pixels: 0-1 colors, 2-11 texture coordinates, 12 fog, 13-15 the others.
const char* const NIDX12_HLSL_COMMON = R"(
cbuffer Draw : register(b0) { uint4 g_tex[2]; uint4 g_smp; float g_alphaRef; float2 g_half; uint g_flags; };
cbuffer VSConst : register(b1) { float4 vc[256]; };
cbuffer PSConst : register(b2) { float4 pc[224]; };
cbuffer Misc : register(b3) { int4 vi[16]; int4 pi[16]; uint4 vb; float4 g_fogColor; float4 g_fog; float4 g_clip[6];
	float4 g_toon; float4 g_toonColor; float4 g_eye; float4 g_rim;
	float4 g_outX; float4 g_outY; float4 g_out; float4 g_outColor; float4 g_veil[8]; float4 g_light[3]; float4 g_wind[7]; };
Texture2D<float4> g_t2[] : register(t0, space1);
TextureCube<float4> g_tc[] : register(t0, space2);
Texture3D<float4> g_t3[] : register(t0, space3);
SamplerState g_s[] : register(s0, space1);
uint TexIndex(uint i) { uint v = g_tex[i >> 3][(i >> 1) & 3]; return (i & 1) ? v >> 16 : v & 0xFFFF; }
uint SmpIndex(uint i) { uint v = g_smp[i >> 2]; return (v >> ((i & 3) * 8)) & 0xFF; }
struct Link
{
	float4 pos : SV_Position;
	INTERP float4 v0 : V0; INTERP float4 v1 : V1;
	float4 v2 : V2; float4 v3 : V3; float4 v4 : V4; float4 v5 : V5; float4 v6 : V6; float4 v7 : V7;
	float4 v8 : V8; float4 v9 : V9; float4 v10 : V10; float4 v11 : V11; float4 v12 : V12; float4 v13 : V13;
	float4 v14 : V14; float4 v15 : V15;
TOONDECL
CLIPDECL
};
float NiRcp(float x) { return x == 0.0f ? 3.402823466e38f : rcp(x); }
float NiRsq(float x) { x = abs(x); return x == 0.0f ? 3.402823466e38f : rsqrt(x); }
float NiLog(float x) { x = abs(x); return x == 0.0f ? -3.402823466e38f : log2(x); }
float NiPow(float x, float y) { x = abs(x); return x == 0.0f ? (y == 0.0f ? 1.0f : 0.0f) : pow(x, y); }
float4 NiLit(float4 s)
{
	float p = clamp(s.w, -127.9961f, 127.9961f);
	return float4(1.0f, max(s.x, 0.0f), (s.x > 0.0f && s.y > 0.0f) ? NiPow(s.y, p) : 0.0f, 1.0f);
}
)";

namespace
{
std::string Format(const char* pcFormat, ...)
{
	char acText[512];
	va_list kArgs;
	va_start(kArgs, pcFormat);
	vsnprintf(acText, sizeof(acText), pcFormat, kArgs);
	va_end(kArgs);
	return acText;
}

int LinkSlot(uint32_t uiUsage, uint32_t uiIndex)
{
	switch (uiUsage)
	{
	case D3DDECLUSAGE_COLOR: return uiIndex < 2 ? int(uiIndex) : -1;
	case D3DDECLUSAGE_TEXCOORD: return uiIndex < 10 ? int(2 + uiIndex) : (uiIndex < 13 ? int(3 + uiIndex) : -1);
	case D3DDECLUSAGE_FOG: return 12;
	case D3DDECLUSAGE_NORMAL: return 13;
	case D3DDECLUSAGE_TANGENT: return 14;
	case D3DDECLUSAGE_BINORMAL: return 15;
	default: return -1;
	}
}

struct Dst
{
	uint32_t m_uiType, m_uiNum, m_uiMask, m_uiMod;
	int m_iShift;
	std::string m_kRel;
};

// How many destination and source parameters each instruction has.
bool Operands(uint32_t uiOp, bool bPixel, uint32_t uiMajor, uint32_t uiMinor, int& iDst, int& iSrc)
{
	iDst = 1;
	switch (uiOp)
	{
	case D3DSIO_NOP: case D3DSIO_RET: case D3DSIO_ENDLOOP: case D3DSIO_ELSE: case D3DSIO_ENDIF: case D3DSIO_BREAK:
	case D3DSIO_ENDREP: case D3DSIO_PHASE:
		iDst = 0; iSrc = 0; return true;
	case D3DSIO_MOV: case D3DSIO_RCP: case D3DSIO_RSQ: case D3DSIO_EXP: case D3DSIO_LOG: case D3DSIO_LIT:
	case D3DSIO_FRC: case D3DSIO_ABS: case D3DSIO_NRM: case D3DSIO_MOVA: case D3DSIO_EXPP: case D3DSIO_LOGP:
	case D3DSIO_DSX: case D3DSIO_DSY:
		iSrc = 1; return true;
	case D3DSIO_ADD: case D3DSIO_SUB: case D3DSIO_MUL: case D3DSIO_DP3: case D3DSIO_DP4: case D3DSIO_MIN:
	case D3DSIO_MAX: case D3DSIO_SLT: case D3DSIO_SGE: case D3DSIO_DST: case D3DSIO_M4x4: case D3DSIO_M4x3:
	case D3DSIO_M3x4: case D3DSIO_M3x3: case D3DSIO_M3x2: case D3DSIO_POW: case D3DSIO_CRS: case D3DSIO_BEM:
	case D3DSIO_SETP:
		iSrc = 2; return true;
	case D3DSIO_MAD: case D3DSIO_LRP: case D3DSIO_CMP: case D3DSIO_CND: case D3DSIO_DP2ADD: case D3DSIO_SGN:
		iSrc = 3; return true;
	case D3DSIO_SINCOS:
		iSrc = uiMajor < 3 ? 3 : 1; return true;
	case D3DSIO_LOOP: iDst = 0; iSrc = 2; return true;
	case D3DSIO_REP: case D3DSIO_IF: case D3DSIO_CALL: case D3DSIO_LABEL: case D3DSIO_BREAKP:
		iDst = 0; iSrc = 1; return true;
	case D3DSIO_IFC: case D3DSIO_BREAKC: case D3DSIO_CALLNZ: iDst = 0; iSrc = 2; return true;
	case D3DSIO_TEXKILL: iSrc = 0; return true;
	case D3DSIO_TEXCOORD:
		iSrc = bPixel && uiMajor == 1 && uiMinor == 4 ? 1 : 0; return true;
	case D3DSIO_TEX:
		iSrc = uiMajor >= 2 ? 2 : (uiMinor == 4 ? 1 : 0); return true;
	case D3DSIO_TEXLDL: iSrc = 2; return true;
	case D3DSIO_TEXLDD: iSrc = 4; return true;
	default: return false;
	}
}

class Translator
{
public:
	Translator(const uint32_t* puiCode, NiDX12ShaderInfo& kInfo) : m_pui(puiCode), m_kInfo(kInfo) {}
	bool Run();

private:
	uint32_t Next() { return *m_pui++; }
	static uint32_t TypeOf(uint32_t t) { return ((t & 0x70000000) >> 28) | ((t & 0x00001800) >> 8); }
	bool SM(uint32_t uiMajor) const { return m_kInfo.m_uiMajor >= uiMajor; }
	void Line(const std::string& kText)
	{
		m_kInfo.m_kBody.append(size_t(m_iIndent + 1), '\t');
		m_kInfo.m_kBody += kText;
		m_kInfo.m_kBody += '\n';
	}
	void Fail(const std::string& kText) { if (m_kInfo.m_kError.empty()) m_kInfo.m_kError = kText; }
	std::string Relative();
	std::string Register(uint32_t uiType, uint32_t uiNum, const std::string& kRel);
	Dst ReadDst();
	std::string ReadSrc();
	void Write(const Dst& kDst, const std::string& kValue);
	std::string Compare(uint32_t uiToken, const std::string& a, const std::string& b);
	std::string Sample(uint32_t uiSampler, const std::string& kCoord, const char* pcCall, const std::string& kMore);
	void Declare();
	void ReadNames(const uint32_t* puiComment, uint32_t uiSize);
	void ToonPlace(uint32_t uiTokenA, uint32_t uiTokenB, const std::string& a, const std::string& b);
	void ToonFog(const uint32_t* puiToken, const std::string& a, const std::string& b);
	void ToonLight(uint32_t uiTokenA, uint32_t uiTokenB, const std::string& a, const std::string& b);
	void Texture(uint32_t uiOp, uint32_t uiToken);
	void Matrix(uint32_t uiOp);

	const uint32_t* m_pui;
	NiDX12ShaderInfo& m_kInfo;
	int m_iIndent = 0;
	int m_iLoop = 0;
	int m_iTemp = 0;
	std::map<uint32_t, std::string> m_kDefs;
	std::map<uint32_t, std::string> m_kIntDefs;
	std::map<uint32_t, bool> m_kBoolDefs;
	std::map<uint32_t, std::string> m_kOutputs;  // vs_3_0: o# to the field of the link
	std::map<uint32_t, std::string> m_kPixelIn;  // ps_3_0: v# to the field of the link
	std::string m_kPredicate;
	int m_iDirection = -1;     // the registers of the first directional light
	int m_iAmbient = -1, m_iDiffuse = -1;
	int m_iViewProj = -1;      // or the view alone, with fog
	int m_iFogColor = -1;      // of the pixels
	bool m_bWorldSeen = false;
	bool m_bSkinned = false;
};

std::string Translator::Relative()
{
	static const char* const s_apc[4] = { "x", "y", "z", "w" };
	if (!SM(2))
		return "a0.x";
	const uint32_t t = Next();
	if (TypeOf(t) == D3DSPR_LOOP)
		return "aL";
	return std::string("a0.") + s_apc[(t >> D3DVS_SWIZZLE_SHIFT) & 3];
}

std::string Translator::Register(uint32_t uiType, uint32_t uiNum, const std::string& kRel)
{
	const bool bPixel = m_kInfo.m_bPixel;
	switch (uiType)
	{
	case D3DSPR_TEMP:
		return Format("r%u", uiNum);
	case D3DSPR_INPUT:
		if (!bPixel)
			return kRel.empty() ? Format("v%u", uiNum) : (Fail("relative input"), "v0");
		if (SM(3))
		{
			auto it = m_kPixelIn.find(uiNum);
			return it == m_kPixelIn.end() ? "float4(0,0,0,0)" : it->second;
		}
		return Format("i.v%u", uiNum & 1);
	case D3DSPR_CONST: case D3DSPR_CONST2: case D3DSPR_CONST3: case D3DSPR_CONST4:
	{
		if (uiType != D3DSPR_CONST)
			uiNum += 2048 * (uiType - D3DSPR_CONST2 + 1);
		const char* pcArray = bPixel ? "pc" : "vc";
		if (!kRel.empty())
		{
			m_kInfo.m_uiConstants = bPixel ? 224 : 256;
			return Format("%s[clamp(%s + %u, 0, %d)]", pcArray, kRel.c_str(), uiNum, bPixel ? 223 : 255);
		}
		auto it = m_kDefs.find(uiNum);
		if (it != m_kDefs.end())
			return it->second;
		if (uiNum >= (bPixel ? 224u : 256u))
			Fail("constant out of range");
		m_kInfo.m_uiConstants = std::max(m_kInfo.m_uiConstants, uiNum + 1);
		return Format("%s[%u]", pcArray, uiNum);
	}
	case D3DSPR_ADDR:  // also D3DSPR_TEXTURE
		if (!bPixel)
			return "float4(a0)";
		return SM(2) ? Format("i.v%u", 2 + uiNum) : Format("t%u", uiNum);
	case D3DSPR_CONSTINT:
	{
		auto it = m_kIntDefs.find(uiNum);
		if (it != m_kIntDefs.end())
			return it->second;
		m_kInfo.m_bMisc = true;
		return Format("%s[%u]", bPixel ? "pi" : "vi", uiNum);
	}
	case D3DSPR_CONSTBOOL:
	{
		auto it = m_kBoolDefs.find(uiNum);
		if (it != m_kBoolDefs.end())
			return it->second ? "true" : "false";
		m_kInfo.m_bMisc = true;
		return Format("(((vb.%s >> %u) & 1) != 0)", bPixel ? "y" : "x", uiNum);
	}
	case D3DSPR_LOOP:
		return "float4(aL, aL, aL, aL)";
	case D3DSPR_MISCTYPE:
		return uiNum == D3DSMO_POSITION ? "float4(floor(i.pos.xy), 0, 0)" : "(face ? 1.0f : -1.0f).xxxx";
	case D3DSPR_PREDICATE:
		return "p0";
	case D3DSPR_SAMPLER:
		return Format("%u", uiNum);
	case D3DSPR_LABEL:
		return Format("%u", uiNum);
	default:
		Fail(Format("register type %u", uiType));
		return "float4(0,0,0,0)";
	}
}

Dst Translator::ReadDst()
{
	const uint32_t t = Next();
	Dst d;
	d.m_uiType = TypeOf(t);
	d.m_uiNum = t & D3DSP_REGNUM_MASK;
	d.m_uiMask = (t & D3DSP_WRITEMASK_ALL) >> 16;
	d.m_uiMod = (t & D3DSP_DSTMOD_MASK) >> D3DSP_DSTMOD_SHIFT;
	d.m_iShift = int((t & D3DSP_DSTSHIFT_MASK) >> D3DSP_DSTSHIFT_SHIFT);
	if (d.m_iShift > 7)
		d.m_iShift -= 16;
	if (t & D3DVS_ADDRESSMODE_MASK)
		d.m_kRel = Relative();
	return d;
}

std::string Translator::ReadSrc()
{
	const uint32_t t = Next();
	const uint32_t uiType = TypeOf(t);
	const std::string kRel = (t & D3DVS_ADDRESSMODE_MASK) ? Relative() : std::string();
	std::string s = Register(uiType, t & D3DSP_REGNUM_MASK, kRel);
	if (uiType == D3DSPR_CONSTBOOL || uiType == D3DSPR_SAMPLER || uiType == D3DSPR_LABEL)
		return (t & D3DSP_SRCMOD_MASK) == D3DSPSM_NOT ? "!" + s : s;
	const uint32_t uiSwizzle = (t >> D3DVS_SWIZZLE_SHIFT) & 0xFF;
	std::string kSwizzle;
	for (int i = 0; i < 4; ++i)
		kSwizzle += "xyzw"[(uiSwizzle >> (i * 2)) & 3];
	if (uiType == D3DSPR_PREDICATE)
		return (t & D3DSP_SRCMOD_MASK) == D3DSPSM_NOT ? "(!" + s + "." + kSwizzle + ")" : s + "." + kSwizzle;
	if (kSwizzle != "xyzw")
		s += "." + kSwizzle;
	switch (t & D3DSP_SRCMOD_MASK)
	{
	case D3DSPSM_NONE: return s;
	case D3DSPSM_NEG: return "(-" + s + ")";
	case D3DSPSM_BIAS: return "(" + s + " - 0.5f)";
	case D3DSPSM_BIASNEG: return "(0.5f - " + s + ")";
	case D3DSPSM_SIGN: return "(" + s + " * 2.0f - 1.0f)";
	case D3DSPSM_SIGNNEG: return "(1.0f - " + s + " * 2.0f)";
	case D3DSPSM_COMP: return "(1.0f - " + s + ")";
	case D3DSPSM_X2: return "(" + s + " * 2.0f)";
	case D3DSPSM_X2NEG: return "(" + s + " * -2.0f)";
	case D3DSPSM_DZ: return "(" + s + " / " + s + ".zzzz)";
	case D3DSPSM_DW: return "(" + s + " / " + s + ".wwww)";
	case D3DSPSM_ABS: return "abs(" + s + ")";
	case D3DSPSM_ABSNEG: return "(-abs(" + s + "))";
	default: Fail("source modifier"); return s;
	}
}

// kValue is a float4 or a scalar.
void Translator::Write(const Dst& d, const std::string& kValue)
{
	std::string kMask;
	for (int i = 0; i < 4; ++i)
		if (d.m_uiMask & (1u << i))
			kMask += "xyzw"[i];
	std::string kTarget;
	bool bScalar = false;
	switch (d.m_uiType)
	{
	case D3DSPR_TEMP: kTarget = Format("r%u", d.m_uiNum); break;
	case D3DSPR_ADDR:
		if (!m_kInfo.m_bPixel)
		{
			Line("a0." + kMask + " = int4(round(float4(" + kValue + ")))." + kMask + ";");
			return;
		}
		kTarget = Format("t%u", d.m_uiNum);
		break;
	case D3DSPR_RASTOUT:
		if (d.m_uiNum == 0)
			kTarget = "o.pos";
		else if (d.m_uiNum == 1)
		{
			m_kInfo.m_bFogOut = true;
			kTarget = "o.v12";
			kMask = "x";
			bScalar = true;
		}
		else
			return;  // the size of the points
		break;
	case D3DSPR_ATTROUT: kTarget = Format("o.v%u", d.m_uiNum & 1); break;
	case D3DSPR_OUTPUT:  // also D3DSPR_TEXCRDOUT
		if (SM(3))
		{
			if (!d.m_kRel.empty())
				Fail("relative output");
			kTarget = Format("oreg%u", d.m_uiNum);
		}
		else
			kTarget = Format("o.v%u", 2 + d.m_uiNum);
		break;
	case D3DSPR_COLOROUT:
		m_kInfo.m_uiColorOut |= 1u << d.m_uiNum;
		kTarget = Format("oC%u", d.m_uiNum);
		break;
	case D3DSPR_DEPTHOUT:
		m_kInfo.m_uiColorOut |= 0x100;
		Line("oDepth = float4(" + kValue + ").x;");
		return;
	case D3DSPR_PREDICATE:
		Line("p0." + kMask + " = (" + kValue + ")." + kMask + ";");
		return;
	default:
		Fail(Format("destination type %u", d.m_uiType));
		return;
	}
	std::string v = kValue;
	if (d.m_iShift)
		v = Format("(%s) * %ff", v.c_str(), d.m_iShift > 0 ? float(1 << d.m_iShift) : 1.0f / float(1 << -d.m_iShift));
	if (d.m_uiMod & 1)
		v = "saturate(" + v + ")";
	v = bScalar ? "float4(" + v + ").x" : "(float4(" + v + "))." + kMask;
	if (!m_kPredicate.empty())
		v = "(" + m_kPredicate + ")." + kMask + " ? " + v + " : " + kTarget + "." + kMask;
	Line(kTarget + "." + kMask + " = " + v + ";");
}

std::string Translator::Compare(uint32_t uiToken, const std::string& a, const std::string& b)
{
	static const char* const s_apc[8] = { "?", ">", "==", ">=", "<", "!=", "<=", "?" };
	return "(" + a + " " + s_apc[(uiToken >> 16) & 7] + " " + b + ")";
}

std::string Translator::Sample(uint32_t uiSampler, const std::string& kCoord, const char* pcCall,
	const std::string& kMore)
{
	m_kInfo.m_uiSamplers |= 1u << uiSampler;
	uint8_t& ucType = m_kInfo.m_aucSamplerType[uiSampler];
	if (!ucType)
		ucType = 2;
	const char* pcArray = ucType == 3 ? "g_tc" : (ucType == 4 ? "g_t3" : "g_t2");
	return Format("%s[TexIndex(%u)].%s(g_s[SmpIndex(%u)], ", pcArray, uiSampler, pcCall, uiSampler) + "(" + kCoord +
		")." + (ucType == 2 ? "xy" : "xyz") + kMore + ")";
}

void Translator::Declare()
{
	const uint32_t uiInfo = Next();
	const uint32_t t = Next();
	const uint32_t uiType = TypeOf(t), uiNum = t & D3DSP_REGNUM_MASK;
	const uint32_t uiUsage = uiInfo & 0x1F, uiIndex = (uiInfo >> 16) & 0xF;
	if (uiType == D3DSPR_SAMPLER)
	{
		m_kInfo.m_aucSamplerType[uiNum] = uint8_t((uiInfo & D3DSP_TEXTURETYPE_MASK) >> D3DSP_TEXTURETYPE_SHIFT);
		return;
	}
	if (!m_kInfo.m_bPixel)
	{
		if (uiType == D3DSPR_INPUT)
		{
			NiDX12ShaderInput kInput;
			kInput.m_ucUsage = uint8_t(uiUsage);
			kInput.m_ucIndex = uint8_t(uiIndex);
			kInput.m_ucRegister = uint8_t(uiNum);
			m_kInfo.m_kInputs.push_back(kInput);
		}
		else if (uiType == D3DSPR_OUTPUT)
		{
			std::string kMask;
			for (int i = 0; i < 4; ++i)
				if (t & (D3DSP_WRITEMASK_0 << i))
					kMask += "xyzw"[i];
			const int iSlot = LinkSlot(uiUsage, uiIndex);
			std::string kField;
			if (uiUsage == D3DDECLUSAGE_POSITION && uiIndex == 0)
				kField = "o.pos";
			else if (iSlot >= 0)
				kField = Format("o.v%d", iSlot);
			else if (uiUsage != D3DDECLUSAGE_PSIZE)
				Fail(Format("output semantic %u %u", uiUsage, uiIndex));
			// Copied at the end of the shader.
			if (!kField.empty())
				m_kOutputs[uiNum * 16 + uint32_t(m_kOutputs.size())] =
					kField + "." + kMask + " = " + Format("oreg%u.", uiNum) + kMask + ";";
			m_kInfo.m_uiColorOut |= 1u << uiNum;  // here: the output registers to declare
		}
	}
	else if (SM(3) && uiType == D3DSPR_INPUT)
	{
		const int iSlot = LinkSlot(uiUsage, uiIndex);
		if (uiUsage == D3DDECLUSAGE_POSITION)
			m_kPixelIn[uiNum] = "i.pos";
		else if (iSlot < 0)
			Fail(Format("input semantic %u %u", uiUsage, uiIndex));
		else
		{
			// Two semantics packed in the same register: the parts are put together.
			const std::string kField = Format("i.v%d", iSlot);
			const uint32_t uiMask = (t & D3DSP_WRITEMASK_ALL) >> 16;
			const std::string kName = Format("ireg%u", uiNum);
			if (m_kPixelIn.find(uiNum) == m_kPixelIn.end())
			{
				m_kPixelIn[uiNum] = kName;
				Line("float4 " + kName + " = " + kField + ";");
			}
			else
			{
				std::string kMask;
				for (int i = 0; i < 4; ++i)
					if (uiMask & (1u << i))
						kMask += "xyzw"[i];
				Line(kName + "." + kMask + " = " + kField + "." + kMask + ";");
			}
		}
	}
}

void Translator::Texture(uint32_t uiOp, uint32_t uiToken)
{
	if (uiOp == D3DSIO_TEXCOORD)
	{
		const Dst d = ReadDst();
		if (m_kInfo.m_uiMinor == 4)
			Write(d, ReadSrc());
		else
			Write(d, Format("float4(saturate(i.v%u.xyz), 1)", 2 + d.m_uiNum));
		return;
	}
	const Dst d = ReadDst();
	if (uiOp == D3DSIO_TEX && !SM(2))
	{
		const std::string kCoord = m_kInfo.m_uiMinor == 4 ? ReadSrc() : Format("i.v%u", 2 + d.m_uiNum);
		Write(d, Sample(d.m_uiNum, kCoord, "Sample", ""));
		return;
	}
	const std::string kCoord = ReadSrc();
	const uint32_t uiSampler = Next() & D3DSP_REGNUM_MASK;
	const uint32_t uiSwizzleToken = m_pui[-1];
	std::string v;
	if (uiOp == D3DSIO_TEXLDL)
		v = Sample(uiSampler, kCoord, "SampleLevel", ", (" + kCoord + ").w");
	else if (uiOp == D3DSIO_TEXLDD)
	{
		const std::string kX = ReadSrc(), kY = ReadSrc();
		const char* pcDim = m_kInfo.m_aucSamplerType[uiSampler] >= 3 ? ").xyz" : ").xy";
		v = Sample(uiSampler, kCoord, "SampleGrad", ", (" + kX + pcDim + ", (" + kY + pcDim);
	}
	else if (uiToken & D3DSI_TEXLD_PROJECT)
		v = Sample(uiSampler, "(" + kCoord + ") / (" + kCoord + ").w", "Sample", "");
	else if (uiToken & D3DSI_TEXLD_BIAS)
		v = Sample(uiSampler, kCoord, "SampleBias", ", (" + kCoord + ").w");
	else
		v = Sample(uiSampler, kCoord, "Sample", "");
	const uint32_t uiSwizzle = (uiSwizzleToken >> D3DVS_SWIZZLE_SHIFT) & 0xFF;
	if (uiSwizzle != 0xE4)
	{
		v += ".";
		for (int i = 0; i < 4; ++i)
			v += "xyzw"[(uiSwizzle >> (i * 2)) & 3];
	}
	Write(d, v);
}

void Translator::Matrix(uint32_t uiOp)
{
	const int iRows = uiOp == D3DSIO_M4x4 || uiOp == D3DSIO_M3x4 ? 4 : (uiOp == D3DSIO_M3x2 ? 2 : 3);
	const char* pcDot = uiOp == D3DSIO_M4x4 || uiOp == D3DSIO_M4x3 ? "" : ".xyz";
	const Dst d = ReadDst();
	const std::string a = ReadSrc();
	const uint32_t t = Next();
	const std::string kRel = (t & D3DVS_ADDRESSMODE_MASK) ? Relative() : std::string();
	std::string v = "float4(";
	for (int i = 0; i < 4; ++i)
	{
		if (i)
			v += ", ";
		if (i < iRows)
			v += "dot((" + a + ")" + pcDot + ", " + Register(TypeOf(t), (t & D3DSP_REGNUM_MASK) + uint32_t(i), kRel) +
				pcDot + ")";
		else
			v += "0";
	}
	Write(d, v + ")");
}

// The names of the constants, that the compiler of Direct3D 9 leaves in a comment.
void Translator::ReadNames(const uint32_t* puiComment, uint32_t uiSize)
{
	if (uiSize < 8 || puiComment[0] != 0x42415443)  // CTAB
		return;
	const char* pc = reinterpret_cast<const char*>(puiComment + 1);
	const uint32_t uiBytes = (uiSize - 1) * 4, uiCount = puiComment[1 + 3], uiInfo = puiComment[1 + 4];
	for (uint32_t i = 0; i < uiCount && uiInfo + (i + 1) * 20 <= uiBytes; ++i)
	{
		uint32_t uiName;
		uint16_t aus[3];
		memcpy(&uiName, pc + uiInfo + i * 20, 4);
		memcpy(aus, pc + uiInfo + i * 20 + 4, 6);
		if (uiName >= uiBytes || aus[0] != 2 || !memchr(pc + uiName, 0, uiBytes - uiName))  // 2: float constants
			continue;
		if (m_kInfo.m_bPixel)
		{
			if (!strcmp(pc + uiName, "g_FogColor"))
				m_iFogColor = aus[1];
		}
		else if (!strcmp(pc + uiName, "g_DirWorldDirection0"))
			m_iDirection = aus[1];
		else if (!strcmp(pc + uiName, "g_DirAmbient0"))
			m_iAmbient = aus[1];
		else if (!strcmp(pc + uiName, "g_DirDiffuse0"))
			m_iDiffuse = aus[1];
		else if (!strcmp(pc + uiName, "g_ViewProj") || !strcmp(pc + uiName, "g_View"))
			m_iViewProj = aus[1];
		else if (!strncmp(pc + uiName, "g_SkinBoneMatrix", 16))
			m_bSkinned = true;
	}
}

// The angle between the normal and the light, taken where the shader of the game computes it: the soft shadows then
// follow its own light and its own bones.
void Translator::ToonLight(uint32_t uiTokenA, uint32_t uiTokenB, const std::string& a, const std::string& b)
{
	if (m_iDirection < 0 || !m_bSkinned || m_kInfo.m_bToon)
		return;
	auto Is = [this](uint32_t t) { return TypeOf(t) == D3DSPR_CONST && int(t & D3DSP_REGNUM_MASK) == m_iDirection &&
		!(t & D3DVS_ADDRESSMODE_MASK); };
	auto Negative = [](uint32_t t) { return (t & D3DSP_SRCMOD_MASK) == D3DSPSM_NEG; };
	if (!Is(uiTokenA) && !Is(uiTokenB))
		return;
	const bool bToLight = Negative(uiTokenA) != Negative(uiTokenB);  // the constant goes from the light to the object
	m_kInfo.m_bToon = true;
	m_kInfo.m_kBody += "#ifdef NI_TOON\n";
	Line("o.toon.x = " + std::string(bToLight ? "" : "-") + "dot((" + a + ").xyz, (" + b + ").xyz);");
	// The normal, without the sign that the compiler can have moved on it.
	const std::string& n = Is(uiTokenA) ? b : a;
	Line("o.toonN.xyz = " + std::string(Negative(Is(uiTokenA) ? uiTokenB : uiTokenA) ? "-" : "") + "(" + n + ").xyz;");
	// How strong the light is: the edges do not shine at night.
	std::string kLight = "1.0f";
	if (m_iAmbient >= 0 && m_iDiffuse >= 0)
		kLight = Format("saturate(dot(vc[%d].rgb + vc[%d].rgb, 0.3333f))", m_iAmbient, m_iDiffuse);
	Line("o.toon.y = " + kLight + ";");
	m_kInfo.m_kBody += "#endif\n";
	m_kInfo.m_uiConstants = std::max(m_kInfo.m_uiConstants, uint32_t(std::max(m_iAmbient, m_iDiffuse) + 1));
}

// The place in the world, taken where it is projected: the edges are seen from the camera.
void Translator::ToonPlace(uint32_t uiTokenA, uint32_t uiTokenB, const std::string& a, const std::string& b)
{
	if (m_iViewProj < 0 || !m_bSkinned || m_bWorldSeen)
		return;
	auto Is = [this](uint32_t t) { return TypeOf(t) == D3DSPR_CONST && int(t & D3DSP_REGNUM_MASK) == m_iViewProj &&
		!(t & D3DVS_ADDRESSMODE_MASK); };
	if (!Is(uiTokenA) && !Is(uiTokenB))
		return;
	m_bWorldSeen = true;
	m_kInfo.m_kBody += "#ifdef NI_TOON\n";
	Line("o.toonV = float4(g_eye.xyz - (" + (Is(uiTokenA) ? b : a) + ").xyz, 1);");
	m_kInfo.m_kBody += "#endif\n";
}

// The fog of the shader, taken where it is mixed (color * factor + color of the fog): the effects go under it.
void Translator::ToonFog(const uint32_t* puiToken, const std::string& a, const std::string& b)
{
	auto Input = [](uint32_t t) { return TypeOf(t) == D3DSPR_INPUT; };
	if (m_iFogColor < 0 || TypeOf(puiToken[2]) != D3DSPR_CONST || int(puiToken[2] & D3DSP_REGNUM_MASK) != m_iFogColor ||
		(puiToken[2] & D3DSP_SRCMOD_MASK) || Input(puiToken[0]) == Input(puiToken[1]))
		return;
	m_kInfo.m_kBody += R"(#ifdef NI_TOON
)";
	Line("toonFog = (" + (Input(puiToken[0]) ? a : b) + ").x;");
	Line(Format("toonFogColor = pc[%d].rgb;", m_iFogColor));
	m_kInfo.m_kBody += R"(#endif
)";
}

bool Translator::Run()
{
	const uint32_t uiVersion = Next();
	m_kInfo.m_bPixel = (uiVersion >> 16) == 0xFFFF;
	m_kInfo.m_uiMajor = (uiVersion >> 8) & 0xFF;
	m_kInfo.m_uiMinor = uiVersion & 0xFF;
	if (!m_kInfo.m_bPixel && (uiVersion >> 16) != 0xFFFE)
	{
		Fail("version");
		return false;
	}
	while (m_kInfo.m_kError.empty())
	{
		const uint32_t uiToken = Next();
		if (uiToken == 0x0000FFFF)
			break;
		const uint32_t uiOp = uiToken & D3DSI_OPCODE_MASK;
		if (uiOp == D3DSIO_COMMENT)
		{
			const uint32_t uiSize = (uiToken & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT;
			ReadNames(m_pui, uiSize);
			m_pui += uiSize;
			continue;
		}
		m_kPredicate.clear();
		if (uiOp == D3DSIO_DCL)
		{
			Declare();
			continue;
		}
		if (uiOp == D3DSIO_DEF)
		{
			const uint32_t uiNum = Next() & D3DSP_REGNUM_MASK;
			std::string v = "float4(";
			for (int i = 0; i < 4; ++i)
				v += Format("asfloat(0x%08Xu)%s", Next(), i < 3 ? ", " : ")");
			const std::string kName = Format("def%u", uiNum);
			Line("const float4 " + kName + " = " + v + ";");
			m_kDefs[uiNum] = kName;
			continue;
		}
		if (uiOp == D3DSIO_DEFI)
		{
			const uint32_t uiNum = Next() & D3DSP_REGNUM_MASK;
			int ai[4];
			for (int& i : ai)
				i = int(Next());
			m_kIntDefs[uiNum] = Format("int4(%d, %d, %d, %d)", ai[0], ai[1], ai[2], ai[3]);
			continue;
		}
		if (uiOp == D3DSIO_DEFB)
		{
			const uint32_t uiNum = Next() & D3DSP_REGNUM_MASK;
			m_kBoolDefs[uiNum] = Next() != 0;
			continue;
		}
		if (uiOp == D3DSIO_TEX || uiOp == D3DSIO_TEXCOORD || uiOp == D3DSIO_TEXLDL || uiOp == D3DSIO_TEXLDD)
		{
			if (uiToken & D3DSHADER_INSTRUCTION_PREDICATED)
				Fail("predicated texture");
			Texture(uiOp, uiToken);
			continue;
		}
		if (uiOp >= D3DSIO_M4x4 && uiOp <= D3DSIO_M3x2)
		{
			Matrix(uiOp);
			continue;
		}
		int iDst = 0, iSrc = 0;
		if (!Operands(uiOp, m_kInfo.m_bPixel, m_kInfo.m_uiMajor, m_kInfo.m_uiMinor, iDst, iSrc))
		{
			Fail(Format("instruction %u", uiOp));
			break;
		}
		Dst d = {};
		if (iDst)
			d = ReadDst();
		if (uiToken & D3DSHADER_INSTRUCTION_PREDICATED)
			m_kPredicate = ReadSrc();
		std::string s[4];
		uint32_t auiToken[4] = {};
		for (int i = 0; i < iSrc; ++i)
		{
			auiToken[i] = *m_pui;
			s[i] = ReadSrc();
		}
		if (uiOp == D3DSIO_DP3)
			ToonLight(auiToken[0], auiToken[1], s[0], s[1]);
		else if (uiOp == D3DSIO_DP4)
			ToonPlace(auiToken[0], auiToken[1], s[0], s[1]);
		else if (uiOp == D3DSIO_MAD)
			ToonFog(auiToken, s[0], s[1]);
		const std::string &a = s[0], &b = s[1], &c = s[2];
		switch (uiOp)
		{
		case D3DSIO_NOP: case D3DSIO_PHASE: break;
		case D3DSIO_MOV: Write(d, a); break;
		case D3DSIO_MOVA: Write(d, a); break;
		case D3DSIO_ADD: Write(d, a + " + " + b); break;
		case D3DSIO_SUB: Write(d, a + " - " + b); break;
		case D3DSIO_MUL: Write(d, a + " * " + b); break;
		case D3DSIO_MAD: Write(d, a + " * " + b + " + " + c); break;
		case D3DSIO_RCP: Write(d, "NiRcp((" + a + ").x).xxxx"); break;
		case D3DSIO_RSQ: Write(d, "NiRsq((" + a + ").x).xxxx"); break;
		case D3DSIO_DP3: Write(d, "dot((" + a + ").xyz, (" + b + ").xyz).xxxx"); break;
		case D3DSIO_DP4: Write(d, "dot(" + a + ", " + b + ").xxxx"); break;
		case D3DSIO_DP2ADD: Write(d, "(dot((" + a + ").xy, (" + b + ").xy) + (" + c + ").x).xxxx"); break;
		case D3DSIO_MIN: Write(d, "min(" + a + ", " + b + ")"); break;
		case D3DSIO_MAX: Write(d, "max(" + a + ", " + b + ")"); break;
		case D3DSIO_SLT: Write(d, "float4(" + a + " < " + b + ")"); break;
		case D3DSIO_SGE: Write(d, "float4(" + a + " >= " + b + ")"); break;
		case D3DSIO_EXP: case D3DSIO_EXPP: Write(d, "exp2((" + a + ").x).xxxx"); break;
		case D3DSIO_LOG: case D3DSIO_LOGP: Write(d, "NiLog((" + a + ").x).xxxx"); break;
		case D3DSIO_LIT: Write(d, "NiLit(" + a + ")"); break;
		case D3DSIO_DST: Write(d, "float4(1, (" + a + ").y * (" + b + ").y, (" + a + ").z, (" + b + ").w)"); break;
		case D3DSIO_LRP: Write(d, a + " * (" + b + " - " + c + ") + " + c); break;
		case D3DSIO_FRC: Write(d, "frac(" + a + ")"); break;
		case D3DSIO_POW: Write(d, "NiPow((" + a + ").x, (" + b + ").x).xxxx"); break;
		case D3DSIO_CRS: Write(d, "float4(cross((" + a + ").xyz, (" + b + ").xyz), 0)"); break;
		case D3DSIO_SGN: Write(d, "float4(sign(" + a + "))"); break;
		case D3DSIO_ABS: Write(d, "abs(" + a + ")"); break;
		case D3DSIO_NRM: Write(d, a + " * NiRsq(dot((" + a + ").xyz, (" + a + ").xyz))"); break;
		case D3DSIO_SINCOS: Write(d, "float4(cos((" + a + ").x), sin((" + a + ").x), 0, 0)"); break;
		case D3DSIO_CMP: Write(d, "(" + a + " >= 0.0f) ? " + b + " : " + c); break;
		case D3DSIO_CND: Write(d, "(" + a + " > 0.5f) ? " + b + " : " + c); break;
		case D3DSIO_DSX: Write(d, "ddx(" + a + ")"); break;
		case D3DSIO_DSY: Write(d, "ddy(" + a + ")"); break;
		case D3DSIO_SETP: Write(d, Compare(uiToken, a, b)); break;
		case D3DSIO_TEXKILL:
		{
			const std::string r = Register(d.m_uiType, d.m_uiNum, "");
			Line(!SM(2) || d.m_uiMask == 7 ? "if (any(" + r + ".xyz < 0.0f)) discard;"
				: "if (any(" + r + " < 0.0f)) discard;");
			break;
		}
		case D3DSIO_IF:
			Line("if (" + (a.find("p0.") != std::string::npos ? "(" + a + ").x" : a) + ") {");
			++m_iIndent;
			break;
		case D3DSIO_IFC: Line("if (" + Compare(uiToken, "(" + a + ").x", "(" + b + ").x") + ") {"); ++m_iIndent; break;
		case D3DSIO_ELSE: --m_iIndent; Line("} else {"); ++m_iIndent; break;
		case D3DSIO_ENDIF: --m_iIndent; Line("}"); break;
		case D3DSIO_REP:
			++m_iTemp;
			Line(Format("[loop] for (int n%d = 0; n%d < min((", m_iTemp, m_iTemp) + a + Format(").x, 255); ++n%d) {", m_iTemp));
			++m_iIndent;
			break;
		case D3DSIO_ENDREP: --m_iIndent; Line("}"); break;
		case D3DSIO_LOOP:
			++m_iTemp;
			Line(Format("{ const int4 l%d = ", m_iTemp) + b + Format("; int aL = l%d.y;", m_iTemp));
			Line(Format("[loop] for (int n%d = 0; n%d < min(l%d.x, 255); ++n%d, aL += l%d.z) {", m_iTemp, m_iTemp, m_iTemp,
				m_iTemp, m_iTemp));
			++m_iIndent;
			break;
		case D3DSIO_ENDLOOP: --m_iIndent; Line("} }"); break;
		case D3DSIO_BREAK: Line("break;"); break;
		case D3DSIO_BREAKC: Line("if (" + Compare(uiToken, "(" + a + ").x", "(" + b + ").x") + ") break;"); break;
		case D3DSIO_BREAKP: Line("if ((" + a + ").x) break;"); break;
		case D3DSIO_RET: break;
		default: Fail(Format("instruction %u", uiOp)); break;
		}
	}
	for (const auto& k : m_kOutputs)
		if (!k.second.empty())
			Line(k.second);
	return m_kInfo.m_kError.empty();
}
}

bool NiDX12ParseShader(const uint32_t* puiCode, NiDX12ShaderInfo& kInfo)
{
	return Translator(puiCode, kInfo).Run();
}

size_t NiDX12ShaderSize(const uint32_t* puiCode)
{
	const uint32_t* p = puiCode + 1;
	const uint32_t uiMajor = (*puiCode >> 8) & 0xFF, uiMinor = *puiCode & 0xFF;
	const bool bPixel = (*puiCode >> 16) == 0xFFFF;
	while (*p != 0x0000FFFF)
	{
		const uint32_t t = *p++;
		const uint32_t uiOp = t & D3DSI_OPCODE_MASK;
		if (uiOp == D3DSIO_COMMENT)
			p += (t & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT;
		else if (uiMajor >= 2)
			p += (t & D3DSI_INSTLENGTH_MASK) >> D3DSI_INSTLENGTH_SHIFT;
		else if (uiOp == D3DSIO_DEF)
			p += 5;
		else if (uiOp == D3DSIO_DCL)
			p += 2;
		else
		{
			int iDst = 0, iSrc = 0;
			if (!Operands(uiOp, bPixel, uiMajor, uiMinor, iDst, iSrc))
				iDst = iSrc = 0;  // an instruction never has the bit 31, a parameter always has it
			p += iDst + iSrc;
			while (*p & 0x80000000)
				++p;
		}
	}
	return size_t(p - puiCode) + 1;
}

namespace
{
std::string Common(bool bFlat, uint32_t uiClip, bool bToon)
{
	std::string s = NIDX12_HLSL_COMMON;
	s.replace(s.find("TOONDECL"), 8, bToon ? "\tfloat4 toon : TOON0; float4 toonN : TOON1; float4 toonV : TOON2;" : "");
	const size_t uiClipAt = s.find("CLIPDECL");
	s.replace(uiClipAt, 8, uiClip ? "\tfloat4 clip0 : SV_ClipDistance0; float2 clip1 : SV_ClipDistance1;" : "");
	return std::string("#define INTERP ") + (bFlat ? "nointerpolation" : "linear") + "\n" +
		(bToon ? "#define NI_TOON 1\n" : "") + s;
}

const char* const TEMPS =
	"\tfloat4 r0 = 0, r1 = 0, r2 = 0, r3 = 0, r4 = 0, r5 = 0, r6 = 0, r7 = 0, r8 = 0, r9 = 0, r10 = 0, r11 = 0;\n"
	"\tfloat4 r12 = 0, r13 = 0, r14 = 0, r15 = 0, r16 = 0, r17 = 0, r18 = 0, r19 = 0, r20 = 0, r21 = 0, r22 = 0;\n"
	"\tfloat4 r23 = 0, r24 = 0, r25 = 0, r26 = 0, r27 = 0, r28 = 0, r29 = 0, r30 = 0, r31 = 0; bool4 p0 = false;\n";
}

std::string NiDX12VertexHLSL(const NiDX12ShaderInfo& kInfo, const NiDX12VertexVariant& kVariant)
{
	std::string s = Common(false, kVariant.m_uiClipPlanes, kVariant.m_uiToon != 0) + "Link main(";
	for (size_t i = 0; i < kInfo.m_kInputs.size(); ++i)
		s += Format("%sfloat4 v%u : IN%u", i ? ", " : "", kInfo.m_kInputs[i].m_ucRegister, unsigned(i));
	s += ")\n{\n\tLink o = (Link)0;\n\tint4 a0 = 0;\n";
	s += TEMPS;
	for (size_t i = 0; i < kInfo.m_kInputs.size(); ++i)
	{
		const unsigned r = kInfo.m_kInputs[i].m_ucRegister;
		if (kVariant.m_uiScale255 & (1u << i))
			s += Format("\tv%u = round(v%u * 255.0f);\n", r, r);
		if (kVariant.m_uiScale32767 & (1u << i))
			s += Format("\tv%u = round(v%u * 32767.0f);\n", r, r);
	}
	if (kInfo.m_uiMajor >= 3)
		for (uint32_t i = 0; i < 12; ++i)
			if (kInfo.m_uiColorOut & (1u << i))
				s += Format("\tfloat4 oreg%u = 0;\n", i);
	s += kInfo.m_kBody;
	if (kInfo.m_uiMajor < 3)
		s += "\to.v0 = saturate(o.v0); o.v1 = saturate(o.v1);\n";
	if (!kInfo.m_bFogOut && kInfo.m_uiMajor < 3)
		s += "\to.v12.x = 1.0f;\n";
	// How much of the effects is left behind the storms: the length of the look inside each of them, from the camera.
	// A plant: its foot stays, its top follows the wind, in gusts that cross the scene.
	if (kVariant.m_uiWind)
		for (const NiDX12ShaderInput& kIn : kInfo.m_kInputs)
			if (kIn.m_ucUsage == D3DDECLUSAGE_POSITION && !kIn.m_ucIndex)
			{
				s += Format("\t{\n\t\tfloat tall = max(v%u.z, 0.0f);\n", kIn.m_ucRegister);
				s += R"(		float4 at = o.pos.x * g_wind[0] + o.pos.y * g_wind[1] + o.pos.z * g_wind[2] + o.pos.w * g_wind[3];
		at /= at.w;
		float t = g_wind[6].x, gust = 0.5f + 0.5f * sin(at.x * 0.12f + at.y * 0.09f - t * 0.8f);
		float move = g_wind[6].y * 0.07f * tall / (1.0f + 0.25f * tall) * (0.3f + 0.7f * gust);
		float a = sin(t * 2.1f + at.x * 0.9f + at.y * 0.7f + at.z * 0.5f), b = sin(t * 3.3f + at.y * 1.7f - at.x * 0.6f);
		o.pos += move * ((0.5f * gust + 0.6f * a + 0.3f * b) * g_wind[4] + (0.3f * gust + 0.3f * a - 0.5f * b) * g_wind[5]);
	}
)";
			}
	if (kVariant.m_uiToon == 3)
		s += R"(	{
		float4 world = float4(g_eye.xyz - o.toonV.xyz, 1.0f);
		o.pos = float4(dot(world, g_light[0]), dot(world, g_light[1]), dot(world, g_light[2]), 1.0f);
		o.pos.xy -= g_half;
	}
)";
	else if (kVariant.m_uiToon)
		s += R"(	{
		float veil = 1.0f;
		float3 look = -o.toonV.xyz;
		float far = length(look);
		for (uint k = 0; k < 8 && o.toonV.w > 0.0f && far > 0.0f && g_veil[k].w > 0.0f; ++k)
		{
			float3 from = g_eye.xyz - g_veil[k].xyz;
			float b = dot(from, look) / far, d = b * b - dot(from, from) + g_veil[k].w * g_veil[k].w;
			if (d > 0.0f)
				veil -= 0.5f * max(min(sqrt(d) - b, far) - max(-sqrt(d) - b, 0.0f), 0.0f) / g_veil[k].w;
		}
		o.toonN.w = lerp(0.3f, 1.0f, smoothstep(0.0f, 1.0f, veil));  // never gone: the storms move, it would blink
	}
)";
	// The outline: moved along the normal on the screen, and a little away from the camera, so that only what is around the
	// object is seen. g_outX, g_outY: the normal to the screen, and the depth from the distance (w).
	// g_out: width, distance where it shrinks, how far it is pushed.
	if (kVariant.m_uiToon == 2)
		s += R"(	{
		float2 pixel = abs(g_half);
		float2 dir = float2(dot(o.toonN.xyz, g_outX.xyz), dot(o.toonN.xyz, g_outY.xyz)) / pixel;
		dir *= rsqrt(max(dot(dir, dir), 1e-8f));
		float width = g_out.x * saturate(g_out.y / max(o.pos.w, 0.01f)) / (720.0f * pixel.y);
		float far = o.pos.w + g_out.z;
		o.pos.z = (g_outX.w + g_outY.w / far) * o.pos.w;
		o.pos.xy += dir * width * 2.0f * pixel * o.pos.w;
		if (width < 0.35f)
			o.pos = asfloat(0x7FC00000u).xxxx;  // not a number: the triangles that touch it are not drawn
	}
)";
	if (kVariant.m_uiClipPlanes)
		s += "\to.clip0 = float4(dot(o.pos, g_clip[0]), dot(o.pos, g_clip[1]), dot(o.pos, g_clip[2]), dot(o.pos, g_clip[3]));\n"
			"\to.clip1 = float2(dot(o.pos, g_clip[4]), dot(o.pos, g_clip[5]));\n";
	// The centers of the pixels of Direct3D 9 are half a pixel away.
	s += "\to.pos.xy += g_half * o.pos.w;\n\treturn o;\n}\n";
	return s;
}

std::string NiDX12PixelEnd(uint32_t uiVariant)
{
	static const char* const s_apc[9] = { "", "false", "<", "==", "<=", ">", "!=", ">=", "true" };
	std::string s;
	const uint32_t uiFunc = uiVariant & NIDX12_PS_ALPHA_MASK;
	if (uiFunc == D3DCMP_NEVER)
		s += "\tdiscard;\n";
	else if (uiFunc && uiFunc != D3DCMP_ALWAYS)
		s += std::string("\tif (!(color.a ") + s_apc[uiFunc] + " g_alphaRef)) discard;\n";
	const bool bToon = (uiVariant & (NIDX12_PS_OUTLINE | NIDX12_PS_TOON)) != 0;
	if (bToon)
		s += R"(	color.rgb -= toonFogColor * (1.0f - toonFog);
)";
	if (uiVariant & NIDX12_PS_OUTLINE)
		s += R"(	color.rgb *= lerp(float3(1, 1, 1), g_outColor.rgb, i.toonN.w);
)";
	// g_toon: strength, and where the shadow starts and ends on the half circle of the light.
	// g_rim: color, strength; more on the side of the light, and mostly in the color of the texture. Both effects fade
	// with the distance, behind the storms, and go under the fog of the shader.
	if (uiVariant & NIDX12_PS_TOON)
	{
		s += std::string("\t{\n\t\tfloat soft = ") + (uiVariant & NIDX12_PS_FACE ? "1.0f - 0.85f * g_toonColor.w" : "1.0f") + ";\n";
		s += R"(		float near = i.toonV.w > 0.0f ? saturate(1.0f - length(i.toonV.xyz) / 150.0f) * i.toonN.w : 1.0f;
		float3 shade = lerp(float3(1, 1, 1), g_toonColor.rgb, g_toon.x * near * soft);
		color.rgb *= lerp(shade, float3(1, 1, 1), smoothstep(g_toon.y, g_toon.z, i.toon.x * 0.5f + 0.5f));
		if (i.toonV.w > 0.0f)
		{
			float rim = 1.0f - saturate(dot(normalize(i.toonN.xyz), normalize(i.toonV.xyz)));
			rim = pow(rim, 2.5f) * lerp(0.6f, 1.0f, smoothstep(-0.2f, 0.6f, i.toon.x)) * g_rim.w * near * soft;
			color.rgb += g_rim.rgb * rim * i.toon.y * (color.rgb * 1.5f + 0.25f * toonFog);
)";
		// An arc around the top of the head, as drawn in the anime, a little broken by the locks of the texture.
		if (uiVariant & NIDX12_PS_HAIR)
			s += R"(			float3 hairN = normalize(i.toonN.xyz);
			float2 hairV = normalize(i.toonV.xy + 1e-4f), hairF = normalize(hairN.xy + 1e-4f);
			float ring = hairN.z + (dot(color.rgb, 0.3333f) - 0.3f) * 0.5f;
			ring = smoothstep(0.42f, 0.56f, ring) * (1.0f - smoothstep(0.60f, 0.76f, ring)) * smoothstep(0.1f, 0.9f, dot(hairV, hairF));
			color.rgb += ring * g_toon.w * near * i.toon.y * lerp(0.5f, 1.0f, smoothstep(-0.3f, 0.5f, i.toon.x)) *
				(color.rgb * 0.8f + 0.06f * toonFog);
)";
		s += "\t\t}\n\t}\n";
	}
	if (bToon)
		s += R"(	color.rgb += toonFogColor * (1.0f - toonFog);
)";
	// g_fog: start, end, density
	const char* pcFactor = nullptr;
	if (uiVariant & NIDX12_PS_FOG_VERTEX)
		pcFactor = "i.v12.x";
	else if (uiVariant & NIDX12_PS_FOG_LINEAR)
		pcFactor = "(g_fog.y - fogDepth) / (g_fog.y - g_fog.x)";
	else if (uiVariant & NIDX12_PS_FOG_EXP)
		pcFactor = "exp(-g_fog.z * fogDepth)";
	else if (uiVariant & NIDX12_PS_FOG_EXP2)
		pcFactor = "exp(-g_fog.z * fogDepth * g_fog.z * fogDepth)";
	if (pcFactor)
		s += std::string("\t{ float fogDepth = i.pos.w; color.rgb = lerp(g_fogColor.rgb, color.rgb, saturate(") + pcFactor +
			")); }\n";
	return s;
}

std::string NiDX12PixelHLSL(const NiDX12ShaderInfo& kInfo, uint32_t uiVariant)
{
	constexpr uint32_t TOON = NIDX12_PS_TOON | NIDX12_PS_OUTLINE | NIDX12_PS_SHADOW;
	std::string s = Common((uiVariant & NIDX12_PS_FLAT) != 0, 0, (uiVariant & TOON) != 0);
	uint32_t uiOut = kInfo.m_uiColorOut & 0xF;
	const bool bDepth = (kInfo.m_uiColorOut & 0x100) != 0;
	if (kInfo.m_uiMajor < 2 || !uiOut)
		uiOut |= 1;
	s += "void main(Link i, bool face : SV_IsFrontFace";
	for (uint32_t n = 0; n < 4; ++n)
		if (uiOut & (1u << n))
			s += Format(", out float4 oC%u : SV_Target%u", n, n);
	if (bDepth)
		s += ", out float oDepth : SV_Depth";
	s += ")\n{\n";
	s += TEMPS;
	if (kInfo.m_uiMajor < 2)
	{
		s += "\tfloat4 t0 = i.v2, t1 = i.v3, t2 = i.v4, t3 = i.v5, t4 = i.v6, t5 = i.v7;\n\tint aL = 0; int4 a0 = 0;\n";
	}
	for (uint32_t n = 0; n < 4; ++n)
		if (uiOut & (1u << n))
			s += Format("\toC%u = 0;\n", n);
	if (bDepth)
		s += "\toDepth = i.pos.z;\n";
	if (uiVariant & TOON)
		s += R"(	float toonFog = 1.0f; float3 toonFogColor = 0;
)";
	s += kInfo.m_kBody;
	if (kInfo.m_uiMajor < 2)
		s += "\toC0 = r0;\n";
	s += "\tfloat4 color = oC0;\n" + NiDX12PixelEnd(uiVariant) + "\toC0 = color;\n}\n";
	return s;
}

uint64_t NiDX12Hash(const void* pvData, size_t uiSize, uint64_t uiSeed)
{
	const uint8_t* p = static_cast<const uint8_t*>(pvData);
	uint64_t h = uiSeed ^ (uiSize * 0x9E3779B97F4A7C15ull);
	while (uiSize >= 8)
	{
		uint64_t v;
		memcpy(&v, p, 8);
		h = (h ^ v) * 0xFF51AFD7ED558CCDull;
		h ^= h >> 32;
		p += 8;
		uiSize -= 8;
	}
	uint64_t v = 0;
	memcpy(&v, p, uiSize);
	h = (h ^ v) * 0xC4CEB9FE1A85EC53ull;
	return h ^ (h >> 29);
}

namespace
{
const std::wstring& CacheFolder()
{
	static const std::wstring s_kFolder = []
	{
		wchar_t awc[MAX_PATH];
		const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", awc, MAX_PATH);
		if (!n || n >= MAX_PATH)
			return std::wstring();
		std::wstring k = std::wstring(awc) + L"\\NIFToolset";
		CreateDirectoryW(k.c_str(), nullptr);
		k += L"\\DX12Shaders";
		CreateDirectoryW(k.c_str(), nullptr);
		return k + L"\\";
	}();
	return s_kFolder;
}
}

namespace
{
pD3DCompile Compiler()
{
	static const pD3DCompile s_pfn = []
	{
		const HMODULE h = LoadLibraryW(L"d3dcompiler_47.dll");
		return h ? reinterpret_cast<pD3DCompile>(GetProcAddress(h, "D3DCompile")) : nullptr;
	}();
	return s_pfn;
}
}

bool NiDX12CompilerReady() { return Compiler() != nullptr; }

bool NiDX12Compile(const std::string& kSource, const char* pcProfile, std::vector<uint8_t>& kCode, bool& bNew,
	std::string& kError)
{
	bNew = false;
	const uint64_t uiA = NiDX12Hash(kSource.data(), kSource.size(), uint64_t(pcProfile[0]));
	const uint64_t uiB = NiDX12Hash(kSource.data(), kSource.size(), 0x1234567887654321ull);
	std::wstring kFile;
	if (!CacheFolder().empty())
	{
		wchar_t awc[64];
		swprintf(awc, 64, L"%c%016llx%016llx.cso", wchar_t(pcProfile[0]), uiA, uiB);
		kFile = CacheFolder() + awc;
		if (FILE* pk = _wfopen(kFile.c_str(), L"rb"))
		{
			fseek(pk, 0, SEEK_END);
			const long l = ftell(pk);
			fseek(pk, 0, SEEK_SET);
			kCode.resize(size_t(l > 0 ? l : 0));
			const bool bRead = !kCode.empty() && fread(kCode.data(), 1, kCode.size(), pk) == kCode.size();
			fclose(pk);
			if (bRead && kCode.size() > 32 && !memcmp(kCode.data(), "DXBC", 4))
				return true;
		}
	}
	ID3DBlob *pkCode = nullptr, *pkErrors = nullptr;
	const HRESULT hr = Compiler()(kSource.data(), kSource.size(), "NiDX12", nullptr, nullptr, "main", pcProfile,
		D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES | D3DCOMPILE_IEEE_STRICTNESS, 0,
		&pkCode, &pkErrors);
	if (pkErrors)
	{
		if (FAILED(hr))
			kError.assign(static_cast<const char*>(pkErrors->GetBufferPointer()), pkErrors->GetBufferSize());
		pkErrors->Release();
	}
	if (FAILED(hr))
		return false;
	bNew = true;
	const uint8_t* p = static_cast<const uint8_t*>(pkCode->GetBufferPointer());
	kCode.assign(p, p + pkCode->GetBufferSize());
	pkCode->Release();
	if (!kFile.empty())
	{
		// Written beside then renamed: another client can read the cache at the same time.
		const std::wstring kTemp = kFile + std::to_wstring(GetCurrentProcessId());
		if (FILE* pk = _wfopen(kTemp.c_str(), L"wb"))
		{
			const bool bWritten = fwrite(kCode.data(), 1, kCode.size(), pk) == kCode.size();
			fclose(pk);
			if (!bWritten || !MoveFileExW(kTemp.c_str(), kFile.c_str(), MOVEFILE_REPLACE_EXISTING))
				DeleteFileW(kTemp.c_str());
		}
	}
	return true;
}
