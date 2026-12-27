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
    '005CD270': 'Menu::updateFocus(this, index)',
    '005B37E8': "the menu movie's fscommand handler (.., .., command, arguments)",
    '005BD56C': 'Widget::draw(this, place): in-game menus (pause, quit, ...)',
    '001147CC': 'files a tuning number (registry, name, where, default): whole number, src/arena.cpp',
    '00114800': 'the same: float',
    '00114834': 'the same: byte',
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
    '001EBD80': 'every shot of every weapon starts here: src/replay_world.cpp',
    '001D9B1C': 'loads a vehicle (kind, player): src/replay_world.cpp',
    '002AF3AC': 'vehicle, colours and paint of a player: src/replay_world.cpp',
    '001390E8': 'names, bars, damage numbers on the screen: src/camera.cpp',
    '003BF560': 'the pager of detailed textures, once a frame: src/tex_pages.cpp',
    '00167440': "another player's gunner: src/online.cpp",
    '00167658': 'the same, the second kind: src/online.cpp',
    # src/newcars: Crazy 8, Yellow Jacket, Twister, Dragula
    '0005AB88': 'training script: is it the same car',
    '00086090': 'which node receives the paint',
    '00086150': 'the same, read',
    '00086170': 'paint files',
    '000861F8': 'the same',
    '00086320': 'names of colours and skins',
    '000863A0': 'the same',
    '00086404': 'the same',
    '00086468': 'the same',
    '000864CC': 'paint files',
    '00086FBC': 'can it be painted',
    '00086FF4': 'is a skin allowed',
    '000870D8': 'default looks',
    '00087210': 'the look that was chosen',
    '000C8AE8': 'the picture beside KILLED BY',
    '000DAB64': 'a computer driver gets a car',
    '00155098': 'the next opponent',
    '0015A034': 'paint records',
    '0015A05C': 'the same',
    '0015A088': 'the same',
    '0018301C': 'portraits',
    '001ACD80': 'trophies that count kills by car',
    '001BE4E8': "a car's weapons",
    '001C5BC0': 'a ram, on the PC of the victim',
    '001C94E8': 'match rules: a car is lost',
    '001CB900': 'health',
    '001E4470': "KILLED BY: a computer driver's car",
    '0026587C': 'the look in the request to the host',
    '00265B04': 'a ram, on the PC of the attacker',
    '0028D760': "a computer driver's name",
    '002A1928': 'match rules: is the car free',
    '002AA25C': 'match rules: is there a limit for this car',
    '002AF300': "a player's car is written down: its look",
    '0038AA60': 'the people of a car are made',
    '00262038': 'the announcer names a car that was destroyed',
    '0039C6DC': 'who leans out for a special',
    '003C3DEC': 'menu cars: which rows ours use',
    '003C4B40': 'the same',
    '003C6E9C': 'names for the menus',
    '003C74C0': 'a menu car gets its paint',
    '003C78E8': 'menu cars: their paint is ordered',
    '003C9900': 'menu cars: where they stand',
    '003CD1A8': 'menu cars: which rows ours use',
    '003CD4E4': 'the same',
    '003CD76C': 'the same',
    '00437A14': 'game room: may this car stay',
    '004ADED4': 'respawn page: the same',
    '004D9058': 'story garage: is it the same car',
    '005C244C': 'lists of cars: room for 28',
    '005E08B4': 'lists of cars: which one comes next',
    '00602FE0': "sounds of launchers: the donor's name",
    '0060319C': 'the same',
    '00603680': 'the same',
    '0060383C': 'the same',
    '0060FFE0': 'sound files of a car',
    '006140EC': "voices: no gunner's voice for Twister",
    '006142C0': 'the same',
    '00614480': 'the same',
    '009B3740': "a sound bank comes into memory: the engine's pitch",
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
        import newcars_patch                # 28 cars instead of 25, tools/newcars_places_uk.txt
        n = newcars_patch.apply(RECOMP)
        if n:
            changed.append(f'{RECOMP}: {n} places of the new cars (tools/newcars_patch.py)')

    for c in changed:
        print(c)
    print(f'post_lift: {len(changed)} change(s)' if changed else 'post_lift: already applied')
    return 0


if __name__ == '__main__':
    sys.exit(main())
