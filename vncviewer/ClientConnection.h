// This file is part of UltraVNC
// https://github.com/ultravnc/UltraVNC
// https://uvnc.com/
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SPDX-FileCopyrightText: Copyright (C) 2002-2025 UltraVNC Team Members. All Rights Reserved.
// SPDX-FileCopyrightText: Copyright (C) 1999-2002 Vdacc-VNC & eSVNC Projects. All Rights Reserved.
//
 

#ifndef CLIENTCONNECTION_H__
#define CLIENTCONNECTION_H__

#pragma once

#include "stdhdrs.h"
#include <atomic>
#include "omnithread/omnithread.h"
#include "VNCOptions.h"
#include "VNCviewerApp.h"
#include "KeyMap.h"
#include "KeyMapjap.h"
#include <rdr/types.h>
#include "../common/UltraVncZ.h"
#ifdef _VCPKG
#include <zlib.h>
#include <zstd.h>
#else
#include "../zlib/zlib.h"
#include "../zstd/lib/zstd.h"
#endif

extern "C"
{
#ifdef _VCPKG
#include <jpeglib.h>
#else
#include "libjpeg-turbo-win/jpeglib.h"
#endif
}
#include "FileTransfer.h" // sf@2002
#include "TextChat.h" // sf@2002
#include "SessionRecorder.h"
//#include "bmpflasher.h"
#include "MRU.h"
// #include <DSMPlugin/DSMPlugin.h> // sf@2002

//adzm - 2009-06-21
#include <DSMPlugin/DSMPlugin.h>

#include "FullScreenTitleBar.h" //Added by: Lars Werner (http://lars.werner.no)

// adzm - 2010-07 - Extended clipboard
#include "common/Clipboard.h"

#include <vector>
#include <algorithm>
#include <thread>
#include <memory>
#include "./directx/directxviewer.h"
#include "FpsCounter.h"
#include "WheelInput.h"
#include "shellscalingapi.h"

#ifdef _Gii
#include "vnctouch.h"
#define TOUCH_REGISTER_TIMER 1014
#define TOUCH_SLEEP_TIMER 1015
#define IDT_RECORD_TIMER 1017
class vnctouch;
#endif
extern const UINT FileTransferSendPacketMessage;
extern const UINT PrintJobReceivedMessage;

#ifndef maximum
#define maximum(a,b)            (((a) > (b)) ? (a) : (b))
#endif

#ifndef minimum
#define minimum(a,b)            (((a) < (b)) ? (a) : (b))
#endif

//adzm 2010-09
// ethernet packet 1500 - 40 tcp/ip header - 8 PPPoE info
#define G_SENDBUFFER 2904

#define SETTINGS_KEY_NAME "Software\\ORL\\VNCviewer\\Settings"
#define SETTINGS_KEY_NAME2 "Software\\ORL\\VNCviewer\\Settingss"
#define MAX_HOST_NAME_LEN 250

#define ZLIBHEX_DECOMP_UNINITED (-1)
#define BZIP2HEX_DECOMP_UNINITED (-1)

// Messages used by VNCon - Copyright (C) 2001-2003 - Alastair Burr
#define WM_SETSCALING WM_USER+101
#define WM_SETVIEWONLY WM_USER+102
#define WM_GETSCALING WM_USER+103


#define TIGHT_ZLIB_BUFFER_SIZE 512 // Tight encoding
class ClientConnection;
class CDSMPlugin;
typedef void (ClientConnection:: *tightFilterFunc)(int);

void JpegErrorHeader(j_common_ptr cinfo);
struct mybool {
 bool b0 : 1;
 bool b1 : 1;
 bool b2 : 1;
 bool b3 : 1;
 bool b4 : 1;
 bool b5 : 1;
 bool b6 : 1;
 bool b7 : 1;
};

struct BitmapInfo {
  BITMAPINFOHEADER bmiHeader;
  union {
    struct {
      DWORD red;
      DWORD green;
      DWORD blue;
    } mask;
    RGBQUAD color[256];
  };
};

namespace rdr { class InStream; class FdInStream; class ZlibInStream; class xzInStream; class ZstdInStream; }
typedef BOOL(WINAPI* PFN_AdjustWindowRectExForDpi) (LPRECT, DWORD, BOOL, DWORD, UINT);

class ClientConnection  : public omni_thread
{
	friend DWORD WINAPI ReconnectThreadProc(LPVOID);
public:
    HWND m_hSessionDialog;
	int m_port;
	int m_proxyport;
//	int m_proxy;
	bool saved_set;
    TCHAR m_host[MAX_HOST_NAME_LEN];
	TCHAR m_proxyhost[MAX_HOST_NAME_LEN];
	ConnectionType m_connectionType;
//	TCHAR m_remotehost[MAX_HOST_NAME_LEN];
	int  LoadConnection(const wchar_t *fname, bool fFromDialog, bool defaultOption = false);
	void HandleQuickOption();

    void RebuildToolbar(HWND hwnd); // 24 March 2008 jdp
	void GTGBS_CreateDisplay(void);
	void CreateButtons(BOOL mini,BOOL ultra);
	//ClientConnection();
	ClientConnection(VNCviewerApp *pApp);
	ClientConnection(VNCviewerApp *pApp, SOCKET sock);
	ClientConnection(VNCviewerApp *pApp, LPTSTR host, int port);
	ClientConnection(VNCviewerApp *pApp, LPTSTR configFile);
	virtual ~ClientConnection();
	void CloseWindows();
	void Run();
	void KillThread();
	void SuspendThread();

	// Helper to centralize QuietException throwing with bridge cleanup
	void QuietException_helper(const wchar_t* info);

	// Exceptions 
	class UserCancelExc {};
	class AuthenticationExc {};
	class SocketExc {};
	class ProtocolExc {};
	class Fatal {};
	HANDLE KillEvent;
	HANDLE KillUpdateThreadEvent;
    bool SetSendTimeout(int msecs = -1);
    bool SetRecvTimeout(int msecs = -1);

	int IsDormant(){ return m_dormant;};

	void SendKeyEvent(CARD32 key, bool down);
	// Types the LOCAL clipboard on the remote machine as Unicode key events
	// (works where a clipboard cannot: e.g. the Windows sign-in screen).
	void TypeClipboardAsKeystrokes();

