/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 oauramos
 *
 * Vendored from claude-usage-stick (github.com/oauramos/claude-usage-stick).
 * Modified: the DUST_UI guard is gone (one board here), and PANEL_ACT_TOKEN is
 * new — the token probe is deferred to loop() rather than run inline, because
 * fetching happens on a worker task in this project and a handler must not
 * touch g_token while that worker is reading it. See PLAN-web-panel.md.
 *
 * See docs/attribution.md.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>

// LAN control panel: HTTP on :80 in STA mode, login = the device PIN.
// Single-threaded: handlers run inside panelService(), which is called from
// loop() and from every blocking wait in the boot phases. Handlers never draw
// and never block; anything slow or destructive is deferred through the
// action flags below and drained by loop().

// Action flags returned by panelTakeAction() once they are due.
static const uint8_t PANEL_ACT_REFRESH       = 0x01;  // ask the fetcher for a poll now
static const uint8_t PANEL_ACT_REDRAW        = 0x02;  // redraw dashboard (no fetch)
static const uint8_t PANEL_ACT_FLIP          = 0x04;  // apply g_settings.flip, then redraw
static const uint8_t PANEL_ACT_TOKEN         = 0x08;  // swap in the pending token, then refresh
static const uint8_t PANEL_ACT_REBOOT        = 0x10;
static const uint8_t PANEL_ACT_FACTORY_RESET = 0x20;

void    panelBegin(const char* hostname);   // mDNS + routes + server start
void    panelService();                     // pump one handleClient pass
bool    panelUnlockPending();               // a web login decrypted the token while locked
void    panelConsumeUnlock();
uint8_t panelTakeAction();                  // due actions; reboot/reset wait ~400ms so the response flushes

// Copies the token waiting to go live into `out` and zeroes the pending buffer.
// Only meaningful right after PANEL_ACT_TOKEN comes back from panelTakeAction().
// Returns false if there was nothing pending, in which case `out` is untouched.
bool    panelTakePendingToken(char* out, size_t outLen);
