/* stb_vorbis 1.25 (plan F17 Task 1). It reads from memory only; the engine opens the files. */
#define STB_VORBIS_NO_STDIO
/* Nobody reads the comments, and the reader trusts their lengths: a file of 60 bytes can ask for 2 GB. */
#define STB_VORBIS_NO_COMMENTS
/* Not used: float samples only, and never a whole file by its own functions. */
#define STB_VORBIS_NO_INTEGER_CONVERSION
#define STB_VORBIS_NO_PUSHDATA_API

/* The code books of a file of 17 KB can ask for 700 MB. Every malloc of stb_vorbis is in a function with the decoder `f`, which
   counts what it has asked for; above the limit the file is an error (VORBIS_outofmem). Measured need of files of libvorbis
   (best quality, 2 to 8 channels, 44100 and 96000 Hz): 0.8 MB at most. */
#include <stdlib.h>
#if defined(_MSC_VER) || defined(__MINGW32__)
#include <malloc.h>
#endif
#define ENG_VORBIS_MEMORY (8u << 20)
#define malloc(size) ((size) > ENG_VORBIS_MEMORY || f->setup_memory_required > ENG_VORBIS_MEMORY ? NULL : (malloc)(size))
#include <stb_vorbis.c>
