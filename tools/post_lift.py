#!/usr/bin/env python3
"""Idempotent post-lift patches for the generated C++ under src/recomp.

The lifter emits every guest function as a direct C++ call, so
ppu_register_function -- which only redirects INDIRECT dispatch -- cannot
replace one. Overriding a guest function therefore means renaming its
definition here and providing the replacement in src/hle_extra.cpp.

Currently one patch: the title's own logger at guest 0x0034ACAC,
log(level, fmt, ...). Its output goes nowhere in this port, which hides the
whole boot trace -- and in a stripped binary that kept 731 Class::method
strings, that trace is the most useful instrument we have. Renaming the lifted
body lets hle_extra.cpp implement it against the host stderr, gated on
TM_GAMELOG so a normal run stays quiet.

Run after every re-lift:  python tools/post_lift.py [--region us|uk]
A lift of another binary passes its title id:  --title BCES01010

--region uk (the UK release, BCES01400) first renames the lifted UK functions
to the US names everything else here uses, from tools/region_uk.json, so the
hooks below and src/hle_extra.cpp stay keyed by the US addresses upstream
found. The guest addresses themselves are untouched: only C++ symbols change.
It goes with the default --title (BCUS98106), whose patches it then applies.
"""
import argparse
import ast
import glob
import json
import os
import re
import sys

# guest address -> reason. The lifted definition is renamed to <name>_lifted;
# src/hle_extra.cpp defines the replacement under the original name.
OVERRIDES = {
    '0034ACAC': "the title's log(level, fmt, ...)",
    '00980B20': "the title's second log(level, fmt, ...) -- FIOS, ArchiveLoader, WorldLoader",
    '004740EC': "the title's third log(channel, fmt, ...) -- the Ui state machine",
    '009CF718': 'TEMP diag: BRB driver block callback (call counter)',
    '009D9590': 'TEMP diag: BRB output processing (call counter)',
    '009D4200': 'TEMP diag: BRB completion poll (call counter)',
    '009BBE60': 'BRB bank free-to-unload check: always free under TM_BRB_SILENT',
    '009D7B08': 'BRB driver thread loop: idles under TM_BRB_SILENT',
    '004DBEC4': 'TEMP: memalign caller trace (TM_ALLOCTRACE)',
    '004DBB70': 'main heap init: TM_HEAP_MB overrides the fixed 15 MB',
    '0062EB40': 'TEMP diag: world query (cycle probe)',
    '00514EF8': 'TEMP diag: AI line-of-sight raycast (NaN probe)',
    '000DB394': 'TEMP diag: per-frame players update (call counter)',
    '0010C898': 'TEMP diag: frame update (call counter)',
    '00676ED8': 'TEMP diag: particle-pool init (logs that it ran)',
    '00678CE8': 'TEMP diag: particle-pool drain wait (dumps the pool once)',
    '009BBFB8': "BRB list append: skip a node already in the list (TM_SKIP_BANKUNLOAD re-registers banks)",
    '00A23140': "Havok hkJobQueue mode change: reset of the SPU task counters waits for, then keeps, the tasks still alive (TM_HAVOK_RESET_WAIT)",
}

