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
#include "PrintJob.h"
#include "common/win32_helpers.h"

#include <xpsprint.h>
#include <prntvpt.h>
#include <commdlg.h>
#include <cwchar>

#pragma comment(lib, "xpsprint.lib")
#pragma comment(lib, "prntvpt.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "ole32.lib")

bool IsValidPrintJobSize(unsigned long long totalSize)
{
	return totalSize > 0 && totalSize <= kMaxPrintJobBytes;
}

bool ValidatePrintJobNameW(const char* remoteNameUtf8, WCHAR* outBaseName, size_t outChars)
{
	if (!outBaseName || !outChars)
		return false;
	outBaseName[0] = L'\0';
	if (!remoteNameUtf8 || !*remoteNameUtf8)
		return false;

	size_t len = strlen(remoteNameUtf8);
	const char* comma = strrchr(remoteNameUtf8, ',');
	const char timestamp[] = "00/00/0000 00:00";
	if (comma && strlen(comma + 1) == sizeof(timestamp) - 1) {
		bool match = true;
		for (size_t i = 0; i < sizeof(timestamp) - 1; ++i) {
			const char c = comma[i + 1];
			if (timestamp[i] == '0' ? (c < '0' || c > '9') : c != timestamp[i]) {
				match = false;
				break;
			}
		}
		if (match)
			len = comma - remoteNameUtf8;
	}

	WCHAR name[MAX_PATH * 4] = {};
	if (len > (_countof(name) - 1) * 4 ||
		!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, remoteNameUtf8, static_cast<int>(len),
			name, _countof(name) - 1))
		return false;

	const WCHAR* base = name;
	for (const WCHAR* p = name; *p; ++p) {
		if (*p == L'/' || *p < L' ')
			return false;
		if (*p == L'\\') {
			const WCHAR* end = p;
			while (end > base && end[-1] == L' ')
				--end;
			if ((end - base == 1 && base[0] == L'.') ||
				(end - base == 2 && base[0] == L'.' && base[1] == L'.'))
				return false;
			base = p + 1;
		}
	}
	const WCHAR* ext = wcsrchr(base, L'.');
	if (!helper::IsSafeFileNameW(base) || !ext || ext == base || _wcsicmp(ext, L".xps") != 0 ||
		ext[-1] == L'.' || ext[-1] == L' ')
		return false;

	const WCHAR* deviceEnd = wcschr(base, L'.');
	while (deviceEnd > base && deviceEnd[-1] == L' ')
		--deviceEnd;
	const size_t deviceLen = deviceEnd - base;
	const WCHAR* const reservedNames[] = {L"CON", L"PRN", L"AUX", L"NUL", L"CONIN$", L"CONOUT$"};
	for (const WCHAR* reserved : reservedNames)
		if (deviceLen == wcslen(reserved) && _wcsnicmp(base, reserved, deviceLen) == 0)
			return false;
	if (deviceLen == 4 && (_wcsnicmp(base, L"COM", 3) == 0 || _wcsnicmp(base, L"LPT", 3) == 0) &&
		wcschr(L"123456789\u00b9\u00b2\u00b3", base[3]))
		return false;

	return wcslen(base) < outChars && wcscpy_s(outBaseName, outChars, base) == 0;
}

bool StripPartSuffixW(WCHAR* path)
{
	if (!path)
		return false;
	const size_t len = wcslen(path);
	const size_t suffixLen = _countof(L".part") - 1;
	if (len < suffixLen || _wcsicmp(path + len - suffixLen, L".part") != 0)
		return false;
	path[len - suffixLen] = L'\0';
	return true;
}

HRESULT WriteAllToXpsStream(IXpsPrintJobStream* stream, const BYTE* data, DWORD len)
{
	while (len) {
		ULONG written = 0;
		HRESULT hr = stream->Write(data, len, &written);
		if (FAILED(hr))
			return hr;
		if (!written || written > len)
			return E_FAIL;
		data += written;
		len -= written;
	}
	return S_OK;
}

void DeletePrintJobFile(LPCWSTR szFilePath)
{
	DeleteFileW(szFilePath);
	WCHAR dir[MAX_PATH * 4];
	const WCHAR* slash = wcsrchr(szFilePath, L'\\');
	if (slash && static_cast<size_t>(slash - szFilePath) < _countof(dir) &&
		wcsncpy_s(dir, szFilePath, slash - szFilePath) == 0)
		RemoveDirectoryW(dir);
}

