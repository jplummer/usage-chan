/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 oauramos
 *
 * Vendored from claude-usage-stick (github.com/oauramos/claude-usage-stick).
 * Modified: the portal now asks only for the token, PIN and preferences, on the
 * home network. WiFi moved to wifi_setup.h.
 *
 * See docs/attribution.md.
 */
#pragma once

// Step 2 of setup. Needs the device already on the home network. Serves a page at
// usage-chan.local that takes the token and PIN, encrypts the token, saves it to
// NVS and reboots. Never returns.
void runTokenPortal(const char* ssid);