# Guest functions to WRAP rather than replace: the lifted body is renamed the
# same way, and src/hle_extra.cpp defines a tracer under the original name that
# logs r3 in/out and calls through. Enabled at run time with TM_TRACE=1.
# These four are RTApp::initHardware's renderer init and its three main
# callees -- the init returns 0 and that is what ends the boot.
TRACE = {
    '00671698': 'renderer init (this, 1280, 720)',
    '00670C10': 'renderer init callee',
    '00671560': 'renderer init callee',
    '006A9430': 'renderer init callee',
    '0076C534': 'fios scheduler ctor (builds m_objectLock..m_workerLock)',
    '0076CDF4': 'fios createSchedulerForMedia',
    '0077A088': 'fios Mutex::lock',
    '00779C18': 'fios Mutex ctor (this, name) -> sys_lwmutex_create',
    '0076CB00': 'fios worker setup (writes the object that is never constructed)',
    '0076756C': 'candidate element ctor (copies a vtable to +0x00)',
    '007556B4': 'fios object base ctor (writes the "FIOS obj ...." tag)',
    '0099790C': 'edge decompressor wait(this, request, ...) -- dumps the request',
    '009978F8': 'edge decompressor isDone(this, request), polled by FIOS -- services the request on the host',
    '0077D180': "the title's command-buffer flush (put = ctx->current): waits for the RSX walker to take the new put",
    '0020C26C': 'WorldLoader::loadGame',
    '0020C33C': 'WorldLoader::loadUi',
    '0020C478': 'WorldLoader::loadCinema',
    '0035FBFC': 'ArchiveLoader::waitIO',
    '0035FD84': 'ArchiveLoader::load',
    '003609AC': 'ArchiveLoader::thread',
    '00474110': 'UiLegal_1::onEnter',
    '00474198': 'UiLegal_1::update',
    '0047447C': 'UiLegal_2::onEnter',
    '00474710': 'UiLegal_3::onEnter',
    '00474A68': 'UiLegal_4::onEnter',
    '00475150': 'UiLegal_Health::onEnter',
    '00475450': 'UiLegal_ESRB::onEnter',
    '005BA908': 'UiState::enter',
    '005BB358': 'UiState::update',
    '005CAEA0': 'UiState::setTimer',
    '004AA780': 'UiNetShutdown::onEnter (NOT IntroMovie -- its own log string names it)',
    '004AAA98': 'UiNetShutdown::update',
    '006AD8E8': 'MoviePlayer::a',
    '006ADA38': 'MoviePlayer::b',
    '004B6270': 'Movie::c',
    '004B6580': 'Movie::d',
    '006AC648': 'MoviePlayer::openFile',
    '0036255C': 'ArchiveLoader::moviesPath',
    '000120C4': 'attractScript',
    '0020C7F8': 'WorldLoader::createWorld (reads script factory +0x3F8)',
    '003A82C8': 'world ctor (takes the script factory in r9)',
    '002B8F38': 'scriptFactory(the one loadGame is normally given)',
    '00059F6C': 'movieNameForId',
    '001DB604': 'playMovieFile',
    '00799B5C': 'movie video-stream path',
    '0079A634': 'movie video-stream path',
    '00799EF0': 'movie video-stream path',
    '0079A1D8': 'movie video-stream path',
    '009B2574': 'cinema load: untraced library callee',
    '009B2784': 'cinema load: untraced library callee',
    '00606F78': 'cinema world load chain',
    '00606CE4': 'cinema world load chain',
    '0036168C': 'cinema world load chain',
    '00361750': 'cinema world load chain',
    '005F8FF4': 'cinema world load chain',
    '00606B6C': 'cinema world load chain',
    '00607670': 'cinema world load chain',
    '0060E500': 'cinema world load chain',
    '00617730': 'cinema world load chain',
    '007675D0': 'cinema world load chain',
    '0076B66C': 'cinema world load chain',
    '004BDA30': 'cinema world init chain',
    '00681630': 'cinema world init chain',
    '005A0AA0': 'cinema world init chain',
    '005A9034': 'cinema world init chain',
    '005A92A0': 'cinema world init chain',
    '006A1FC8': 'cinema world init chain',
    '001111EC': 'cinema world init chain',
    '003C00FC': 'cinema world init chain',
    '006107E8': 'cinema world init chain',
    '005B1D64': 'cinema world init chain',
    '000CBC3C': 'cinema world init chain',
    '003499E0': 'cinema world init chain',
    '003A87C4': 'cinema setup chain',
    '003A9050': 'cinema setup chain',
    '003AA034': 'cinema setup chain',
    '003BE230': 'cinema setup chain',
    '003BE810': 'cinema setup chain',
    '004DDCE0': 'cinema setup chain',
    '004DDD04': 'cinema setup chain',
    '004DDFD0': 'cinema setup chain',
    '00667DF8': 'cinema setup chain',
    '00669F8C': 'cinema setup chain',
    '003C24B4': 'WorldLoader::setup callee',
    '003A8A20': 'WorldLoader::setup callee',
    '004DCB4C': 'WorldLoader::setup callee',
    '003A78C8': 'WorldLoader::setup callee',
    '003622B0': 'WorldLoader::setup callee',
    '0005A028': 'forms avi names st_mid/mg_mid/df_mid (table A)',
    '0005A82C': 'forms an avi name from table A',
    '003D40E0': 'forms st_intro/mg_intro/df_intro + mid/end (table C) -- the campaign cinematics',
    '003D7BE0': 'forms st_intro (table C)',
    '003F1AF0': 'forms mg_intro/df_intro (table C2)',
    '003F33D0': 'forms mg_intro/df_intro (table C2)',
    '0066DD48': 'references avi table A (0x00C7DD34)',
    '002997B8': 'references avi table B (0x00C897B4)',
    '0056EF3C': 'references avi table D (0x00CBBED0)',
    '0056F7B0': 'references avi table D',
    '00692924': 'references avi table D',
    '00693600': 'references avi table D',
    '00693AD0': 'references avi table D',
    '00081D88': 'references avi table D',
    '001DB6B8': 'vtable 0x00CE78E0 slot 1, references avi table B',
    '001DB4FC': 'ctor of the class whose vtable slot 0 is playMovieFile (vtable 0x00CE78E0)',
    '0014BCA8': 'boot::seq',
    '0020C698': 'WorldLoader::setup',
    '00360B90': 'AL::b90',
    '00360C3C': 'AL::c3c',
    '00360E84': 'AL::e84',
    '00360EBC': 'AL::ebc',
    '00360F68': 'AL::f68',
    '00360F88': 'AL::f88',
    '0064BA08': 'updateLoadBar::frame',
    '0064C410': 'loadBar::finish -- sets the load-complete byte',
    '0010E57C': 'setLoadDone -- the other writer of that byte',
    '0036204C': 'AL::204c',
    '004AA5D8': 'a fourth log(level, fmt, ...)',
    '0034F060': 'stringTable::get(table, id) -- names the intro movie',
}

# Guest fragments the lifter emitted without a fall-through edge, mapped to the
# guest address execution should continue at. find_functions ended
# func_0076C534 at 0x0076CAFC while the real function runs to 0x0076CDF4, so the
# ~190 instructions in between became disconnected fragments. Every one of them
# ends in a trampoline except 0x0076CB00, whose loop simply falls off the end of
# the emitted function -- so when the loop exits, the rest of the FIOS scheduler
# constructor never runs, its workers are never built and the caller resumes
# with clobbered callee-saved registers.
FALLTHROUGH = {
    '0076CB00': '0076CBB4',
}

# Per-title tables. Every address above is a BCUS98106 one.
# BCES01010 (Europe, v01.01): the title's three loggers, found through the
# format strings they are passed, with the same bodies as their US
# counterparts, and the Edge decompressor's wait, the binary's only caller of
# cellSpursEventFlagWait. No tracer or other by-address fix is ported yet; the
# vector-op lowerings below are generic and apply to every title.
TITLES = {
    'BCUS98106': dict(overrides=OVERRIDES, trace=TRACE, fallthrough=FALLTHROUGH,
                      address_patches=True),
    'BCES01010': dict(overrides={
                          '0034AE6C': "the title's log(level, fmt, ...) (BCUS98106 0x0034ACAC)",
                          '00981860': "the title's second log (BCUS98106 0x00980B20)",
                          '004747BC': "the Ui state machine's log (BCUS98106 0x004740EC)",
                          '0099864C': "the Edge decompressor's completion wait (BCUS98106 0x0099790C)",
                          '00998638': "the Edge decompressor's isDone(this, request), polled by FIOS's archive reader",
                          '00976FD4': "the title's dlmalloc free(mspace, mem), checked under TM_FREECHECK",
                          '0077DEC0': "the title's command-buffer flush (put = ctx->current): waits for the RSX walker to take the new put",
                      },
                      trace={}, fallthrough={}, address_patches=False),
}
# False for a title the TOI/segment probes below have not been ported to.
ADDRESS_PATCHES = True

