/* libchdr (BSD) in one file, with its own copies of LZMA, miniz, zstd (decoder) and dr_flac. dr_flac stays inside: the runtime has one of its own. */
#define DRFLAC_API static
#include "unity.c"
