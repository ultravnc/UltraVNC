// This file is part of UltraVNC
// https://github.com/ultravnc/UltraVNC
// https://uvnc.com/
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SPDX-FileCopyrightText: Copyright (C) 2002-2025 UltraVNC Team Members. All Rights Reserved.
// SPDX-FileCopyrightText: Copyright (C) 1999-2002 Vdacc-VNC & eSVNC Projects. All Rights Reserved.
// SPDX-FileCopyrightText: Copyright (C) 1999 AT&T Laboratories Cambridge. All Rights Reserved.
//


#include "stdhdrs.h"
#include "vncviewer.h"
#include "ClientConnection.h"
#include "Exception.h"
#include <new>
extern char sz_C1[64];
extern char sz_C2[64];
extern char sz_C3[64];

// This file contains the code for getting text from, and putting text into
// the Windows clipboard.

//
// ProcessClipboardChange
// Called by ClientConnection::WndProc.
// We've been informed that the local clipboard has been updated.
// If it's text we want to send it to the server.
//

void ClientConnection::ProcessLocalClipboardChange()
{
	vnclog.Print(2, _T("Clipboard changed\n"));
	
	HWND hOwner = GetClipboardOwner();

	//adzm 2010-05-11 - Ignore clipboard while initializing (copying a password, for example, will end up sending a packet and causing a failure)
	if (!m_running)
	{
		vnclog.Print(2, _T("Ignore Clipboard while initializing!\n"));
		//m_initialClipboardSeen = true;
	}
	else if (m_settingClipboardViewer)
	{
		vnclog.Print(2, _T("Ignore Clipboard while setting viewer!\n"));
		//m_initialClipboardSeen = true;
	}
	else if (m_pFileTransfer && (m_pFileTransfer->m_fFileTransferRunning ||m_pFileTransfer->m_fFileUploadRunning || m_pFileTransfer->m_fFileDownloadRunning))
	{
		vnclog.Print(2, _T("Defer clipboard while file transfer is busy\n"));
		UpdateRemoteClipboard();
		//m_initialClipboardSeen = true;
	}
	else if (hOwner == m_hwndcn) {
		vnclog.Print(2, _T("We changed it - ignore!\n"));
	/*} else if (!m_initialClipboardSeen) {
		vnclog.Print(2, _T("Don't send initial clipboard!\n"));
		m_initialClipboardSeen = true;*/
	} else if (!m_opts->m_DisableClipboard && !m_opts->m_ViewOnly) {
		{
			omni_mutex_lock l(m_clipMutex);
			KillTimer(m_hwndcn, ClipboardRetryTimer);
			m_clipboardRetryData.clear();
			m_clipboardRetryAttempts = 0;
			m_clipboardLocalRetry = false;
			m_clipboardRetryFlags = 0;
		}
		UpdateRemoteClipboard();
	}
	// Pass the message to the next window in clipboard viewer chain
	if (m_hwndNextViewer != NULL && m_hwndNextViewer != (HWND)INVALID_HANDLE_VALUE) {
		vnclog.Print(6, _T("Passing WM_DRAWCLIPBOARD to 0x%08x\n"), m_hwndNextViewer);
		// use SendNotifyMessage instead of SendMessage so misbehaving or hung applications
		// (like ourself before this) won't cause our thread to hang.
		::SendNotifyMessage(m_hwndNextViewer, WM_DRAWCLIPBOARD , 0,0); 
	} else {
		vnclog.Print(6, _T("No next window in chain; WM_DRAWCLIPBOARD will not be passed\n"), m_hwndNextViewer);
	}
}