	// adzm 2010-09
	void SendKeepAlive(bool bForce, bool bAsync);
    void Internal_SendKeepAlive(bool bForce); // 16 july 2008 jdp

	bool m_Is_Listening;

// _Gii need to be global 
	RECT m_TBr;
	int m_hScrollPos, m_vScrollPos;
	rfbServerInitMsg m_si;
	// The size of the current client area
	int m_cliwidth, m_cliheight;
	void WriteExact(char *buf, int bytes); //adzm 2010-09
	void WriteExactFT(char *buf, int bytes);
	void ResizeToolbar(RECT& rect);
	void SaveAllowUntrustedServers();

private:
	bool brfbClientInitExtraMsgSupportNew = false;
	CRITICAL_SECTION crit;
	UltraVncZ *ultraVncZlib;

	UltraVncZ ultraVncZTight[4];
	Fps fps;
#ifdef _Gii
	vnctouch *mytouch;
#endif
	static LRESULT CALLBACK WndProc(HWND hwnd, UINT iMsg, WPARAM wParam, LPARAM lParam);
	static LRESULT CALLBACK WndProcTBwin(HWND hwnd, UINT iMsg, WPARAM wParam, LPARAM lParam);
	static LRESULT CALLBACK WndProchwnd(HWND hwnd, UINT iMsg, WPARAM wParam, LPARAM lParam);
	void DoBlit();
	VNCviewerApp *m_pApp;

	HBITMAP hbmToolbig;
	HBITMAP hbmToolsmall;
	HBITMAP hbmToolbigX;
	HBITMAP hbmToolsmallX;

	SOCKET m_sock;
	//adzm 2010-09
	char m_QueueBuffer[G_SENDBUFFER+1];
	DWORD m_nQueueBufferLength;
	//adzm 2010-08-01
	DWORD m_LastSentTick;
	bool m_serverInitiated;
	HWND m_hwndcn, m_hbands,m_hwndTB,m_hwndTBwin,m_hwndStatus,m_TrafficMonitor,m_logo_wnd,m_button_wnd;
	HANDLE m_statusThread;
	bool m_remote_mouse_disable;
	bool m_SWselect;
	POINT m_SWpoint;
	HCURSOR hNewCursor;
	HCURSOR hOldCursor;

	void Init(VNCviewerApp *pApp);
	void CreateDisplay();
	// adzm - 2010-07 - Extended clipboard
	void UpdateMenuItems();
	void GTGBS_CreateToolbar();
	HWND GTGBS_ShowConnectWindow();
	//DWORD WINAPI GTGBS_ShowStatusWindow(LPVOID lpParameter);
	static LRESULT CALLBACK GTGBS_ShowStatusWindow(LPVOID lpParameter);
	static LRESULT CALLBACK GTGBS_StatusProc(HWND hwnd, UINT iMsg, WPARAM wParam, LPARAM lParam);
	static LRESULT CALLBACK GTGBS_SendCustomKey_proc(HWND Dlg, UINT iMsg, WPARAM wParam, LPARAM lParam);
	void LoadDSMPlugin(bool fForceReload); // sf@2002 - DSM Plugin
	void SetDSMPluginStuff();
	void GetConnectDetails();
	void Connect();
	void ConnectProxy();
	void SetSocketOptions();
	///////////////////////////////////////////////
	void Authenticate(std::vector<CARD32>& current_auth);
	void AuthenticateServer(CARD32 authScheme, std::vector<CARD32>& current_auth);
	void NegotiateProtocolVersion();
	void AuthRSAAES(int keySize, bool encrypted);
	void AuthVeNCrypt();
	// QEMU-compatible SASL client exchange (VeNCrypt subtypes 263/264).
	// Requires TLS to be active and the TLS plugin already installed.
	void AuthSasl(uint8_t* cbData, size_t cbDataLen);
	void AuthVnc();
	void AuthXvp();
	void AuthAppleDH();
	void SendXvpMsg(CARD8 code);
	void AuthSCPrompt(); // adzm 2010-10
	void AuthSessionSelect(); // adzm 2010-10
	void AuthMsLogonI();
	void AuthMsLogonII();
	void AuthMsLogonIII();  // X25519 key exchange, credentials still DES-CBC
	void AuthMsLogonIV();   // X25519 + XChaCha20-Poly1305 AEAD (secure replacement for MS-Logon II/III)
	void AuthSecureVNCPlugin();
	void AuthSecureVNCPlugin_old();
	////////////////////////////////////////////////
	void NegotiateProxy();
	void ReadServerInit(bool reconnect);
	void SendClientInit();
	void CreateLocalFramebuffer();
	void SaveConnection();
	
	
	void SetupPixelFormat();
	void SetFormatAndEncodings();

	// adzm 2010-09
	void HandleFramebufferUpdateRequest(WPARAM wParam, LPARAM lParam);
	void SendIncrementalFramebufferUpdateRequest(bool bAsync);	
	void SendFullFramebufferUpdateRequest(bool bAsync);
	void SendAppropriateFramebufferUpdateRequest(bool bAsync);
	void SendFramebufferUpdateRequest(WPARAM requestType, bool bAsync);

	void Internal_SendIncrementalFramebufferUpdateRequest();	
	void Internal_SendFullFramebufferUpdateRequest();
	void Internal_SendAppropriateFramebufferUpdateRequest();
	void Internal_SendFramebufferUpdateRequest(int x, int y, int w, int h, bool incremental);
	
	//adzm 2010-09 - Now returns false if not processed
	bool ProcessPointerEvent(int x, int y, DWORD keyflags, UINT msg);
 	void SubProcessPointerEvent(int x, int y, DWORD keyflags);
	void ProcessMouseWheel(unsigned axis, int delta);
	bool WheelInputAllowed() const;
	void SendWheelEvent(bool precise, unsigned axis, int delta);
	void SetWheelSupport(WPARAM generation, bool enabled);
	void ResetWheelInput();
	omni_mutex m_wheelMutex;
	WheelInput m_wheelInput;
	ULONG_PTR m_wheelGeneration;
	bool m_wheelConnectionActive; // Protected by m_wheelMutex.
	void SendPointerEvent(int x, int y, int buttonMask);
    void ProcessKeyEvent(int virtkey, DWORD keyData);
	//adzm 2010-09 - Ensure the mouse is moved to the last known spot
	bool FlushThrottledMouseMove();

