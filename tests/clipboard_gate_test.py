"""Exercise the production direct-paste gate with native ListView and edit controls."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = (root / 'vncviewer/FileTransfer.cpp').read_text('utf-8-sig')
start = src.index('bool FileTransfer::CanPasteDirectly')
method = src[start:src.index('\n}', start)+2]
reset = src.index('void FileTransfer::ResetPasteSession()')
method += '\n' + src[reset:src.index('\n}', reset)+2]
fixture = r"""
#include <windows.h>
#include <commctrl.h>
#include <cassert>
#include <atomic>
#define rfbFTCapExplorerTarget 0x00000001
#define GetClipboardSequenceNumber() 123u
#include "ClipboardFiles.h"
#define IDC_CURR_LOCAL 1
#define IDC_CURR_REMOTE 2
#define IDC_LOCAL_FILELIST 3
#define FT_LPARAM_UNREADABLE 1
struct Options { bool m_DisableClipboard=false, m_ViewOnly=false; };
struct Client { bool m_running=true; Options* m_opts; };
struct FileTransfer {
    Client* m_pCC;
    bool pasteTargetPending=false, pasteShortcut=true, m_fFTAllowed=true, m_fFileCommandPending=false;
    std::atomic<unsigned> m_remoteFTCapabilities{rfbFTCapExplorerTarget};
    DWORD ignoreSequence=0, pasteKeySequence=0, shortcutSequence=0;
    FilePaste::Selection pasteSelection;
    void ResetPasteSession();
    FilePaste::Selection directPaste;
    wchar_t pasteDirectory[MAX_PATH] = L"D:\\target\\";
    bool CanPasteDirectly(HWND);
};
METHOD
int wmain() {
    InitCommonControls();
    HWND dlg = CreateWindowW(L"STATIC", L"", WS_POPUP, 0,0,400,300,0,0,0,0);
    wchar_t dir[MAX_PATH] = {};
    GetCurrentDirectoryW(MAX_PATH,dir);
    std::wstring source = std::wstring(dir) + L"\\";
    Options opts;
    Client cc;
    cc.m_opts=&opts;
    FileTransfer ft;
    ft.m_pCC=&cc;
    CreateWindowW(L"EDIT",source.c_str(),WS_CHILD,0,0,100,25,dlg,(HMENU)1,0,0);
    CreateWindowW(L"EDIT",ft.pasteDirectory,WS_CHILD,0,0,100,25,dlg,(HMENU)2,0,0);
    HWND list=CreateWindowW(WC_LISTVIEWW,L"",WS_CHILD|LVS_REPORT,0,0,100,100,dlg,(HMENU)3,0,0);
    std::wstring items[]={L"\u8cc7\u6599",L"\u6e2c\u8a66.txt"};
    FilePaste::Selection copied;
    copied.parent=source;
    copied.sequence=123;
    for (int i=0;i<2;i++) {
        copied.names.insert(items[i]);
        LVITEMW item={};
        item.mask=LVIF_PARAM;
        item.iItem=i;
        item.lParam=(LPARAM)&items[i];
        assert(SendMessageW(list,LVM_INSERTITEMW,0,(LPARAM)&item)==i);
        ListView_SetItemState(list,i,LVIS_SELECTED,LVIS_SELECTED);
    }
    auto test=[&](){ft.directPaste=copied;return ft.CanPasteDirectly(dlg);};
    assert(test());
    assert(!ft.CanPasteDirectly(dlg));
    opts.m_ViewOnly=true; assert(!test()); opts.m_ViewOnly=false;
    opts.m_DisableClipboard=true; assert(!test()); opts.m_DisableClipboard=false;
    ft.m_fFTAllowed=false; assert(!test()); ft.m_fFTAllowed=true;
    ft.m_remoteFTCapabilities=0; assert(!test()); ft.m_remoteFTCapabilities=rfbFTCapExplorerTarget;
    ft.pasteShortcut=false; assert(!test()); ft.pasteShortcut=true;
    ft.pasteTargetPending=true; assert(!test()); ft.pasteTargetPending=false;
    ft.ignoreSequence=123; assert(!test()); ft.ignoreSequence=0;
    copied.sequence=124; assert(!test()); copied.sequence=123;
    copied.dropped=true; copied.sequence=0; ft.pasteShortcut=false;
    assert(test()); assert(!ft.CanPasteDirectly(dlg));
    ft.m_remoteFTCapabilities=0; assert(!test()); ft.m_remoteFTCapabilities=rfbFTCapExplorerTarget;
    opts.m_ViewOnly=true; assert(!test()); opts.m_ViewOnly=false;
    opts.m_DisableClipboard=true; assert(!test()); opts.m_DisableClipboard=false;
    ft.m_fFTAllowed=false; assert(!test()); ft.m_fFTAllowed=true;
    copied.dropped=false; assert(!test()); copied.sequence=123; ft.pasteShortcut=true;
    SetDlgItemTextW(dlg,2,L"D:\\other\\"); assert(!test());
    SetDlgItemTextW(dlg,2,ft.pasteDirectory); assert(test());
    ListView_SetItemState(list,0,0,LVIS_SELECTED); assert(!test());
    ListView_SetItemState(list,0,LVIS_SELECTED,LVIS_SELECTED);
    assert(test());
    ft.pasteKeySequence=ft.shortcutSequence=ft.ignoreSequence=123;
    ft.pasteTargetPending=true;
    ft.pasteSelection=ft.directPaste=copied;
    ft.ResetPasteSession();
    assert(!ft.pasteShortcut && !ft.pasteTargetPending && !ft.pasteDirectory[0]);
    assert(!ft.pasteKeySequence && !ft.shortcutSequence && !ft.ignoreSequence && !ft.m_remoteFTCapabilities);
    assert(ft.pasteSelection.names.empty() && ft.directPaste.names.empty());
    ft.pasteShortcut=true;
    wcscpy_s(ft.pasteDirectory,L"D:\\target\\");
    assert(!ft.CanPasteDirectly(dlg));
    assert(!test()); // a reconnect must negotiate capabilities again
    ft.m_remoteFTCapabilities=rfbFTCapExplorerTarget;
    assert(test());
    DestroyWindow(dlg);
}
"""
with tempfile.TemporaryDirectory() as temp:
    folder=Path(temp)
    (folder/'資料').mkdir()
    (folder/'測試.txt').write_text('test')
    (folder/'gate.cpp').write_text(fixture.replace('METHOD',method),encoding='utf-8')
    subprocess.run(['cl','/nologo','/EHsc','/utf-8','/I'+str(root/'vncviewer'),'gate.cpp',
                    'user32.lib','comctl32.lib','shell32.lib'],cwd=temp,check=True)
    subprocess.run([str(folder/'gate.exe')],cwd=temp,check=True)
    print('PASS paste gate, permission, replay, clipboard, destination and selection checks')
