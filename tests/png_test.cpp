#include <windows.h>
#include <gdiplus.h>
#include <shlwapi.h>

#include <string>

#include "check.h"
#include "game/png.h"

// Decoded by Windows, so that the compression is checked by an independent program.
static void CheckImage(int size, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    std::string data = png::Uniform(size, r, g, b, a);
    IStream* s = SHCreateMemStream((const BYTE*)data.data(), (UINT)data.size());
    {
        Gdiplus::Bitmap image(s);
        EQUAL((int)image.GetLastStatus(), (int)Gdiplus::Ok);
        EQUAL(image.GetWidth(), (UINT)size);
        EQUAL(image.GetHeight(), (UINT)size);
        for (int i : {0, size / 2, size - 1}) {
            Gdiplus::Color c;
            EQUAL((int)image.GetPixel(i, size - 1 - i, &c), (int)Gdiplus::Ok);
            EQUAL((int)c.GetR(), (int)r);
            EQUAL((int)c.GetG(), (int)g);
            EQUAL((int)c.GetB(), (int)b);
            EQUAL((int)c.GetA(), (int)a);
        }
    }
    s->Release();
}

TEST(png, images) {
    ULONG_PTR token;
    Gdiplus::GdiplusStartupInput in;
    EQUAL((int)Gdiplus::GdiplusStartup(&token, &in, nullptr), (int)Gdiplus::Ok);
    CheckImage(1, 1, 2, 3, 255);
    CheckImage(3, 200, 150, 144, 143);
    CheckImage(64, 255, 0, 128, 255);
    CheckImage(2048, 0, 0, 0, 0);  // the masks of a clean vehicle
    CheckImage(2048, 0, 0, 0, 255);
    Gdiplus::GdiplusShutdown(token);
}