	//adzm 2010-09
	struct PendingMouseMove {
		PendingMouseMove();

		DWORD dwMinimumMouseMoveInterval; // 150ms
		DWORD dwLastSentMouseMove;

		int x;
		int y;
		DWORD keyflags;

		bool bValid;

		inline bool ShouldThrottle(bool bMouseKeyDown)
		{
			return 
				(GetTickCount() - dwLastSentMouseMove) 
				< 
				(bMouseKeyDown ? (dwMinimumMouseMoveInterval / 2) : dwMinimumMouseMoveInterval);
		};
	};
	PendingMouseMove m_PendingMouseMove;
	int initialupdate_counter;
	void ReadScreenUpdate();
	void Update(RECT *pRect);
	bool IsOnlyOneMonitor();
	void  setTitle();
	void SizeWindow(bool noPosChange = true, bool noSizeChange = false);
	bool ScrollScreen(int dx, int dy, bool absolute = false);
	void UpdateScrollbars();
	void AddRemoveScrollbars(HWND hwnd, RECT Rtb);
	void Scollbar_wm_sizing(WPARAM wParam, LPARAM lParam);
	void Scollbar_wm_siz(HWND hwnd);
	void Scrollbar_RecalculateSize(HWND hwnd);
	bool incorrectParameters(CARD16 width, CARD16 height, CARD16 xx, CARD16 yy, int framebufferWidth, int framebufferHeight);
	void checkParemeters();
    
	void ReadRawRect(rfbFramebufferUpdateRectHeader *pfburh);
	void ReadUltraRect(rfbFramebufferUpdateRectHeader *pfburh);
	void ReadUltra2Rect(rfbFramebufferUpdateRectHeader *pfburh);
	void DecompressJpegRect(BYTE *src, int srclen, BYTE *dst, int dst_size,int w, int h,rfbPixelFormat m_remoteformat);
	void ReadUltraZip(rfbFramebufferUpdateRectHeader *pfburh,HRGN *prgn);
	void ReadCopyRect(rfbFramebufferUpdateRectHeader *pfburh);
    void ReadRRERect(rfbFramebufferUpdateRectHeader *pfburh);
	void ReadCoRRERect(rfbFramebufferUpdateRectHeader *pfburh);
	void ReadHextileRect(rfbFramebufferUpdateRectHeader *pfburh);
	void ReadZlibRect(rfbFramebufferUpdateRectHeader *pfburh, bool zstd);
	void HandleHextileEncoding8(int x, int y, int w, int h);
	void HandleHextileEncoding16(int x, int y, int w, int h);
	void HandleHextileEncoding32(int x, int y, int w, int h);
	
	void ReadRBSRect(rfbFramebufferUpdateRectHeader *pfburh);
	BOOL DrawRBSRect8(int x, int y, int w, int h, CARD8 **pptr);
	BOOL DrawRBSRect16(int x, int y, int w, int h, CARD8 **pptr);
	BOOL DrawRBSRect32(int x, int y, int w, int h, CARD8 **pptr);

	// ClientConnectionFullScreen.cpp
	void SetFullScreenMode(bool enable);
	bool InFullScreenMode();
	void saveScreenPosition();
	void restoreScreenPosition();
	RECT mainRect;
	bool saveScreenPositionOK;
	void RealiseFullScreenMode();
	void BorderlessMode();
	bool BumpScroll(int x, int y);
	CTitleBar TitleBar; //Added by: Lars Werner (http://lars.werner.no)

	//SINGLE WINDOW
	void ReadNewFBSize(rfbFramebufferUpdateRectHeader *pfburh);
	void SendMonitorSizes();

	// Caching
	void SaveArea(RECT &r);
	void CleanCache(RECT &r);
	void RestoreArea(RECT &r);
	void ReadCacheRect(rfbFramebufferUpdateRectHeader *pfburh);
	void ClearCache();
	void ReadCacheZip(rfbFramebufferUpdateRectHeader *pfburh,HRGN *prgn);
	void ReadQueueZip(rfbFramebufferUpdateRectHeader *pfburh,HRGN *prgn, bool zstd);

	// ClientConnectionTight.cpp
	void ReadTightRect(rfbFramebufferUpdateRectHeader *pfburh, bool zstd);
	int ReadCompactLen();
	int InitFilterCopy (int rw, int rh);
	int InitFilterGradient (int rw, int rh);
	int InitFilterPalette (int rw, int rh);
	void FilterCopy8 (int numRows);
	void FilterCopy16 (int numRows);
	void FilterCopy24 (int numRows);
	void FilterCopy32 (int numRows);
	void FilterGradient8 (int numRows);
	void FilterGradient16 (int numRows);
	void FilterGradient24 (int numRows);
	void FilterGradient32 (int numRows);
	void FilterPalette (int numRows);
	void DecompressJpegRect(int x, int y, int w, int h);

	// Tight ClientConnectionCursor.cpp
	bool prevCursorSet;
	BYTE *m_SavedAreaBIB;
	COLORREF *rcSource;
	bool *rcMask;
	int rcHotX, rcHotY, rcWidth, rcHeight;
	int rcCursorX, rcCursorY;
	int rcLockX, rcLockY, rcLockWidth, rcLockHeight;
	bool rcCursorHidden, rcLockSet;
	void ReadCursorShape(rfbFramebufferUpdateRectHeader *pfburh);
	// marscha PointerPos
	void ReadCursorPos(rfbFramebufferUpdateRectHeader *pfburh);
	void SoftCursorLockArea(int x, int y, int w, int h);
	void SoftCursorUnlockScreen();
	void SoftCursorMove(int x, int y);
	void SoftCursorFree();
	bool SoftCursorInLockedArea();
	void SoftCursorSaveArea();
	void SoftCursorRestoreArea();
	void SoftCursorDraw();
	void SoftCursorToScreen(RECT *screenArea, POINT *cursorOffset);
	void InvalidateScreenRect(const RECT *pRect);
	void InvalidateRegion(const RECT *pRect,HRGN *prgn);

