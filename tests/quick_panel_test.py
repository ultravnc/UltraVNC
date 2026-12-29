"""Smoke-test the compact upload UI with a real Win32 modal loop."""
import subprocess,tempfile
from pathlib import Path
root=Path(__file__).resolve().parents[1]
src=(root/'vncviewer/FileTransfer.cpp').read_text('utf8')
def block(start,end):
 a=src.index(start)
 return src[a:src.index(end,a)]
code=r'''
#include <windows.h>
#include <commctrl.h>
#include <cassert>
#include <atomic>
#include "ClipboardFiles.h"
#define IDC_PROGRESS 12
#define IDC_LOCAL_FILELIST 13
#define IDC_REMOTE_FILELIST 14
void FTListViewClear(HWND) {}
#define IDS_QUICK_DETAILS 50495
HINSTANCE m_hInstResDLL=GetModuleHandle(nullptr);
struct Client {void SendKeepAlive(bool,bool) {} HWND m_hwndMain=nullptr;};
struct FileTransfer {
 bool m_fFileCommandPending=false;
 UINT_PTR m_timer=0;
 void RequestPermission(){assert(false && "QuickTick requested permission");}
 Client client;
 Client* m_pCC=&client;
 HWND hWnd=nullptr;
 bool m_fVisible=true;
 int m_nFilesToTransfer=0,m_nFilesTransfered=0;
 FilePaste::Selection directPaste;
 void ShowFileTransferWindow(bool visible){ShowWindow(hWnd, SW_SHOW); m_fVisible=visible;}
 MEMBERS
};
DEFS
static int pass=0;
static void CALLBACK drive(HWND hwnd, UINT, UINT_PTR id, DWORD){
 SendMessage(hwnd,WM_APP+55,id,0);
}
static INT_PTR CALLBACK proc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam){
 auto _this=reinterpret_cast<FileTransfer*>(GetWindowLongPtr(hWnd,DWLP_USER));
 switch(uMsg){
 case WM_INITDIALOG:
  _this=(FileTransfer*)lParam;
  SetWindowLongPtr(hWnd,DWLP_USER,lParam);
  _this->hWnd=hWnd;
  CreateWindowW(PROGRESS_CLASSW,L"",WS_CHILD,0,0,100,20,hWnd,(HMENU)IDC_PROGRESS,nullptr,nullptr);
  _this->BeginQuickTransfer();
  assert(_this->quickPanel);
  SetTimer(hWnd,55,250,drive);
  return TRUE;
 HANDLERS
 case WM_APP+55:
  if(wParam==55){
   KillTimer(hWnd,55);
   assert(!IsWindowVisible(hWnd));
   assert(IsWindowVisible(_this->quickPanel));
   _this->m_nFilesToTransfer=4;
   _this->m_nFilesTransfered=2;
   _this->quickFile=2;
   _this->waitingForTarget=false;
   SendDlgItemMessage(hWnd,IDC_PROGRESS,PBM_SETPOS,47,0);
   SendMessage(hWnd,WM_TIMER,QuickTick,0);
   assert(SendDlgItemMessage(_this->quickPanel,1,PBM_GETPOS,0,0)==47);
   if(pass==0)PostMessage(hWnd, QuickDone,0,0);
   else {
    if(pass==1) SendMessage(_this->quickPanel,WM_LBUTTONUP,0,0);
    if(pass==2){_this->waitingForTarget=true;_this->m_nFilesToTransfer=0;_this->quickStart=GetTickCount()-21000;SendMessage(hWnd,WM_TIMER,QuickTick,0);}
    if(pass==3){_this->quickRefresh=true;_this->quickRefreshStart=GetTickCount()-21000;SendMessage(hWnd,WM_TIMER,QuickTick,0);}
    SetTimer(hWnd,56,150,drive);
   }
  }
  if(wParam==56){
   assert(IsWindowVisible(hWnd)&&!_this->quickPanel);
   EndDialog(hWnd,1);
  }
  return TRUE;
 case WM_COMMAND:
  if(wParam==IDCANCEL){assert(!_this->quickPanel); EndDialog(hWnd,1);}
 }
 return FALSE;
}
int main(){
 InitCommonControls();
 struct { DLGTEMPLATE d; WORD menu,cls,title; } dlg={};
 dlg.d.style=WS_POPUP|WS_CAPTION|DS_CENTER|DS_SETFOREGROUND;
 dlg.d.cx=100;dlg.d.cy=80;
 for(pass=0;pass<4;pass++){
  FileTransfer ft;
  assert(DialogBoxIndirectParamW(m_hInstResDLL,&dlg.d,nullptr,proc,(LPARAM)&ft)==1);
 }
}
'''
h=(root/'vncviewer/FileTransfer.h').read_text('utf8')
code=code.replace('MEMBERS',h[h.index('HWND quickPanel'):h.index('bool CanPasteDirectly')]).replace('DEFS',block('namespace {\nconstexpr UINT QuickDetails','void FileTransfer::ShowFileTransferWindow')+block('void FileTransfer::BeginQuickTransfer()', 'int FileTransfer::DoDialog()')).replace('HANDLERS',block('case WM_WINDOWPOSCHANGING:', 'case WM_INITDIALOG:'))
with tempfile.TemporaryDirectory() as d:
 Path(d,'quick.cpp').write_text(code,encoding='utf8')
 subprocess.run(['cl','/nologo','/EHsc','/std:c++17','/utf-8','/I'+str(root/'vncviewer'),'quick.cpp','comctl32.lib','user32.lib','gdi32.lib'],cwd=d,check=True)
 subprocess.run([str(Path(d,'quick.exe'))],cwd=d,check=True,timeout=10)
 print('PASS hidden dialog, visible progress, completion and click to expand')

