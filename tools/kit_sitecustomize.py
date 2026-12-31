# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Goes into the Python of a download as sitecustomize.py (tools/make_kit.py): every Python started with it reads this first.
Under Wine about one start of a program in a thousand fails with error 731 (ERROR_WAIT_1: the end of a wait taken for a fault) when many are
started at once, and the setup starts hundreds. Nothing runs then, so it is started again. On Windows that error does not come."""
import _winapi, time
_create = _winapi.CreateProcess
def _again(*a):
    for n in range(8):
        try: return _create(*a)
        except OSError as e:
            if e.winerror != 731 or n == 7: raise
            time.sleep(.05 * (n + 1))
_winapi.CreateProcess = _again