// adzm - 2010-07 - Extended clipboard
void ClientConnection::UpdateRemoteClipboard(CARD32 overrideFlags)
{			
	// The clipboard should not be modified by more than one thread at once
	omni_mutex_lock l(m_clipMutex);
	auto retry = [this, overrideFlags](bool failed = true) {
		if (!m_clipboardLocalRetry)
			m_clipboardRetryAttempts = 0;
		m_clipboardLocalRetry = true;
		m_clipboardRetryFlags = overrideFlags;
		if (failed)
			ScheduleClipboardRetry();
		else if (!SetTimer(m_hwndcn, ClipboardRetryTimer, 250, NULL))
			m_clipboardLocalRetry = false;
	};
	
	if (m_opts->m_DisableClipboard || m_opts->m_ViewOnly || !m_running)
		return;
	if (m_pFileTransfer && (m_pFileTransfer->m_fFileTransferRunning || m_pFileTransfer->m_fFileUploadRunning || m_pFileTransfer->m_fFileDownloadRunning)) {
		retry(false);
		return;
	}
	if (m_clipboard.settings.m_bSupportsEx) {
		ClipboardData newClipboard;

		if (newClipboard.Load(NULL, true)) {
			m_clipboardLocalRetry = false;
			if (m_clipboard.m_hasExtendedCRC && newClipboard.ExtendedCRC() == m_clipboard.m_extendedCRC && overrideFlags == 0) {
				vnclog.Print(6, _T("Ignoring extended SendClientCutText due to identical data\n"));
				return;
			}

			m_clipboard.UpdateClipTextEx(newClipboard, overrideFlags);
			
			if (m_clipboard.m_bNeedToProvide) {
				m_clipboard.m_bNeedToProvide = false;
				int actualLen = m_clipboard.extendedClipboardDataMessage.GetDataLength();

				rfbClientCutTextMsg message;
				memset(&message, 0, sizeof(rfbClientCutTextMsg));
				message.type = rfbClientCutText;

				message.length = Swap32IfLE(-actualLen);
				
				//adzm 2010-09
				WriteExactQueue((char*)&message, sz_rfbClientCutTextMsg, rfbClientCutText);
				WriteExact((char*)(m_clipboard.extendedClipboardDataMessage.GetData()), m_clipboard.extendedClipboardDataMessage.GetDataLength());
			
				vnclog.Print(6, _T("Sent extended clipboard\n"));
			}

			m_clipboard.extendedClipboardDataMessage.Reset();

			if (m_clipboard.m_bNeedToNotify) {
				m_clipboard.m_bNeedToNotify = false;
				if (m_clipboard.settings.m_bSupportsEx) {

					int actualLen =m_clipboard.extendedClipboardDataNotifyMessage.GetDataLength();

					rfbClientCutTextMsg message;
					memset(&message, 0, sizeof(rfbClientCutTextMsg));
					message.type = rfbClientCutText;

					message.length = Swap32IfLE(-actualLen);

					WriteExactQueue((char*)&message, sz_rfbClientCutTextMsg, rfbClientCutText);
					WriteExact((char*)(m_clipboard.extendedClipboardDataNotifyMessage.GetData()), m_clipboard.extendedClipboardDataNotifyMessage.GetDataLength());

				}
				m_clipboard.extendedClipboardDataNotifyMessage.Reset();
			}

		} else {
			vnclog.Print(6, _T("Failed to load local clipboard!\n"));
			retry();
		}
	} else {		
		vnclog.Print(6, _T("Checking clipboard...\n"));
		ClipboardHolder holder(m_hwndcn);
		if (holder.m_bIsOpen) {
			vnclog.Print(6, _T("Opened...\n"));
			HGLOBAL hglb = GetClipboardData(CF_TEXT); 
			if (hglb == NULL) {
				m_clipboardLocalRetry = false;
				vnclog.Print(6, _T("No CF_TEXT!\n"));
			} else {
				vnclog.Print(6, _T("Got CF_TEXT!\n"));
				LPSTR lpstr = (LPSTR) GlobalLock(hglb);
				if (!lpstr) {
					retry();
					return;
				}
				
				char *contents = new char[strlen(lpstr) + 1];
				char *unixcontents = new char[strlen(lpstr) + 1];
				strcpy_s(contents, strlen(lpstr) + 1, lpstr);
				GlobalUnlock(hglb);
				m_clipboardLocalRetry = false;
				
				// Translate to Unix-format lines before sending
				int j = 0;
				for (int i = 0; contents[i] != '\0'; i++) {
					if (contents[i] != '\x0d') {
						unixcontents[j++] = contents[i];
					}
				}
				unixcontents[j] = '\0';
				try {
					SendClientCutText(unixcontents, strlen(unixcontents));
				} catch (WarningException &e) {
					vnclog.Print(0, _T("Exception while sending clipboard text : %s\n"), e.GetInfo());
					DestroyWindow(m_hwndcn);
				}
				delete [] contents; 
				delete [] unixcontents;
			}
		} else {
			retry();
		}
	}
}

