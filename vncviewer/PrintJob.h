// This file is part of UltraVNC
// https://github.com/ultravnc/UltraVNC
// https://uvnc.com/
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SPDX-FileCopyrightText: Copyright (C) 2002-2025 UltraVNC Team Members. All Rights Reserved.
// SPDX-FileCopyrightText: Copyright (C) 1999-2002 Vdacc-VNC & eSVNC Projects. All Rights Reserved.
//

#pragma once

#include <windows.h>

struct IXpsPrintJobStream;

static constexpr unsigned long long kMaxPrintJobBytes = 100ULL * 1024 * 1024;
bool IsValidPrintJobSize(unsigned long long totalSize);
bool ValidatePrintJobNameW(const char* remoteNameUtf8, WCHAR* outBaseName, size_t outChars);
bool StripPartSuffixW(WCHAR* path);
HRESULT WriteAllToXpsStream(IXpsPrintJobStream* stream, const BYTE* data, DWORD len);
void DeletePrintJobFile(LPCWSTR szFilePath);

// Prompts for a printer and submits the XPS document to it.
// Deletes the file afterwards.
void PrintJobDocument(HWND hwndOwner, LPCWSTR szFilePath);
