/* The few entry points of Direct3D 12 the live renderer calls by name, as a table the title may replace before
 * rsx_live_draw_init / rsx_live_draw_prepare: a layer that makes the same objects on another API (Vulkan) goes under the
 * renderer that way. Everything else is called through the objects these make. Untouched, it is Microsoft's own.
 * Include behind d3d12.h, dxgi1_4.h and d3dcompiler.h. */
#ifndef RSX_D3D_API_H
#define RSX_D3D_API_H
#include <dxgi1_4.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Low latency by the graphics card's driver, on a foreign API; types of marks: NVIDIA's (0 start .. 5 shown), the frame's number goes with each. */
typedef struct {
    int (*can)(void); int (*set)(int on, int boost, unsigned min_interval_us); void (*sleep)(void); void (*mark)(unsigned long long frame, int type);
    unsigned (*report)(double* ms);       /* start of a frame to the end of its drawing: how many frames, and the sum */
} rsx_low_latency_t;
struct up_engine;
typedef struct {
    HRESULT (WINAPI* create_device)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
    HRESULT (WINAPI* serialize_root)(const D3D12_ROOT_SIGNATURE_DESC*, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob**, ID3DBlob**);
    HRESULT (WINAPI* compile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
    HRESULT (*create_swapchain)(IUnknown* queue, HWND, const DXGI_SWAP_CHAIN_DESC1*, IDXGISwapChain1**);   /* NULL: the DXGI factory's */
    int foreign;                          /* not Microsoft's: another library gets its device through what follows, or not at all */
    struct up_engine* const* engines;     /* foreign: DLSS, FSR and XeSS as 1, 2, 3 (rsx_upscale_engine.h), NULL: none, or not that one */
    const rsx_low_latency_t* latency;     /* foreign: NULL = none */
} rsx_d3d_api_t;
extern rsx_d3d_api_t g_rsx_d3d;
#ifdef __cplusplus
}
#endif
#ifndef RSX_D3D_API_PLAIN
#define D3D12CreateDevice(...)           g_rsx_d3d.create_device(__VA_ARGS__)
#define D3D12SerializeRootSignature(...) g_rsx_d3d.serialize_root(__VA_ARGS__)
#define D3DCompile(...)                  g_rsx_d3d.compile(__VA_ARGS__)
#endif
#endif