// adzm - 2010-07 - Extended clipboard
void ClientConnection::UpdateRemoteClipboardCaps(bool bSavePreferences)
{
	omni_mutex_lock l(m_clipMutex);
	if (!m_clipboard.settings.m_bSupportsEx) return;

	ExtendedClipboardDataMessage extendedClipboardDataMessage;
	
	if (m_opts->m_DisableClipboard || m_opts->m_ViewOnly) {
		// messages and formats that we can handle
		extendedClipboardDataMessage.m_pExtendedData->flags = Swap32IfLE(clipCaps | clipText | clipRTF | clipHTML | clipDIB);

		// now include our limits in order of enum value
		extendedClipboardDataMessage.AppendInt(0);
		extendedClipboardDataMessage.AppendInt(0);
		extendedClipboardDataMessage.AppendInt(0);
		extendedClipboardDataMessage.AppendInt(0);
	} else {
		if (bSavePreferences) {
			SaveClipboardPreferences();
		}
		m_clipboard.settings.PrepareCapsPacket(extendedClipboardDataMessage);
	}

	int actualLen = extendedClipboardDataMessage.GetDataLength();

	rfbClientCutTextMsg message;
	memset(&message, 0, sizeof(rfbClientCutTextMsg));
	message.type = rfbClientCutText;

	message.length = Swap32IfLE(-actualLen);
	
	//adzm 2010-09
	WriteExactQueue((char*)&message, sz_rfbClientCutTextMsg, rfbClientCutText);
	WriteExact((char*)(extendedClipboardDataMessage.GetData()), extendedClipboardDataMessage.GetDataLength());
}

void ClientConnection::RequestRemoteClipboard(CARD32 formats, bool automatic)
{
	omni_mutex_lock l(m_clipMutex);
	if (!m_clipboard.settings.m_bSupportsEx || m_opts->m_DisableClipboard || m_opts->m_ViewOnly || !m_running ||
		(m_pFileTransfer && (m_pFileTransfer->m_fFileTransferRunning || m_pFileTransfer->m_fFileUploadRunning || m_pFileTransfer->m_fFileDownloadRunning)))
		return;
	formats = m_clipboard.RequestFormats(formats, automatic);
	if (!formats)
		return;
	ExtendedClipboardDataMessage extendedClipboardDataMessage;

	int actualLen = extendedClipboardDataMessage.GetDataLength();
	extendedClipboardDataMessage.AddFlag(clipRequest | formats);

	rfbClientCutTextMsg message;
	memset(&message, 0, sizeof(rfbClientCutTextMsg));
	message.type = rfbClientCutText;

	message.length = Swap32IfLE(-actualLen);
	
	//adzm 2010-09
	WriteExactQueue((char*)&message, sz_rfbClientCutTextMsg, rfbClientCutText);
	WriteExact((char*)(extendedClipboardDataMessage.GetData()), extendedClipboardDataMessage.GetDataLength());
}

