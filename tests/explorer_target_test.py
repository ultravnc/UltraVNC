"""Compile the actual resolver process/pipe and FT capability logic with mocked OS/transport calls.

This is a deterministic fault-injection test, not a Windows service or Explorer integration test.
Requires a C++17 compiler (CXX, g++, or MSVC from a developer prompt).
"""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
helper = (root / "winvnc/winvnc/ExplorerTarget.h").read_text()
helper = helper[helper.index("inline int WriteForegroundDirectory"):helper.rindex("}")]
server = (root / "winvnc/winvnc/vncclient.cpp").read_text()
server = server[server.index("void vncClient::SendFTProtocolMsg()"):]
server = server[:server.index("\n}") + 2]
viewer = (root / "vncviewer/FileTransfer.cpp").read_text()
viewer = viewer[viewer.index("case rfbFileTransferCapabilities:"):viewer.index("case rfbDirPacket:", viewer.index("case rfbFileTransferCapabilities:"))]
wire = (root / "rfb/rfbproto.h").read_text()
assert "clipExplorerTarget" not in wire
header = wire[wire.index("typedef struct _rfbFileTransferMsg"):wire.index("// FileTransfer Content types", wire.index("typedef struct _rfbFileTransferMsg"))]
defines = "\n".join(line for line in wire.splitlines() if any(line.startswith("#define " + key + " ") or line.startswith("#define " + key + "\t") for key in ("rfbFileTransfer", "rfbFileTransferCapabilities", "rfbFileTransferProtocolVersion", "rfbFTCapExplorerTarget")))

