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

#include <xpsprint.h>
#include <prntvpt.h>
#include <commdlg.h>

#pragma comment(lib, "xpsprint.lib")
#pragma comment(lib, "prntvpt.lib")
#pragma comment(lib, "comdlg32.lib")

static void DeletePrintJobFile(LPCWSTR szFilePath)
{
	WCHAR szLongW[MAX_PATH * 4 + 8];
	_snwprintf_s(szLongW, _countof(szLongW), _TRUNCATE, L"\\\\?\\%s", szFilePath);
	DeleteFileW(szLongW);
}

void PrintJobDocument(HWND hwndOwner, LPCWSTR szFilePath)
{
	const WCHAR* pBase = wcsrchr(szFilePath, L'\\');
	pBase = pBase ? pBase + 1 : szFilePath;

	WCHAR msg[512];
	_snwprintf_s(msg, _countof(msg), _TRUNCATE,
		L"The remote computer sent a document to print:\n\n%s\n\nPrint it on a local printer?", pBase);
	if (MessageBox(hwndOwner, msg, L"UltraVNC Viewer - Remote Print", MB_YESNO | MB_ICONQUESTION) != IDYES)
	{
		DeletePrintJobFile(szFilePath);
		return;
	}

	// Printer picker
	PRINTDLGW pd = {};
	pd.lStructSize = sizeof(pd);
	pd.hwndOwner = hwndOwner;
	pd.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION | PD_USEDEVMODECOPIESANDCOLLATE;
	pd.nCopies = 1;
	if (!PrintDlgW(&pd) || !pd.hDevNames)
	{
		DeletePrintJobFile(szFilePath);
		return;
	}

	LPDEVNAMES pDevNames = (LPDEVNAMES)GlobalLock(pd.hDevNames);
	LPCWSTR pPrinterName = pDevNames ? (LPCWSTR)pDevNames + pDevNames->wDeviceOffset : NULL;
	GlobalUnlock(pd.hDevNames);
	HANDLE hCompletion = CreateEvent(NULL, FALSE, FALSE, NULL);

	bool ok = false;
	if (pPrinterName && hCompletion)
	{
		WCHAR szLongW[MAX_PATH * 4 + 8];
		_snwprintf_s(szLongW, _countof(szLongW), _TRUNCATE, L"\\\\?\\%s", szFilePath);
		HANDLE hFile = CreateFileW(szLongW, GENERIC_READ, FILE_SHARE_READ, NULL,
			OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
		if (hFile != INVALID_HANDLE_VALUE)
		{
			IXpsPrintJob* pJob = NULL;
			IXpsPrintJobStream* pStream = NULL;
			WCHAR jobName[512];
			_snwprintf_s(jobName, _countof(jobName), _TRUNCATE, L"UltraVNC remote print: %s", pBase);
			HRESULT hr = StartXpsPrintJob(pPrinterName, jobName, NULL, NULL, hCompletion,
				NULL, 0, &pJob, &pStream, NULL);
			if (SUCCEEDED(hr) && pStream)
			{
				BYTE buf[65536];
				DWORD read = 0;
				hr = S_OK;
				while (SUCCEEDED(hr) && ReadFile(hFile, buf, sizeof(buf), &read, NULL) && read > 0)
					hr = pStream->Write(buf, read, &read);
				pStream->Close();
				pStream->Release();
				if (SUCCEEDED(hr))
				{
					WaitForSingleObject(hCompletion, 30000);
					ok = true;
				}
			}
			if (pJob) pJob->Release();
			CloseHandle(hFile);
		}
	}
	if (hCompletion) CloseHandle(hCompletion);
	if (pd.hDevMode) GlobalFree(pd.hDevMode);
	if (pd.hDevNames) GlobalFree(pd.hDevNames);
	if (pd.hDC) DeleteDC(pd.hDC);

	if (!ok)
		MessageBox(hwndOwner, L"Printing failed. The document was not sent to the printer.",
			L"UltraVNC Viewer - Remote Print", MB_OK | MB_ICONERROR);
	DeletePrintJobFile(szFilePath);
}