# vsumsws sites this lift emitted as "/* TODO */" no-ops -- the lifter only
# learned the instruction afterwards (ps3recomp 93f1377). 1100 of them sit in
# Havok, mostly "count the lanes that passed": vcmpgefp, vand, vsumsws. With
# the sum missing, Havok reads a lane value as a count. Same lowering as the
# lifter: vr[] is big-endian bytes, saturated sum of vA's four words plus
# vB word 3 lands in word 3, the rest are zero.
VSUMSWS = re.compile(r'/\* TODO: vsumsws v(\d+), v(\d+), v(\d+) \*/;')


def replace_file(path, text):
    """Never half a file, also when this is stopped (or the PC restarts)."""
    with open(path + '.new', 'w', encoding='utf-8', errors='surrogateescape', newline='') as f: f.write(text)
    os.replace(path + '.new', path)


def vsumsws(m):
    vd, va, vb = m.groups()
    return ('{ const uint8_t* a=(const uint8_t*)&ctx->vr[%s]; '
            'const uint8_t* b=(const uint8_t*)&ctx->vr[%s]; uint8_t o[16]; '
            'memset(o,0,16); int64_t acc=0; '
            'for(int j=0;j<4;j++){ acc+=(int64_t)(int32_t)(((uint32_t)a[j*4]<<24)|'
            '((uint32_t)a[j*4+1]<<16)|((uint32_t)a[j*4+2]<<8)|a[j*4+3]); } '
            'acc+=(int64_t)(int32_t)(((uint32_t)b[12]<<24)|((uint32_t)b[13]<<16)|'
            '((uint32_t)b[14]<<8)|b[15]); '
            'if(acc>2147483647LL) acc=2147483647LL; '
            'if(acc<-2147483648LL) acc=-2147483648LL; '
            'uint32_t r=(uint32_t)(int32_t)acc; '
            'for(int k=0;k<4;k++) o[12+k]=(uint8_t)(r>>(8*(3-k))); '
            'memcpy(&ctx->vr[%s], o, 16); }' % (va, vb, vd))

# The other vector ops this lift left as "/* TODO */". Halfword lanes are
# big-endian byte pairs; word lanes go through the lifter's ppu_vldu4/vstu4.
VMXOPS = re.compile(r'/\* TODO: (vslh|vsrh|vsubuws|vpkuwum|vrfin|vexptefp) v(\d+), v(\d+), v(\d+) \*/;')
HALF = ('{ const uint8_t* a=(const uint8_t*)&ctx->vr[%(a)s]; const uint8_t* b=(const uint8_t*)&ctx->vr[%(b)s]; '
        'uint8_t o[16]; for(int i=0;i<8;i++){ uint16_t x=(uint16_t)((a[2*i]<<8)|a[2*i+1]); '
        'unsigned n=b[2*i+1]&15u; uint16_t r=(uint16_t)(%(expr)s); o[2*i]=(uint8_t)(r>>8); o[2*i+1]=(uint8_t)r; } '
        'memcpy(&ctx->vr[%(d)s], o, 16); }')


def vmxop(m):
    mn, d, a, b = m.groups()
    if mn == 'vslh':
        return HALF % dict(a=a, b=b, d=d, expr='x<<n')
    if mn == 'vsrh':
        return HALF % dict(a=a, b=b, d=d, expr='x>>n')
    if mn == 'vsubuws':
        return ('{ uint32_t x[4],y[4]; ppu_vldu4(&ctx->vr[%s],x); ppu_vldu4(&ctx->vr[%s],y); '
                'for(int i=0;i<4;i++) x[i]=x[i]>y[i]?x[i]-y[i]:0u; ppu_vstu4(&ctx->vr[%s],x); }' % (a, b, d))
    if mn == 'vpkuwum':
        return ('{ const uint8_t* x=(const uint8_t*)&ctx->vr[%s]; const uint8_t* y=(const uint8_t*)&ctx->vr[%s]; '
                'uint8_t o[16]; for(int i=0;i<4;i++){ o[2*i]=x[4*i+2]; o[2*i+1]=x[4*i+3]; '
                'o[8+2*i]=y[4*i+2]; o[8+2*i+1]=y[4*i+3]; } memcpy(&ctx->vr[%s], o, 16); }' % (a, b, d))
    # vrfin / vexptefp vD,vB: the disassembler prints them as vD, v0, vB.
    fn = 'nearbyintf' if mn == 'vrfin' else 'exp2f'
    return ('{ float x[4]; ppu_vldf4(&ctx->vr[%s],x); for(int i=0;i<4;i++) x[i]=%s(x[i]); '
            'ppu_vstf4(&ctx->vr[%s],x); }' % (b, fn, d))

# Havok's time-of-impact loop at guest 0x00B955D0 runs `while (t + dt < tEnd)`
# via fcmpu + cror(GT|EQ). An unordered compare (any NaN) never sets the exit
# bit, so a NaN that real hardware does not produce spins it forever on the
# match's first physics step. Exit when unordered, and report the operands.
# ponytail: guard, not a fix -- the NaN's producer is the real bug.
TOI_HEAD = ('ctx->fpr[0] = ppu_fp_single(ppu_fadd(ctx->fpr[25], ctx->fpr[18]));')  # the t + dt compare; the guard goes 3 lines on
TOI_EXIT = {'us': '00B96088', 'uk': '00B96EC8'}
TOI_GUARD = ('        if (ctx->cr & 1u) { extern void tm_toi_nan(ppu_context*); tm_toi_nan(ctx); goto loc_%s; }' + chr(10))

