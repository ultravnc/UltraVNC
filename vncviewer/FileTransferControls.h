// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <windows.h>
#include <commctrl.h>

namespace FileTransferControls {

// Enumerate in list order. For Select All, no per-row selection query is needed.
class SelectedRows {
    HWND list;
    int count;
    bool all;

public:
    explicit SelectedRows(HWND hwnd)
        : list(hwnd), count(ListView_GetItemCount(hwnd)),
          all(ListView_GetSelectedCount(hwnd) == static_cast<UINT>(count)) {}

    int next(int previous) const
    {
        const int index = all ? previous + 1 : ListView_GetNextItem(list, previous, LVNI_SELECTED);
        return index < count ? index : -1;
    }
};

inline void AppendHistory(HWND combo, LPCWSTR entry, int& maxExtent)
{
    COMBOBOXINFO info = {};
    info.cbSize = sizeof(info);
    if (GetComboBoxInfo(combo, &info) && info.hwndList) {
        if (HDC dc = GetDC(info.hwndList)) {
            RECT rect = {};
            DrawTextW(dc, entry, -1, &rect, DT_CALCRECT | DT_SINGLELINE);
            ReleaseDC(info.hwndList, dc);
            const int width = rect.right - rect.left;
            if (width > maxExtent) {
                maxExtent = width;
                SendMessageW(combo, CB_SETHORIZONTALEXTENT, width, 0);
            }
        }
    }
    const LRESULT index = SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)entry);
    if (index >= 0)
        SendMessageW(combo, CB_SETCURSEL, (WPARAM)index, 0);
}

}
