// This file is part of UltraVNC
// https://github.com/ultravnc/UltraVNC
// https://uvnc.com/
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SPDX-FileCopyrightText: Copyright (C) 2002-2025 UltraVNC Team Members. All Rights Reserved.
// SPDX-FileCopyrightText: Copyright (C) 1999-2002 Vdacc-VNC & eSVNC Projects. All Rights Reserved.
//
 

#ifndef VNCVIEWER_H__
#define VNCVIEWER_H__

#pragma once

#include "res/resource.h"
#include "VNCviewerApp.h"
#include "Log.h"
#include "AccelKeys.h"

#define WM_SOCKEVENT WM_APP+1
#define WM_TRAYNOTIFY WM_SOCKEVENT+1
//adzm 2010-09
#define WM_REQUESTUPDATE WM_TRAYNOTIFY+1
	// WM_REQUESTUPDATE (wParam, lParam)
	// wParam: 
	//		0x00000000 = Full Framebuffer Update Request
	//		0x00000001 = Incremental Framebuffer Update Request
	//		0xFFFFFFFF = 'Appropriate' Framebuffer Update Request
//adzm 2010-09
#define WM_UPDATEREMOTECLIPBOARDCAPS WM_REQUESTUPDATE+1
#define WM_UPDATEREMOTECLIPBOARD WM_REQUESTUPDATE+2
#define WM_NOTIFYPLUGINSTREAMING WM_REQUESTUPDATE+3
//adzm 2010-09
#define WM_SENDKEEPALIVE WM_NOTIFYPLUGINSTREAMING+1
#define WM_SOCKEVENT6 WM_SENDKEEPALIVE+1
#define WM_SOCKEVENT4 WM_SENDKEEPALIVE+2
#define WM_HIGHRESOLUTIONWHEEL WM_SENDKEEPALIVE+3
#define WM_REQUESTREMOTECLIPBOARD WM_HIGHRESOLUTIONWHEEL+1
#define WM_RETRYCLIPBOARD WM_REQUESTREMOTECLIPBOARD+1

// The Application
extern VNCviewerApp *pApp;

// Global logger - may be used by anything
extern Log vnclog;
extern AccelKeys TheAccelKeys;

// Display given window in centre of screen
void CentreWindow(HWND hwnd);

// Convert "host:display" into host and port
// Returns true if valid.
bool ParseDisplay(LPTSTR display, LPTSTR phost, int hostlen, int *port);

// Reload language DLL and all strings
void ReloadLanguage(const wchar_t* langCode);

// Macro DIALOG_MAKEINTRESOURCE is used to allow both normal windows dialogs
// and the selectable aspect ratio dialogs under WinCE (PalmPC vs HPC).
#define DIALOG_MAKEINTRESOURCE MAKEINTRESOURCE
#endif