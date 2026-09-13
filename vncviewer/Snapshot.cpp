// This file is part of UltraVNC
// https://github.com/ultravnc/UltraVNC
// https://uvnc.com/
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SPDX-FileCopyrightText: Copyright (C) 2002-2025 UltraVNC Team Members. All Rights Reserved.
// SPDX-FileCopyrightText: Copyright (C) 1999-2002 Vdacc-VNC & eSVNC Projects. All Rights Reserved.
//


#include "stdhdrs.h"
#include "Snapshot.h"
#include "vncviewer.h"
#include <windows.h>
#include <string>
#include <shlobj.h>
#include <iostream>
#include <sstream>
#include "common/win32_helpers.h"
#include <gdiplus.h>

#pragma comment( lib, "gdiplus" )

static int CALLBACK BrowseCallbackProc(HWND hwnd,UINT uMsg, LPARAM lParam, LPARAM lpData)
{

    if(uMsg == BFFM_INITIALIZED)
    {
        SendMessage(hwnd, BFFM_SETSELECTION, TRUE, lpData);
    }

    return 0;
}

TCHAR * BrowseFolder(TCHAR * saved_path, HWND hwnd)
{
    static TCHAR path[MAX_PATH];

    const TCHAR * path_param = saved_path;

    BROWSEINFO bi = { 0 };
    bi.lpszTitle  = _T("Browse for folder...");
    bi.ulFlags    = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    bi.lpfn       = BrowseCallbackProc;
    bi.lParam     = (LPARAM) path_param;
	bi.hwndOwner = hwnd;

    LPITEMIDLIST pidl = SHBrowseForFolder ( &bi );

    if ( pidl != 0 )
    {
        //get the name of the folder and put it in path
        SHGetPathFromIDList ( pidl, path );

        //free memory used
        IMalloc * imalloc = 0;
        if ( SUCCEEDED( SHGetMalloc ( &imalloc )) )
        {
            imalloc->Free ( pidl );
            imalloc->Release ( );
        }
        return path;
    }
    return  saved_path;
}
std::string datetime()
{
    time_t rawtime;
    struct tm * timeinfo;
    TCHAR buffer[80];
    time (&rawtime);
    timeinfo = localtime(&rawtime);
    _tcsftime(buffer,80,_T("%d-%m-%Y %H-%M-%S"),timeinfo);


    char s[80];
    WideCharToMultiByte(CP_UTF8, 0, buffer, -1, s, sizeof(s), NULL, NULL);
    return std::string(s);
}

static std::basic_string<TCHAR> ReplaceToken(const TCHAR *src, const TCHAR *token, const std::basic_string<TCHAR>& value)
{
	std::basic_string<TCHAR> out;
	const size_t tokenLen = _tcslen(token);
	for (const TCHAR *p = src; *p;) {
		if (_tcsnicmp(p, token, tokenLen) == 0) {
			out += value;
			p += tokenLen;
		}
		else {
			out += *p++;
		}
	}
	return out;
}

static std::basic_string<TCHAR> SanitizeFileName(std::basic_string<TCHAR> name)
{
	for (auto& c : name) {
		if (c < 32 || _tcschr(_T("\\/:*?\"<>|"), c) != NULL)
			c = _T('_');
	}
	size_t start = name.find_first_not_of(_T(" "));
	size_t end = name.find_last_not_of(_T(" ."));
	return (start == std::basic_string<TCHAR>::npos) ? _T("") : name.substr(start, end - start + 1);
}