	// ClientConnectionZlibHex.cpp
	void HandleZlibHexEncoding8(int x, int y, int w, int h, bool zstd);
	void HandleZlibHexEncoding16(int x, int y, int w, int h, bool zstd);
	void HandleZlibHexEncoding32(int x, int y, int w, int h, bool zstd);
	void HandleZlibHexSubencodingStream8(int x, int y, int w, int h, int subencoding);
	void HandleZlibHexSubencodingStream16(int x, int y, int w, int h, int subencoding);
	void HandleZlibHexSubencodingStream32(int x, int y, int w, int h, int subencoding);
	void HandleZlibHexSubencodingBuf8(int x, int y, int w, int h, int subencoding, unsigned char * buffer, unsigned int bufLen);
	void HandleZlibHexSubencodingBuf16(int x, int y, int w, int h, int subencoding, unsigned char * buffer, unsigned int bufLen);
	void HandleZlibHexSubencodingBuf32(int x, int y, int w, int h, int subencoding, unsigned char * buffer, unsigned int bufLen);
	void ReadZlibHexRect(rfbFramebufferUpdateRectHeader *pfburh, bool zstd);

	bool zlibDecompress(unsigned char *from_buf, unsigned char *to_buf, unsigned int count, unsigned int size, UltraVncZ * ultravncZ, bool zstd, unsigned int *pProduced = NULL);

	// ClientConnectionClipboard.cpp
	void ProcessLocalClipboardChange();
	bool StartContentPaste();
	bool HandlePasteRequest(CARD32 flags);
	void CancelContentPaste();
	bool IsContentPasteCurrent() const;
	void SendPasteKeystroke();
	void OnContentPasteTimeout();
	void SendPastePacket(ExtendedClipboardDataMessage& packet);
	static constexpr UINT_PTR ContentPasteTimer = 1018;
	static constexpr DWORD ContentPasteTimeoutMs = 3000;
	DWORD m_initialClipboardSequence = 0;
	// Protected by m_clipMutex. Never queue clipboard bytes across focus changes.
	DWORD m_pasteSequence = 0;
	DWORD m_pasteStarted = 0;
	CARD32 m_pasteFormats = 0;
	DWORD m_remoteSequence = 0;
	DWORD m_sentSequence = 0;
	bool m_eatPasteKey = false; // UI thread only
	// adzm - 2010-07 - Extended clipboard
	void UpdateRemoteClipboard(CARD32 overrideFlags = 0);
	void UpdateRemoteClipboardCaps(bool bSavePreferences = false);
	void RequestRemoteClipboard(CARD32 formats = clipText | clipRTF | clipHTML | clipDIB, bool automatic = false);
	void UpdateLocalClipboard(char *buf, int len);
	void SendClientCutText(char *str, int len);
	void ReadServerCutText();
	void SaveClipboardPreferences();
	bool LoadClipboardPreferences();
	
	// adzm 2010-09 - Notify streaming DSM plugin support
	void NotifyPluginStreamingSupport();

	// adzm - 2010-07 - Extended clipboard
	Clipboard m_clipboard;

	void ReadBell();
	
	
	void ReadExactProxy(char *buf, int bytes);
	void ReadString(char *buf, unsigned int length);

	int Send(const char *buff, const unsigned int bufflen,int timeout);
	//adzm 2010-09
	bool Write_timeout(char *buf, int bytes,int timeout, bool bQueue);
	
	void WriteTransformed_timeout(char *buf, int bytes, int timeout, bool bQueue); //adzm 2010-09
	void WriteTransformed_timeout(char *buf, int bytes, CARD8 msgType, int timeout, bool bQueue); //sf@2002 - DSM Plugin

	void WriteExact_timeout(char *buf, int bytes, int timeout);
	void WriteExact_timeout(char *buf, int bytes, CARD8 msgType, int timeout); //sf@2002 - DSM Plugin

	//adzm 2010-09
	bool Write(char *buf, int bytes, bool bQueue, bool bTimeout = false, int timeout = 0); // no DSM transform etc

	bool WriteTransformed(char *buf, int bytes, bool bQueue); //adzm 2010-09
	void WriteTransformed(char *buf, int bytes, CARD8 msgType, bool bQueue); //sf@2002 - DSM Plugin

	//adzm 2010-09	
	bool WriteExactProxy(char *buf, int bytes); // same as Write
	void WriteExact(char *buf, int bytes, CARD8 msgType); //sf@2002 - DSM Plugin
	void WriteExactFT(char *buf, int bytes, CARD8 msgType); //sf@2002 - DSM Plugin

	//adzm 2010-09
	bool WriteQueue(char *buf, int bytes); // no DSM transform etc
	void WriteExactQueue(char *buf, int bytes);
	void WriteExactFTQueue(char *buf, int bytes);
	void WriteExactQueue(char *buf, int bytes, CARD8 msgType); //sf@2002 - DSM Plugin
	void WriteExactFTQueue(char *buf, int bytes, CARD8 msgType); //sf@2002 - DSM Plugin
	void WriteExactQueue_timeout(char *buf, int bytes,int timeout);
	void WriteExactQueue_timeout(char *buf, int bytes, CARD8 msgType,int timeout); //sf@2002 - DSM Plugin

	bool FlushOutstandingWriteQueue(char*& buf2, int& bytes2, bool bTimeout = false, int timeout = 0);
	bool FlushWriteQueue(bool bTimeout = false, int timeout = 0);
	
	void ReadExactProtocolVersion(char *buf, int bytes, bool& fNotEncrypted); //adzm 2009-06-21

	void GetFriendlySizeString(__int64 Size, char* szText);
	void UpdateStatusFields();	// sf@2002

	// This is what controls the thread
	void * run_undetached(void* arg);
	

	// Modif sf@2002 - File Transfer
	friend class FileTransfer;  
	friend class TextChat;  
	friend struct TLSPlugin;

	// Modif sf@2002 - Server Scaling
	bool SendServerScale(int nScale);
	// Modif rdv@2002 - Server dis/enable input
	bool SendServerInput(BOOL enabled);
	bool SendSW(int x, int y);
	bool SendSetMonitor(int nbr);
	// sf@2002 - DSM Plugin
	void CheckNetRectBufferSize(int nBufSize);
	void CheckZRLENetRectBufferSize(int nBufSize);
#ifdef _XZ
	void CheckXZNetRectBufferSize(int nBufSize);
#endif
	//
	int EncodingStatusWindow,OldEncodingStatusWindow;

    // 21 March 2008 jdp
    void ReadServerState(ULONG_PTR wheelGeneration);
	// Utilities
	void ReadMonitorInfo();

