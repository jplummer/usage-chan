/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Jon Plummer
 */
#pragma once

// Step 1 of setup: get the device onto the home network. Opens the device's own
// network, serves one page that asks for WiFi details, and tries them while the
// phone is still connected, so a wrong password is reported where it can be
// fixed. Saves the details and returns once the device has joined.
//
// With reconnect=true the token is already stored and only the WiFi changes,
// so the page doesn't point to step 2.
//
// The device's own network may still be up on return, so the phone can finish
// reading. Call wifiSetupEnd() to close it.
void runWifiSetup(bool reconnect);
void wifiSetupEnd();