void PrintJobDocument(HWND hwndOwner, LPCWSTR szFilePath)
{
	const WCHAR* pBase = wcsrchr(szFilePath, L'\\');
	pBase = pBase ? pBase + 1 : szFilePath;

	WCHAR msg[512];
	_snwprintf_s(msg, _countof(msg), _TRUNCATE,
		L"The remote computer sent a document to print:\n\n%s\n\nPrint it on a local printer?", pBase);
	if (MessageBox(hwndOwner, msg, L"UltraVNC Viewer - Remote Print", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES)
	{
		DeletePrintJobFile(szFilePath);
		return;
	}

	HRESULT coHr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	const bool comInited = SUCCEEDED(coHr);
	if (FAILED(coHr) && coHr != RPC_E_CHANGED_MODE) {
		MessageBox(hwndOwner, L"Could not initialize printing.", L"UltraVNC Viewer - Remote Print", MB_OK | MB_ICONERROR);
		DeletePrintJobFile(szFilePath);
		return;
	}

	// Printer picker
	PRINTDLGW pd = {};
	pd.lStructSize = sizeof(pd);
	pd.hwndOwner = hwndOwner;
	pd.Flags = PD_NOPAGENUMS | PD_NOSELECTION | PD_USEDEVMODECOPIESANDCOLLATE;
	pd.nCopies = 1;
	const BOOL selected = PrintDlgW(&pd);
	WCHAR printerName[MAX_PATH * 2] = {};
	if (selected && pd.hDevNames && GlobalSize(pd.hDevNames) >= sizeof(DEVNAMES)) {
		const DEVNAMES* names = static_cast<const DEVNAMES*>(GlobalLock(pd.hDevNames));
		if (names) {
			const size_t count = GlobalSize(pd.hDevNames) / sizeof(WCHAR);
			const size_t offset = names->wDeviceOffset;
			if (offset >= sizeof(DEVNAMES) / sizeof(WCHAR) && offset < count) {
				const WCHAR* start = reinterpret_cast<const WCHAR*>(names) + offset;
				const WCHAR* end = wmemchr(start, L'\0', count - offset);
				if (end && static_cast<size_t>(end - start) < _countof(printerName))
					wcscpy_s(printerName, start);
			}
			GlobalUnlock(pd.hDevNames);
		}
	}
	if (pd.hDevMode) GlobalFree(pd.hDevMode);
	if (pd.hDevNames) GlobalFree(pd.hDevNames);
	if (!selected)
	{
		if (comInited) CoUninitialize();
		DeletePrintJobFile(szFilePath);
		return;
	}

	HANDLE hCompletion = CreateEvent(NULL, FALSE, FALSE, NULL);

	bool ok = false;
	if (*printerName && hCompletion)
	{
		HANDLE hFile = CreateFileW(szFilePath, GENERIC_READ, FILE_SHARE_READ, NULL,
			OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
		if (hFile != INVALID_HANDLE_VALUE)
		{
			IXpsPrintJob* pJob = NULL;
			IXpsPrintJobStream* pStream = NULL;
			WCHAR jobName[512];
			_snwprintf_s(jobName, _countof(jobName), _TRUNCATE, L"UltraVNC remote print: %s", pBase);
			HRESULT hr = StartXpsPrintJob(printerName, jobName, NULL, NULL, hCompletion,
				NULL, 0, &pJob, &pStream, NULL);
			if (SUCCEEDED(hr) && pJob && pStream)
			{
				BYTE buf[65536];
				DWORD read = 0;
				while (SUCCEEDED(hr)) {
					if (!ReadFile(hFile, buf, sizeof(buf), &read, NULL)) {
						hr = HRESULT_FROM_WIN32(GetLastError());
						break;
					}
					if (!read)
						break;
					hr = WriteAllToXpsStream(pStream, buf, read);
				}
				if (SUCCEEDED(hr))
					hr = pStream->Close();
				if (SUCCEEDED(hr) && WaitForSingleObject(hCompletion, 30000) == WAIT_OBJECT_0) {
					XPS_JOB_STATUS status = {};
					hr = pJob->GetJobStatus(&status);
					ok = SUCCEEDED(hr) && status.completion == XPS_JOB_COMPLETED;
				}
			}
			if (pJob) {
				if (!ok)
					pJob->Cancel();
				pJob->Release();
			}
			if (pStream) pStream->Release();
			CloseHandle(hFile);
		}
	}
	if (hCompletion) CloseHandle(hCompletion);
	if (comInited) CoUninitialize();

	if (!ok)
		MessageBox(hwndOwner, L"Printing failed. The document was not sent to the printer.",
			L"UltraVNC Viewer - Remote Print", MB_OK | MB_ICONERROR);
	DeletePrintJobFile(szFilePath);
}
