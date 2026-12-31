# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The room server (server/rooms) with many pretend players at once, about 40 s:  python tools/dev/room_server_test.py [players] [port]
Starts its own copy. All sign on, half of them have rooms, all look for rooms, meet, pass packets through it; then half of the lines break."""
import asyncio, hashlib, hmac, os, socket, struct, subprocess, sys, tempfile, time
N = int(sys.argv[1]) if len(sys.argv) > 1 else 2000; PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 36210
R = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..')); T = tempfile.mkdtemp(prefix='sye_rooms_'); names = os.path.join(T, 'names'); os.mkdir(names); LIST = os.path.join(T, 'rooms')
EXE = os.environ.get('ROOM_SERVER', os.path.join(R, 'server', 'rooms', 'target', 'release', 'scrapyard-rooms' + ('.exe' if os.name == 'nt' else '')))
t8 = lambda s: bytes([len(s)]) + s.encode()
frame = lambda k, b=b'': struct.pack('>HB', len(b) + 1, k) + b
class P:
    def __init__(p, i): p.i, p.seen, p.passed, p.peers, p.rooms = i, 0, 0, 0, None
    async def get(p): n = struct.unpack('>H', await p.r.readexactly(2))[0]; b = await p.r.readexactly(n); return b[0], b[1:]
    async def come(p, ticket=b'', name=None, version='v'):
        p.r, p.w = await asyncio.open_connection('127.0.0.1', PORT); name = name or 'Pretend%d' % p.i
        p.w.write(frame(1, b'SYE1' + t8(version) + t8('T') + t8(name) + struct.pack('>QQ', p.i, 7) + os.urandom(64) + bytes(2))); k, b = await p.get()
        if k != 2: return k, b
        p.w.write(frame(3, hmac.new(ticket, b + name.encode(), hashlib.sha256).digest() if ticket else bytes(32))); k, b = await p.get(); assert k == 4, (k, b)
        p.at, p.token = struct.unpack('>HQ', b[:10]); p.mine = b[11]; p.name = b[13:13 + b[12]].decode(); p.task = asyncio.create_task(p.hear()); return k, b
    async def hear(p):
        try:
            while True:
                k, b = await p.get()
                if k == 11: p.new = getattr(p, 'new', 0) + (len(b) - 1) // 304; p.rooms = p.new if b[0] else p.rooms
                if k == 8: p.peers += 1
        except (asyncio.IncompleteReadError, ConnectionError, asyncio.CancelledError): p.over = True
class U(asyncio.DatagramProtocol):
    got = {}
    def datagram_received(s, d, a):
        if d[:2] == b'\xd7\x81': U.seen = getattr(U, 'seen', 0) + 1
        if d[:2] == b'\xd7\x82': U.got[d[4:]] = U.got.get(d[4:], 0) + 1
def ok(x, what): print('ok  ' if x else 'BAD ', what); ok.bad += not x
ok.bad = 0
async def main():
    open(os.path.join(names, 'rusty'), 'w').write('abc'); loop = asyncio.get_running_loop(); t = time.time(); all_ = [P(i) for i in range(N)]
    for i in range(0, N, 100): await asyncio.gather(*(p.come() for p in all_[i:i + 100]))
    ok(len({p.at for p in all_}) == N, '%d players with an address each in %.1f s' % (N, time.time() - t))
    a, b, c = P(N + 1), P(N + 2), P(N + 3); await a.come(b'abc', 'Rusty'); await b.come(b'', 'Rusty'); k, _ = await c.come(version='old'); ok(a.mine and a.name == 'Rusty' and not b.mine and b.name != 'Rusty' and k == 5, 'the ticket counts, another version stays out')
    u, _ = await loop.create_datagram_endpoint(U, local_addr=('127.0.0.1', 0)); u.get_extra_info('socket').setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 22)
    for i, p in enumerate(all_): u.sendto((b'\xd7\x01' + struct.pack('>QI', p.token, i)).ljust(32, b'\0'), ('127.0.0.1', PORT)); await asyncio.sleep(0) if i % 50 else await asyncio.sleep(.002)
    for p in all_[::2]: p.w.write(frame(10, struct.pack('>I', p.i) + bytes(296)))
    await asyncio.sleep(1); ok(U.seen > N * .98, 'the server saw %d of %d' % (U.seen, N))
    t = time.time(); [p.w.write(frame(11)) for p in all_[:200]]
    while time.time() - t < 15 and any(p.rooms is None for p in all_[:200]): await asyncio.sleep(.01)
    ok(all(p.rooms == N // 2 for p in all_[:200]), '200 ask at once for the list of %d rooms: %.2f s' % (N // 2, time.time() - t))
    for p, q in zip(all_[::2], all_[1::2]): p.w.write(frame(7, struct.pack('>H', q.at)))
    await asyncio.sleep(1); ok(all(p.peers == 1 for p in all_[:N // 2 * 2]), 'all meet somebody')
    n = 0
    for r in range(4):
        for p, q in zip(all_[::2], all_[1::2]):
            u.sendto(b'\xd7\x02' + struct.pack('>QH', p.token, q.at) + struct.pack('>II', p.i, r) + bytes(92), ('127.0.0.1', PORT)); n += 1
            if n % 20 == 0: await asyncio.sleep(.002)
    await asyncio.sleep(1); ok(len(U.got) > n * .98 and max(U.got.values()) == 1, 'passed on: %d of %d' % (len(U.got), n))
    s = open(LIST).read(); ok(s.count('\nP\t') + s.startswith('P') == N + 2 and s.count('R\t') == N // 2, 'the list for the account service')
    for p in all_[::2]: p.w.transport.abort()
    # rubbish on both lines
    for i in range(50):
        r, w = await asyncio.open_connection('127.0.0.1', PORT); w.write(os.urandom(500)); u.sendto(os.urandom(i), ('127.0.0.1', PORT)); w.close()
    await asyncio.sleep(2.5); s = open(LIST).read(); ok('R\t' not in s and s.count('P\t') == N - N // 2 + 2, 'half are gone, and their rooms')
    p = all_[0]; was = p.at; await p.come(); ok(p.at == was, 'he comes again and has his address')
s = subprocess.Popen([EXE, '--port', str(PORT), '--bind', '127.0.0.1', '--version', 'v', '--names', names, '--listing', LIST], stdout=subprocess.DEVNULL)
try: time.sleep(.5); asyncio.run(main()); ok(s.poll() is None, 'the server still runs')
finally: s.kill()
print('all good' if not ok.bad else '%d BAD' % ok.bad); sys.exit(ok.bad != 0)
