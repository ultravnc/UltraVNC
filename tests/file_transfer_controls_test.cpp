// SPDX-License-Identifier: GPL-3.0-or-later
// From an MSVC developer prompt: cl /EHsc /std:c++17 file_transfer_controls_test.cpp user32.lib comctl32.lib
#include "../vncviewer/FileTransferControls.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

static void check(bool passed, const char* reason)
{
    if (!passed) {
        std::fprintf(stderr, "%s\n", reason);
        std::exit(1);
    }
}

struct Counts {
    int state = 0;
    int next = 0;
    int extent = 0;
};

static LRESULT CALLBACK CountMessages(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                      UINT_PTR, DWORD_PTR data)
{
    auto& counts = *reinterpret_cast<Counts*>(data);
    if (msg == LVM_GETITEMSTATE) ++counts.state;
    if (msg == LVM_GETNEXTITEM) ++counts.next;
    if (msg == CB_SETHORIZONTALEXTENT) ++counts.extent;
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void TestSelection(HWND parent, int size, bool virtualList)
{
    HWND list = CreateWindowW(WC_LISTVIEWW, L"", WS_CHILD | LVS_REPORT |
        (virtualList ? LVS_OWNERDATA : 0), 0, 0, 400, 200, parent, nullptr, nullptr, nullptr);
    check(list != nullptr, "Create list");
    if (virtualList) {
        ListView_SetItemCount(list, size);
    } else {
        for (int i = 0; i < size; ++i) {
            LVITEMW row = {};
            row.iItem = i;
            check(SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&row) == i, "Insert row");
        }
    }

    Counts counts;
    check(SetWindowSubclass(list, CountMessages, 1, (DWORD_PTR)&counts), "Observe list messages");
    for (int stride : {0, 1, 2, 997, 10001}) {
        ListView_SetItemState(list, -1, 0, LVIS_SELECTED);
        if (stride == 1) {
            ListView_SetItemState(list, -1, LVIS_SELECTED, LVIS_SELECTED);
        } else if (stride) {
            for (int i = size - 1; i >= 0; i -= stride) {
                ListView_SetItemState(list, i, LVIS_SELECTED, LVIS_SELECTED);
            }
        }

        // Compare with the old full scan, including the exact index order.
        std::vector<int> expected, actual;
        for (int i = 0; i < size; ++i)
            if (ListView_GetItemState(list, i, LVIS_SELECTED) & LVIS_SELECTED)
                expected.push_back(i);
        check(expected.size() == (stride ? (size + stride - 1) / stride : 0u), "Selection fixture");

        counts = {};
        const FileTransferControls::SelectedRows rows(list);
        for (int i = rows.next(-1); i >= 0; i = rows.next(i)) {
            check(i < size && (actual.empty() || i > actual.back()), "Invalid selection order");
            actual.push_back(i);
        }
        check(actual == expected, "Selection differs from full scan");
        check(!counts.state && counts.next <= int(actual.size()) + 1, "Unexpected per-row queries");
        if (int(actual.size()) == size) check(!counts.next, "Select All queried individual rows");
        if (size == 10000)
            std::printf("%d rows, %zu selected, %d next-item queries\n", size, actual.size(), counts.next);
    }
    DestroyWindow(list);
}

static void TestHistory(HWND parent)
{
    HWND combo = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | CBS_DROPDOWNLIST |
        CBS_AUTOHSCROLL | WS_VSCROLL, 0, 0, 300, 150, parent, nullptr, nullptr, nullptr);
    Counts counts;
    check(combo && SetWindowSubclass(combo, CountMessages, 1, (DWORD_PTR)&counts), "Create history");
    int extent = 0;
    FileTransferControls::AppendHistory(combo, L"Medium", extent);
    const int original = extent;
    check(original > 0 && counts.extent == 1, "Missing initial history extent");
    FileTransferControls::AppendHistory(combo, L"Medium", extent);
    FileTransferControls::AppendHistory(combo, L"M", extent);
    check(extent == original && counts.extent == 1, "Redundant history extent update");
    FileTransferControls::AppendHistory(combo, L"Much longer entry \u6e2c\u8a66", extent);
    check(extent > original && counts.extent == 2, "History did not grow");
    check(SendMessageW(combo, CB_GETCOUNT, 0, 0) == 4 &&
          SendMessageW(combo, CB_GETCURSEL, 0, 0) == 3, "History lost or deselected an entry");
    DestroyWindow(combo);
}

int main()
{
    InitCommonControls();
    HWND parent = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 400, 300,
                                nullptr, nullptr, nullptr, nullptr);
    check(parent != nullptr, "Create parent");
    for (int size : {0, 1, 17, 10000}) {
        TestSelection(parent, size, false);
        TestSelection(parent, size, true);
    }
    TestHistory(parent);
    DestroyWindow(parent);
    std::puts("PASS native list selection and history updates");
}