	// These draw a solid rectangle of colour on the bitmap
	// They assume the bitmap is already selected into the DC, and the
	// DC is locked if necessary.
	// Normally this is an inline call to a GDI method.
	inline void FillSolidRect(RECT *pRect, COLORREF color) {
		COLORREF oldbgcol = SetBkColor(m_hBitmapDC, color);
		// This is the call MFC uses for FillSolidRect. Who am I to argue?
		::ExtTextOut(m_hBitmapDC, 0, 0, ETO_OPAQUE, pRect, NULL, 0, NULL);			
	};
	inline void FillSolidRect(int x, int y, int w, int h, COLORREF color) {
		RECT r;
		r.left = x;		r.right = x + w;
		r.top = y;		r.bottom = y + h;
		FillSolidRect(&r, color);
	};
	inline void FillSolidRect_ultra(int x, int y, int w, int h, int bpp,BYTE *color) {
		if (m_DIBbits) SolidColor(w, h, x, y,bpp/8,(BYTE*) color,(BYTE*)m_DIBbits,m_si.framebufferWidth);
	};
	

    // how many other windows are owned by this process?
    unsigned int CountProcessOtherWindows();

    // Buffer for network operations
	void CheckBufferSize(UINT bufsize);
	UINT getBufferSize(){return m_netbufsize;}
	char *m_netbuf;
	UINT m_netbufsize;
	omni_mutex	m_bufferMutex, m_zlibBufferMutex,
				m_bitmapdcMutex,  m_clipMutex,
				m_writeMutex, m_sockMutex,m_cursorMutex, m_readMutex  ;
	
	// Buffer for zlib decompression.
	void CheckZlibBufferSize(int bufsize);
	unsigned char *m_zlibbuf;
	int m_zlibbufsize;

	// zlib decompression state
	//bool m_decompStreamInited;
	//z_stream m_decompStream;
	UltraVncZ *ultraVncZRaw;
	UltraVncZ *ultraVncZEncoded;

	void CheckZipBufferSize(int bufsize);
	unsigned char *m_zipbuf;
	int m_zipbufsize;

	// sf@2002 - v1.1.0 - Buffer for zip decompression (File Transfer)
	void CheckFileZipBufferSize(int bufsize);
	unsigned char *m_filezipbuf;
	int m_filezipbufsize;

	void CheckFileChunkBufferSize(UINT bufsize);
	unsigned char *m_filechunkbuf;
	UINT m_filechunkbufsize;


	// Variables used by tight encoding:
	// Separate buffer for tight-compressed data.
	char m_tightbuf[TIGHT_ZLIB_BUFFER_SIZE];

	// Tight filter stuff. Should be initialized by filter initialization code.
	tightFilterFunc m_tightCurrentFilter;
	bool m_tightCutZeros;
	int m_tightRectWidth, m_tightRectColors;
	COLORREF m_tightPalette[256];
	CARD8 m_tightPrevRow[2048*3*sizeof(CARD16)];
	//

	// Bitmap for local copy of screen, and DC for writing to it.
	//HBITMAP m_hBitmap;
	HDC		m_hBitmapDC;
	HPALETTE m_hPalette;

	// Keyboard mapper
    KeyMap *m_keymap;
	KeyMapJap *m_keymapJap;

	FileTransfer *m_pFileTransfer; // Modif sf@2002 - File Transfer
	TextChat *m_pTextChat;			// Modif sf@2002 - Text Chat
	int m_nServerScale; 	       // Modif sf@2002 - Server Scaling

	int m_reconnectcounter;

    bool m_bClosedByUser;
	bool m_bReachedAuth;
	// Modif sf@2002 - Data Stream Modification Plugin handling
	int m_nTO;
	CDSMPlugin *m_pDSMPlugin;
	bool m_fUsePlugin;
	bool m_fPluginStreamingIn; // adzm 2010-09
	bool m_fPluginStreamingOut; // adzm 2010-09

	//adzm - 2009-06-21
	IPlugin* m_pPluginInterface;
	//adzm 2010-05-10
	IIntegratedPlugin* m_pIntegratedPluginInterface;
	BYTE* TransformBuffer(BYTE* pDataBuffer, int nDataLen, int* nTransformedDataLen);
	BYTE* RestoreBufferStep1(BYTE* pDataBuffer, int nDataLen, int* nRestoredDataLen);
	BYTE* RestoreBufferStep2(BYTE* pDataBuffer, int nDataLen, int* nRestoredDataLen);

	BYTE* m_pNetRectBuf;
	bool m_fReadFromNetRectBuf;  // 
	int m_nNetRectBufOffset;
	int m_nReadSize;
	int m_nNetRectBufSize;
	BYTE* m_pZRLENetRectBuf;
	bool m_fReadFromZRLENetRectBuf;  // 
	int m_nZRLENetRectBufOffset;
	int m_nZRLEReadSize;
	int m_nZRLENetRectBufSize;

#ifdef _XZ
	BYTE* m_pXZNetRectBuf;
	bool m_fReadFromXZNetRectBuf;  // 
	int m_nXZNetRectBufOffset;
	int m_nXZReadSize;
	int m_nXZNetRectBufSize;
#endif
	omni_mutex	m_NetRectBufferMutex;
	omni_mutex	m_ZRLENetRectBufferMutex;
#ifdef _XZ
	omni_mutex	m_XZNetRectBufferMutex;
#endif
	omni_mutex	m_ZipBufferMutex;
	omni_mutex	m_FileZipBufferMutex;
	omni_mutex	m_FileChunkBufferMutex;
	omni_mutex	m_ZlibBufferMutex;
	
	TCHAR *m_desktopName;
	TCHAR *m_desktopName_viewonly;
	TCHAR m_serverName[260];
	unsigned char m_encPasswd[8];
	unsigned char m_encPasswdMs[32];
	char m_ms_user[256];  // act: add user storage for MS-Logon autoreconnect
	char m_cmdlnUser[256]; // act: add user option on command line
	char m_clearPasswd[256]; // Modif sf@2002
	bool m_usedSavedVncPassword;

	// VeNCrypt state for versioned subtype-300 session-token reconnect.
	int m_lastVeNCryptSubType;
	// Human-readable description of the negotiated VeNCrypt/TLS encryption and
	// SASL mechanism, shown in the connection-info status window.
	char m_veNCryptDesc[256];
	char m_saslMech[64];