# TEMP diag: the segment-raycast loop in func_00630150 (back-edge to
# loc_00630288) steps t by `step` until t >= tmax; report its operands.
SEG_LOOP = {'us': '00630288', 'uk': '00630FD8'}
SEG_EDGE = '        goto loc_%s;'
SEG_PROBE = '        { extern void tm_seg_probe(ppu_context*); tm_seg_probe(ctx); }'

RECOMP = 'src/recomp'
REGION = 'us'


# Vector byte moves an older lifter wrote as loops over the bytes: the same
# operation through ppu_vmx.h's helpers (what the lifter writes now).
_VR = r'\(uint8_t\*\)&ctx->vr\[(\d+)\]'
VPERM = re.compile(r'\{ uint8_t\* a = ' + _VR + r'; uint8_t\* b = ' + _VR + r'; uint8_t\* c = ' + _VR
                   + r'; uint8_t\* d = ' + _VR + r'; uint8_t tmp\[16\]; for \(int i = 0; i < 16; i\+\+\) \{ '
                   r'uint8_t sel = c\[i\] & 0x1F; tmp\[i\] = \(sel < 16\) \? a\[sel\] : b\[sel - 16\]; \} memcpy\(d, tmp, 16\); \}')
LVLRX = re.compile(r'uint32_t sh = \(uint32_t\)\(ea & 0xF\); uint8_t\* m = vm_base \+ \(uint32_t\)\(ea & ~0xFULL\); '
                   r'uint8_t\* d = ' + _VR + r'; for \(int i = 0; i < 16; i\+\+\) d\[i\] = '
                   r'(?:(\(sh \+ \(uint32_t\)i < 16\) \? m\[sh \+ i\] : 0)|\(\(uint32_t\)i >= 16u - sh\) \? m\[i - \(int\)\(16u - sh\)\] : 0); \}')


def fast_vector_moves(out):
    out, n = VPERM.subn(r'vmx_vperm(&ctx->vr[\4], &ctx->vr[\1], &ctx->vr[\2], &ctx->vr[\3]);', out)
    out, k = LVLRX.subn(lambda m: 'vmx_%s(&ctx->vr[%s], vm_base + (uint32_t)(ea & ~0xFULL), (uint32_t)(ea & 0xF)); }'
                        % ('lvlx' if m.group(2) else 'lvrx', m.group(1)), out)
    return out, n + k


def memory_helpers(h):
    """The guest load/store helpers in ppu_recomp.h, brought up to the ones the
    current lifter writes (they are the same for every lift)."""
    first, last = '/* Inline guest-load fast paths', '/* Syscall handler */'
    up = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'); inside = os.path.join(up, 'ps3recomp', 'tools', 'ppu_lifter.py')      # a download has the runtime inside
    lifter = inside if os.path.exists(inside) else os.path.join(up, '..', 'ps3recomp', 'tools', 'ppu_lifter.py')
    if first not in h or last not in h or not os.path.exists(lifter):
        return h
    for node in ast.walk(ast.parse(open(lifter, encoding='utf-8').read())):
        if isinstance(node, ast.Constant) and isinstance(node.value, str) and first in node.value and last in node.value:
            t = node.value
            return h[:h.index(first)] + t[t.index(first):t.index(last)] + h[h.index(last):]
    return h


