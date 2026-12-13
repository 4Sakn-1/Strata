/* Implementation unit for miniaudio, with Ogg Vorbis decoding through stb_vorbis. */

/* stb_vorbis must be declared before miniaudio's implementation to enable Vorbis decoding. */
#define STB_VORBIS_HEADER_ONLY
#include "extras/stb_vorbis.c"

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

/* The stb_vorbis implementation must come after the implementation of miniaudio. */
#undef STB_VORBIS_HEADER_ONLY
#include "extras/stb_vorbis.c"
