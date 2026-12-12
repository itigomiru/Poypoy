#pragma once

// ASCII-only.
// Minimal image decoder for PNG/JPG/BMP/TGA using GDI+ (present in the Windows SDK,
// no vcpkg needed since WIC/windowscodecs is unavailable). Produces straight-alpha
// RGBA8 bytes for upload to a D3D11 SRV. Kept D3D-free so it is easy to test headlessly.

#include <vector>

bool LoadTextureRGBA(const wchar_t* path,
                     std::vector<unsigned char>& rgba,
                     unsigned& width,
                     unsigned& height);