def patch(path, changed):
    src = open(path, encoding='utf-8', errors='surrogateescape').read()
    out = src
    for addr in list(OVERRIDES) + list(TRACE):
        definition = f'void func_{addr}(ppu_context* ctx) {{'
        if definition in out:
            out = out.replace(definition, f'void func_{addr}_lifted(ppu_context* ctx) {{')
            changed.append(f'{path}: renamed func_{addr} definition')
    for addr, nxt in FALLTHROUGH.items():
        head = f'void func_{addr}_lifted(ppu_context* ctx) {{'
        i = out.find(head)
        if i < 0:
            continue
        end = out.find('\n}\n', i)
        edge = f'        {{ g_trampoline_fn = (void(*)(void*))func_{nxt}; return; }}'
        if end > 0 and edge not in out[i:end]:
            out = out[:end] + '\n' + edge + out[end:]
            changed.append(f'{path}: func_{addr} falls through to func_{nxt}')

    out, n = fast_vector_moves(out)
    if n:
        changed.append(f'{path}: {n} vector byte moves')
    out, n = VSUMSWS.subn(vsumsws, out)
    out, k = VMXOPS.subn(vmxop, out)
    seg_edge, toi_guard = SEG_EDGE % SEG_LOOP[REGION], TOI_GUARD % TOI_EXIT[REGION]
    if ADDRESS_PATCHES and seg_edge in out and 'tm_seg_probe' not in out and 'func_00630150_' not in out and 'void func_00630150(' in out:
        eol = chr(13) + chr(10) if chr(13) + chr(10) in out else chr(10)
        out = out.replace(seg_edge, SEG_PROBE + eol + seg_edge)
        changed.append(f'{path}: probed segment raycast loop')
    if ADDRESS_PATCHES and TOI_HEAD in out and 'tm_toi_nan' not in out:
        eol = chr(13) + chr(10) if chr(13) + chr(10) in out else chr(10)
        exit_br = '        if (((ctx->cr >> 0) & 2)) goto loc_%s;' % TOI_EXIT[REGION]
        # Newer lifts split the loop head into its own function, so the exit is
        # a trampoline to func_<exit> rather than a goto: guard that form too.
        jump = '{ g_trampoline_fn = (void(*)(void*))func_%s; return; }' % TOI_EXIT[REGION]
        exit_tr = '        if (((ctx->cr >> 0) & 2)) ' + jump
        guard_tr = ('        if (ctx->cr & 1u) { extern void tm_toi_nan(ppu_context*); tm_toi_nan(ctx); '
                    + jump + ' }' + chr(10))
        # TOI_HEAD, the fcmpu, the cror, then the exit branch: guard only there.
        out, g = re.subn(re.escape(TOI_HEAD) + r'((?:[^\n]*\n){3})' + re.escape(exit_br),
                         lambda m: TOI_HEAD + m.group(1) + toi_guard.replace(chr(10), eol) + exit_br, out)
        if not g:
            out, g = re.subn(re.escape(TOI_HEAD) + r'((?:[^\n]*\n){3})' + re.escape(exit_tr),
                             lambda m: TOI_HEAD + m.group(1) + guard_tr.replace(chr(10), eol) + exit_tr, out)
        if g:
            changed.append(f'{path}: guarded {g} TOI loop heads')
    # UK: Havok per-pair PPU/SPU track fix (hle_extra.cpp tm_havok_track_fix,
    # TM_HAVOK_TRACK_FIX). Right after agent create func_00AF7FD8 picks the
    # track ("or r19, r10, r0" at 0x00AF80A0), the track is corrected per pair:
    # predictive list pairs (PPU-only bridge agent) -> PPU, pairs whose agent
    # has no PPU code (4/5) -> SPU. r14 = the contact manager.
    track_head = 'void func_00AF7FD8(ppu_context* ctx) {'
    if REGION == 'uk' and track_head in out and 'tm_havok_track_fix' not in out:
        i = out.find(track_head)
        j = out.find('ctx->gpr[19] = ctx->gpr[10] | ctx->gpr[0];', i)
        end = out.find('\n}\n', i)
        if 0 <= j < end:
            eol = chr(13) + chr(10) if chr(13) + chr(10) in out else chr(10)
            k2 = out.find(chr(10), j) + 1
            call = ('        ctx->gpr[19] = tm_havok_track_fix((uint32_t)ctx->gpr[27], (uint32_t)ctx->gpr[26], '
                    '(uint32_t)ctx->gpr[21], (uint32_t)ctx->gpr[22], (uint32_t)ctx->gpr[19], (uint32_t)ctx->gpr[14]);'
                    ' /* Scrapyard: Havok track fix */' + eol)
            out = out[:k2] + call + out[k2:]
            decl = 'extern "C" uint32_t tm_havok_track_fix(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);' + eol
            out = out[:i] + decl + out[i:]
            changed.append(f'{path}: Havok track fix in func_00AF7FD8')
    # UK: where opponents get a vehicle at random, ours (src/our_cars.cpp) are as good as the title's: (the number's register, the first compare, the label for "take it").
    if REGION == 'uk':
        for reg, first_cmp, take in ((3, '385', '00052E14'), (29, '386', '000553C4'), (30, '389', '00055AAC'), (3, '384', '00155188'), (26, '386', '0015530C')):
            anchor = f'        {{ int64_t a = (int32_t)ctx->gpr[{reg}]; int64_t b = (int64_t)0x{first_cmp};'
            test = f'        if (tm_our_car_open((uint32_t)ctx->gpr[{reg}])) goto loc_{take};'
            at = 0
            while (at := out.find(f'loc_{take}:', at)) >= 0:
                a, b = out.rfind(chr(10) + 'void func_', 0, at), out.find(chr(10) + '}', at)
                i = out.find(anchor, a, b)
                if i >= 0 and test not in out[a:b]:
                    eol = chr(13) + chr(10) if chr(13) + chr(10) in out else chr(10)
                    out = out[:i] + test + eol + out[i:]
                    at += len(test) + len(eol)
                    changed.append(f'{path}: our vehicles among the random ones at {take}')
                at += 1
        # ... and numbers of its own: what reads the driving (0xF2ADF4) and suspension (0xF2B400) tables asks for the vehicle's row; so does 0005EFF0, which gives an opponent the name of its vehicle (0xF28064).
        for fn in ('0005EFF0', '00091578', '00095590', '0009590C', '00095B70', '000998B8', '0009A434', '0009FEC8'):
            for m in reversed(list(re.finditer(rf'^(?:static )?void func_{fn}(?:_lifted)?\(ppu_context\* ctx\)\s*\{{', out, re.M))):
                b = out.find(chr(10) + '}', m.end())
                body, n = re.subn(r'ctx->gpr\[(\d+)\] = vm_read32\(ctx->gpr\[(\d+)\] \+ 0x6C\);', r'ctx->gpr[\1] = tm_our_car_row((uint32_t)ctx->gpr[\2]);', out[m.end():b])
                if n:
                    out = out[:m.end()] + body + out[b:]
                    changed.append(f'{path}: our vehicles\' own numbers in func_{fn} ({n})')
        # The name of a vehicle as a text is number + 100 (results page, messages about wrecks): ours has the base's number there.
        out, n = re.subn(r'(ctx->gpr\[(\d+)\] = )vm_read32\(ctx->gpr\[(\d+)\] \+ 0x68\);((?:[^\n]*\n){1,3}?[^\n]*gpr\[\2\][^\n]*\(int64_t\)\(0x64\))', r'\1tm_our_car_number((uint32_t)ctx->gpr[\3]);\4', out)
        if n: changed.append(f'{path}: names of our vehicles as texts ({n})')
        # Vehicle select: the driver's place, from a list by rows (0x01789A74), for each player.
        out, n = re.subn(r'(loc_003C50EC:\r?\n)(?=        ctx->gpr\[5\] = ppc_rlw64\(ctx->gpr\[3\], 2, 0, 29, 0, 0\);)', lambda m: m[1] + '        ctx->gpr[3] = tm_our_car_driver((uint32_t)ctx->gpr[30], (uint32_t)ctx->gpr[3]);' + m[1][len('loc_003C50EC:'):], out)
        if n: changed.append(f'{path}: the driver of our vehicles in vehicle select ({n})')
        if 'tm_our_car_driver(' in out and 'uint32_t tm_our_car_driver(' not in out:
            first = re.search(r'^(?:static )?void func_', out, re.M)
            out = out[:first.start()] + 'uint32_t tm_our_car_driver(uint32_t player, uint32_t row);' + (chr(13) + chr(10) if chr(13) + chr(10) in out else chr(10)) + out[first.start():]
        if 'tm_our_car_number(' in out and 'uint32_t tm_our_car_number(' not in out:
            first = re.search(r'^(?:static )?void func_', out, re.M)
            out = out[:first.start()] + 'uint32_t tm_our_car_number(uint32_t car);' + (chr(13) + chr(10) if chr(13) + chr(10) in out else chr(10)) + out[first.start():]
        if 'tm_our_car_row(' in out and 'uint32_t tm_our_car_row(' not in out:
            first = re.search(r'^(?:static )?void func_', out, re.M)
            out = out[:first.start()] + 'uint32_t tm_our_car_row(uint32_t car);' + (chr(13) + chr(10) if chr(13) + chr(10) in out else chr(10)) + out[first.start():]
        if 'tm_our_car_open(' in out and 'bool tm_our_car_open(' not in out:
            first = re.search(r'^(?:static )?void func_', out, re.M)
            out = out[:first.start()] + 'bool tm_our_car_open(uint32_t number);' + (chr(13) + chr(10) if chr(13) + chr(10) in out else chr(10)) + out[first.start():]
    # UK: the settings of a room have two rows more (src/match_cars.cpp): func_004420B0 spaces 0x2F lines.
    if REGION == 'uk' and 'uint32_t tm_room_lines(' not in out:
        for m in reversed(list(re.finditer(r'^(?:static )?void func_004420B0(?:_lifted)?\(ppu_context\* ctx\)\s*\{', out, re.M))):
            b = out.find(chr(10) + '}', m.end())
            body, n = re.subn(r'(ctx->gpr\[26\] = )\(int64_t\)\(int32_t\)\(0x2F\);', r'\1tm_room_lines();', out[m.end():b])
            if n:
                out = out[:m.start()] + 'uint32_t tm_room_lines();' + (chr(13) + chr(10) if chr(13) + chr(10) in out else chr(10)) + out[m.start():m.end()] + body + out[b:]
                changed.append(f'{path}: lines of the settings of a room ({n})')
    # UK: the length of what another PC sent, before the title copies it (src/online.cpp tm_answer_fits, tm_piece_fits).
    # Every copy the lifter wrote is found by the return address of the memcpy.
    if REGION == 'uk':
        for lr, fits in (('007133F4', 'tm_answer_fits'), ('007140B0', 'tm_answer_fits'), ('007285C4', 'tm_piece_fits')):
            call = f'ctx->lr = 0x{lr}; func_0095081C(ctx);'
            if call in out and f'{fits}(ctx); {call}' not in out:
                out = out.replace(call, f'{fits}(ctx); {call}')
                decl = f'void {fits}(ppu_context* ctx);'
                first = re.search(r'^(?:static )?void func_', out, re.M)
                if decl not in out:
                    out = out[:first.start()] + decl + (chr(13) + chr(10) if chr(13) + chr(10) in out else chr(10)) + out[first.start():]
                changed.append(f'{path}: packet length check at {lr}')

    # UK: Havok PPU agent create fallback (hle_extra.cpp tm_havok_ppu_agent_fix,
    # TM_HAVOK_PPU_AGENT_FIX). The agent dispatch at UK 0x00AF82A8 (lifted on
    # its own and inlined into callers) indexes the agent table by byte 1 of the
    # record (r29); an agent with no PPU create (4/5) becomes agent 6. Every copy
    # is found by the agent-byte load followed by the call with lr 0x00AF82DC.
    if REGION == 'uk' and 'lr = 0x00AF82DC;' in out:
        pat = re.compile(r'ctx->gpr\[9\] = vm_read8\(ctx->gpr\[29\] \+ 0x1\);(?=(?:[^\n]*\n){1,14}?[^\n]*lr = 0x00AF82DC;)')
        out, g = pat.subn('ctx->gpr[9] = tm_havok_ppu_agent_fix((uint32_t)ctx->gpr[29], (uint32_t)ctx->gpr[7]);'
                          ' /* scrapyard: tm_havok_ppu_agent_fix */', out)
        if g:
            eol = chr(13) + chr(10) if chr(13) + chr(10) in out else chr(10)
            decl = 'extern "C" uint32_t tm_havok_ppu_agent_fix(uint32_t, uint32_t);'
            use = out.find('tm_havok_ppu_agent_fix((uint32_t)')
            if out.find(decl) < 0 or out.find(decl) > use:
                first = re.search(r'^(?:static )?void func_', out, re.M)
                if first:
                    out = out[:first.start()] + decl + eol + out[first.start():]
            changed.append(f'{path}: Havok PPU agent fallback at {g} site(s)')
    if k:
        changed.append(f'{path}: lowered {k} vector ops')
    if n:
        changed.append(f'{path}: lowered {n} vsumsws')
    if out != src:
        replace_file(path, out)
        return True
    return False


