# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Puts the source into the local copy of the public repository: the same files as in a release (tools/make_release.py), as they are in git.

    python tools/publish_public.py D:\\ScrapyardEngine-public      copies, then shows what changed. Look at it, then commit and push there.

What must not go out stops it: parts of the game, keys, the private notes (CLAUDE.md), names of this PC. Files of the public repository
alone (.github) stay; everything else there that is not in the list any more is taken away."""
import os, re, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_release import LEAVE_OUT, git, runtime_files, wrong
PRIVATE = re.compile(rb'-----BEGIN [A-Z ]*PRIVATE KEY-----\s+[A-Za-z0-9+/]{20}|gh[pousr]_[A-Za-z0-9]{20}|github_pat_\w{20}|[A-Za-z0-9._%+-]+@(?!users\.noreply|example\.)[A-Za-z0-9-]+\.(?:net|com|org)\b')
KEEP = re.compile(r'^\.github/')
def main():
    to = os.path.abspath(sys.argv[1]); at = lambda n: os.path.join(to, *n.split('/'))
    run = lambda *a: subprocess.run(['git', '-C', to, *a], capture_output=True, check=True).stdout.decode('utf-8')
    if 'AdeebMark/ScrapyardEngine' not in run('remote', 'get-url', 'origin'): raise SystemExit('That is not the public repository.')
    if git('status', '--porcelain', '--untracked-files=no').strip(): raise SystemExit('There are changes that are not committed.')
    files = {n: subprocess.run(['git', 'show', 'HEAD:' + n], cwd=os.path.join(os.path.dirname(__file__), '..'), capture_output=True, check=True).stdout
             for n in git('ls-files', '-z').split('\0') if n and not LEAVE_OUT.match(n)}
    more = runtime_files(); bad = ['%s: %s' % (n, w) for n, d in files.items() if (w := wrong(n, d))] + ['%s: %s' % (n, w) for n, d in more.items() if (w := wrong(n[len('ps3recomp/'):], d))]
    bad += ['%s: %s' % (n, m.group()[:60]) for n, d in files.items() if b'\0' not in d[:4096] for m in PRIVATE.finditer(d)]
    if bad: raise SystemExit('Nothing copied. These must not go out:\n  ' + '\n  '.join(bad))
    files.update(more)      # ps3recomp with our changes; its authors' addresses in it are public already
    for n in run('ls-files', '-z').split('\0'):
        if n and n not in files and not KEEP.match(n): os.remove(at(n)); print('gone:', n)
    for n, d in files.items():
        os.makedirs(os.path.dirname(at(n)), exist_ok=True)
        with open(at(n), 'wb') as f: f.write(d)
    run('add', '-A'); print(run('status', '--short')); print(len(files), 'files')
if __name__ == '__main__': main()
