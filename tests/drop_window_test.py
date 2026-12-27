"""Exercise the Viewer drop handler with a Win32 HDROP, without using the clipboard."""
from pathlib import Path
import tempfile,subprocess
root=Path(__file__).resolve().parents[1]
src=(root/'vncviewer/ClientConnection.cpp').read_text('utf8')
i=src.index('case WM_DROPFILES:')
j=src.index('case ID_CLIPBOARD_PASTE_FILES:',i)
k=src.index('case ID_FILETRANSFER:',j)
handler=src[i:src.index('case ID_SW:',i)]+src[j:k]
cpp=r'''
#include <windows.h>
#include <shlobj.h>
#include <cassert>
#include "ClipboardFiles.h"
#include "res/resource.h"
struct Options { bool m_restricted=false,m_DisableClipboard=false,m_ViewOnly=false; wchar_t m_szUploadLocal[1]={}; } opts;
struct Transfer {
 FilePaste::Selection pasteSelection,directPaste;
 bool pasteShortcut=false,m_fFileTransferRunning=false,pasteTargetPending=false;
 DWORD shortcutSequence=0;
} ft;
struct Chat {bool m_fTextChatRunning=false;} chat;
struct Client {
 Options* m_opts=&opts; Transfer* m_pFileTransfer=&ft; Chat* m_pTextChat=&chat;
 bool m_running=true, m_fServerKnowsFileTransfer=true;
} client;
int accepted=0,warnings=0;
#define MessageBoxW(...) (++warnings)
LRESULT CALLBACK proc(HWND hwnd, UINT iMsg, WPARAM wParam, LPARAM lParam){
 auto _this=&client;
 switch(iMsg){
 HANDLER
 case ID_FILETRANSFER:
  assert(ft.directPaste.dropped && ft.pasteSelection.dropped);
  assert(ft.directPaste.names.size()==2 && ft.directPaste.names.count(L"資料夾") && ft.directPaste.names.count(L"測試.txt"));
  ++accepted;return 0;
 }
 break;}
 }
 return DefWindowProcW(hwnd,iMsg,wParam,lParam);
}
int main(){
 WNDCLASSW c={};c.lpfnWndProc=proc;c.lpszClassName=L"DropTest";c.hInstance=GetModuleHandle(nullptr);
 assert(RegisterClassW(&c));
 HWND h=CreateWindowW(c.lpszClassName,L"",WS_POPUP,0,0,1,1,nullptr,nullptr,c.hInstance,nullptr);
 assert(h);DragAcceptFiles(h,TRUE);
 auto send=[&](bool nonClient=false){
  const wchar_t paths[]=L"C:\\test\\資料夾\0C:\\test\\測試.txt\0";
  auto mem=GlobalAlloc(GHND,sizeof(DROPFILES)+sizeof(paths));
  auto block=(DROPFILES*)GlobalLock(mem);
  block->pFiles=sizeof(DROPFILES);block->fWide=TRUE;block->fNC=nonClient;
  memcpy(block+1,paths,sizeof(paths));GlobalUnlock(mem);
  SendMessage(h,WM_DROPFILES,(WPARAM)mem,0);
  assert(GlobalFlags(mem)==GMEM_INVALID_HANDLE);
  assert(ft.directPaste.names.empty()&&ft.pasteSelection.names.empty());
 };
 ft.shortcutSequence=77;
 SendMessage(h, WM_DROPFILES, 0, 0);
 send(true);
 assert(!accepted && !warnings && ft.shortcutSequence==77);
 send();assert(accepted==1 && warnings==0 && ft.shortcutSequence==77);
 opts.m_restricted=true;send();opts.m_restricted=false;
 client.m_running=false;send();client.m_running=true;
 chat.m_fTextChatRunning=true;send();chat.m_fTextChatRunning=false;
 opts.m_szUploadLocal[0]=L'x';send();opts.m_szUploadLocal[0]=0;
 opts.m_ViewOnly=true;send();opts.m_ViewOnly=false;
 opts.m_DisableClipboard=true;send();opts.m_DisableClipboard=false;
 ft.m_fFileTransferRunning=true;send();ft.m_fFileTransferRunning=false;
 client.m_fServerKnowsFileTransfer=false;send();
 assert(accepted==1 && warnings==8);
 DestroyWindow(h);
}
'''
with tempfile.TemporaryDirectory() as d:
 Path(d,'drop.cpp').write_text(cpp.replace('HANDLER',handler),encoding='utf8')
 subprocess.run(['cl','/nologo','/std:c++17','/utf-8','/EHsc','/I'+str(root/'vncviewer'),'drop.cpp','user32.lib','shell32.lib'],cwd=d,check=True)
 subprocess.run([str(Path(d,'drop.exe'))],cwd=d,check=True,timeout=10)
 print('PASS WM_DROPFILES Unicode file and folder, permission, busy and handle cleanup')
