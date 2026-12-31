/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The one place for the version (three numbers) and for where updates come from. */
#pragma once
#define SCRAPYARD_VERSION      "0.3.1"
#define SCRAPYARD_VERSION_RC   0,3,1,0
/* The releases of the public repository, for example "https://github.com/<name>/<repository>/releases/latest/download/".
 * Empty: no updates, and the launcher asks nobody for anything. */
#define SCRAPYARD_UPDATE_URL   "https://github.com/AdeebMark/ScrapyardEngine/releases/latest/download/"
/* What is new in each release, as written there: GitHub's own list, open to everybody. */
#define SCRAPYARD_NEWS_URL     "https://api.github.com/repos/AdeebMark/ScrapyardEngine/releases?per_page=20"
/* The public half of the key the releases are signed with: python tools/make_release.py --new-key prints this line. */
#define SCRAPYARD_UPDATE_KEY   "c3f5d4f48cf523b12f0bf74e8d14405d38c96c1b6a7b1ab84a5b943d81e684200cbb7be35d503250c994d633f92891465564a9796b9e0bc5258386e90c24514e"
/* Our server (docs/online.md): where it is, and the SHA-256 of the account service's certificate. A new certificate needs a new launcher. */
#define SCRAPYARD_SERVER       "192.129.133.224"
#define SCRAPYARD_ACCOUNT_PORT 36101
#define SCRAPYARD_SERVER_CERT  "89e04dc1fbd422785777cc9a4d84d6361c70cea07165d45737a1fea8d4e523a3"