	rfbPixelFormat m_myFormat, m_pendingFormat;
	// protocol version in use.
	int m_majorVersion, m_minorVersion;
	// mid-connection format change requested

	// sf@2002 - v1.1.0
	bool m_pendingFormatChange;
	bool m_pendingScaleChange;
	bool m_pendingCacheInit;

	// Display connection info;
	void ShowConnInfo();

	// adzm - 2010-07 - Extended clipboard
	HMENU m_hPopupMenuClipboard;
	HMENU m_hPopupMenuClipboardFormats;
	HMENU m_hPopupMenuDisplay;
	HMENU m_hPopupMenuKeyboard;
	HMENU m_hPopupMenuXvp;

	// Window may be scrollable - these control the scroll position
	int m_hScrollMax, m_vScrollMax;
	// The current window size
	int m_winwidth, m_winheight;
	bool SB_HORZ_BOOL;
	bool SB_VERT_BOOL;
	__int64 m_BytesSend;
	__int64 m_BytesRead;
	HANDLE m_bitmapFRONT,m_bitmapBACK,m_bitmapNONE,m_logo_min;
	// The size of a window needed to hold entire screen without scrollbars
	int m_fullwinwidth, m_fullwinheight;
	// The size of the CE CommandBar
	int m_barheight;

	// Dormant basically means minimized; updates will not be requested 
	// while dormant.
	void SetDormant(int newstate);
	int m_dormant;
	void processIdleTimer(HWND hwnd);

	// The number of bytes required to hold at least one pixel.
	unsigned int m_minPixelBytes;
	// adzm - 2010-07 - Fix clipboard hangs
	//bool m_initialClipboardSeen;
	bool m_settingClipboardViewer;
	void WatchClipboard();
	static constexpr UINT_PTR ClipboardRetryTimer = 1016;
	bool m_clipboardLocalRetry = false;
	CARD32 m_clipboardRetryFlags = 0;
	unsigned int m_clipboardRetryAttempts = 0;
	DWORD m_clipboardRetrySequence = 0;
	std::vector<BYTE> m_clipboardRetryData;
	void ScheduleClipboardRetry();
	void RetryClipboard();
	void CancelClipboardRetry();


	// Are we waiting on a timer for emulating three buttons?
	bool m_waitingOnEmulateTimer;
	// Or are we emulating the middle button now?
	bool m_emulatingMiddleButton;
	// Emulate 3 buttons mouse timer:
	UINT m_emulate3ButtonsTimer;
	// Buttons pressed, waiting for timer in emulating 3 buttons:
	DWORD m_emulateKeyFlags;
	int m_emulateButtonPressedX;
	int m_emulateButtonPressedY;
	// adzm 2010-09
	UINT m_flushMouseMoveTimer;

//	BmpFlasher *flash;

	// MS-Logon
	bool m_ms_logon_I_legacy;
	char m_ad_passwd[256];
	char m_ad_domain[256];
	char m_ad_user[256];

	// sf@2002 - File Transfer on server
	BOOL m_fServerKnowsFileTransfer;
	BOOL m_fServerSupportsXvp;

	// sf@2002 - Auto mode
	int  m_nConfig;

	// sf@2002 - Options Window flag
	BOOL m_fOptionsOpen;

	BOOL m_fStatusOpen;
	int  m_nStatusTimer;
//	int m_FTtimer;

	int oldPointerX, oldPointerY, oldButtonMask;
	std::atomic<bool> m_extendedMouseButtons{ false };
	std::atomic<BYTE> m_extButtonMask{ 0 };
	
	unsigned int kbitsPerSecond;
	unsigned int avg_kbitsPerSecond;
	int m_lLastChangeTime; // sf@2003 - Last time the Auto mode has changed the encoding
	int m_lLastChangeTimeTimeout;  //dynamic timeout
	bool m_fScalingDone; // sf@2003 - Auto Scaling flag
	bool m_FullScreen;

	int offsetXExtSDisplay;
	int offsetYExtSDisplay;
	int widthExtSDisplay;
	int heightExtSDisplay;
	bool extSDisplay;

	rdr::FdInStream* fis;
	rdr::ZlibInStream* zis;
	rdr::ZstdInStream* zstdis;
	void zrleDecode(int x, int y, int w, int h, bool use_zstd);
	template <class myInStream>
	void zrleDecode8NE(int x, int y, int w, int h, rdr::InStream* is,
		myInStream* zis, rdr::U8* buf);
	template <class myInStream>
	void zrleDecode15LE(int x, int y, int w, int h, rdr::InStream* is,
		myInStream* zis, rdr::U16* buf);
	template <class myInStream>
	void zrleDecode16LE(int x, int y, int w, int h, rdr::InStream* is,
		myInStream* zis, rdr::U16* buf);
	template <class myInStream>
	void zrleDecode24ALE(int x, int y, int w, int h, rdr::InStream* is,
		myInStream* zis, rdr::U32* buf);
	template <class myInStream>
	void zrleDecode24BLE(int x, int y, int w, int h, rdr::InStream* is,
		myInStream* zis, rdr::U32* buf);
	template <class myInStream>
	void zrleDecode32LE(int x, int y, int w, int h, rdr::InStream* is,
		myInStream* zis, rdr::U32* buf);
	long zywrle;
	long zywrle_level;
	int zywrleBuf[rfbZRLETileWidth*rfbZRLETileHeight];

#ifdef _XZ
	rdr::xzInStream* xzis;
	void xzDecode(int x, int y, int w, int h);
	void xzDecode8NE(int x, int y, int w, int h, rdr::InStream* is,
		rdr::xzInStream* xzis, rdr::U8* buf);
	void xzDecode15LE(int x, int y, int w, int h, rdr::InStream* is,
		rdr::xzInStream* xzis, rdr::U16* buf);
	void xzDecode16LE(int x, int y, int w, int h, rdr::InStream* is,
		rdr::xzInStream* xzis, rdr::U16* buf);
	void xzDecode24ALE(int x, int y, int w, int h, rdr::InStream* is,
		rdr::xzInStream* xzis, rdr::U32* buf);
	void xzDecode24BLE(int x, int y, int w, int h, rdr::InStream* is,
		rdr::xzInStream* xzis, rdr::U32* buf);
	void xzDecode32LE(int x, int y, int w, int h, rdr::InStream* is,
		rdr::xzInStream* xzis, rdr::U32* buf);

