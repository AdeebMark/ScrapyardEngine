#if defined(_WIN32) && defined(TM_TITLE_BCES01400)
/* The effects of the new cars in the renderer: not there yet, so every answer is 0 and the hooks draw them with particles. */
#include "newcars_draw.h"
void rsx_live_draw_storms_prepare(void) {}
int  rsx_live_draw_storms(uint32_t, const rsx_storm*, int) { return 0; }
void rsx_live_draw_skulls_prepare(void) {}
int  rsx_live_draw_skulls(uint32_t, const rsx_skull*, int, const rsx_jet*, int) { return 0; }
#endif
