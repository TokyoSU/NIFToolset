#pragma once
#ifndef NIOPENALINCLUDE_H
#define NIOPENALINCLUDE_H

// Private to NIFToolset_Audio: the applications do not need the OpenAL headers.
#ifndef AL_LIBTYPE_STATIC
    #define AL_LIBTYPE_STATIC
#endif
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>

#endif