	long xzyw;
	long xzyw_level;
	int xzywBuf[rfbXZTileWidth*rfbXZTileHeight];
#endif

	void ConvertAll(CARD16 width, CARD16 height, CARD16 xx, CARD16 yy,int bytes_per_pixel,BYTE* source,BYTE* dest,int framebufferWidth, int framebufferHeight);
	void ConvertAll_secure(CARD16 width, CARD16 height, CARD16 xx, CARD16 yy,int bytes_per_pixel,BYTE* source,BYTE* dest,int framebufferWidth, int sourceSize, int framebufferHeight);
	void ConvertPixel(int xx, int yy,int bytes_per_pixel,BYTE* source,BYTE* dest,int framebufferWidth);
	void Copybuffer(int width, int height, int xx, int yy,int bytes_per_pixel,BYTE* source,BYTE* dest,int framebufferWidth,int framebufferHeight);
	void Copyto0buffer(int width, int height, int xx, int yy,int bytes_per_pixel,BYTE* source,BYTE* dest,int framebufferWidth,int framebufferHeight);
	void Copyfrom0buffer(int width, int height, int xx, int yy,int bytes_per_pixel,BYTE* source,BYTE* dest,int framebufferWidth,int framebufferHeight);
	void Switchbuffer(int width, int height, int xx, int yy,int bytes_per_pixel,BYTE* source,BYTE* dest,int framebufferWidth);
	void ConvertPixel_to_bpp_from_32(int xx, int yy,int bytes_per_pixel,BYTE* source,BYTE* dest,int framebufferWidth);
	void ConvertPixels_to_bpp_from_32_batch(int x, int y, int w, int h, int bytes_per_pixel, BYTE* source, BYTE* dest, int framebufferWidth, int framebufferHeight);
	void SolidColor(int width, int height, int xx, int yy,int bytes_per_pixel,BYTE* source,BYTE* dest,int framebufferWidth);
	HDC				m_hmemdc;
 	HBITMAP			m_membitmap;
 	VOID			*m_DIBbits;
	BYTE			*m_DIBbitsCache;

	void Createdib();
	bool Check_Rectangle_borders(int x,int y,int w,int h);
	BOOL m_BigToolbar;
	DWORD newtick;
	DWORD oldtick;
	std::atomic_bool Pressed_Cancel{false};
	std::atomic_bool forcedexit{false};
	std::atomic_bool havetobekilled{false};
	static DWORD WINAPI SocketTimeout(LPVOID lpParam);
	void StopSocketTimeout();


	// sf@2007 - AutoReconnect
	void Reconnect();
	HANDLE ThreadSocketTimeout;

    bool m_server_wants_keepalives;
	UINT m_keepalive_timer;
	UINT m_fullupdate_timer;
	UINT m_idle_timer;
	UINT m_idle_time;

	ViewerDirectxClass *directx_output;
	bool directx_used;

	// Session recording to .mp4/.avi
	SessionRecorder *m_pSessionRecorder;
	BYTE *m_recBuffer;
	UINT m_recBufSize;
	void ToggleRecording(HWND hwnd);
	void UpdateRecordMenuState(bool recording);
	void CaptureRecordFrame();


	jpeg_source_mgr m_jpegSrcManager;
	bool desktopsize_requested;
	int ShowToolbar;
	bool ExtDesktop;
	int prevMouseX;
	int prevMousey;
	DWORD prevMousekeyflags;
	UINT prevMousemsg;

	
	UINT m_DpiOld;
	bool m_DpiMove;
	HMODULE hUser32;	
	short nbrMonitors = 0;

public:
	UINT m_Dpi;
	PFN_AdjustWindowRectExForDpi adjustWindowRectExForDpi;

	// RFB settings
	VNCOptions m_optsCopy; // Per-connection copy of options; m_opts points here so each connection is independent
	VNCOptions *m_opts;
	bool m_FullScreenNotDone;
	int m_autoReconnect;
	int reconnectcounter;
	void DoConnection(bool reconnect = false);
	bool m_bKillThread;
	bool m_running;
	HWND m_hwndMain;
	HANDLE rcth;
	void ReadExact(char *buf, int bytes);
	bool new_ultra_server;
	bool m_supportsUnicodeTextChat;  // Server confirmed Unicode chat support via rfbServerState
	void Save_Latest_Connection();	
	bool tbWM_Set;
	RECT tbWM_rect;
	TCHAR c_proxyhost[MAX_HOST_NAME_LEN]{};
};

// Some handy classes for temporary GDI object selection
// These select objects when constructed and automatically release them when destructed.
class ObjectSelector {
public:
	ObjectSelector(HDC hdc, HGDIOBJ hobj) { m_hdc = hdc; m_hOldObj = SelectObject(hdc, hobj); }
	~ObjectSelector() { m_hOldObj = SelectObject(m_hdc, m_hOldObj); }
	HGDIOBJ m_hOldObj;
	HDC m_hdc;
};

class PaletteSelector {
public:
    PaletteSelector(HDC hdc, HPALETTE hpal) : m_hOldPal(0), m_hdc(0) { 
		m_hdc = hdc; 
		if (hpal)
		{
		m_hOldPal = SelectPalette(hdc, hpal, FALSE); 
		RealizePalette(hdc);
		}
	}
	~PaletteSelector() { 
		if(m_hOldPal)
		{
		m_hOldPal = SelectPalette(m_hdc, m_hOldPal, FALSE); 
		RealizePalette(m_hdc);
		}
	}
	HPALETTE m_hOldPal;
	HDC m_hdc;
};

class TempDC {
public:
	TempDC(HWND hwnd) { m_hdc = GetDC(hwnd); m_hwnd = hwnd; }
	~TempDC() { ReleaseDC(m_hwnd, m_hdc); }
	operator HDC() {return m_hdc;};
	HDC m_hdc;
	HWND m_hwnd;
};

// Colour decoding utility functions
// Define rs,rm, bs,bm, gs & gm before using, eg with the following:

// read a pixel from the given address, and return a color value
#define SETUP_COLOR_SHORTCUTS \
	 CARD8 rs = m_myFormat.redShift;   CARD16 rm = m_myFormat.redMax;   \
     CARD8 gs = m_myFormat.greenShift; CARD16 gm = m_myFormat.greenMax; \
     CARD8 bs = m_myFormat.blueShift;  CARD16 bm = m_myFormat.blueMax;  \

