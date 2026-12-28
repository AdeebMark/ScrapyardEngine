/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* settings.ini beside the exe, one NAME=value a line: puts one line in, every other one as it is. false = it could not be written.
 * tm_setting_drop takes the line out. */
bool tm_setting_keep(const char* name, const char* value);
bool tm_setting_drop(const char* name);
