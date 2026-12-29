// web.h - the web page and its API, on the local network only.
//
// Only answers devices in its own subnet. Every request that changes something
// must carry the header "X-GS3: 1": a web page from elsewhere, open in a browser
// on the same network, can't send that without asking first, so it can't
// switch the machine on behind your back.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

void webBegin();
void webLoop();
