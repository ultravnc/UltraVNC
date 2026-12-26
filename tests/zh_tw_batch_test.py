"""Run in an x64 MSVC developer prompt. Test actual Viewer methods against mock list controls."""
from pathlib import Path
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[1] / "vncviewer/FileTransfer.cpp").read_text(encoding="utf-8")

def method(signature):
    start = source.index(signature)
    return source[start:source.index("\n}", start) + 2]

fixture = r"""
#include <windows.h>
#include <cassert>
#include <map>
#include <string>
#include <vector>
#include <cstdio>
using std::wstring;
struct List { std::vector<wstring> data; int selected=0,scroll=0; };
#define ListView_GetItemCount(h) int(((List*)h)->data.size())
#define ListView_GetItemText(h,i,k,b,n) wcscpy_s(b,n,((List*)h)->data.at(i).c_str())
#define ListView_SetItemState(h,i,k,m) ++((List*)h)->selected
#define ListView_EnsureVisible(h,i,b) ++((List*)h)->scroll
#define IDS_FT_BATCH_RESULT 50460
struct FileTransfer {
 struct C {int m_nTO=1;} c,*m_pCC=&c;
 bool m_readNextLegacyPacket=false;
 int packets=0;
 void ProcessOneFileTransferMsg(){if(packets)assert(!c.m_nTO); m_readNextLegacyPacket=++packets<100000;}
 void ProcessFileTransferMsg();
 int m_nFilesTransfered=6,m_batchCompleted=4,m_batchSkipped=1,m_nFilesToTransfer=6;
 HINSTANCE m_hInstResDLL=nullptr;
 std::vector<int> m_FilesList;
 const wchar_t* sz_H6=L"OK";
 wstring result;
 void SetStatus(const wchar_t* t){result=t;}
 void ShowBatchResult();
 void HighlightTransferedFiles(HWND,HWND);
};
"""
for signature in ("void FileTransfer::ProcessFileTransferMsg(void)", "void FileTransfer::ShowBatchResult()", "void FileTransfer::HighlightTransferedFiles("):
    fixture += method(signature) + "\n"
fixture += r"""
int main(){
 FileTransfer f; f.ProcessFileTransferMsg();assert(f.packets==100000);
 f.ShowBatchResult();assert(f.result==L"Completed: 4, failed: 1, skipped: 1");
 List a,b;
 for(int i=0;i<10000;i++){
  auto suffix=wstring(160,L'\x4e2d')+std::to_wstring(i);
  a.data.push_back(L"A"+suffix);b.data.push_back(L"a"+suffix);f.m_FilesList.push_back(i);
 }
 f.HighlightTransferedFiles((HWND)&a,(HWND)&b);
 assert(b.selected==10000 && b.scroll==1 && f.m_FilesList.empty());
 puts("PASS 100000 legacy packets, mixed batch result, 10000 long unicode names, one scroll");
}
"""
with tempfile.TemporaryDirectory() as work:
    Path(work, "batch.cpp").write_text(fixture, encoding="utf-8")
    subprocess.run(["cl", "/EHsc", "/nologo", "batch.cpp", "user32.lib"], cwd=work, check=True)
    subprocess.run([str(Path(work, "batch.exe"))], cwd=work, check=True)