# UK addresses, wrapped like TRACE by src/menu_mouse.cpp; not mapped to US ones.
UK_HOOKS = {
    '00A855F8': 'a box comes into the physics, the three sorted lists: src/sweep.cpp',
    '001F02D0': 'what a shot met, before the title goes through it: src/our_weapons.cpp',
    '001E36B0': 'one thing a shot has just met: src/our_weapons.cpp',
    '002CD0D8': 'the flame of the rocket on the roof: src/our_weapons.cpp',
    '000E55A0': 'a thing breaks into pieces: src/our_weapons.cpp',
    '00602FE0': 'a launcher goes in, its sound by the name of the vehicle: src/our_cars.cpp',
    '0060319C': 'a launcher comes out, the same: src/our_cars.cpp',
    '00603680': 'the same for others: src/our_cars.cpp',
    '0060383C': 'the same for others: src/our_cars.cpp',
    '0060FFE0': 'the path of a sound file, ours to the one the title has loaded: src/our_cars.cpp',
    '005CD270': 'Menu::updateFocus(this, index)',
    '005E00F0': 'makes a list of rows (how many): src/main_menu.cpp',
    '005E0A4C': 'puts a row into a list: src/main_menu.cpp',
    '0048009C': 'the main menu, which rows can be chosen: src/main_menu.cpp',
    '004809A0': 'the main menu, a row is chosen: src/main_menu.cpp',
    '007A8BFC': 'the memory of the menu library, up to four blocks: src/main_menu.cpp',
    '004825E8': 'the page OPTIONS, a row is chosen: src/main_menu.cpp',
    '0049D890': 'the page behind SINGLE PLAYER, a row is chosen: src/free_roam.cpp',
    '003E2F58': 'the setup page of a challenge, accept: src/free_roam.cpp',
    '003E3098': 'the same, default: src/free_roam.cpp',
    '003E297C': 'the same, its hint: src/free_roam.cpp',
    '003E2318': 'the same, puts its lines below each other: src/match_cars.cpp',
    '005E08B4': 'a widget goes into a list or selector: src/match_cars.cpp',
    '004420B0': 'the room page puts the lines of a pane below each other: src/match_cars.cpp',
    '0043F454': 'the room page writes its settings into the rules: src/match_cars.cpp',
    '004ADED4': 'two players at one PC in a room, a vehicle is no longer allowed: src/match_cars.cpp',
    '004AF9B8': 'one half of the vehicle page of two players at one PC in a room: src/match_cars.cpp',
    '0043B8C4': 'the text beside the settings of a room: src/match_cars.cpp',
    '0042DEA4': 'the room page reads its settings from the rules: src/match_cars.cpp',
    '005D3438': 'a line of a page of settings (page, which, label, value): src/free_roam.cpp',
    '005B37E8': "the menu movie's fscommand handler (.., .., command, arguments)",
    '005BD56C': 'Widget::draw(this, place): in-game menus (pause, quit, ...)',
    '001147CC': 'files a tuning number (registry, name, where, default): whole number, src/arena.cpp',
    '00114800': 'the same: float',
    '00114834': 'the same: byte',
    '001CB900': 'a vehicle gets its health: src/our_cars.cpp',
    '005CCF34': 'a page reads the keys: src/our_cars.cpp',
    '0048D664': 'vehicle select, once a frame: src/our_cars.cpp',
    '00490438': 'the same in split screen, a page a player: src/our_cars.cpp',
    '003CD76C': 'show this body in a half of the screen (.., place, row of the vehicle, player): src/our_cars.cpp',
    '003CD1A8': 'show this body (.., place, row of the vehicle): src/our_cars.cpp',
    '001F3AB0': 'moves a shot by one step (r3): src/our_weapons.cpp',
    '003C3DEC': 'takes a menu camera\'s place for the vehicle under it (which, .., player): src/our_cars.cpp',
    '003CD008': 'the menu camera goes to a vehicle (row, player, ..): src/our_cars.cpp',
    '004465B4': 'vehicle page of a game room, once a frame: src/our_cars.cpp',
    '00437A14': 'the same, fills its list: src/our_cars.cpp',
    '005D0E3C': 'a page sets a picture of its movie (page, part, variable, value): src/our_cars.cpp',
    '005D0B68': 'the same (page, variable, value): src/our_cars.cpp',
    '005D0FBC': 'the same (page, part, part, variable, value): src/our_cars.cpp',
    '005D0CCC': 'the same (page, part, variable, value): src/our_cars.cpp',
    '001D18DC': "where a vehicle hangs on Road Boat's magnet (vehicle, three places for the answer): src/our_cars.cpp",
    '001D1D38': "the same for Talon's: src/our_cars.cpp",
    '001826D8': 'is this item owned (item): extra content, src/dlc.cpp',
    '001827A8': 'is this item owned (item, kind): extra content, src/dlc.cpp',
    '00182A1C': 'is this vehicle locked (id, online): extra content, src/dlc.cpp',
    '004D4780': 'story results screen update(this): ranking server messages',
    '001CC2B8': "the title's own cheats (vehicle), once a frame: src/cheats.cpp",
    '004DF010': 'the clock of a frame: src/camera.cpp',
    '00677390': 'the RSX asks for the next frame (interval in vblanks): src/rate_fix.cpp',
    '0066E8C8': 'camera: field of view across (camera, f1): src/camera.cpp',
    '0066E970': 'camera: shape (camera, f1): src/camera.cpp',
    '0066ED08': 'a point of the world to the screen, labels: src/camera.cpp',
    '0066EEB8': 'the same for names and health bars: src/camera.cpp',
    '00658E60': "the frame's cameras into the renderer's table: src/camera.cpp",
    '0066E808': "a camera's matrices, worked out: src/camera.cpp (3D replay)",
    '006AE664': "the picture's shape: src/camera.cpp",
    '006AE888': "where the screen's 3D parts sit: src/camera.cpp",
    '004674C8': 'results page of a challenge match: src/records.cpp',
    '001FAB18': 'moves all shots, once a frame: src/our_weapons.cpp',
    '001EBD80': 'every shot of every weapon starts here: src/replay_world.cpp',
    '001D9B1C': 'loads a vehicle (kind, player): src/replay_world.cpp',
    '000CA77C': 'the car of a player, from the list without Talon: src/our_cars.cpp',
    '0015272C': 'is a challenge match over: src/our_cars.cpp',
    '0024D70C': 'has anybody logged in to the old servers: src/main_menu.cpp',
    '002AF3AC': 'vehicle, colours and paint of a player: src/replay_world.cpp',
    '001390E8': 'names, bars, damage numbers on the screen: src/camera.cpp',
    '003BF560': 'the pager of detailed textures, once a frame: src/tex_pages.cpp',
    '00167440': "another player's gunner: src/online.cpp",
    '00167658': 'the same, the second kind: src/online.cpp',
    '001AC5B0': 'the end of a match for the trophies: src/ranked.cpp',
    '001ACD80': 'a kill for the trophies: src/ranked.cpp',
    '0026E388': 'a line of chat from another PC: src/chat.cpp',
}
with open(os.path.join(os.path.dirname(__file__), '..', 'src', 'hud_parts.h'), encoding='utf-8') as _f:
    UK_HOOKS.update({a: 'draws a part of the HUD: src/hud.cpp' for a in re.findall(r'X\(([0-9A-F]{8})\)', _f.read())})
