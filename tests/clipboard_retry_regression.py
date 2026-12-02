import pathlib
import subprocess
import tempfile

from native_regression import MSBUILD, ROOT, function


HARNESS = r'''
#include <windows.h>
#include <tchar.h>
#include <vector>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <new>
using CARD32 = unsigned long;
constexpr CARD32 clipRequest = 0x04000000;
constexpr int rfbClientCutText = 6, sz_rfbClientCutTextMsg = 8;
struct rfbClientCutTextMsg { BYTE type, pad[3]; CARD32 length; };
CARD32 Swap32IfLE(CARD32 value) { return value; }
int loads = 0, writes = 0, accepted = 0, scheduled = 0, killed = 0;
bool loadOK = true, restoreOK = true, failWrite = false, failAllocation = false, timerOK = true;
bool insideRestore = false, changeOnOpen = false;
int emptied = 0;
BOOL TestEmptyClipboard() { ++emptied; return TRUE; }
HANDLE TestSetClipboardData(UINT, HANDLE handle) { GlobalFree(handle); return handle; }
#define EmptyClipboard TestEmptyClipboard
#define SetClipboardData TestSetClipboardData
int closeMessages = 0;
BOOL TestPostMessage(HWND, UINT message, WPARAM, LPARAM) { if (message == WM_CLOSE) ++closeMessages; return TRUE; }
#undef PostMessage
#define PostMessage TestPostMessage
DWORD sequence = 10;
HWND owner = nullptr;
DWORD TestSequence() { return sequence; }
HWND TestOwner() { return owner; }
UINT_PTR TestSetTimer(HWND, UINT_PTR id, UINT, TIMERPROC) { ++scheduled; return timerOK ? id : 0; }
BOOL TestKillTimer(HWND, UINT_PTR) { ++killed; return TRUE; }
#define GetClipboardSequenceNumber TestSequence
#define GetClipboardOwner TestOwner
#define SetTimer TestSetTimer
#define KillTimer TestKillTimer
bool listenerOK = true;
int listenerCalls = 0, legacyCalls = 0, chainMessages = 0;
BOOL TestAddListener(HWND) { ++listenerCalls; return listenerOK; }
HWND TestSetViewer(HWND) { ++legacyCalls; return reinterpret_cast<HWND>(3); }
BOOL TestNotify(HWND, UINT, WPARAM, LPARAM) { ++chainMessages; return TRUE; }
#define AddClipboardFormatListener TestAddListener
#define SetClipboardViewer TestSetViewer
#undef SendNotifyMessage
#define SendNotifyMessage TestNotify
struct omni_mutex_lock { explicit omni_mutex_lock(int&) {} };
struct Logger { template<typename... T> void Print(T...) {} } vnclog;
struct Exception { const TCHAR* GetInfo() { return L"test"; } };
struct WarningException : Exception {};
struct ClipboardHolder {
    bool m_bIsOpen;
    explicit ClipboardHolder(HWND) : m_bIsOpen(insideRestore && restoreOK) {
        insideRestore = false;
        if (changeOnOpen) { ++sequence; changeOnOpen = false; }
    }
};
struct ExtendedClipboardDataMessage {
    std::vector<BYTE> data = std::vector<BYTE>(4);
    void Reset() {}
    int GetDataLength() { return (int)data.size(); }
    int GetRemainingLength() { return 4; }
    const BYTE* GetData() { return data.data(); }
    BYTE* GetBuffer() { return data.data(); }
    void EnsureBufferLength(int size, bool) { if (failAllocation) throw std::bad_alloc(); data.resize(size); }
    bool SetReceivedLength(int size) { return size >= 4; }
};
struct ClipboardSettings {
    static constexpr UINT formatUnicodeText = CF_UNICODETEXT, formatRTF = 1000, formatHTML = 1001, formatDIB = CF_DIB;
};
struct ClipboardData {
    BYTE text[2] = {'x', 0};
    int m_lengthText = 2, m_lengthRTF = 0, m_lengthHTML = 0, m_lengthDIB = 0;
    BYTE *m_pDataText = text, *m_pDataRTF = nullptr, *m_pDataHTML = nullptr, *m_pDataDIB = nullptr;
    bool Load(HWND, bool) { ++loads; return loadOK; }
    DWORD ExtendedCRC() { return 123; }
    bool Decode(ExtendedClipboardDataMessage&) { insideRestore = true; return true; }
    bool Restore(HWND, ExtendedClipboardDataMessage&, const DWORD* expectedSequence = nullptr);
};
struct Clipboard {
    struct Settings { bool m_bSupportsEx = true; } settings;
    bool m_hasExtendedCRC = false, m_bNeedToProvide = false, m_bNeedToNotify = false;
    DWORD m_extendedCRC = 0;
    CARD32 m_requestedRemoteFormats = 1;
    ExtendedClipboardDataMessage extendedClipboardDataMessage, extendedClipboardDataNotifyMessage;
    void UpdateClipTextEx(ClipboardData&, CARD32) { m_bNeedToProvide = true; m_hasExtendedCRC = true; m_extendedCRC = 123; }
    void AcceptRemoteData(ClipboardData&) { ++accepted; m_requestedRemoteFormats = 0; }
};
struct Options { bool m_DisableClipboard = false, m_ViewOnly = false; };
struct Transfer { bool m_fFileTransferRunning = false, m_fFileUploadRunning = false, m_fFileDownloadRunning = false; };
struct ClientConnection {
    FIELDS
    Options opts, *m_opts = &opts;
    Transfer transfer, *m_pFileTransfer = &transfer;
    Clipboard m_clipboard;
    int m_clipMutex = 0;
    bool m_running = true, m_settingClipboardViewer = false;
    HWND m_hwndcn = reinterpret_cast<HWND>(1), m_hwndMain = reinterpret_cast<HWND>(2);
    HWND m_hwndNextViewer = (HWND)INVALID_HANDLE_VALUE;
    int reconnectcounter = 3;
    void WriteExactQueue(char*, int, int) { if (failWrite) throw Exception(); ++writes; }
    void WriteExact(char*, int) { ++writes; }
    void SendClientCutText(char*, size_t) {}
    void UpdateRemoteClipboard(CARD32 = 0);
    void ProcessLocalClipboardChange();
    void WatchClipboard();
    void ScheduleClipboardRetry();
    void CancelClipboardRetry();
    void RetryClipboard();
};
FUNCTIONS
int checks = 0;
void require(bool ok, const char* label) {
    ++checks;
    if (!ok) { std::printf("FAIL: %s\n", label); std::exit(1); }
}
int main() {
    ClientConnection cc, other;
    loadOK = false;
    cc.ProcessLocalClipboardChange();
    require(loads == 1 && cc.m_clipboardLocalRetry && scheduled == 1, "failed local read schedules retry");
    require(!other.m_clipboardLocalRetry, "retry is per session");
    loadOK = true;
    cc.RetryClipboard();
    require(loads == 2 && writes == 2 && !cc.m_clipboardLocalRetry, "local read recovers without recopy");
    cc.ProcessLocalClipboardChange();
    require(writes == 2, "identical data still suppressed");
    loadOK = false;
    cc.UpdateRemoteClipboard(clipRequest);
    require(cc.m_clipboardLocalRetry && cc.m_clipboardRetryFlags == clipRequest, "requested send retains flags");
    loadOK = true; owner = cc.m_hwndcn;
    cc.RetryClipboard();
    require(writes == 4, "requested reply is not suppressed by owner or CRC");
    owner = nullptr;
    cc.m_clipboardRetryData.assign(4, 0); cc.m_clipboardRetrySequence = sequence;
    restoreOK = false; cc.m_clipboardRetryAttempts = 0;
    cc.RetryClipboard();
    require(!cc.m_clipboardRetryData.empty(), "failed remote apply remains pending");
    restoreOK = true; cc.RetryClipboard();
    require(accepted == 1 && cc.m_clipboardRetryData.empty(), "remote apply recovers");
    cc.m_clipboardRetryData.assign(4, 0); cc.m_clipboardRetrySequence = sequence;
    ++sequence; cc.RetryClipboard();
    require(accepted == 1 && cc.m_clipboardRetryData.empty(), "new local clipboard invalidates old remote retry");
    cc.m_clipboardRetryData.assign(4, 0); cc.m_clipboardRetrySequence = sequence;
    cc.m_opts->m_ViewOnly = true; cc.RetryClipboard();
    require(accepted == 1 && cc.m_clipboardRetryData.empty(), "view-only cancels pending apply");
    cc.m_opts->m_ViewOnly = false;
    cc.m_clipboardRetryData.assign(4, 0); cc.m_clipboardRetrySequence = sequence;
    failAllocation = true; cc.RetryClipboard(); failAllocation = false;
    require(accepted == 1 && cc.m_clipboardRetryData.empty(), "allocation failure cannot escape retry timer callback");
    cc.m_clipboardRetryData.assign(4, 0);
    cc.ProcessLocalClipboardChange();
    require(cc.m_clipboardRetryData.empty(), "new local notification discards pending remote payload");
    int emptyBeforeRace = emptied;
    cc.m_clipboardRetryData.assign(4, 0); cc.m_clipboardRetrySequence = sequence;
    changeOnOpen = true; cc.RetryClipboard();
    require(accepted == 1 && emptied == emptyBeforeRace, "sequence is checked after opening clipboard, before emptying");
    cc.RetryClipboard();
    require(cc.m_clipboardRetryData.empty(), "racing local update cancels pending remote apply");
    cc.m_clipboardRetryData.assign(4, 0); cc.m_clipboardRetrySequence = sequence;
    cc.m_pFileTransfer->m_fFileDownloadRunning = true;
    unsigned int attemptsBeforeTransfer = cc.m_clipboardRetryAttempts;
    for (int i = 0; i < 100; ++i) cc.RetryClipboard();
    require(accepted == 1 && !cc.m_clipboardRetryData.empty(), "long download defers pending apply");
    require(cc.m_clipboardRetryAttempts == attemptsBeforeTransfer, "transfer deferral does not consume failure budget");
    cc.CancelClipboardRetry();
    require(!cc.m_clipboardLocalRetry && cc.m_clipboardRetryData.empty() && cc.m_clipboardRetryAttempts == 0, "disconnect cancels pending work");
    for (int i = 0; i < 100; ++i) cc.ProcessLocalClipboardChange();
    require(cc.m_clipboardLocalRetry && cc.m_clipboardRetryAttempts == 0, "clipboard events during transfer coalesce without consuming failure budget");
    cc.CancelClipboardRetry();
    cc.m_pFileTransfer->m_fFileDownloadRunning = false;
    cc.m_running = false; cc.m_clipboardLocalRetry = true; cc.RetryClipboard();
    require(!cc.m_clipboardLocalRetry && writes == 4, "disconnected session never sends");
    cc.m_running = true; loadOK = false; cc.UpdateRemoteClipboard();
    for (int i = 0; i < 25; ++i) cc.RetryClipboard();
    require(!cc.m_clipboardLocalRetry && cc.m_clipboardRetryAttempts <= 21, "retries are bounded");
    cc.UpdateRemoteClipboard(clipRequest);
    require(cc.m_clipboardLocalRetry && cc.m_clipboardRetryAttempts == 1, "fresh request gets new retry budget after exhaustion");
    cc.CancelClipboardRetry();
    cc.m_clipboard.settings.m_bSupportsEx = false;
    cc.UpdateRemoteClipboard();
    require(cc.m_clipboardLocalRetry, "legacy busy clipboard also schedules retry");
    cc.CancelClipboardRetry(); cc.m_clipboard.settings.m_bSupportsEx = true;
    require(killed > 0, "pending timers are cancelled");
    loadOK = true; failWrite = true;
    cc.m_clipboardLocalRetry = true; cc.m_clipboardRetryFlags = clipRequest;
    cc.RetryClipboard();
    require(closeMessages == 1, "network failure cannot escape retry timer callback");
    loadOK = false; timerOK = false;
    cc.UpdateRemoteClipboard(clipRequest);
    require(!cc.m_clipboardLocalRetry, "timer creation failure drops pending work safely");
    cc.WatchClipboard();
    require(listenerCalls == 1 && legacyCalls == 0 && cc.m_hwndNextViewer == (HWND)INVALID_HANDLE_VALUE, "format listener avoids viewer chain");
    cc.ProcessLocalClipboardChange();
    require(chainMessages == 0, "listener notification is not forwarded into legacy chain");
    listenerOK = false; cc.WatchClipboard();
    require(legacyCalls == 1 && cc.m_hwndNextViewer == reinterpret_cast<HWND>(3), "listener registration failure falls back to legacy chain");
    cc.ProcessLocalClipboardChange();
    require(chainMessages == 1, "legacy fallback still forwards notifications");
    std::printf("%d clipboard retry checks passed\n", checks);
}
'''