// We've read some text from the remote server, and
// we need to copy it into the local clipboard.
// Called by ClientConnection::ReadServerCutText()
// adzm - 2010-07 - Extended clipboard
void ClientConnection::UpdateLocalClipboard(char *buf, int len)
{	
	if (m_opts->m_DisableClipboard || m_opts->m_ViewOnly)
		return;

	// Copy to wincontents replacing LF with CR-LF
	char *wincontents = new char[len * 2 + 1];

	int j = 0;;
	for (int i = 0; buf[i] != 0; i++, j++) {
		if (buf[i] == '\x0a') {
			wincontents[j++] = '\x0d';
			len++;
		}
		wincontents[j] = buf[i];
	}
	wincontents[j] = '\0';

    // The clipboard should not be modified by more than one thread at once
    {
        omni_mutex_lock l(m_clipMutex);
		ClipboardHolder holder(m_hwndcn);

		if (!holder.m_bIsOpen) {
			vnclog.Print(2, _T("UpdateLocalClipboard: Failed to open clipboard! Last error 0x%08x"), GetLastError());
			delete [] wincontents;
			return;
        }
        if (! ::EmptyClipboard()) {
			vnclog.Print(2, _T("UpdateLocalClipboard: Failed to empty clipboard! Last error 0x%08x"), GetLastError());
			delete [] wincontents;
			return;
        }
			
		int finalLen = strlen(wincontents) + 1;

        // Allocate a global memory object for the text. 
        HGLOBAL hglbCopy = GlobalAlloc(GMEM_DDESHARE, finalLen); // in bytes
        if (hglbCopy != NULL) { 
	        // Lock the handle and copy the text to the buffer.  
	        LPSTR lpstrCopy = (LPSTR) GlobalLock(hglbCopy);
			memcpy(lpstrCopy, wincontents, finalLen); // in bytes
	        lpstrCopy[finalLen - 1] = 0;    // null character
	        GlobalUnlock(hglbCopy);          // Place the handle on the clipboard.  
			
			// Convert ANSI to Unicode for m_strLastCutText (now std::wstring)
			int nWideLen = MultiByteToWideChar(CP_ACP, 0, wincontents, -1, NULL, 0);
			if (nWideLen > 0) {
				wchar_t* wideStr = new wchar_t[nWideLen];
				MultiByteToWideChar(CP_ACP, 0, wincontents, -1, wideStr, nWideLen);
				m_clipboard.m_strLastCutText = wideStr;
				delete[] wideStr;
			}

	        SetClipboardData(CF_TEXT, hglbCopy); 
        }
		
        delete [] wincontents;
    }
}

void ClientConnection::ScheduleClipboardRetry()
{
	if (m_clipboardRetryAttempts++ < 20 && SetTimer(m_hwndcn, ClipboardRetryTimer, 100, NULL))
		return;
	vnclog.Print(2, _T("Clipboard retry stopped after %u attempts\n"), m_clipboardRetryAttempts);
	m_clipboardLocalRetry = false;
	m_clipboardRetryData.clear();
	m_clipboard.m_requestedRemoteFormats = 0;
}

void ClientConnection::CancelClipboardRetry()
{
	omni_mutex_lock l(m_clipMutex);
	KillTimer(m_hwndcn, ClipboardRetryTimer);
	m_clipboardLocalRetry = false;
	m_clipboardRetryData.clear();
	m_clipboardRetryFlags = 0;
	m_clipboardRetryAttempts = 0;
}

