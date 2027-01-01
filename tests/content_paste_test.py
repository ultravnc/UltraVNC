"""Compile the actual Viewer paste methods with simulated Win32 and socket boundaries.
Run with Python 3, g++ and zlib on Linux, or cl from an x64 MSVC Developer
Command Prompt with VCPKG_ROOT (or VCPKG_INSTALL) pointing to an installed
x64-windows-static zlib. No graphical session required.
"""
from pathlib import Path
import os
import shutil
from native_regression import function
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
viewer = (root / "vncviewer/ClientConnection.cpp").read_text(errors="replace")
common = (root / "common/Clipboard.cpp").read_text()
methods = "\n\n".join(
    function(viewer, signature) for signature in (
        "void ClientConnection::SendPastePacket(", "void ClientConnection::CancelContentPaste(",
        "bool ClientConnection::StartContentPaste(", "bool ClientConnection::IsContentPasteCurrent(",
        "void ClientConnection::SendPasteKeystroke(", "void ClientConnection::OnContentPasteTimeout(",
        "bool ClientConnection::HandlePasteRequest("))
codec = function(common, "bool Clipboard::UpdateExtended(")
restore = function(common, "bool ClipboardData::Restore(")
reader = function(viewer, "void ClientConnection::ReadServerCutText()")
notify = reader[reader.index("case clipNotify:"):reader.index("case clipRequest:")]
provide = reader[reader.index("case clipProvide:"):reader.index("case clipNotify:")]
retry = function((root / "vncviewer/ClientConnectionClipboard.cpp").read_text(),
                 "void ClientConnection::RetryClipboard()")
assert "m_remoteSequence" not in notify
assert "newClipboard.Restore(m_hwndcn, extendedClipboardDataMessage, NULL, &m_remoteSequence)" in provide
assert "data.Restore(m_hwndcn, message, &m_clipboardRetrySequence, &m_remoteSequence)" in retry
assert "_this->OnContentPasteTimeout();" in viewer
assert "m_pasteFormats = 0;" in reader[reader.index("case clipCaps:"):reader.index("case clipProvide:")]
assert "m_remoteSequence = 0;" in function(viewer, "void* ClientConnection::run_undetached(")

