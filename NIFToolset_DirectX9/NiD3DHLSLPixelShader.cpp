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

#include "NiD3DHLSLPixelShader.h"
#include "NiShaderConstantMapEntry.h"

NiImplementRTTI(NiD3DHLSLPixelShader, NiD3DPixelShader, NiTypeMask::NiD3DHLSLPixelShader);

//--------------------------------------------------------------------------------------------------
NiD3DHLSLPixelShader::~NiD3DHLSLPixelShader()
{
    NiFree(m_pcEntryPoint);
    NiFree(m_pcShaderTarget);

    if (m_pkConstantTable)
    {
        m_pkConstantTable->Release();
        m_pkConstantTable = NULL;
    }
}

//--------------------------------------------------------------------------------------------------
void NiD3DHLSLPixelShader::DestroyRendererData()
{
    if (m_pkConstantTable)
    {
        m_pkConstantTable->Release();
        m_pkConstantTable = NULL;
    }

    NiD3DPixelShader::DestroyRendererData();
}

//--------------------------------------------------------------------------------------------------
void NiD3DHLSLPixelShader::RecreateRendererData()
{
    // Constant table will be replaced by NiD3DShaderProgramCreatorHLSL.
    NiD3DPixelShader::RecreateRendererData();
}

//--------------------------------------------------------------------------------------------------
bool NiD3DHLSLPixelShader::SetShaderConstant(
    NiShaderConstantMapEntry* pkEntry, const void* pvDataSource,
    unsigned int)
{
    if (m_pkConstantTable == NULL || m_pkD3DDevice == NULL)
        return false;

    if (pvDataSource == NULL)
        pvDataSource = pkEntry->GetDataSource();

    if (false == pkEntry->GetVariableHookupValid())
    {
        NiFixedString kVariableName = pkEntry->GetVariableName();
        if (!kVariableName.Exists())
        {
            // If setting constants here, use register instead of key name
            kVariableName = pkEntry->GetKey();
            pkEntry->SetVariableName(kVariableName);
        }

        D3DXHANDLE pkVariable = m_pkConstantTable->GetConstantByName(NULL,
            kVariableName);

        if (pkVariable)
        {
            D3DXCONSTANT_DESC kDesc;
            unsigned int uiCount = 1;
            HRESULT hr =
                m_pkConstantTable->GetConstantDesc(
                pkVariable, &kDesc, &uiCount);
            EE_UNUSED_ARG(hr);
            EE_ASSERT(SUCCEEDED(hr) && uiCount == 1);

            pkEntry->SetShaderRegister(kDesc.RegisterIndex);
            pkEntry->SetRegisterCount(kDesc.RegisterCount);
            pkEntry->SetRegisterSet(kDesc.RegisterSet);
            pkEntry->SetVariableHookupValid(true);

            if (kDesc.Class == D3DXPC_MATRIX_COLUMNS)
                pkEntry->SetColumnMajor(true);
        }
        else
        {
            NiD3DRenderer::Warning(
                "NiD3DHLSLPixelShader::SetShaderConstant"
                " - %s - variable %s not found\n", m_pszName, kVariableName);
            return false;
        }
    }

    bool bReturn = false;

    // Read the attribute type once: each IsXXX() call goes through
    // GetAttributeType() and the static table (3 calls per test in Debug).
    const NiShaderAttributeDesc::AttributeType eType =
        pkEntry->GetAttributeType();

    if ((eType == NiShaderAttributeDesc::ATTRIB_TYPE_MATRIX3) || (eType == NiShaderAttributeDesc::ATTRIB_TYPE_MATRIX4))
    {
#if defined(NIDEBUG)
        D3DXHANDLE pkVariable = m_pkConstantTable->GetConstantByName(NULL,
            pkEntry->GetVariableName());
        D3DXCONSTANT_DESC kDesc;
        unsigned int uiCount = 1;
        m_pkConstantTable->GetConstantDesc(
            pkVariable, &kDesc, &uiCount);
        EE_ASSERT(
            (kDesc.RegisterSet == D3DXRS_FLOAT4 &&
            kDesc.Class == D3DXPC_MATRIX_COLUMNS &&
            kDesc.Type == D3DXPT_FLOAT &&
            pkEntry->GetColumnMajor()) ||
            (kDesc.RegisterSet == D3DXRS_FLOAT4 &&
            kDesc.Class == D3DXPC_MATRIX_ROWS &&
            kDesc.Type == D3DXPT_FLOAT &&
            !pkEntry->GetColumnMajor()));
#endif //#if defined(NIDEBUG)

        unsigned int uiRegSizeOfMatrix = 4;
        unsigned int uiNumMatrices = 1;

        D3DXALIGNEDMATRIX kMat;
        const float* pfTarget = NULL;
        bReturn = true;

        if ((NiShaderConstantMapEntry::SCME_MAP_MASK &
            pkEntry->GetFlags()) == NiShaderConstantMapEntry::SCME_MAP_OBJECT)
        {
            uiNumMatrices = (pkEntry->GetInternal() &
                NiShaderConstantMapEntry::SCME_OBJECT_COUNT_MASK) >>
                NiShaderConstantMapEntry::SCME_OBJECT_COUNT_SHIFT;
        }
        else
        {
            if ((eType == NiShaderAttributeDesc::ATTRIB_TYPE_MATRIX3) || pkEntry->GetRegisterCount() == 3)
                uiRegSizeOfMatrix = 3;

            uiNumMatrices = pkEntry->GetRegisterCount() / uiRegSizeOfMatrix;
        }

        unsigned int uiRegsPerMat = pkEntry->GetRegisterCount() / uiNumMatrices;
        for (unsigned int i = 0; i < uiNumMatrices; ++i)
        {
            CONST D3DXMATRIX* pkMatrix =
                (CONST D3DXMATRIX*)&((NiUInt8*)pvDataSource)[
                i * uiRegSizeOfMatrix * sizeof(float) * 4];
            if (pkEntry->GetColumnMajor())
            {
                D3DXMatrixTranspose(&kMat, pkMatrix);
                pfTarget = (const float*)&kMat;
            }
            else
            {
                pfTarget = (const float*)pkMatrix;
            }

            if (!m_pkD3DRenderState->SetPixelShaderConstantF(
                pkEntry->GetShaderRegister() + uiRegSizeOfMatrix * i,
                pfTarget, uiRegsPerMat))
            {
                bReturn = false;
            }
        }
    }
    else if ((eType == NiShaderAttributeDesc::ATTRIB_TYPE_POINT2) ||
        (eType == NiShaderAttributeDesc::ATTRIB_TYPE_POINT3) ||
        (eType == NiShaderAttributeDesc::ATTRIB_TYPE_POINT4) ||
        (eType == NiShaderAttributeDesc::ATTRIB_TYPE_COLOR))
    {
#if defined(NIDEBUG)
        D3DXHANDLE pkVariable = m_pkConstantTable->GetConstantByName(NULL,
            pkEntry->GetVariableName());
        D3DXCONSTANT_DESC kDesc;
        unsigned int uiCount = 1;
        m_pkConstantTable->GetConstantDesc(
            pkVariable, &kDesc, &uiCount);
        // Vector or scalar can set a float, though only 1 value will apply
        EE_ASSERT(kDesc.RegisterSet == D3DXRS_FLOAT4 &&
            (kDesc.Class == D3DXPC_VECTOR ||
            kDesc.Class == D3DXPC_SCALAR) &&
            kDesc.Type == D3DXPT_FLOAT);
#endif //#if defined(NIDEBUG)

        if (m_pkD3DRenderState->SetPixelShaderConstantF(
            pkEntry->GetShaderRegister(), (const float*)pvDataSource,
            pkEntry->GetRegisterCount()))
        {
            bReturn = true;
        }
    }
    else if ((eType == NiShaderAttributeDesc::ATTRIB_TYPE_FLOAT))
    {
#if defined(NIDEBUG)
        D3DXHANDLE pkVariable = m_pkConstantTable->GetConstantByName(NULL,
            pkEntry->GetVariableName());
        D3DXCONSTANT_DESC kDesc;
        unsigned int uiCount = 1;
        m_pkConstantTable->GetConstantDesc(
            pkVariable, &kDesc, &uiCount);
        EE_ASSERT(kDesc.RegisterSet == D3DXRS_FLOAT4 &&
            kDesc.Class == D3DXPC_SCALAR &&
            kDesc.Type == D3DXPT_FLOAT);
#endif //#if defined(NIDEBUG)

        if (m_pkD3DRenderState->SetPixelShaderConstantF(
            pkEntry->GetShaderRegister(), (const float*)pvDataSource,
            pkEntry->GetRegisterCount()))
        {
            bReturn = true;
        }
    }
    else if ((eType == NiShaderAttributeDesc::ATTRIB_TYPE_UNSIGNEDINT))
    {
#if defined(NIDEBUG)
        D3DXHANDLE pkVariable = m_pkConstantTable->GetConstantByName(NULL,
            pkEntry->GetVariableName());
        D3DXCONSTANT_DESC kDesc;
        unsigned int uiCount = 1;
        m_pkConstantTable->GetConstantDesc(
            pkVariable, &kDesc, &uiCount);

        EE_ASSERT(kDesc.RegisterSet == (int)pkEntry->GetRegisterSet() &&
            kDesc.Class == D3DXPC_SCALAR &&
            kDesc.Type == D3DXPT_INT &&
            uiCount == 1);
#endif //#if defined(NIDEBUG)

        if (pkEntry->GetRegisterSet() == D3DXRS_FLOAT4)
        {
            float fValue = (float)*((const int*)pvDataSource);
            return m_pkD3DRenderState->SetPixelShaderConstantF(
                pkEntry->GetShaderRegister(), &fValue,
                pkEntry->GetRegisterCount());
        }
        if (pkEntry->GetRegisterSet() == D3DXRS_INT4)
        {
            return m_pkD3DRenderState->SetPixelShaderConstantI(
                pkEntry->GetShaderRegister(), (const int*)pvDataSource,
                pkEntry->GetRegisterCount());
        }
    }
    else if ((eType == NiShaderAttributeDesc::ATTRIB_TYPE_BOOL))
    {
#if defined(NIDEBUG)
        D3DXHANDLE pkVariable = m_pkConstantTable->GetConstantByName(NULL,
            pkEntry->GetVariableName());
        D3DXCONSTANT_DESC kDesc;
        unsigned int uiCount = 1;
        m_pkConstantTable->GetConstantDesc(
            pkVariable, &kDesc, &uiCount);

        EE_ASSERT(kDesc.RegisterSet == (int)pkEntry->GetRegisterSet() &&
            kDesc.Class == D3DXPC_SCALAR &&
            kDesc.Type == D3DXPT_BOOL &&
            uiCount == 1);
#endif //#if defined(NIDEBUG)

        if (pkEntry->GetRegisterSet() == D3DXRS_FLOAT4)
        {
            float fValue = (float)*((const BOOL*)pvDataSource);
            return m_pkD3DRenderState->SetPixelShaderConstantF(
                pkEntry->GetShaderRegister(), &fValue,
                pkEntry->GetRegisterCount());
        }
        else if (pkEntry->GetRegisterSet() == D3DXRS_BOOL)
        {
            return m_pkD3DRenderState->SetPixelShaderConstantB(
                pkEntry->GetShaderRegister(), (const BOOL*)pvDataSource,
                pkEntry->GetRegisterCount());
        }
    }
    else
    {
        EE_ASSERT((eType == NiShaderAttributeDesc::ATTRIB_TYPE_STRING) || (eType == NiShaderAttributeDesc::ATTRIB_TYPE_TEXTURE));
    }

    return bReturn;
}