void ClientConnection::RetryClipboard()
{
	KillTimer(m_hwndcn, ClipboardRetryTimer);
	CARD32 flags = 0;
	bool send = false;
	{
		omni_mutex_lock l(m_clipMutex);
		if (!m_running || m_opts->m_DisableClipboard || m_opts->m_ViewOnly) {
			m_clipboardLocalRetry = false;
			m_clipboardRetryData.clear();
			return;
		}
		if (m_pFileTransfer && (m_pFileTransfer->m_fFileTransferRunning || m_pFileTransfer->m_fFileUploadRunning || m_pFileTransfer->m_fFileDownloadRunning)) {
			if ((m_clipboardLocalRetry || !m_clipboardRetryData.empty()) && !SetTimer(m_hwndcn, ClipboardRetryTimer, 250, NULL)) {
				m_clipboardLocalRetry = false;
				m_clipboardRetryData.clear();
			}
			return;
		}
		if (!m_clipboardRetryData.empty()) {
			if (GetClipboardSequenceNumber() != m_clipboardRetrySequence) {
				m_clipboardRetryData.clear();
				m_clipboard.m_requestedRemoteFormats = 0;
			} else {
				try {
					ExtendedClipboardDataMessage message;
					message.EnsureBufferLength((int)m_clipboardRetryData.size(), false);
					memcpy(message.GetBuffer(), m_clipboardRetryData.data(), m_clipboardRetryData.size());
					ClipboardData data;
					if (message.SetReceivedLength((int)m_clipboardRetryData.size()) && data.Restore(m_hwndcn, message, &m_clipboardRetrySequence)) {
						m_clipboard.AcceptRemoteData(data);
						m_clipboardRetryData.clear();
					} else {
						ScheduleClipboardRetry();
					}
				} catch (const std::bad_alloc&) {
					std::vector<BYTE>().swap(m_clipboardRetryData);
					m_clipboardLocalRetry = false;
					m_clipboard.m_requestedRemoteFormats = 0;
					vnclog.Print(0, _T("Clipboard retry abandoned: out of memory\n"));
				}
			}
		}
		if (m_clipboardLocalRetry && m_clipboardRetryData.empty()) {
			flags = m_clipboardRetryFlags;
			send = flags != 0 || GetClipboardOwner() != m_hwndcn;
			if (!send)
				m_clipboardLocalRetry = false;
		}
	}
	if (send) {
		try {
			UpdateRemoteClipboard(flags);
		} catch (Exception &e) {
			vnclog.Print(0, _T("Clipboard retry send failed: %s\n"), e.GetInfo());
			PostMessage(m_hwndMain, WM_CLOSE, reconnectcounter, 1);
		}
	}
}

void ClientConnection::SaveClipboardPreferences()
{
	omni_mutex_lock l(m_clipMutex);

	{
		DWORD dwClipboardPrefs = 0;
		if (m_clipboard.settings.m_nLimitText > 0) {
			dwClipboardPrefs |= clipText;
		}
		if (m_clipboard.settings.m_nLimitRTF > 0) {
			dwClipboardPrefs |= clipRTF;
		}
		if (m_clipboard.settings.m_nLimitHTML > 0) {
			dwClipboardPrefs |= clipHTML;
		}
		//ofnInit();
		char buf[32];
		sprintf_s(buf, "%d", dwClipboardPrefs);
		{ char _fn[MAX_PATH]; WideCharToMultiByte(CP_UTF8,0,m_opts->getDefaultOptionsFileName(),-1,_fn,MAX_PATH,NULL,NULL); vnclog.Print(1, _T("Saving to %S\n"), m_opts->getDefaultOptionsFileName()); WritePrivateProfileStringA("connection", "ClipboardPrefs", buf, _fn); }
	}
}

bool ClientConnection::LoadClipboardPreferences()
{
	omni_mutex_lock l(m_clipMutex);
	DWORD dwClipboardPrefs = 0;
//	ofnInit();
	{ char _fn[MAX_PATH]; WideCharToMultiByte(CP_UTF8,0,m_opts->getDefaultOptionsFileName(),-1,_fn,MAX_PATH,NULL,NULL); vnclog.Print(1, _T("Loading from %S\n"), m_opts->getDefaultOptionsFileName()); dwClipboardPrefs = clipText | clipRTF | clipHTML; dwClipboardPrefs = GetPrivateProfileIntA("connection", "ClipboardPrefs", dwClipboardPrefs, _fn); }
	dwClipboardPrefs |= clipText;
	if (!(dwClipboardPrefs & clipRTF)) {
		m_clipboard.settings.m_nLimitRTF = 0;
	}
	if (!(dwClipboardPrefs & clipHTML)) {
		m_clipboard.settings.m_nLimitHTML = 0;
	}
	return true;
}