#define COLOR_FROM_PIXEL8_ADDRESS(p) (PALETTERGB( \
                (int) (((*(CARD8 *)(p) >> rs) & rm) * 255 / rm), \
                (int) (((*(CARD8 *)(p) >> gs) & gm) * 255 / gm), \
                (int) (((*(CARD8 *)(p) >> bs) & bm) * 255 / bm) ))

#define COLOR_FROM_PIXEL16_ADDRESS(p) (PALETTERGB( \
                (int) ((( *(CARD16 *)(p) >> rs) & rm) * 255 / rm), \
                (int) ((( *(CARD16 *)(p) >> gs) & gm) * 255 / gm), \
                (int) ((( *(CARD16 *)(p) >> bs) & bm) * 255 / bm) ))

#define COLOR_FROM_PIXEL24_ADDRESS(p) (PALETTERGB( \
                (int) (((CARD8 *)(p))[0]), \
                (int) (((CARD8 *)(p))[1]), \
                (int) (((CARD8 *)(p))[2]) ))

#define COLOR_FROM_PIXEL32_ADDRESS(p) (PALETTERGB( \
                (int) ((( *(CARD32 *)(p) >> rs) & rm) * 255 / rm), \
                (int) ((( *(CARD32 *)(p) >> gs) & gm) * 255 / gm), \
                (int) ((( *(CARD32 *)(p) >> bs) & bm) * 255 / bm) ))

#define SETPIXEL(b,x,y,c) SetPixelV((b),(x),(y),(c))

#define SETPIXELS(buffer, bpp, x, y, w, h)										\
	{																			\
			if (m_DIBbits) ConvertAll(w,h,x,y,bpp/8,(BYTE*)buffer,(BYTE*)m_DIBbits,m_si.framebufferWidth,m_si.framebufferHeight);\
	}



#define SETPIXELS_NOCONV(buffer, x, y, w, h)									\
	{																			\
		if (m_DIBbits) ConvertPixels_to_bpp_from_32_batch(x, y, w, h,			\
			m_myFormat.bitsPerPixel/8, (BYTE*)buffer, (BYTE*)m_DIBbits,			\
			m_si.framebufferWidth, m_si.framebufferHeight);						\
	}

#define SETXORPIXELS(mask,buffer, bpp, x, y, w, h,aantal)						\
	{																			\
		CARD##bpp *p = (CARD##bpp *) buffer;									\
        register CARD##bpp pix;													\
		int i=0;																\
		bool result;															\
		for (int k = y; k < y+h; k++) {											\
			for (int j = x; j < x+w; j++) {										\
					MYMASK(mask,i,result);										\
					if (result)													\
						{														\
						pix = *p;												\
						if (m_DIBbits)ConvertPixel(j,k,bpp/8,(BYTE*)p,(BYTE*)m_DIBbits,m_si.framebufferWidth);\
						p++;													\
						aantal++;												\
						}														\
					i++;														\
			}																	\
		}																		\
	}

/*#define SETXORSOLPIXELS(mask,buffer, color, bpp, x, y, w, h)					\
	{																			\
		CARD##bpp *p = (CARD##bpp *) buffer;									\
		CARD##bpp *pc = (CARD##bpp *) color;									\
        register CARD##bpp pix;													\
		int i=0;																\
		bool result;															\
		for (int k = y; k < y+h; k++) {											\
			for (int j = x; j < x+w; j++) {										\
					MYMASK(mask,i,result);										\
					if (result)													\
						{														\
						pix = *p;												\
						if (m_DIBbits)ConvertPixel(j,k,bpp/8,(BYTE*)p,(BYTE*)m_DIBbits,m_si.framebufferWidth);\
						p++;													\
						}														\
					else														\
						{														\
						pix = *pc;												\
						if (m_DIBbits)ConvertPixel(j,k,bpp/8,(BYTE*)pc,(BYTE*)m_DIBbits,m_si.framebufferWidth);\
						}														\
					i++;														\
			}																	\
		}																		\
	}

#define SETXORMONOPIXELS(mask,color2, color, bpp, x, y, w, h)					\
	{																			\
		CARD##bpp *pc2 = (CARD##bpp *) color2;									\
		CARD##bpp *pc = (CARD##bpp *) color;									\
        register CARD##bpp pix;													\
		int i=0;																\
		bool result;															\
		for (int k = y; k < y+h; k++) {											\
			for (int j = x; j < x+w; j++) {										\
				MYMASK(mask,i,result);											\
					if (result)												\
						{														\
						pix = *pc2;												\
						if (m_DIBbits)ConvertPixel(j,k,bpp/8,(BYTE*)pc2,(BYTE*)m_DIBbits,m_si.framebufferWidth);\
						}														\
					else														\
						{														\
						pix = *pc;												\
						if (m_DIBbits)ConvertPixel(j,k,bpp/8,(BYTE*)pc,(BYTE*)m_DIBbits,m_si.framebufferWidth);\
						}														\
					i++;														\
			}																	\
		}																		\
	}

#define SETSOLPIXELS(color, bpp, x, y, w, h)									\
	{																			\
		CARD##bpp *pc = (CARD##bpp *) color;									\
        register CARD##bpp pix;													\
		int i=0;																\
		for (int k = y; k < y+h; k++) {											\
			for (int j = x; j < x+w; j++) {										\
						pix = *pc;												\
						if (m_DIBbits)ConvertPixel(j,k,bpp/8,(BYTE*)pc,(BYTE*)m_DIBbits,m_si.framebufferWidth);\
					i++;														\
			}																	\
		}																		\
	}*/

/*#define MYMASK(mask,i,result)						\
	{												\
		int byte_nr,bit_nr;							\
		byte_nr=i/8;								\
		bit_nr=i%8;								\
		if (bit_nr==0) result=mask[byte_nr].b0;		\
		if (bit_nr==1) result=mask[byte_nr].b1;		\
		if (bit_nr==2) result=mask[byte_nr].b2;		\
		if (bit_nr==3) result=mask[byte_nr].b3;		\
		if (bit_nr==4) result=mask[byte_nr].b4;		\
		if (bit_nr==5) result=mask[byte_nr].b5;		\
		if (bit_nr==6) result=mask[byte_nr].b6;		\
		if (bit_nr==7) result=mask[byte_nr].b7;		\
	}*/
#endif
