#include "NiBgfxDataStreamFactory.h"

#include <NiToolDataStream.h>

NiBgfxDataStreamFactory::NiBgfxDataStreamFactory()
{
    NiDataStream::SetFactory(this);
}

NiBgfxDataStreamFactory::~NiBgfxDataStreamFactory()
{
    // Do not tear down a factory installed by another renderer after us.
    if (NiDataStream::GetFactory() == this)
        NiDataStream::SetFactory(nullptr);
}

NiDataStream* NiBgfxDataStreamFactory::CreateDataStreamImpl(
    const NiDataStreamElementSet& elements,
    NiUInt32 count,
    NiUInt8 accessMask,
    NiDataStream::Usage usage)
{
    return NiNew NiToolDataStream(elements, count, accessMask, usage);
}

NiDataStream* NiBgfxDataStreamFactory::CreateDataStreamImpl(
    NiUInt8 accessMask,
    NiDataStream::Usage usage,
    bool canOverrideAccessMask)
{
    (void)canOverrideAccessMask;
    return NiNew NiToolDataStream(accessMask, usage);
}
