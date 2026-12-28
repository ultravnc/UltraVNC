// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <windows.h>
#include <shellapi.h>
#include <oleidl.h>
#include <cwctype>
#include <set>
#include <string>

namespace FilePaste {
inline std::wstring Label(HINSTANCE module, UINT id, LPCWSTR fallback)
{
    wchar_t text[256];
    if (LoadStringW(module, id, text, _countof(text))) return text;
    return fallback;
}

struct Selection {
    std::wstring parent;
    std::set<std::wstring> names;
    DWORD sequence = 0;
    bool dropped = false;
    bool current() const { return dropped || (sequence && sequence == GetClipboardSequenceNumber()); }
};

// The existing transfer queue operates on one directory at a time. Never
// silently drop entries, expand a shortcut or interpret a cut as a move.
inline bool ParseDrop(HDROP drop, Selection& result)
{
    const UINT count = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
    if (!count || count > 10000) return false;
    Selection next;
    for (UINT i = 0; i < count; ++i) {
        wchar_t path[MAX_PATH] = {};
        const UINT length = DragQueryFileW(drop, i, nullptr, 0);
        if (length < 4 || length >= MAX_PATH - 8 ||
            DragQueryFileW(drop, i, path, MAX_PATH) != length) return false;
        std::wstring full(path);
        if (full.size() != length || !(L'A' <= towupper(path[0]) && towupper(path[0]) <= L'Z') || path[1] != L':' ||
            path[2] != L'\\' || full.find_first_of(L":/*?\"<>|", 2) != std::wstring::npos ||
            full.find(L"\\.\\") != std::wstring::npos || full.find(L"\\..\\") != std::wstring::npos)
            return false;
        auto split = full.find_last_of(L'\\');
        auto parent = full.substr(0, split + 1);
        auto name = full.substr(split + 1);
        if (name.empty() || name.back() == L'.' || name.back() == L' ' ||
            (!next.parent.empty() && next.parent != parent) || !next.names.insert(name).second)
            return false;
        next.parent = parent;
    }
    result = std::move(next);
    return true;
}

inline bool IsCopyEffect(DWORD value)
{
    return (value & DROPEFFECT_COPY) && !(value & DROPEFFECT_MOVE);
}

inline bool Read(HWND owner, Selection& result)
{
    if (!OpenClipboard(owner)) return false;
    struct Guard { ~Guard() { CloseClipboard(); } } close;
    HANDLE effect = GetClipboardData(RegisterClipboardFormatW(L"Preferred DropEffect"));
    if (effect) {
        const DWORD* value = static_cast<const DWORD*>(GlobalLock(effect));
        if (!value) return false;
        bool copy = GlobalSize(effect) >= sizeof(DWORD) && IsCopyEffect(*value);
        GlobalUnlock(effect);
        if (!copy) return false;
    }
    HDROP drop = static_cast<HDROP>(GetClipboardData(CF_HDROP));
    if (!drop || !ParseDrop(drop, result)) return false;
    result.sequence = GetClipboardSequenceNumber();
    return result.sequence != 0;
}
}
