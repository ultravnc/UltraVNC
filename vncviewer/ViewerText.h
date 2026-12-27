// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <windows.h>
#include <string>

extern HINSTANCE m_hInstResDLL;

inline std::wstring ViewerText(UINT id)
{
    // Older language DLLs may lack newer strings. Use the embedded English
    // resource in that case. LoadStringW returns a counted, non-terminated view.
    const wchar_t* text = nullptr;
    int length = LoadStringW(m_hInstResDLL, id, reinterpret_cast<LPWSTR>(&text), 0);
    if (!length)
        length = LoadStringW(GetModuleHandleW(nullptr), id, reinterpret_cast<LPWSTR>(&text), 0);
    return length ? std::wstring(text, length) : std::wstring();
}
