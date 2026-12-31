/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* The launcher's pictures out of the player's own files: vehicles drawn from their models (car_picture.cpp), the clown of the Play page and the title's name (poster.cpp). They stay on this PC. */
#pragma once
#include <string>
namespace car_picture {
/* <dir>\card-<name>-1.png, unless it is there and newer than the vehicle. folder: where cars\<name>.psarc lies. False: the files are not there. */
bool car(const std::string& usrdir, const std::string& folder, const std::string& name, const std::string& dir);
/* what: "clown" (<dir>\clown-2.png) or "title" (<dir>\title-2.png) */
bool art(const std::string& usrdir, const std::string& what, const std::string& dir);
}
