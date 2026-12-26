// SPDX-License-Identifier: GPL-3.0-or-later
// cl /EHsc /std:c++17 clipboard_files_test.cpp shell32.lib user32.lib
#include <windows.h>
#include <shlobj.h>
#include "../vncviewer/ClipboardFiles.h"
#include <cassert>
#include <cstdio>
#include <vector>

// Construct a genuine Unicode DROPFILES block without replacing the user's clipboard.
static bool parse(const std::vector<std::wstring>& paths, FilePaste::Selection& selection)
{
    std::wstring names;
    for (const auto& path : paths) {
        names += path;
        names.push_back(0);
    }
    names.append(2, 0);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + names.size()*sizeof(wchar_t));
    assert(memory);
    auto block = static_cast<DROPFILES*>(GlobalLock(memory));
    assert(block);
    block->pFiles = sizeof(DROPFILES);
    block->fWide = TRUE;
    memcpy(block + 1, names.data(), names.size()*sizeof(wchar_t));
    GlobalUnlock(memory);
    bool ok = FilePaste::ParseDrop(static_cast<HDROP>(memory), selection);
    GlobalFree(memory);
    return ok;
}

int main()
{
    using namespace FilePaste;
    Selection s;
    assert(IsCopyEffect(DROPEFFECT_COPY));
    assert(IsCopyEffect(DROPEFFECT_COPY | DROPEFFECT_LINK));
    assert(!IsCopyEffect(DROPEFFECT_MOVE));
    assert(!IsCopyEffect(DROPEFFECT_LINK));
    assert(!IsCopyEffect(DROPEFFECT_COPY | DROPEFFECT_MOVE));
    assert(parse({L"C:\\docs\\\u8cc7\u6599", L"C:\\docs\\\u6e2c\u8a66 1.txt"}, s));
    assert(s.parent == L"C:\\docs\\" && s.names.size() == 2 && s.names.count(L"\u8cc7\u6599"));
    assert(!parse({L"C:\\a", L"D:\\b"}, s));
    assert(!parse({L"C:\\a", L"C:\\a"}, s));
    assert(!parse({L"C:\\docs\\..\\x"}, s));
    assert(!parse({L"C:\\docs\\x:alt"}, s));
    assert(!parse({L"\\\\host\\share\\file"}, s));
    assert(!parse({L"C:\\" + std::wstring(MAX_PATH, L'x')}, s));
    assert(s.names.size() == 2);
    std::vector<std::wstring> batch;
    for (int i=0; i<10000; ++i) batch.emplace_back(L"D:\\data\\" + std::to_wstring(i));
    assert(parse(batch, s) && s.names.size() == batch.size());
    batch.emplace_back(L"D:\\data\\over");
    assert(!parse(batch, s));
    puts("PASS Unicode, copy vs move, invalid paths, atomic selection, 10000 files");
}
