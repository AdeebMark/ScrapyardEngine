/*
 * ps3recomp - native OSK host for Windows (see osk_native.h)
 *
 * The title's executable draws the keyboard itself, so this only passes a
 * request on to it. Without a hook a dialog answers at once with its initial
 * text: a title that opens one goes on instead of waiting for ever.
 */
#include "osk_native.h"
#if defined(PS3RECOMP_NATIVE_OSK) && defined(_WIN32) && !defined(PS3RECOMP_TEST_NATIVE_OSK)
void (*g_osk_open_hook)(const OskNativeRequest* request);   /* on the guest's thread; the text goes to osk_native_did_finish */
void (*g_osk_close_hook)(uint64_t token);

int osk_native_available(void) { return 1; }

void osk_native_open(const OskNativeRequest* request)
{
    if (!osk_native_is_pending(request->token)) return;
    osk_native_did_open(request->token);
    if (g_osk_open_hook) { g_osk_open_hook(request); return; }
    uint32_t n = 0;
    while (n < request->limit && request->initial[n]) n++;
    osk_native_did_finish(request->token, 0, request->initial, n);
}

void osk_native_close(uint64_t token) { if (g_osk_close_hook) g_osk_close_hook(token); }
void osk_native_confirm(uint64_t token) { (void)token; }   /* the control mailbox is not read on Windows */
#endif