assert viewer.index("IsClipboardFormatAvailable(CF_HDROP)", viewer.index("inline void ClientConnection::ProcessKeyEvent")) < viewer.index("StartContentPaste())")
assert "if (!_this->HandlePasteRequest((CARD32)wParam))" in viewer
harness = r'''
#include <vector>
#include <string>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <zlib.h>
using BYTE=unsigned char;
using CARD32=uint32_t;
using DWORD=uint32_t;
using HWND=int;
constexpr int clipText=1,clipRTF=2,clipHTML=4,clipDIB=8,clipFormatMask=65535,
 clipRequest=0x02000000,clipPeek=0x04000000,clipNotify=0x08000000,clipProvide=0x10000000,
 CF_UNICODETEXT=13,CF_DIBV5=17,CF_HDROP=15, VK_CONTROL=17,VK_MENU=18,VK_SHIFT=16,VK_LWIN=91,VK_RWIN=92,
 MB_ICONWARNING=1,WM_CLOSE=2,XK_Control_L=65507,rfbClientCutText=6,sz_rfbClientCutTextMsg=8;
struct rfbClientCutTextMsg{int type;CARD32 length;};
CARD32 Swap32IfLE(CARD32 x){return (x>>24) | ((x>>8)&0xff00) | ((x<<8)&0xff0000) | (x<<24);}
struct omni_mutex_lock{explicit omni_mutex_lock(int){}};
DWORD seq=2,ticks=10;
int focus=1,owner=0,available=8,modifier=0;
bool loadOK=true,timerOK=true,restoreOK=true,failSet=false,changeOnClose=false;
int emptied=0;
DWORD GetClipboardSequenceNumber(){return seq;}
DWORD GetTickCount(){return ticks;}
using HGLOBAL=void*;
using UINT=unsigned int;
using LPCSTR=const char*;
using LPWSTR=wchar_t*;
constexpr int CP_UTF8=65001,MB_ERR_INVALID_CHARS=8,GMEM_MOVEABLE=2,GMEM_DDESHARE=0x2000,GMEM_ZEROINIT=0x40;
// Model clipboard ownership/sequence only, not actual Win32 text conversion.
int MultiByteToWideChar(int,int,LPCSTR source,int length,LPWSTR target,int){
 if(target) for(int i=0;i<length;++i) target[i]=(unsigned char)source[i];
 return length;
}
HGLOBAL GlobalAlloc(int,size_t size){return calloc(1,size);}
void* GlobalLock(HGLOBAL h){return h;}
void GlobalUnlock(HGLOBAL){}
void GlobalFree(HGLOBAL h){free(h);}
bool EmptyClipboard(){++emptied;++seq;return true;}
HGLOBAL SetClipboardData(UINT,HGLOBAL h){
 if(failSet) return nullptr;
 ++seq;free(h);return h;
}
struct ClipboardHolder{
 bool m_bIsOpen=restoreOK;
 explicit ClipboardHolder(HWND){}
 ~ClipboardHolder(){if(changeOnClose && m_bIsOpen) ++seq;}
};
int GetKeyState(int k){return modifier==k?0x8000:0;}
int GetFocus(){return focus;}
int GetClipboardOwner(){return owner;}
bool IsClipboardFormatAvailable(int f){return (f==CF_UNICODETEXT && (available&clipText)) ||
 (f==CF_DIBV5 && (available&clipDIB)) || (f==CF_HDROP && (available&16));}
bool SetTimer(int,int,int,void*){return timerOK;}
void KillTimer(int,int){}
void PostMessage(int,int,int,int){assert(false);}
void MessageBeep(int){}
struct ExtendedClipboardDataMessage{
 static const int maxPayload=100*1024*1024;
 CARD32 flags=0;
 std::vector<BYTE> bytes;
 void Reset(){flags=0;bytes.clear();}
 void AddFlag(CARD32 f){flags|=f;}
 CARD32 GetFlags(){return flags;}
 int GetDataLength(){return 4+(int)bytes.size();}
 int GetRemainingLength(){return GetDataLength();}
 const BYTE* GetData(){return (const BYTE*)this;}
 void AppendBytes(BYTE* b,int n){bytes.insert(bytes.end(),b,b+n);}
};
namespace rdr{
 struct MemOutStream{
  std::vector<BYTE> v;
  void writeU32(CARD32 n){for(int i=24;i>=0;i-=8)v.push_back(n>>i);}
  void writeBytes(BYTE* b,int n){v.insert(v.end(),b,b+n);}
  int length(){return v.size();}
  BYTE* data(){return v.data();}
 };
}
struct ClipboardSettings{
 static const int formatUnicodeText=CF_UNICODETEXT,formatDIB=CF_DIBV5,formatRTF=1000,formatHTML=1001;
 bool m_bSupportsEx=true;
 CARD32 m_myCaps=15|clipProvide|clipNotify|clipRequest,m_remoteCaps=m_myCaps;
 CARD32 m_nRequestedLimitText=100,m_nRequestedLimitRTF=0,m_nRequestedLimitHTML=0,m_nRequestedLimitDIB=0;
 int m_nLimitText=100;
 CARD32 AutomaticFormats(){return 1;}
};
BYTE txt[]=u8"繁中\r\n🙂",dib[128]={124,0,0,0,1,0,0,0,1,0,0,0,1,0,32};
struct ClipboardData{
 int m_lengthText=available&1?sizeof(txt):0,m_lengthRTF=0,m_lengthHTML=0,m_lengthDIB=available&8?sizeof(dib):0;
 BYTE *m_pDataText=txt,*m_pDataRTF=nullptr,*m_pDataHTML=nullptr,*m_pDataDIB=dib;
 DWORD ExtendedCRC(){return 0;}
 CARD32 Formats(){return available;}
 bool Load(void*,bool){return loadOK;}
 bool Decode(ExtendedClipboardDataMessage&){return true;}
 bool Restore(HWND,ExtendedClipboardDataMessage&,const DWORD* = nullptr,DWORD* = nullptr);
};
struct Clipboard{
 Clipboard(int=0){}
 ClipboardSettings settings;
 bool m_hasExtendedCRC=false,m_bNeedToProvide=false,m_bNeedToNotify=false;
 DWORD m_extendedCRC=0;
 ExtendedClipboardDataMessage extendedClipboardDataMessage,extendedClipboardDataNotifyMessage;
 bool UpdateExtended(ClipboardData&,CARD32);
};
struct ClientConnection{
 int m_hwndcn=2,m_hwndMain=1,m_clipMutex=0,ContentPasteTimer=1018,reconnectcounter=0;
 struct Options{bool m_ViewOnly=false,m_DisableClipboard=false;} opt,*m_opts=&opt;
 struct FT{DWORD ignoreSequence=0;bool m_fFileTransferRunning=false,m_fFileUploadRunning=false,m_fFileDownloadRunning=false;} ft,*m_pFileTransfer=&ft;
 static constexpr DWORD ContentPasteTimeoutMs=3000;
 DWORD m_pasteStarted=0,m_pasteSequence=0,m_remoteSequence=0,m_sentSequence=0,m_pasteFormats=0,m_initialClipboardSequence=0;
 bool m_running=true;
 Clipboard m_clipboard;
 std::string events;
 std::vector<BYTE> payload;
 void WriteExactQueue(char*,int,int){}
 void WriteExact(char* p,int){
  auto& msg=*(ExtendedClipboardDataMessage*)p;
  events+=msg.flags&clipNotify?'N':'P';
  payload=msg.bytes;
 }
 void SendKeyEvent(int k,bool down){events+=k==XK_Control_L?(down?'C':'c'):(down?'V':'v');}
 void FlushWriteQueue(bool,int){}
 void SendPastePacket(ExtendedClipboardDataMessage&);
 void CancelContentPaste();
 bool StartContentPaste();
 bool HandlePasteRequest(CARD32);
 bool IsContentPasteCurrent() const;
 void SendPasteKeystroke();
 void OnContentPasteTimeout();
};
'''
cases = r'''
int main(){
 for(int fmt:{1,8,9}){
  available=fmt;
  for(int mod:{0,VK_CONTROL}){
   modifier=mod;
   ClientConnection c;
   assert(c.StartContentPaste() && c.events=="N" && c.payload.empty());
   assert(!c.HandlePasteRequest(clipPeek));
   assert(c.HandlePasteRequest(clipRequest|fmt));
   assert(c.events==(mod?"NPVv":"NPCVvc"));
   assert(!c.StartContentPaste());
   assert(!c.HandlePasteRequest(clipRequest|fmt));
   rdr::MemOutStream expected;
   if(fmt&1){expected.writeU32(sizeof(txt));expected.writeBytes(txt,sizeof(txt));}
   if(fmt&8){expected.writeU32(sizeof(dib));expected.writeBytes(dib,sizeof(dib));}
   BYTE out[512]={};z_stream z={};assert(inflateInit(&z)==Z_OK);
   z.next_in=c.payload.data();z.avail_in=c.payload.size();z.next_out=out;z.avail_out=sizeof(out);
   assert(inflate(&z,Z_SYNC_FLUSH)==Z_OK);
   assert(expected.v==std::vector<BYTE>(out,out+z.total_out));inflateEnd(&z);
  }
 }
 for(int i=0;i<15;++i){
  ClientConnection c; available=8;owner=0;timerOK=true;
  switch(i){
   case 0:c.opt.m_ViewOnly=true;break;
   case 1:c.opt.m_DisableClipboard=true;break;
   case 2:available=16|1;break;
   case 3:c.m_remoteSequence=seq;break;
   case 4:owner=2;break;
   case 5:c.ft.ignoreSequence=seq;break;
   case 6:c.m_clipboard.settings.m_bSupportsEx=false;break;
   case 7:c.m_clipboard.settings.m_remoteCaps=clipText;break;
   case 8:c.m_running=false;break;
   case 9:c.m_clipboard.settings.m_nLimitText=0;available=1;break;
   case 10:c.ft.m_fFileTransferRunning=true;break;
   case 11:c.ft.m_fFileUploadRunning=true;break;
   case 12:c.ft.m_fFileDownloadRunning=true;break;
   case 13:timerOK=false;break;
   case 14:c.m_initialClipboardSequence=seq;break;
  }
  assert(!c.StartContentPaste()&&c.events.empty());
 }
 for(int i=0;i<8;++i){
  ClientConnection c;available=8;focus=1;loadOK=true;modifier=0;timerOK=true;
  assert(c.StartContentPaste());
  switch(i){
   case 0:++seq;break;
   case 1:focus=3;break;
   case 2:c.opt.m_ViewOnly=true;break;
   case 3:loadOK=false;break;
   case 4:modifier=VK_MENU;break;
   case 5:c.ft.m_fFileUploadRunning=true;break;
   case 6:c.CancelContentPaste();break;
   case 7:c.opt.m_DisableClipboard=true;break;
  }
  c.HandlePasteRequest(clipRequest|clipDIB);
  assert(c.events=="N");
 }
 // Timeout on a lazy peer sends one ordinary keystroke, not a duplicate.
 for(int mod:{0,VK_CONTROL}){
  ClientConnection c; available=clipDIB; focus=1; loadOK=true; modifier=mod;
  assert(c.StartContentPaste());
  ticks+=c.ContentPasteTimeoutMs-1;
  c.OnContentPasteTimeout(); assert(c.events=="N"); // stale WM_TIMER
  ++ticks; c.OnContentPasteTimeout();
  assert(c.events==(mod?"NVv":"NCVvc"));
  auto events=c.events;
  c.OnContentPasteTimeout();
  assert(!c.HandlePasteRequest(clipRequest|clipDIB) && c.events==events);
  // The later Request will use ordinary clipboard routing, not another key.
  // A subsequent paste still gets ordered delivery when the peer responds.
  ++seq; assert(c.StartContentPaste());
  assert(c.HandlePasteRequest(clipRequest|clipDIB));
  assert(c.events==events+(mod?"NPVv":"NPCVvc"));
 }
 for(int i=0;i<8;++i){
  ClientConnection c;available=clipDIB;focus=1;modifier=0;
  assert(c.StartContentPaste());
  switch(i){
   case 0:++seq;break;
   case 1:focus=3;break;
   case 2:c.opt.m_ViewOnly=true;break;
   case 3:c.opt.m_DisableClipboard=true;break;
   case 4:modifier=VK_SHIFT;break;
   case 5:c.ft.m_fFileDownloadRunning=true;break;
   case 6:c.CancelContentPaste();break;
   case 7:c.m_running=false;break;
  }
  ticks+=c.ContentPasteTimeoutMs; c.OnContentPasteTimeout(); assert(c.events=="N");
 }
 // Compile the real Restore path: failure never overwrites the old
 // remote sequence; success records the sequence before the holder closes.
 {
  available=clipText; ClientConnection c; ClipboardData data;
  ExtendedClipboardDataMessage message; message.AddFlag(clipProvide|clipText);
  c.m_remoteSequence=1; restoreOK=false; auto before=seq;
  assert(!data.Restore(c.m_hwndcn,message,nullptr,&c.m_remoteSequence));
  assert(c.m_remoteSequence==1 && seq==before);
  restoreOK=true; failSet=true;
  assert(!data.Restore(c.m_hwndcn,message,nullptr,&c.m_remoteSequence));
  assert(c.m_remoteSequence==1); failSet=false;
  DWORD expected=seq-1; int emptyBefore=emptied;
  assert(!data.Restore(c.m_hwndcn,message,&expected,&c.m_remoteSequence));
  assert(c.m_remoteSequence==1 && emptied==emptyBefore);
  expected=seq; changeOnClose=true;
  assert(data.Restore(c.m_hwndcn,message,&expected,&c.m_remoteSequence));
  assert(c.m_remoteSequence==seq-1 && c.m_remoteSequence>expected);
  changeOnClose=false; expected=seq;
  assert(data.Restore(c.m_hwndcn,message,&expected,&c.m_remoteSequence));
  assert(c.m_remoteSequence==seq);
 }
 puts("PASS 6 payload/order cases, 15 routing guards, 8 request cancellations, 2 lazy fallback/recovery, 8 timeout cancellations, 5 restore/sequence checks");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    src = Path(tmp) / "test.cpp"
    src.write_text(harness + codec + restore + methods + cases, encoding="utf-8")
    if os.name == "nt":
        exe = Path(tmp) / "paste.exe"
        install = Path(os.environ.get("VCPKG_INSTALL") or str(Path(os.environ["VCPKG_ROOT"]) / "installed"))
        triplet = install / "x64-windows-static"
        # vcpkg zlib 1.4 and older versions use different static lib names.
        zlib = next((triplet / "lib" / name for name in (
            "zlib.lib", "zlibstatic.lib", "z.lib", "zstatic.lib", "libz.lib", "libzstatic.lib")
                     if (triplet / "lib" / name).is_file()), None)
        if zlib is None:
            # vcpkg records installed files per port; use the exact library
            # listed for zlib even when the upstream library name changes.
            candidates = set()
            for manifest in (install / "vcpkg" / "info").glob("zlib_*_x64-windows-static.list"):
                for line in manifest.read_text(encoding="utf-8").splitlines():
                    path = install / line
                    if path.parent == triplet / "lib" and path.suffix.lower() == ".lib" and path.is_file():
                        candidates.add(path)
            if len(candidates) != 1:
                # A test-only install may contain just one static library.
                candidates = set((triplet / "lib").glob("*.lib"))
            if len(candidates) != 1:
                raise RuntimeError(f"Cannot identify static zlib in {triplet / 'lib'}: {candidates}")
            zlib = candidates.pop()
        print(f"Using static zlib library: {zlib.name}", flush=True)
        subprocess.run([shutil.which("cl") or "cl", "/nologo", "/utf-8", "/std:c++17", "/EHsc", "/MT",
                        "/I" + str(triplet / "include"), str(src),
                        str(zlib), "/Fe:" + str(exe)], cwd=tmp, check=True)
    else:
        exe = Path(tmp) / "paste"
        subprocess.run(["g++", "-std=c++17", str(src), "-lz", "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
