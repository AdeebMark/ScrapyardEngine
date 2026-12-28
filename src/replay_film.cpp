/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The replay's film file (replay_film.h). */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <strmif.h>
#include <codecapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "replay_film.h"
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "propsys.lib")
using Microsoft::WRL::ComPtr;
namespace {
struct Mf { HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED), mf = MFStartup(MF_VERSION, MFSTARTUP_LITE); ~Mf() { if (SUCCEEDED(mf)) MFShutdown(); if (SUCCEEDED(co)) CoUninitialize(); } };
LONGLONG ticks(double s) { return (LONGLONG)std::llround(s * 1e7); }
std::string hex(const char* what, HRESULT hr) { char b[96]; snprintf(b, sizeof b, "%s failed (%08lX)", what, (unsigned long)hr); return b; }
void colours(IMFMediaType* t) { t->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709); t->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709); t->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709); t->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235); }
}

struct FilmWriter::Impl { Mf mf; ComPtr<IMFSinkWriter> w; DWORD v = 0, a = 0; int W = 0, H = 0, fps = 60; bool ok = false, any = false; };
FilmWriter::FilmWriter() : d(new Impl) {}
FilmWriter::~FilmWriter() = default;
bool FilmWriter::open(const std::wstring& path, int w, int h, int fps)
{
    d->W = w; d->H = h; d->fps = fps;
    for (int hardware = 1; hardware >= 0; hardware--) {
        d->w.Reset(); ComPtr<IMFAttributes> at; ComPtr<IMFMediaType> out, in, aout, ain; HRESULT hr = MFCreateAttributes(&at, 3); const char* what = "attributes";
        const auto step = [&](const char* n, HRESULT r) { if (SUCCEEDED(hr)) { what = n; hr = r; } return SUCCEEDED(hr); };
        if (!step(what, hr)) { how = hex(what, hr); return false; }
        at->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, hardware); at->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, 1); at->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
        MFCreateMediaType(&out); MFCreateMediaType(&in); MFCreateMediaType(&aout); MFCreateMediaType(&ain);
        const UINT32 rate = (UINT32)std::min(20e6, (double)w * h * fps * .1);      /* 12 Mbit/s for 1920x1080 at 60 */
        for (IMFMediaType* t : { out.Get(), in.Get() }) { t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); MFSetAttributeSize(t, MF_MT_FRAME_SIZE, w, h); MFSetAttributeRatio(t, MF_MT_FRAME_RATE, fps, 1); MFSetAttributeRatio(t, MF_MT_PIXEL_ASPECT_RATIO, 1, 1); t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive); colours(t); }
        out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264); out->SetUINT32(MF_MT_AVG_BITRATE, rate); out->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High); out->SetUINT32(MF_MT_MAX_KEYFRAME_SPACING, fps);
        in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12); in->SetUINT32(MF_MT_DEFAULT_STRIDE, w); in->SetUINT32(MF_MT_FIXED_SIZE_SAMPLES, 1); in->SetUINT32(MF_MT_SAMPLE_SIZE, w * h * 3 / 2);
        for (IMFMediaType* t : { aout.Get(), ain.Get() }) { t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000); t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2); t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16); }
        aout->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC); aout->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
        ain->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM); ain->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4); ain->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 192000);
        if (step("creating the file", MFCreateSinkWriterFromURL(path.c_str(), nullptr, at.Get(), &d->w)) && step("H.264", d->w->AddStream(out.Get(), &d->v)) && step("AAC", d->w->AddStream(aout.Get(), &d->a)) &&
            step("the picture's format", d->w->SetInputMediaType(d->v, in.Get(), nullptr)) && step("the sound's format", d->w->SetInputMediaType(d->a, ain.Get(), nullptr))) {
            ComPtr<ICodecAPI> c; if (SUCCEEDED(d->w->GetServiceForStream(d->v, GUID_NULL, IID_PPV_ARGS(&c)))) { VARIANT v = {}; v.vt = VT_UI4; v.ulVal = fps; c->SetValue(&CODECAPI_AVEncMPVGOPSize, &v); }
            step("the start", d->w->BeginWriting());
        }
        if (SUCCEEDED(hr)) {
            how = "software"; ComPtr<IMFSinkWriterEx> ex; GUID cat; ComPtr<IMFTransform> t;
            if (SUCCEEDED(d->w.As(&ex))) for (DWORD i = 0; SUCCEEDED(ex->GetTransformForStream(d->v, i, &cat, &t)); i++, t.Reset()) if (cat == MFT_CATEGORY_VIDEO_ENCODER) {
                ComPtr<IMFAttributes> x; UINT32 n = 0; WCHAR name[128] = L""; if (SUCCEEDED(t->GetAttributes(&x)) && x && SUCCEEDED(x->GetString(MFT_FRIENDLY_NAME_Attribute, name, 128, &n))) { char b[160]; snprintf(b, sizeof b, "%ls", name); how = b; } else if (hardware && x && SUCCEEDED(x->GetStringLength(MFT_ENUM_HARDWARE_URL_Attribute, &n))) how = "hardware"; }
            return d->ok = true;
        }
        how = hex(what, hr);
    }
    d->w.Reset(); return false;
}
static bool put(IMFSinkWriter* w, DWORD stream, const void* data, DWORD bytes, double at, double length)
{
    ComPtr<IMFMediaBuffer> b; ComPtr<IMFSample> s; BYTE* p = nullptr;
    if (FAILED(MFCreateMemoryBuffer(bytes, &b)) || FAILED(b->Lock(&p, nullptr, nullptr))) return false;
    memcpy(p, data, bytes); b->Unlock(); b->SetCurrentLength(bytes);
    return SUCCEEDED(MFCreateSample(&s)) && SUCCEEDED(s->AddBuffer(b.Get())) && SUCCEEDED(s->SetSampleTime(ticks(at))) && SUCCEEDED(s->SetSampleDuration(ticks(length))) && SUCCEEDED(w->WriteSample(stream, s.Get()));
}
bool FilmWriter::video(const uint8_t* nv12, double at) { if (!d->ok) return false; d->any = true; return d->ok = put(d->w.Get(), d->v, nv12, (DWORD)(d->W * d->H * 3 / 2), at, 1. / d->fps); }
bool FilmWriter::sound(const float* s, int n, double at)
{
    if (!d->ok) return false;
    std::vector<int16_t> v((size_t)n * 2); for (int i = 0; i < n * 2; i++) v[i] = (int16_t)std::lround(std::clamp(s[i], -1.f, 1.f) * 32767);
    return d->ok = put(d->w.Get(), d->a, v.data(), (DWORD)n * 4, at, n / 48000.);
}
bool FilmWriter::close() { if (!d->w) return false; const HRESULT hr = d->any ? d->w->Finalize() : E_FAIL; const bool ok = d->ok && SUCCEEDED(hr); if (!ok) how = hex("finishing the file", hr); d->w.Reset(); d->ok = false; return ok; }