def main():
    cpp = (ROOT / "vncviewer/ClientConnectionClipboard.cpp").read_text(encoding="utf-8-sig")
    header = (ROOT / "vncviewer/ClientConnection.h").read_text(encoding="utf-8-sig")
    connection = (ROOT / "vncviewer/ClientConnection.cpp").read_text(encoding="utf-8-sig")
    reader = function(connection, "void ClientConnection::ReadServerCutText()")
    assert "PostMessage(m_hwndcn, WM_RETRYCLIPBOARD" in reader, "remote retries must be marshalled to the window thread"
    assert "ScheduleClipboardRetry();" not in reader, "reader thread must not arm window timers"
    fields = header[header.index("static constexpr UINT_PTR ClipboardRetryTimer"):header.index("void ScheduleClipboardRetry();")]
    functions = [function(cpp, signature) for signature in (
        "void ClientConnection::ProcessLocalClipboardChange()",
        "void ClientConnection::UpdateRemoteClipboard(",
        "void ClientConnection::ScheduleClipboardRetry()",
        "void ClientConnection::CancelClipboardRetry()",
        "void ClientConnection::RetryClipboard()",
    )]
    assert "case WM_CLIPBOARDUPDATE:" in connection, "format-listener notifications must reach the clipboard handler"
    functions.append(function(connection, "void ClientConnection::WatchClipboard()"))
    common = (ROOT / "common/Clipboard.cpp").read_text(encoding="utf-8-sig")
    functions.insert(0, function(common, "bool ClipboardData::Restore("))
    project = '''<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
<ItemGroup Label="ProjectConfigurations"><ProjectConfiguration Include="Debug|x64"><Configuration>Debug</Configuration><Platform>x64</Platform></ProjectConfiguration></ItemGroup>
<PropertyGroup Label="Globals"><WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion></PropertyGroup>
<Import Project="$(VCTargetsPath)\\Microsoft.Cpp.Default.props" />
<PropertyGroup Label="Configuration"><ConfigurationType>Application</ConfigurationType><PlatformToolset>v143</PlatformToolset><CharacterSet>Unicode</CharacterSet><UseDebugLibraries>true</UseDebugLibraries></PropertyGroup>
<Import Project="$(VCTargetsPath)\\Microsoft.Cpp.props" />
<PropertyGroup><VcpkgEnabled>false</VcpkgEnabled><OutDir>$(ProjectDir)out\\</OutDir><IntDir>$(ProjectDir)obj\\</IntDir></PropertyGroup>
<ItemDefinitionGroup><ClCompile><LanguageStandard>stdcpp17</LanguageStandard><ExceptionHandling>Sync</ExceptionHandling><PreprocessorDefinitions>UNICODE;_UNICODE;_CRT_SECURE_NO_WARNINGS</PreprocessorDefinitions><Optimization>Disabled</Optimization><DebugInformationFormat>ProgramDatabase</DebugInformationFormat></ClCompile><Link><AdditionalDependencies>user32.lib;%(AdditionalDependencies)</AdditionalDependencies><GenerateDebugInformation>true</GenerateDebugInformation></Link></ItemDefinitionGroup>
<ItemGroup><ClCompile Include="retry.cpp" /></ItemGroup>
<Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" /></Project>'''
    with tempfile.TemporaryDirectory(prefix="uvnc-clipboard-retry-") as directory:
        folder = pathlib.Path(directory)
        (folder / "retry.cpp").write_text(HARNESS.replace("FIELDS", fields).replace("FUNCTIONS", "\n\n".join(functions)), encoding="utf-8")
        (folder / "retry.vcxproj").write_text(project, encoding="utf-8")
        subprocess.run([str(MSBUILD), str(folder / "retry.vcxproj"), "-p:Configuration=Debug", "-p:Platform=x64", "-verbosity:minimal", "-nologo"], check=True)
        subprocess.run([str(folder / "out/retry.exe")], check=True)


if __name__ == "__main__":
    main()