UK_HOOKS.update({'00138930': 'puts a 3D part of the HUD before the camera: src/hud.cpp', '000D86D0': 'the crosshair: src/hud.cpp'})


def apply_region(changed):
    """UK only: rename lifted func_<UK> symbols to func_<US>, once.

    A UK function whose own address happens to equal one of the US names is
    renamed func_<addr>_uk first, so no two definitions collide. Hooked US
    functions with no confirmed UK match get empty _lifted bodies in
    region_stubs.cpp: their wrappers in hle_extra.cpp link but never run."""
    marker = f'{RECOMP}/.region'
    table = json.load(open(os.path.join(os.path.dirname(__file__), 'region_uk.json')))
    uk2us, unmapped = {}, []
    for us, e in table['functions'].items():
        if e['uk']:
            uk2us[e['uk']] = us
        else:
            unmapped.append(us)
    us_names = set(table['functions'])
    pat = re.compile(r'\bfunc_([0-9A-F]{8})\b')

    def sub(m):
        a = m.group(1)
        if a in uk2us:
            return f'func_{uk2us[a]}'
        if a in us_names:
            return f'func_{a}_uk'
        return m.group(0)

    for path in sorted(glob.glob(f'{RECOMP}/*.cpp') + glob.glob(f'{RECOMP}/*.h')):
        src = open(path, encoding='utf-8', errors='surrogateescape').read()
        out, n = pat.subn(sub, src)
        if out != src:
            replace_file(path, out)
            changed.append(f'{path}: region {REGION}: renamed symbols')
    with open(f'{RECOMP}/region_stubs.cpp', 'w', newline='') as f:
        f.write('// Generated by tools/post_lift.py --region uk. Hooked US functions with\n'
                '// no confirmed UK match: their wrappers link, but nothing calls them.\n'
                '#include "ppu_recomp.h"\n')
        for us in unmapped:
            f.write(f'void func_{us}_lifted(ppu_context* ctx) {{ (void)ctx; }}\n')
    changed.append(f'{RECOMP}/region_stubs.cpp: {len(unmapped)} unmapped hook(s)')
    open(marker, 'w').write(REGION)


