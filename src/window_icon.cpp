/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The game window's icon (title bar, taskbar, Alt+Tab), read at run time from the
 * player's own files: the first trophy's picture (the "TM" skull, readable at 16
 * pixels), else PS3_GAME/ICON0.PNG (the wide logo). Nothing of the game is built
 * into the exe or kept in this repository. Without the files: no icon. */
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <shobjidl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>

/* A whole file, or [off, off+size) of it when size is not 0. */
static std::vector<uint8_t> read_part(const std::string& path, uint64_t off = 0, uint64_t size = 0)
{
    std::vector<uint8_t> v;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return v;
    _fseeki64(f, 0, SEEK_END);
    const uint64_t len = (uint64_t)_ftelli64(f);
    if (!size && off < len) size = len - off;
    if (size && size <= (16u << 20) && off <= len && size <= len - off) {
        v.resize((size_t)size);
        _fseeki64(f, (long long)off, SEEK_SET);
        if (fread(v.data(), 1, v.size(), f) != v.size()) v.clear();
    }
    fclose(f);
    return v;
}

static uint64_t be(const uint8_t* p, int n)
{
    uint64_t v = 0;
    while (n--) v = v << 8 | *p++;
    return v;
}

/* TROP000.PNG out of PS3_GAME/TROPDIR/<id>/TROPHY.TRP: a 64-byte header (entry
 * count at 0x10), then 64-byte entries (name, offset at 0x20, size at 0x28). */
static std::vector<uint8_t> trophy_picture(const std::string& root)
{
    const std::string dir = root + "/PS3_GAME/TROPDIR/";
    std::vector<uint8_t> png;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "NPWR*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return png;
    do {
        const std::string trp = dir + fd.cFileName + "/TROPHY.TRP";
        const std::vector<uint8_t> head = read_part(trp, 0, 64);
        if (head.size() != 64 || be(head.data(), 4) != 0xDCA24D00u) continue;
        const uint64_t count = be(&head[0x10], 4);
        if (!count || count > 4096) continue;
        const std::vector<uint8_t> dirv = read_part(trp, 64, count * 64);
        for (size_t i = 0; i + 64 <= dirv.size() && png.empty(); i += 64)
            if (!strncmp((const char*)&dirv[i], "TROP000.PNG", 32)) {
                const uint64_t size = be(&dirv[i + 0x28], 8);
                if (size) png = read_part(trp, be(&dirv[i + 0x20], 8), size);
            }
    } while (png.empty() && FindNextFileA(h, &fd));
    FindClose(h);
    return png;
}

struct IconPic { UINT w = 0, h = 0; std::vector<uint8_t> px; };   /* BGRA, premultiplied */

static bool load_png(std::vector<uint8_t>& file, IconPic& out)
{
    if (file.empty()) return false;
    IWICStream* stream = nullptr;
    IWICImagingFactory* fac = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&fac));
    if (SUCCEEDED(hr)) hr = fac->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromMemory(file.data(), (DWORD)file.size());
    if (SUCCEEDED(hr)) hr = fac->CreateDecoderFromStream(stream, nullptr,
                                                         WICDecodeMetadataCacheOnDemand, &dec);
    if (SUCCEEDED(hr)) hr = dec->GetFrame(0, &frame);
    if (SUCCEEDED(hr)) hr = fac->CreateFormatConverter(&conv);
    if (SUCCEEDED(hr)) hr = conv->Initialize(frame, GUID_WICPixelFormat32bppPBGRA,
                                             WICBitmapDitherTypeNone, nullptr, 0.0,
                                             WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr)) hr = conv->GetSize(&out.w, &out.h);
    if (SUCCEEDED(hr) && (!out.w || !out.h || out.w > 4096 || out.h > 4096)) hr = E_FAIL;
    if (SUCCEEDED(hr)) {
        out.px.resize((size_t)out.w * out.h * 4);
        hr = conv->CopyPixels(nullptr, out.w * 4, (UINT)out.px.size(), out.px.data());
    }
    if (conv) conv->Release();
    if (frame) frame->Release();
    if (dec) dec->Release();
    if (stream) stream->Release();
    if (fac) fac->Release();
    return SUCCEEDED(hr);
}