bool Snapshot::SaveJpeg(HBITMAP membit,TCHAR folder[MAX_PATH], TCHAR prefix[56], TCHAR imageFormat[56], const TCHAR *hostname)
{
	m_error.clear();
	m_savedPath.clear();
	_tcscpy_s(m_folder, folder);
	_tcscpy_s(m_prefix, prefix);
	if ((!*m_folder || !*m_prefix) && DoDialogSnapshot(folder, prefix) != TRUE)
		return false;
	auto fail = [this](const wchar_t* reason, unsigned long code) {
		m_error = std::wstring(reason) + L" (" + std::to_wstring(code) + L")\n" + m_savedPath;
		return false;
	};
	if (!membit || !*m_folder || !*m_prefix)
		return fail(L"Invalid snapshot bitmap, folder or prefix", ERROR_INVALID_PARAMETER);
	const wchar_t* mime = nullptr;
	if (_tcsicmp(imageFormat, L".jpeg") == 0 || _tcsicmp(imageFormat, L".jpg") == 0)
		mime = L"image/jpeg";
	else if (_tcsicmp(imageFormat, L".png") == 0)
		mime = L"image/png";
	else if (_tcsicmp(imageFormat, L".gif") == 0)
		mime = L"image/gif";
	else if (_tcsicmp(imageFormat, L".bmp") == 0)
		mime = L"image/bmp";
	if (!mime)
		return fail(L"Unsupported snapshot image format", ERROR_INVALID_PARAMETER);

	// Replace %hostname% token with the connected server's name
	std::basic_string<TCHAR> folderExpanded =
		ReplaceToken(m_folder, _T("%hostname%"), SanitizeFileName(hostname ? hostname : _T("")));
	TCHAR expandedFolder[MAX_PATH];
	DWORD length = ExpandEnvironmentStrings(folderExpanded.c_str(), expandedFolder, _countof(expandedFolder));
	m_savedPath = folderExpanded;
	if (!length || length > _countof(expandedFolder))
		return fail(L"Cannot expand snapshot folder", length ? ERROR_FILENAME_EXCED_RANGE : GetLastError());
	TCHAR absoluteFolder[MAX_PATH];
	length = GetFullPathName(expandedFolder, _countof(absoluteFolder), absoluteFolder, NULL);
	if (!length || length >= _countof(absoluteFolder))
		return fail(L"Invalid snapshot folder", length ? ERROR_FILENAME_EXCED_RANGE : GetLastError());
	m_savedPath = absoluteFolder;
	int result = SHCreateDirectoryEx(NULL, absoluteFolder, NULL);
	if (result != ERROR_SUCCESS && result != ERROR_ALREADY_EXISTS && result != ERROR_FILE_EXISTS)
		return fail(L"Cannot create snapshot folder", result);
	DWORD attributes = GetFileAttributes(absoluteFolder);
	if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY))
		return fail(L"Snapshot folder is not a directory", ERROR_DIRECTORY);

	TCHAR expandedPrefix[MAX_PATH];
	std::basic_string<TCHAR> prefixExpanded =
		ReplaceToken(m_prefix, _T("%hostname%"), SanitizeFileName(hostname ? hostname : _T("")));
	length = ExpandEnvironmentStrings(prefixExpanded.c_str(), expandedPrefix, _countof(expandedPrefix));
	if (!length || length > _countof(expandedPrefix))
		return fail(L"Cannot expand snapshot prefix", length ? ERROR_FILENAME_EXCED_RANGE : GetLastError());
	if (!*expandedPrefix || SanitizeFileName(expandedPrefix) != expandedPrefix)
		return fail(L"Invalid snapshot prefix", ERROR_INVALID_NAME);
	SYSTEMTIME now;
	GetLocalTime(&now);
	TCHAR stamp[40];
	_stprintf_s(stamp, L"_%04u%02u%02u_%02u%02u%02u", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
	std::wstring base = std::wstring(absoluteFolder) + L"\\" + expandedPrefix + stamp;
	using namespace Gdiplus;
	GdiplusStartupInput input;
	ULONG_PTR token;
	Status status = GdiplusStartup(&token, &input, NULL);
	if (status != Ok)
		return fail(L"Cannot initialize snapshot encoder (GDI+ status)", status);
	bool saved = false;
	{
		Bitmap bitmap(membit, NULL);
		CLSID clsid = {};
		status = bitmap.GetLastStatus();
		if (status != Ok)
			fail(L"Cannot read snapshot bitmap (GDI+ status)", status);
		else if (GetEncoderClsid(mime, &clsid) < 0)
			fail(L"Cannot find snapshot encoder", ERROR_NOT_SUPPORTED);
		else {
			for (unsigned int attempt = 0; attempt < 10000; ++attempt) {
				m_savedPath = base + (attempt ? L"_" + std::to_wstring(attempt) : L"") + imageFormat;
				if (m_savedPath.size() >= MAX_PATH) {
					fail(L"Snapshot path is too long", ERROR_FILENAME_EXCED_RANGE);
					break;
				}
				HANDLE file = CreateFile(m_savedPath.c_str(), GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
				if (file == INVALID_HANDLE_VALUE) {
					DWORD error = GetLastError();
					if (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS)
						continue;
					fail(L"Cannot create snapshot file", error);
					break;
				}
				CloseHandle(file);
				status = bitmap.Save(m_savedPath.c_str(), &clsid, NULL);
				saved = status == Ok;
				if (!saved) {
					DeleteFile(m_savedPath.c_str());
					fail(L"Cannot save snapshot (GDI+ status)", status);
				}
				break;
			}
		}
	}
	GdiplusShutdown(token);
	if (!saved && m_error.empty())
		fail(L"Too many snapshots with the same timestamp", ERROR_FILE_EXISTS);
	return saved;
}

int Snapshot::GetEncoderClsid(const WCHAR* format, CLSID* pClsid)
{
	using namespace Gdiplus;
	UINT  num = 0;          // number of image encoders
	UINT  size = 0;         // size of the image encoder array in bytes
	ImageCodecInfo* pImageCodecInfo = NULL;
	if (GetImageEncodersSize(&num, &size) != Ok)
		return -1;
	if(size == 0)
		return -1;  // Failure
	pImageCodecInfo = (ImageCodecInfo*)(malloc(size));
	if(pImageCodecInfo == NULL)
		return -1;  // Failure
	if (GetImageEncoders(num, size, pImageCodecInfo) != Ok) {
		free(pImageCodecInfo);
		return -1;
	}
	for(UINT j = 0; j < num; ++j)
	{
		if( wcscmp(pImageCodecInfo[j].MimeType, format) == 0 )
		{
			*pClsid = pImageCodecInfo[j].Clsid;
			free(pImageCodecInfo);
			return j;  // Success
		}    
	}
	free(pImageCodecInfo);
	return -1;
}

Snapshot::Snapshot()
{
	_tcscpy_s(m_folder, _T(""));
	_tcscpy_s(m_prefix, _T(""));
}

Snapshot::~Snapshot()
{
}

int Snapshot::DoDialogSnapshot(TCHAR folder[MAX_PATH], TCHAR prefix[56])
{
	extern HINSTANCE m_hInstResDLL;
	_tcscpy_s(m_folder,  folder);
	_tcscpy_s(m_prefix,  prefix);
	return DialogBoxParam(m_hInstResDLL, DIALOG_MAKEINTRESOURCE(IDD_SAVEIMAGE), NULL, (DLGPROC) DlgProc, (LONG_PTR) this);
}

BOOL CALLBACK Snapshot::DlgProc(  HWND hwnd,  UINT uMsg,  
									   WPARAM wParam, LPARAM lParam ) 
{
    Snapshot *_this = helper::SafeGetWindowUserData<Snapshot>(hwnd); 

	switch (uMsg) {

	case WM_INITDIALOG:
		{
            helper::SafeSetWindowUserData(hwnd, lParam);
			_this = (Snapshot *) lParam;
			SetDlgItemText(hwnd, IDC_FOLDER, _this->m_folder);
			SetDlgItemText(hwnd, IDC_PREFIX, _this->m_prefix);
			HICON hIcon = LoadIcon(GetModuleHandle(NULL), MAKEINTRESOURCE(IDR_TRAY));
			SendMessage(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
			SendMessage(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
			return TRUE;
		}
	case WM_COMMAND:
		switch (LOWORD(wParam)) {
		case IDOK:
			{
				UINT res= GetDlgItemText( hwnd,  IDC_FOLDER,
					_this->m_folder, 256);
				res= GetDlgItemText( hwnd,  IDC_PREFIX,
					_this->m_prefix, _countof(_this->m_prefix));
				EndDialog(hwnd, TRUE);
				return TRUE;
			}
		case IDCANCEL:
			EndDialog(hwnd, FALSE);
			return TRUE;

		case IDC_BROWSE:
			_tcscpy_s(_this->m_folder,MAX_PATH ,BrowseFolder(_this->m_folder, hwnd));
			SetDlgItemText(hwnd, IDC_FOLDER, _this->m_folder);
			return TRUE;
		}

		break;
	case WM_DESTROY:
		EndDialog(hwnd, FALSE);
		return TRUE;
	}
	return 0;
}