struct FilmReader::Impl { Mf mf; ComPtr<IMFSourceReader> r; int pitch = 0, coded = 0, left = 0, top = 0; };
FilmReader::FilmReader() : d(new Impl) {}
FilmReader::~FilmReader() = default;
static bool format(FilmReader& f)
{
    ComPtr<IMFMediaType> t; UINT32 W = 0, H = 0, st = 0; auto& d = *f.d; if (FAILED(d.r->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &t)) || FAILED(MFGetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, &W, &H))) return false;
    d.pitch = SUCCEEDED(t->GetUINT32(MF_MT_DEFAULT_STRIDE, &st)) && (int)st > 0 ? (int)st : (int)W; d.coded = (int)H; f.w = (int)W; f.h = (int)H; d.left = d.top = 0;
    MFVideoArea a; if (SUCCEEDED(t->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*)&a, sizeof a, nullptr)) && a.Area.cx > 0 && a.Area.cy > 0) { f.w = a.Area.cx & ~1; f.h = a.Area.cy & ~1; d.left = a.OffsetX.value & ~1; d.top = a.OffsetY.value & ~1; }
    return f.w > 0 && f.h > 0;
}
bool FilmReader::open(const std::wstring& path)
{
    ComPtr<IMFMediaType> v, a; if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &d->r))) return false;
    MFCreateMediaType(&v); v->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); v->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    MFCreateMediaType(&a); a->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); a->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float); a->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000); a->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    if (FAILED(d->r->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, v.Get())) || !format(*this)) { d->r.Reset(); return false; }
    if (FAILED(d->r->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, a.Get()))) d->r->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, FALSE);
    PROPVARIANT p; PropVariantInit(&p); if (SUCCEEDED(d->r->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &p))) length = p.uhVal.QuadPart / 1e7;
    PropVariantClear(&p); return true;
}
bool FilmReader::seek(double at) { if (!d->r) return false; PROPVARIANT p; PropVariantInit(&p); p.vt = VT_I8; p.hVal.QuadPart = ticks(std::max(0., at)); return SUCCEEDED(d->r->SetCurrentPosition(GUID_NULL, p)); }
bool FilmReader::next(Piece& p, bool picture)
{
    p.kind = Piece::NOTHING; p.nv12.clear(); p.stereo.clear(); if (!d->r) return false;
    DWORD which = 0, flags = 0; LONGLONG t = 0; ComPtr<IMFSample> s; if (FAILED(d->r->ReadSample((DWORD)MF_SOURCE_READER_ANY_STREAM, 0, &which, &flags, &t, &s))) return false;
    ComPtr<IMFMediaType> mt; GUID major = {}; if (SUCCEEDED(d->r->GetCurrentMediaType(which, &mt))) mt->GetMajorType(&major);
    if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED && major == MFMediaType_Video) format(*this);
    if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { if (major == MFMediaType_Video) p.kind = Piece::END; return true; }
    if (!s) return true;
    p.at = t / 1e7; ComPtr<IMFMediaBuffer> b; BYTE* q = nullptr; DWORD n = 0;
    if (major == MFMediaType_Video && !picture) { p.kind = Piece::PICTURE; return true; }
    if (FAILED(s->ConvertToContiguousBuffer(&b)) || FAILED(b->Lock(&q, nullptr, &n))) return false;
    if (major == MFMediaType_Video) {
        if (n >= (DWORD)(d->pitch * d->coded * 3 / 2)) { p.kind = Piece::PICTURE; p.nv12.resize((size_t)w * h * 3 / 2);
            for (int y = 0; y < h; y++) memcpy(&p.nv12[(size_t)y * w], q + (size_t)(y + d->top) * d->pitch + d->left, w);
            for (int y = 0; y < h / 2; y++) memcpy(&p.nv12[(size_t)(h + y) * w], q + (size_t)(d->coded + y + d->top / 2) * d->pitch + d->left, w); }
    } else { p.kind = Piece::SOUND; p.stereo.resize(n / 4); memcpy(p.stereo.data(), q, n / 4 * 4); }
    b->Unlock(); return true;
}
#endif