/* The visible part of the picture, centred in a size x size icon (area average). */
static HICON make_icon(const IconPic& p, int size)
{
    int x0 = (int)p.w, y0 = (int)p.h, x1 = 0, y1 = 0;
    for (int y = 0; y < (int)p.h; y++)
        for (int x = 0; x < (int)p.w; x++)
            if (p.px[((size_t)y * p.w + x) * 4 + 3] >= 128) {
                x0 = std::min(x0, x); x1 = std::max(x1, x + 1);
                y0 = std::min(y0, y); y1 = std::max(y1, y + 1);
            }
    if (x0 >= x1 || y0 >= y1) return nullptr;
    const double step = (double)std::max(x1 - x0, y1 - y0) / size;   /* source pixels per icon pixel */
    const double ox = (x0 + x1 - step * size) / 2, oy = (y0 + y1 - step * size) / 2;

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP color = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    const std::vector<uint8_t> zero((size_t)((size + 15) / 16 * 2) * size, 0);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, zero.data());
    HICON icon = nullptr;
    if (color && mask) {
        uint8_t* d = (uint8_t*)bits;
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++, d += 4) {
                const double l = ox + x * step, r = l + step, t = oy + y * step, b = t + step;
                double sum[4] = {};
                for (int sy = std::max(0, (int)t); sy < (int)p.h && sy < b; sy++)
                    for (int sx = std::max(0, (int)l); sx < (int)p.w && sx < r; sx++) {
                        const double cw = std::min(r, sx + 1.0) - std::max(l, (double)sx);
                        const double ch = std::min(b, sy + 1.0) - std::max(t, (double)sy);
                        if (cw <= 0 || ch <= 0) continue;
                        const uint8_t* s = &p.px[((size_t)sy * p.w + sx) * 4];
                        for (int c = 0; c < 4; c++) sum[c] += s[c] * cw * ch;
                    }
                /* icons take straight alpha */
                const double a = sum[3];
                for (int c = 0; c < 3; c++)
                    d[c] = a > 0 ? (uint8_t)std::min(255.0, sum[c] * 255.0 / a + 0.5) : 0;
                d[3] = (uint8_t)std::min(255.0, a / (step * step) + 0.5);
            }
        ICONINFO ii = {};
        ii.fIcon = TRUE;
        ii.hbmColor = color;
        ii.hbmMask = mask;
        icon = CreateIconIndirect(&ii);
    }
    if (color) DeleteObject(color);
    if (mask) DeleteObject(mask);
    return icon;
}

/* Call before the window is made. With an identity of its own the taskbar shows
 * the window's icon; without one it shows the exe file's, which has none. */
extern "C" void tm_window_identity(void)
{
    SetCurrentProcessExplicitAppUserModelID(L"ScrapyardEngine.Game");
}

/* Call on the thread that made the window. The icons live as long as the process. */
extern "C" void tm_set_window_icon(void* hwnd, const char* vfs_root)
{
    if (!hwnd || !vfs_root) return;
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IconPic pic;
    const char* from = "trophy picture";
    std::vector<uint8_t> png = trophy_picture(vfs_root);
    bool ok = load_png(png, pic);
    if (!ok) {
        from = "ICON0.PNG";
        png = read_part(std::string(vfs_root) + "/PS3_GAME/ICON0.PNG");
        ok = load_png(png, pic);
    }
    if (SUCCEEDED(co)) CoUninitialize();
    HICON big = ok ? make_icon(pic, GetSystemMetrics(SM_CXICON)) : nullptr;
    HICON sml = ok ? make_icon(pic, GetSystemMetrics(SM_CXSMICON)) : nullptr;
    if (big) SendMessageW((HWND)hwnd, WM_SETICON, ICON_BIG, (LPARAM)big);
    if (sml) SendMessageW((HWND)hwnd, WM_SETICON, ICON_SMALL, (LPARAM)sml);
    fprintf(stderr, "[icon] %s\n", big && sml ? from : "no usable picture, no window icon");
}
#endif
