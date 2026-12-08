// EMERGENT GAME TECHNOLOGIES PROPRIETARY INFORMATION
//
// This software is supplied under the terms of a license agreement or
// nondisclosure agreement with Emergent Game Technologies and may not
// be copied or disclosed except in accordance with the terms of that
// agreement.
//
//      Copyright (c) 1996-2009 Emergent Game Technologies.
//      All Rights Reserved.
//
// Emergent Game Technologies, Calabasas, CA 91302
// http://www.emergent.net

// Precompiled Header
#include "NiD3DRendererPCH.h"
#include "NiD3DShaderProgramCreator.h"
#include "NiD3DShaderFactory.h"

#include <dxsdk-d3dx/d3dx9.h>

#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "dxguid.lib")

//--------------------------------------------------------------------------------------------------
NiD3DVertexShaderHandle NiD3DShaderProgramCreator::CreateVertexShader(void* pvCode, NiD3DVertexDeclaration&, unsigned int, void*, unsigned int)
{
    EE_ASSERT(ms_pkD3DDevice);

    NiD3DVertexShaderHandle hShader;
    HRESULT eResult = ms_pkD3DDevice->CreateVertexShader((const DWORD*)pvCode, &hShader);
    if (FAILED(eResult))
    {
        NiD3DShaderFactory::ReportError(NISHADERERR_UNKNOWN, false,
            "Failed to create vertex shader\nError 0x%08x\n", eResult);
        return 0;
    }

    return hShader;
}

//--------------------------------------------------------------------------------------------------
NiD3DPixelShaderHandle NiD3DShaderProgramCreator::CreatePixelShader(
    void* pvCode)
{
    EE_ASSERT(ms_pkD3DDevice);

    NiD3DPixelShaderHandle hShader;

    HRESULT eResult = ms_pkD3DDevice->CreatePixelShader((const DWORD*)pvCode,
        &hShader);
    if (FAILED(eResult))
    {
        NiD3DShaderFactory::ReportError(NISHADERERR_UNKNOWN, false,
            "Failed to create pixel shader\nError 0x%08x\n", eResult);
        return 0;
    }

    return hShader;}
//--------------------------------------------------------------------------------------------------
