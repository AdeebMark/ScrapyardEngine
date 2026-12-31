/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#pragma once
/* TM_RENDERER=vulkan: the renderer on Vulkan (src/vk12) instead of Direct3D 12. Without a card that can, Direct3D stays
 * and the reason is kept. Called once, before anything of the renderer. */
void tm_renderer_choose();
bool tm_renderer_vulkan();             /* it runs on Vulkan */
void tm_renderer_save();               /* behind a preparation: what the driver made is kept for the next start */
const char* tm_renderer_why_not();     /* asked for and refused: a sentence; else "" */