//--------------------------------------------------------------------------------------------------
bool NiD3DHLSLPixelShader::SetShaderConstantArray(
    NiShaderConstantMapEntry* pkEntry,
    const void* pvDataSource,
    unsigned int uiNumEntries,
    unsigned int uiRegistersPerEntry,
    const unsigned short* pusReorderArray)
{
    if (m_pkConstantTable == NULL || m_pkD3DDevice == NULL)
        return false;

    if (pvDataSource == NULL)
        pvDataSource = pkEntry->GetDataSource();

    D3DXHANDLE pkVariable;
    D3DXCONSTANT_DESC kDesc;
    if (false == pkEntry->GetVariableHookupValid())
    {
        NiFixedString kVariableName = pkEntry->GetVariableName();
        if (!kVariableName.Exists())
        {
            // If setting constants here, use register instead of key name
            kVariableName = pkEntry->GetKey();
            pkEntry->SetVariableName(kVariableName);
        }

        pkVariable = m_pkConstantTable->GetConstantByName(NULL, kVariableName);
        if (pkVariable)
        {
            unsigned int uiCount = 1;
            HRESULT hr =
                m_pkConstantTable->GetConstantDesc(pkVariable,
                &kDesc, &uiCount);
            EE_UNUSED_ARG(hr);
            EE_ASSERT(SUCCEEDED(hr) && uiCount == 1);

            EE_ASSERT(uiNumEntries <= kDesc.Elements);
            EE_ASSERT(kDesc.RegisterSet == D3DXRS_FLOAT4 &&
                kDesc.Type == D3DXPT_FLOAT);

            pkEntry->SetShaderRegister(kDesc.RegisterIndex);
            pkEntry->SetRegisterCount(kDesc.RegisterCount);
            pkEntry->SetRegisterSet(kDesc.RegisterSet);
            pkEntry->SetVariableHookupValid(true);

            EE_ASSERT(kDesc.Elements * uiRegistersPerEntry ==
                kDesc.RegisterCount);
        }
        else
        {
            NiD3DRenderer::Warning(
                "NiD3DHLSLPixelShader::SetShaderConstantArray"
                " - %s - variable %s not found\n", m_pszName, kVariableName);
            return false;
        }
    }
    else
    {
        pkVariable = m_pkConstantTable->GetConstantByName(NULL,
            pkEntry->GetVariableName());
        EE_ASSERT(pkVariable);

        unsigned int uiCount = 1;
        HRESULT hr =
            m_pkConstantTable->GetConstantDesc(
            pkVariable, &kDesc, &uiCount);
        EE_UNUSED_ARG(hr);
        EE_ASSERT(SUCCEEDED(hr) && uiCount == 1);
        EE_ASSERT(kDesc.RegisterSet == D3DXRS_FLOAT4 &&
            kDesc.Type == D3DXPT_FLOAT);
    }

    // adjust number of entries based on register count
    //  This number may differ because the shader program may not use all
    //  array entries and thus not allocate registers for the entire array.
    uiNumEntries = pkEntry->GetRegisterCount()/uiRegistersPerEntry;

    bool bNeedsTranspose = (kDesc.Class == D3DXPC_MATRIX_COLUMNS);

    if (pusReorderArray)
    {
        unsigned int uiBaseRegister = pkEntry->GetShaderRegister();
        EE_ASSERT(uiBaseRegister + uiRegistersPerEntry <=
            pkEntry->GetShaderRegister() +  pkEntry->GetRegisterCount());

        for (unsigned int i = 0; i < uiNumEntries; i++)
        {
            EE_ASSERT(uiBaseRegister + uiRegistersPerEntry <=
                pkEntry->GetShaderRegister() + pkEntry->GetRegisterCount());
            unsigned short usNewIndex = pusReorderArray[i];

#if defined(NIDEBUG)
            D3DXHANDLE pkEntryHandle = m_pkConstantTable->GetConstantElement(
                pkVariable, i);
            EE_ASSERT(pkEntryHandle);

            unsigned int uiCount = 1;
            HRESULT hr = m_pkConstantTable->GetConstantDesc(
                pkEntryHandle, &kDesc, &uiCount);
            EE_ASSERT(SUCCEEDED(hr) && uiCount == 1);

            EE_ASSERT(
                kDesc.RegisterIndex == uiBaseRegister &&
                kDesc.RegisterCount == uiRegistersPerEntry);
#endif //#if defined(NIDEBUG)

            D3DXALIGNEDMATRIX kMat;
            const float* pfEntryData = ((const float*)pvDataSource) +
                (usNewIndex * uiRegistersPerEntry * 4);
            if (bNeedsTranspose)
            {
                D3DXMatrixTranspose(&kMat, (CONST D3DXMATRIX*)(pfEntryData));
                pfEntryData = (const float*)&kMat;
            }

            if (!m_pkD3DRenderState->SetPixelShaderConstantF(uiBaseRegister,
                pfEntryData, uiRegistersPerEntry))
            {
                return false;
            }

            uiBaseRegister += uiRegistersPerEntry;
        }
    }
    else
    {
        // set registers
        unsigned int uiBaseRegister = pkEntry->GetShaderRegister();
        EE_ASSERT(uiBaseRegister + uiRegistersPerEntry <=
            pkEntry->GetShaderRegister() +  pkEntry->GetRegisterCount());

        const float* pfDataSourceIterator = (const float*)pvDataSource;
        for (unsigned int i = 0; i < uiNumEntries; i++)
        {
#if defined(NIDEBUG)
            D3DXHANDLE pkEntryHandle =
                m_pkConstantTable->GetConstantElement(pkVariable, i);
            EE_ASSERT(pkEntryHandle);

            unsigned int uiCount = 1;
            HRESULT hr = m_pkConstantTable->GetConstantDesc(
                pkEntryHandle, &kDesc, &uiCount);
            EE_ASSERT(SUCCEEDED(hr) && uiCount == 1);

            EE_ASSERT(kDesc.RegisterIndex == uiBaseRegister &&
                kDesc.RegisterCount == uiRegistersPerEntry);
#endif //#if defined(NIDEBUG)

            D3DXALIGNEDMATRIX kMat;
            const float* pfEntryData = pfDataSourceIterator;
            if (bNeedsTranspose)
            {
                D3DXMatrixTranspose(&kMat, (CONST D3DXMATRIX*)(pfEntryData));
                pfEntryData = (const float*)&kMat;
            }

            if (!m_pkD3DRenderState->SetPixelShaderConstantF(
                uiBaseRegister, pfEntryData, uiRegistersPerEntry))
            {
                return false;
            }

            uiBaseRegister += uiRegistersPerEntry;
            pfDataSourceIterator += uiRegistersPerEntry * 4;
        }
    }

    return true;
}

//--------------------------------------------------------------------------------------------------
unsigned int NiD3DHLSLPixelShader::GetVariableCount()
{
    if (!m_pkConstantTable)
        return 0;

    D3DXCONSTANTTABLE_DESC kDesc;
    if (SUCCEEDED(m_pkConstantTable->GetDesc(&kDesc)))
        return kDesc.Constants;
    else
        return 0;
}

//--------------------------------------------------------------------------------------------------
const char* NiD3DHLSLPixelShader::GetVariableName(unsigned int uiIndex)
{
    EE_ASSERT(uiIndex < GetVariableCount());
    D3DXHANDLE hConstant = m_pkConstantTable->GetConstant(NULL, uiIndex);

    if (hConstant == NULL)
        return NULL;

    D3DXCONSTANT_DESC kDesc;
    unsigned int uiCount = 1;
    if (FAILED(m_pkConstantTable->GetConstantDesc(hConstant, &kDesc,
        &uiCount)) || uiCount == 0)
    {
        return NULL;
    }

    return kDesc.Name;
}

//--------------------------------------------------------------------------------------------------
