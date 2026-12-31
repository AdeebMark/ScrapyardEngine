#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The upscalers for this PC: fetches the makers' own files from the makers' repositories on GitHub into sdk\\<name>.

    python tools/get_dlss.py [dlss] [fsr] [xess]     fetch what is missing, check all of it (nothing named: dlss)
    python tools/setup_game.py --build-only --dlss | --fsr | --xess     the same, then build the game with it (the launcher: Graphics)

One fixed release each, every file checked against its SHA-256. The files are NVIDIA's, AMD's and Intel's, under their licences
(LICENSE beside them): they stay on this PC and are never committed or passed on with this project. Without them everything
builds and runs, only without that upscaler."""
import hashlib, os, sys, urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
SETS = {      # name: (title, from, [(here, there, SHA-256)])
    'dlss': ('NVIDIA DLSS 310.9.16', 'https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16/', [
        ('LICENSE.txt', 'LICENSE.txt', 'd4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0'),
        ('include/nvsdk_ngx.h', 'include/nvsdk_ngx.h', 'dc38e7467cf415379c9d12ae1b6e4a494c453ed92720fb53e92aecb523e7b848'),
        ('include/nvsdk_ngx_defs.h', 'include/nvsdk_ngx_defs.h', 'ea23f33497cd274860d1c25a97644fce807dcb0037c594547203343103fad03e'),
        ('include/nvsdk_ngx_helpers.h', 'include/nvsdk_ngx_helpers.h', '5bcbadfe7478b802cf6d3aca4dc5ddd7d0889b99726e69c63f9e9bd555f44471'),
        ('include/nvsdk_ngx_helpers_cuda.h', 'include/nvsdk_ngx_helpers_cuda.h', 'f2851a76107bdf4fbcb7b261f3c35573c312d8ecb4bc18fb02d9e2cec7705042'),
        ('include/nvsdk_ngx_helpers_d3d.h', 'include/nvsdk_ngx_helpers_d3d.h', 'ec75224f36ed6580baaf250fa83620405ad81a1d98c2c436654a0c9cf6a6b8ba'),
        ('include/nvsdk_ngx_loader.h', 'include/nvsdk_ngx_loader.h', 'abdf5f66a692620538357d29fdf78e3e2a677ee8140b7a638962ecb766585e75'),
        ('include/nvsdk_ngx_params.h', 'include/nvsdk_ngx_params.h', '943bc8cc5cdae03b6303016fbad3183636f2335ae27a2d18776798c3b4efabbc'),
        ('include/nvsdk_ngx_vk.h', 'include/nvsdk_ngx_vk.h', '2d364ce7132881eb669e9498fd570d74cba563b1fbebc82c235f8e1ad2dd8b6d'),
        ('include/nvsdk_ngx_defs_vk.h', 'include/nvsdk_ngx_defs_vk.h', '0a24d0861ace7d6b9362a67b7f08bea1b33ea123c5ce730b19133de8a891d031'),
        ('include/nvsdk_ngx_helpers_vk.h', 'include/nvsdk_ngx_helpers_vk.h', 'c192bff72138f12f770db48e12c1d8f712dfc81ea0e8e055ebb27d8dd1b31623'),
        ('lib/nvsdk_ngx_d.lib', 'lib/Windows_x86_64/x64/nvsdk_ngx_d.lib', 'bc43df9ec032004fde681d3e3afd01cde239e03a0125b822e88674c84287f99c'),
        ('bin/nvngx_dlss.dll', 'lib/Windows_x86_64/rel/nvngx_dlss.dll', 'd00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e'),
    ]),
    'fsr': ('AMD FSR SDK 2.4.0', 'https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/', [
        ('LICENSE.md', 'Kits/FidelityFX/docs/license.md', '32357259b965d6a8001e9e508ba60eda6034027c5923a7d226ffbaff813c2bfb'),
        ('upscalers/include/ffx_upscale.h', 'Kits/FidelityFX/upscalers/include/ffx_upscale.h', '13091e7fe5fd9c82b1fb7c044b9f08f664d9653f599d2ea500738709236fca4d'),
        ('api/include/ffx_api.h', 'Kits/FidelityFX/api/include/ffx_api.h', '4d9dcf243ef5efbf03340a02f16b51a22053243a22e8a9a0b3ce91c26982b4bf'),
        ('api/include/ffx_api_types.h', 'Kits/FidelityFX/api/include/ffx_api_types.h', '53f07c113a9ba493f297656e4481b6539aed0afc9f3cc8da682aa477d270c46c'),
        ('api/include/ffx_api_loader.h', 'Kits/FidelityFX/api/include/ffx_api_loader.h', '18d1901dbbc881e8131b91c65ad44bb3b4a1de6c31435d5b75236f16727ba80e'),
        ('api/include/dx12/ffx_api_dx12.h', 'Kits/FidelityFX/api/include/dx12/ffx_api_dx12.h', 'c9afbc3c4c673723e9e5369a666f0ff54560543b5a93537f8ff453bf1c3bf530'),
        ('api/include/vk/ffx_api_vk.h', 'Kits/FidelityFX/api/include/vk/ffx_api_vk.h', '09ac1855bc4c2f711243d6982909385072ca3f8d30db44d1a82ee5bd637832ad'),
        ('bin/amd_fidelityfx_loader_dx12.dll', 'Kits/FidelityFX/signedbin/amd_fidelityfx_loader_dx12.dll', 'e2191d3c0828be45eb8affd4e3ec0378f2293adc345b772a7170edcf3b021ecb'),
        ('bin/amd_fidelityfx_upscaler_dx12.dll', 'Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_dx12.dll', 'aad4fccccb29084a655f9a4f9f613bd22c8c03fb4a0f8840148cc6543b4ccace'),
        ('bin/amd_fidelityfx_loader_vk.dll', 'Kits/FidelityFX/signedbin/amd_fidelityfx_loader_vk.dll', '38a56a01fb3565c0757d9f5c1e4e69de4b65e5f2e5769b323b200dc1f142bab9'),
        ('bin/amd_fidelityfx_upscaler_vk.dll', 'Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_vk.dll', '4a7e895af6e0b615d40a84d59eb8c2b1054ad91cdd0c739567940270d51bdab7'),
    ]),
    'xess': ('Intel XeSS 3.0.2', 'https://raw.githubusercontent.com/intel/xess/v3.0.2/', [
        ('LICENSE.txt', 'LICENSE.txt', '784be42c39a4a4d03cf85d88e15e59d75828fca773ce45b8dbfffbd7eaf208df'),
        ('include/xess/xess.h', 'inc/xess/xess.h', '98dc435f5aed252d83a161fc1f86223f20c67eb863214fe3b5cb215a3f6e3319'),
        ('include/xess/xess_d3d12.h', 'inc/xess/xess_d3d12.h', 'a582a60c3e39ee6fd6aa4871e23082cfb5ec510f98a19fc04acf7a7edb2f6b6c'),
        ('include/xess/xess_vk.h', 'inc/xess/xess_vk.h', '859086df3c531ceccab628b287f69bd9a4528045bcbdd8c639589082dcbf8977'),
        ('include/xess/xess_debug.h', 'inc/xess/xess_debug.h', '067d2ba4cc8380d83b36d4648412cd1f911f7990085b0a063ae5b4adb0cce358'),
        ('include/xess/xess_d3d12_debug.h', 'inc/xess/xess_d3d12_debug.h', 'a1c1c2a2f10fa3602fbefbbb89d567c3ce92eaacc13448587b8d9eff1f151f53'),
        ('bin/libxess.dll', 'bin/libxess.dll', '251659dd84a3e84de67c886a4186e01f3eca49b00641906fe38bb6b807e5d5b7'),
    ]),
}

def digest(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        while b := f.read(1 << 20): h.update(b)
    return h.hexdigest()
def main(names):
    if any(n not in SETS for n in names): print(__doc__); return 2
    work = [(n, *f) for n in names for f in SETS[n][2]]
    for i, (name, here, there, want) in enumerate(work):
        path = os.path.join(ROOT, 'sdk', name, *here.split('/'))
        if not (os.path.exists(path) and digest(path) == want):
            os.makedirs(os.path.dirname(path), exist_ok=True); part = path + '.part'
            try:
                with urllib.request.urlopen(SETS[name][1] + there, timeout=60) as r, open(part, 'wb') as f:
                    while b := r.read(1 << 20): f.write(b)
            except OSError as e: print('@failed No answer from GitHub: %s' % e, flush=True); return 1
            if digest(part) != want: os.remove(part); print('@failed %s is not the file expected.' % here, flush=True); return 1
            os.replace(part, path)
        print('@part %d %d' % (i + 1, len(work)), flush=True)
    for n in names: print('%s is in %s' % (SETS[n][0], os.path.join(ROOT, 'sdk', n)), flush=True)
    return 0
if __name__ == '__main__': sys.exit(main(sys.argv[1:] or ['dlss']))