fixture = r'''
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>
#include <stdexcept>
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
using HANDLE = void*; using HWND = void*; using LPVOID = void*;
using DWORD = uint32_t; using SIZE_T = size_t; using BOOL = int;
using CARD8=uint8_t; using CARD16=uint16_t; using CARD32=uint32_t;
#define MAX_PATH 260
#define TRUE 1
#define FALSE 0
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define STD_OUTPUT_HANDLE 1
#define FILE_TYPE_PIPE 2
#define LMEM_FIXED 0
#define PROC_THREAD_ATTRIBUTE_HANDLE_LIST 1
#define HANDLE_FLAG_INHERIT 1
#define GENERIC_READ 1
#define GENERIC_WRITE 2
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define OPEN_EXISTING 1
#define FILE_ATTRIBUTE_NORMAL 1
#define STARTF_USESTDHANDLES 1
#define CREATE_NO_WINDOW 1
#define EXTENDED_STARTUPINFO_PRESENT 2
#define CREATE_UNICODE_ENVIRONMENT 4
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 258
struct SECURITY_ATTRIBUTES { DWORD n; void* descriptor; BOOL inherit; };
struct STARTUPINFO { DWORD cb, dwFlags; HANDLE hStdInput,hStdOutput,hStdError; wchar_t* lpDesktop; };
struct STARTUPINFOEXW { STARTUPINFO StartupInfo; void* lpAttributeList; };
using LPPROC_THREAD_ATTRIBUTE_LIST=void*;
struct PROCESS_INFORMATION { HANDLE hProcess,hThread; };
static HANDLE h(int n){return reinterpret_cast<HANDLE>(static_cast<intptr_t>(n));}
static struct State {
    bool foreground=true, changed=false, pipe=true, attr=true, environment=true;
    bool revert=true, restore=true, create=true, timeout=false, read=true;
    bool pipeType=true, resolve=true, shortWrite=false;
    DWORD exitCode=0;
    std::string payload=std::string("C:\\folder\\")+char(0);
    int app=0,service=0,wait=0,kill=0,reads=0,writes=0,closed=0,envFreed=0,restores=0;
} s;
static State defaults;
static void reset(){s=defaults;}
static HWND GetForegroundWindow(){return s.changed ? h(71):h(70);}
static HANDLE GetStdHandle(int){return h(2);}
static DWORD GetFileType(HANDLE){return s.pipeType ? FILE_TYPE_PIPE:0;}
static BOOL WriteFile(HANDLE out,const void*,DWORD n,DWORD* written,void*){
    assert(out==h(2)); ++s.writes; *written=s.shortWrite ? n-1:n; return TRUE;
}
static BOOL CloseHandle(HANDLE v){assert(v&&v!=INVALID_HANDLE_VALUE);++s.closed;return TRUE;}
static BOOL CreatePipe(HANDLE* read,HANDLE* write,void* sa,DWORD capacity){
    assert(!sa&&capacity>=MAX_PATH*3+2);if(!s.pipe)return FALSE;*read=h(1);*write=h(2);return TRUE;
}
static BOOL SetHandleInformation(HANDLE v,DWORD mask,DWORD value){assert(v==h(2)&&mask==1&&value==1);return TRUE;}
static HANDLE CreateFileW(const wchar_t* name,DWORD,DWORD,SECURITY_ATTRIBUTES* a,DWORD,DWORD,void*){
    assert(std::wstring(name)==L"NUL"&&a->inherit);return h(3);
}
static BOOL InitializeProcThreadAttributeList(void* list,DWORD n,DWORD,SIZE_T* bytes){
    assert(n==1);*bytes=64;return list?s.attr:FALSE;
}
static void DeleteProcThreadAttributeList(void*){}
static void* LocalAlloc(int,SIZE_T n){return std::malloc(n);}
static void LocalFree(void* p){std::free(p);}
static BOOL UpdateProcThreadAttribute(void*,DWORD,DWORD attribute,HANDLE* list,SIZE_T size,void*,void*){
    assert(attribute==1&&size==2*sizeof(HANDLE)&&list[0]==h(2)&&list[1]==h(3));return TRUE;
}
static DWORD GetModuleFileNameW(void*,wchar_t* path,DWORD n){
    std::wstring p=L"C:\\Program Files\\UltraVNC\\winvnc.exe";assert(n>p.size());std::wcscpy(path,p.c_str());return static_cast<DWORD>(p.size());
}
static BOOL CreateEnvironmentBlock(void** env,HANDLE user,BOOL inherit){
    assert(user==h(9)&&!inherit);*env=s.environment?h(10):nullptr;return s.environment;
}
static BOOL DestroyEnvironmentBlock(void* env){assert(env==h(10));++s.envFreed;return TRUE;}
static BOOL RevertToSelf(){return s.revert;}
static BOOL ImpersonateLoggedOnUser(HANDLE user){assert(user==h(9));++s.restores;return s.restore;}
static BOOL createCommon(const wchar_t* exe,wchar_t* cmd,BOOL inherit,DWORD flags,
    const wchar_t* dir,STARTUPINFO* start,PROCESS_INFORMATION* info){
    assert(std::wstring(exe)==L"C:\\Program Files\\UltraVNC\\winvnc.exe");
    assert(std::wstring(cmd)==L"\"C:\\Program Files\\UltraVNC\\winvnc.exe\" -explorer-target");
    assert(std::wstring(dir)==L"C:\\Program Files\\UltraVNC\\");
    assert(inherit&&flags==7&&start->hStdOutput==h(2)&&start->hStdInput==h(3)&&start->hStdError==h(3));
    assert(std::wstring(start->lpDesktop)==L"Winsta0\\Default");
    if(!s.create)return FALSE;
    info->hProcess=h(4);info->hThread=h(5);return TRUE;
}
static BOOL CreateProcessW(const wchar_t* exe,wchar_t* cmd,void*,void*,BOOL inherit,DWORD flags,
    void* env,const wchar_t* dir,STARTUPINFO* start,PROCESS_INFORMATION* info){
    assert(!env);++s.app;return createCommon(exe,cmd,inherit,flags,dir,start,info);
}
static BOOL CreateProcessAsUserW(HANDLE user,const wchar_t* exe,wchar_t* cmd,void*,void*,BOOL inherit,DWORD flags,
    void* env,const wchar_t* dir,STARTUPINFO* start,PROCESS_INFORMATION* info){
    assert(user==h(9)&&env==h(10));++s.service;return createCommon(exe,cmd,inherit,flags,dir,start,info);
}
static DWORD WaitForSingleObject(HANDLE v,DWORD ms){assert(v==h(4)&&ms==1000);++s.wait;return s.timeout?WAIT_TIMEOUT:WAIT_OBJECT_0;}
static BOOL TerminateProcess(HANDLE v,int){assert(v==h(4));++s.kill;return TRUE;}
static BOOL GetExitCodeProcess(HANDLE v,DWORD* exit){assert(v==h(4));*exit=s.exitCode;return TRUE;}
static BOOL PeekNamedPipe(HANDLE v,void*,DWORD,void*,DWORD* available,void*){
    assert(v==h(1));*available=static_cast<DWORD>(s.payload.size());return TRUE;
}
static BOOL ReadFile(HANDLE v,void* out,DWORD available,DWORD* got,void*){
    assert(v==h(1)&&available==s.payload.size());++s.reads;if(!s.read)return FALSE;
    std::memcpy(out,s.payload.data(),available);*got=available;return TRUE;
}
namespace FilePaste {
static HWND ForegroundExplorer(){return s.foreground?h(70):nullptr;}
static bool ForegroundDirectory(char* output,int capacity){
    if(!s.resolve || capacity < 4)return false;
    std::strcpy(output,"C:\\");return true;
}
HELPER
}
HEADER
DEFINES
static_assert(sizeof(rfbFileTransferMsg)==12);
static_assert(rfbFileTransferCapabilities==18 && rfbFTCapExplorerTarget==1);
static CARD32 Swap32IfLE(CARD32 n){return (n>>24)|((n>>8)&0x0000ff00)|((n<<8)&0x00ff0000)|(n<<24);}
#define FT_PROTO_VERSION_4 4
#define sz_rfbBlockSize 65536
struct Settings {
    bool ft=true,remote=true,service=false,impersonate=true;
    bool getEnableFileTransfer(){return ft;} bool getEnableRemoteInputs(){return remote;}
    bool RunningFromExternalService(){return service;} bool getFTUserImpersonation(){return impersonate;}
};
Settings setting; Settings* settings=&setting;
struct Socket {
    std::vector<rfbFileTransferMsg> sent;
    void SendExact(char* data,int size,int kind){assert(size==12&&kind==rfbFileTransfer);rfbFileTransferMsg m;memcpy(&m,data,12);sent.push_back(m);}
};
struct vncClient { bool m_keyboardenabled=true,m_pointerenabled=true;Socket* m_socket;void SendFTProtocolMsg();};
SERVER
static unsigned advertised(vncClient& client,Socket& socket){
    socket.sent.clear();client.SendFTProtocolMsg();assert(socket.sent.size()==2);
    assert(socket.sent[0].type==rfbFileTransfer && socket.sent[0].contentType==rfbFileTransferProtocolVersion);
    assert(socket.sent[1].type==rfbFileTransfer && socket.sent[1].contentType==rfbFileTransferCapabilities);
    assert(socket.sent[1].length==0&&socket.sent[1].contentParam==0);
    return Swap32IfLE(socket.sent[1].size);
}
struct ErrorException{ErrorException(const wchar_t*){}};
static unsigned receive(rfbFileTransferMsg ft,bool m_fServerSupportsUnicode){
    std::atomic<unsigned> m_remoteFTCapabilities{0};
    switch(ft.contentType){
    VIEWER
    default:break;
    }
    return m_remoteFTCapabilities.load();
}
int main(){
    using namespace FilePaste;
    char out[MAX_PATH*3+2];bool restored;
    reset();s.foreground=false;assert(!ResolveDirectory(nullptr,out,sizeof(out),restored)&&s.app==0&&restored);
    reset();assert(ResolveDirectory(nullptr,out,sizeof(out),restored)&&s.app==1&&s.service==0&&s.wait==1&&s.reads==1&&s.closed==5);
    reset();assert(ResolveDirectory(h(9),out,sizeof(out),restored)&&s.service==1&&s.restores==1&&s.envFreed==1&&restored);
    reset();s.environment=false;assert(!ResolveDirectory(h(9),out,sizeof(out),restored)&&restored&&s.service==0&&s.closed==3);
    reset();s.revert=false;assert(!ResolveDirectory(h(9),out,sizeof(out),restored)&&!restored&&s.service==0&&s.envFreed==1);
    reset();s.restore=false;assert(!ResolveDirectory(h(9),out,sizeof(out),restored)&&!restored&&s.kill==1&&s.wait==0&&s.reads==0);
    reset();s.create=false;assert(!ResolveDirectory(h(9),out,sizeof(out),restored)&&restored&&s.restores==1&&s.closed==3);
    for(HANDLE token : {static_cast<HANDLE>(nullptr),h(9)}) {
        reset();s.timeout=true;assert(!ResolveDirectory(token,out,sizeof(out),restored)&&restored&&s.kill==1&&s.reads==0);
    }
    reset();s.exitCode=1;assert(!ResolveDirectory(nullptr,out,sizeof(out),restored)&&s.reads==0);
    reset();s.payload.clear();assert(!ResolveDirectory(nullptr,out,sizeof(out),restored)&&s.reads==0);
    reset();s.payload.assign(sizeof(out)+1,'x');assert(!ResolveDirectory(nullptr,out,sizeof(out),restored)&&s.reads==0);
    reset();s.payload="unterminated";assert(!ResolveDirectory(nullptr,out,sizeof(out),restored));
    reset();s.payload=std::string("bad\0path\0",9);assert(!ResolveDirectory(nullptr,out,sizeof(out),restored));
    reset();s.read=false;assert(!ResolveDirectory(nullptr,out,sizeof(out),restored));
    reset();s.changed=true;assert(!ResolveDirectory(nullptr,out,sizeof(out),restored));
    reset();s.pipe=false;assert(!ResolveDirectory(nullptr,out,sizeof(out),restored)&&s.app==0);
    reset();s.attr=false;assert(!ResolveDirectory(nullptr,out,sizeof(out),restored)&&s.app==0);
    reset();assert(WriteForegroundDirectory()==0&&s.writes==1);
    reset();s.pipeType=false;assert(WriteForegroundDirectory()!=0&&s.writes==0);
    reset();s.resolve=false;assert(WriteForegroundDirectory()!=0&&s.writes==0);
    reset();s.shortWrite=true;assert(WriteForegroundDirectory()!=0&&s.writes==1);
    Socket socket;vncClient client;client.m_socket=&socket;
    // Every permission combination, including impersonation-disabled service.
    for(int n=0;n<64;n++){
        setting.ft=n&1;setting.remote=n&2;setting.service=n&4;setting.impersonate=n&8;
        client.m_keyboardenabled=n&16;client.m_pointerenabled=n&32;
        bool allowed=setting.ft&&setting.remote&&(!setting.service||setting.impersonate)&&
            client.m_keyboardenabled&&client.m_pointerenabled;
        assert(advertised(client,socket)==(allowed?rfbFTCapExplorerTarget:0));
    }
    rfbFileTransferMsg ft={};ft.contentType=rfbFileTransferCapabilities;ft.size=Swap32IfLE(1);
    assert(receive(ft,true)==1&&receive(ft,false)==0);
    ft.size=0;assert(receive(ft,true)==0);
    ft.length=Swap32IfLE(1);try{receive(ft,true);assert(false);}catch(const ErrorException&){}
    ft.length=0;ft.contentParam=1;try{receive(ft,true);assert(false);}catch(const ErrorException&){}
}
'''
fixture = fixture.replace("HELPER",helper).replace("HEADER",header).replace("DEFINES",defines).replace("SERVER",server).replace("VIEWER",viewer)
with tempfile.TemporaryDirectory() as temp:
    folder=Path(temp); src=folder/"test.cpp"; src.write_text(fixture, encoding="utf-8")
    compiler=os.environ.get("CXX") or (shutil.which("cl") if os.name=="nt" else None) or shutil.which("g++")
    if not compiler:
        raise SystemExit("C++17 compiler not found")
    target=folder/("test.exe" if os.name=="nt" else "test")
    if Path(compiler).stem.lower()=="cl":
        args=[compiler,"/nologo","/EHsc","/std:c++17","/W4","/Fe:"+str(target),str(src)]
    else:
        args=[compiler,"-std=c++17","-Wall","-Wextra","-Werror",str(src),"-o",str(target)]
    subprocess.run(args,cwd=temp,check=True)
    subprocess.run([str(target)],cwd=temp,check=True)
    print("PASS extracted bounded helper/pipe fault injection and FT capability/permission matrix")
