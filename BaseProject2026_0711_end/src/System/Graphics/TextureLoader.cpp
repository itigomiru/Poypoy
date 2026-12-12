// ASCII-only.
// GDI+-backed image decoder -> straight-alpha RGBA8. GDI+ init is process-wide.

#include "TextureLoader.h"

#include <gdiplus.h>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "gdi32.lib")

namespace {

struct GdiplusEnv {
    ULONG_PTR token = 0;
    bool      ok    = false;
    GdiplusEnv() {
        Gdiplus::GdiplusStartupInput input;
        ok = (Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok);
    }
    ~GdiplusEnv() { if(ok) { Gdiplus::GdiplusShutdown(token); } }
};

GdiplusEnv& Env()
{
    static GdiplusEnv env;   // initialized on first use, shut down at process exit
    return env;
}

}   // namespace

bool LoadTextureRGBA(const wchar_t* path,
                     std::vector<unsigned char>& rgba,
                     unsigned& width,
                     unsigned& height)
{
    rgba.clear();
    width = 0;
    height = 0;
    if(path == nullptr || !Env().ok) { return false; }

    Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromFile(path, FALSE);
    if(bmp == nullptr) { return false; }

    unsigned w = (unsigned)bmp->GetWidth();
    unsigned h = (unsigned)bmp->GetHeight();
    if(w == 0 || h == 0) { delete bmp; return false; }

    Gdiplus::BitmapData data{};
    Gdiplus::Rect rect(0, 0, w, h);
    // GDI+ converts the source pixel format (e.g. 24bpp JPEG) to 32bppARGB BGRA in Scan0.
    if(bmp->LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) != Gdiplus::Ok) {
        delete bmp;
        return false;
    }

    rgba.resize((size_t)w * h * 4);
    const unsigned char* src = (const unsigned char*)data.Scan0;
    const long pitch = data.Stride;
    for(unsigned y = 0; y < h; ++y) {
        const unsigned char* row = src + (size_t)y * pitch;
        unsigned char* dst = rgba.data() + (size_t)y * w * 4;
        for(unsigned x = 0; x < w; ++x) {
            const unsigned char B = row[x * 4 + 0];
            const unsigned char G = row[x * 4 + 1];
            const unsigned char R = row[x * 4 + 2];
            const unsigned char A = row[x * 4 + 3];
            dst[x * 4 + 0] = R;
            dst[x * 4 + 1] = G;
            dst[x * 4 + 2] = B;
            dst[x * 4 + 3] = A;
        }
    }

    bmp->UnlockBits(&data);
    delete bmp;
    width = w;
    height = h;
    return true;
}