LIFT_AGAIN = 3      # what this program ends with then


def main():
    global OVERRIDES, TRACE, FALLTHROUGH, ADDRESS_PATCHES, REGION
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--title', default='BCUS98106', choices=sorted(TITLES),
                    help='title id of the lifted EBOOT (default: BCUS98106)')
    ap.add_argument('--region', default='us', type=str.lower, choices=('us', 'uk'),
                    help='uk: the lift is BCES01400, renamed to the BCUS98106 names first')
    args = ap.parse_args()
    if args.region == 'uk' and args.title != 'BCUS98106':
        ap.error('--region uk renames the lift to the BCUS98106 names; keep the default --title')
    REGION = args.region
    t = TITLES[args.title]
    OVERRIDES, TRACE, FALLTHROUGH = t['overrides'], t['trace'], t['fallthrough']
    ADDRESS_PATCHES = t['address_patches']

    files = sorted(glob.glob(f'{RECOMP}/*.cpp'))
    if not files:
        print(f'no lifted sources under {RECOMP}/ -- run ppu_lifter first', file=sys.stderr)
        return 1

    changed = []
    marker = f'{RECOMP}/.region'
    done = open(marker).read().strip() if os.path.exists(marker) else 'us'
    if done != REGION:
        if done != 'us':
            sys.exit(f'{RECOMP} was post-lifted for region {done}, not {REGION}; re-lift first')
        apply_region(changed)
    if REGION == 'uk':
        TRACE.update(UK_HOOKS)
        # A hook that is not there any more cannot be taken out of a lift: it has to be made again (tools/setup_game.py does).
        with open(f'{RECOMP}/ppu_recomp.h', encoding='utf-8', errors='surrogateescape') as f:
            gone = set(re.findall(r'^void func_([0-9A-F]{8})_lifted\(', f.read(), re.M)) - set(OVERRIDES) - set(TRACE)
        if gone:
            print(f'post_lift: {RECOMP} has {len(gone)} hooks of an older version ({min(gone)} ...): translate the game code again', file=sys.stderr)
            return LIFT_AGAIN
    for f in files:
        patch(f, changed)

    # The header still declares the original name, which is what hle_extra.cpp
    # defines, so it needs no edit -- but the renamed body needs a declaration.
    hdr = f'{RECOMP}/ppu_recomp.h'
    h = before = open(hdr, encoding='utf-8', errors='surrogateescape').read()
    for addr in list(OVERRIDES) + list(TRACE):
        decl = f'void func_{addr}_lifted(ppu_context* ctx);'
        if decl not in h:
            with_it = h.replace(f'void func_{addr}(ppu_context* ctx);',
                                f'void func_{addr}(ppu_context* ctx);\n{decl}')
            if with_it == h:
                continue                  # not a function of this build
            h = with_it
            changed.append(f'{hdr}: declared func_{addr}_lifted')
    new = memory_helpers(h)
    if new != h:
        h = new
        changed.append(f'{hdr}: load/store helpers updated')
    if h != before:                       # a new date on it would build everything again
        open(hdr, 'w', encoding='utf-8', errors='surrogateescape', newline='').write(h)

    if REGION == 'uk':                    # the 60 mode's corrections, tools/rate_places_uk.txt
        import rate_fix
        n = rate_fix.apply(RECOMP)
        if n:
            changed.append(f'{RECOMP}: {n} places of the 60 mode corrected (tools/rate_fix.py)')

    for c in changed:
        print(c)
    print(f'post_lift: {len(changed)} change(s)' if changed else 'post_lift: already applied')
    return 0


if __name__ == '__main__':
    sys.exit(main())
