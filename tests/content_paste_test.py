"""Compile the actual Viewer paste methods with simulated Win32 and socket boundaries.
Run on Linux with python3 tests/content_paste_test.py (g++ and zlib required).
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
viewer = (root / "vncviewer/ClientConnection.cpp").read_text(errors="replace")
common = (root / "common/Clipboard.cpp").read_text()
methods = viewer[viewer.index("void ClientConnection::SendPastePacket"):viewer.index("// ProcessKeyEvent\n")]
codec = common[common.index("bool Clipboard::UpdateExtended("):common.index("bool Clipboard::UpdateClipTextEx(")]
assert viewer.index("IsClipboardFormatAvailable(CF_HDROP)", viewer.index("inline void ClientConnection::ProcessKeyEvent")) < viewer.index("StartContentPaste())")
assert "if (!_this->HandlePasteRequest((CARD32)wParam))" in viewer
harness = r'''
#include <vector>
#include <string>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <zlib.h>
using BYTE=unsigned char;
using CARD32=uint32_t;
using DWORD=uint32_t;
using HWND=int;
constexpr int clipText=1,clipRTF=2,clipHTML=4,clipDIB=8,clipFormatMask=65535,
 clipRequest=0x02000000,clipPeek=0x04000000,clipNotify=0x08000000,clipProvide=0x10000000,
 CF_UNICODETEXT=1,CF_HDROP=16, VK_CONTROL=17,VK_MENU=18,VK_SHIFT=19,VK_LWIN=20,VK_RWIN=21,
 MB_ICONWARNING=1,WM_CLOSE=2,XK_Control_L=65507,rfbClientCutText=6,sz_rfbClientCutTextMsg=8;
struct rfbClientCutTextMsg{int type;CARD32 length;};
CARD32 Swap32IfLE(CARD32 x){return __builtin_bswap32(x);}
struct omni_mutex_lock{explicit omni_mutex_lock(int){}};
DWORD seq=2,ticks=10;
int focus=1,owner=0,available=8,modifier=0;
bool loadOK=true;
DWORD GetClipboardSequenceNumber(){return seq;}
DWORD GetTickCount(){return ticks;}
int GetKeyState(int k){return modifier==k?0x8000:0;}
int GetFocus(){return focus;}
int GetClipboardOwner(){return owner;}
bool IsClipboardFormatAvailable(int f){return available & f;}
bool SetTimer(int,int,int,void*){return true;}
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
 int GetDataLength(){return 4+bytes.size();}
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
 static const int formatDIB=8;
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
 DWORD m_pasteStarted=0,m_pasteSequence=0,m_remoteSequence=0,m_sentSequence=0,m_pasteFormats=0;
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
 for(int i=0;i<10;++i){
  ClientConnection c; available=8;owner=0;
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
  }
  assert(!c.StartContentPaste()&&c.events.empty());
 }
 for(int i=0;i<8;++i){
  ClientConnection c;available=8;focus=1;loadOK=true;modifier=0;
  assert(c.StartContentPaste());
  switch(i){
   case 0:++seq;break;
   case 1:focus=3;break;
   case 2:ticks+=3000;break;
   case 3:loadOK=false;break;
   case 4:modifier=VK_MENU;break;
   case 5:c.ft.m_fFileUploadRunning=true;break;
   case 6:c.CancelContentPaste();break;
   case 7:c.opt.m_DisableClipboard=true;break;
  }
  c.HandlePasteRequest(clipRequest|clipDIB);
  assert(c.events=="N");
 }
 puts("PASS 6 payload/order cases, 10 routing guards, 8 cancellations");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    src = Path(tmp) / "test.cpp"
    src.write_text(harness + codec + methods + cases)
    exe = Path(tmp) / "paste"
    subprocess.run(["g++", "-std=c++17", str(src), "-lz", "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
