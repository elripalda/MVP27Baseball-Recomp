// The player's disc image, whatever it is kept in: a plain .iso, a .chd (MAME's, through libchdr), a .cso or a .zso. All of them read like the plain one: any piece,
// from any thread. The game goes on reading it while it runs, so nothing is unpacked beforehand and nothing is written next to it.
#pragma once
#include "ee_context.h"
#include <memory>
#include <string>
#include <vector>

struct HostFile {                                              // a file, read at any place from any thread
#if defined(_WIN32)
    void* h = (void*)(intptr_t)-1;
#else
    int fd = -1;
#endif
    u64 size = 0;
    HostFile() = default; HostFile(const HostFile&) = delete; HostFile& operator=(const HostFile&) = delete; ~HostFile();
    bool open(const std::string& path);
    size_t at(u64 off, u8* d, size_t n) const;                 // how many bytes there were
};

struct DiscImage {
    u64 bytes = 0;                                             // of the disc, not of the file
    const char* kind = "ISO"; bool packed = false; std::string path;
    virtual ~DiscImage() {}
    virtual size_t at(u64 off, u8* d, size_t n) = 0;           // how many bytes it could give; less than asked for: the end, or a damaged place
};
std::shared_ptr<DiscImage> image_open(const std::string& path, std::string& why);      // nothing: why, a sentence for the player
u64 image_promised(DiscImage& d);                              // how large the disc says it is itself (0: it is none); an image with less than that is incomplete
