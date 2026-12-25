import argparse
import pathlib
import re
import subprocess
import tempfile
from xml.sax.saxutils import escape

from native_regression import MSBUILD, ROOT, function


HARNESS = r'''
#include "vncviewer/PrintJob.h"
#include <xpsprint.h>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <vector>

int checks = 0;
void require(bool ok, const char* label) {
    ++checks;
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", label);
        std::exit(1);
    }
}

class MockStream : public IXpsPrintJobStream {
public:
    ULONG limit = 7;
    HRESULT result = S_OK;
    std::vector<BYTE> received;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** out) override {
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE Read(void*, ULONG, ULONG*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Close() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Write(const void* data, ULONG bytes, ULONG* written) override {
        *written = 0;
        if (FAILED(result))
            return result;
        *written = bytes < limit ? bytes : limit;
        const auto* first = static_cast<const BYTE*>(data);
        received.insert(received.end(), first, first + *written);
        return result;
    }
};

int main() {
    WCHAR name[MAX_PATH];
    struct NameCase { const char* remote; const WCHAR* expected; };
    for (const auto& test : {
        NameCase{"report.xps", L"report.xps"},
        NameCase{R"(C:\spool\invoice.xps,12/25/2026 10:00)", L"invoice.xps"},
        NameCase{"JOB.XPS", L"JOB.XPS"},
        NameCase{"my doc (1).xps", L"my doc (1).xps"},
        NameCase{"notes, revised.xps", L"notes, revised.xps"},
        NameCase{"report-\xc3\xa9.xps", L"report-\u00e9.xps"},
    }) {
        require(ValidatePrintJobNameW(test.remote, name, _countof(name)), test.remote);
        require(wcscmp(name, test.expected) == 0, "expected XPS basename");
    }
    for (const char* bad : {"evil.oxps", "evil.exe", R"(..\escape.xps)", "a/b.xps",
        "CON.xps", ".xps", "", "a:b.xps", "trailing..xps", R"(C:\spool\..\other.xps)",
        "LPT1.xps", "COM1.extra.xps", "invalid-\xc3.xps", "report.xps,not a timestamp"}) {
        require(!ValidatePrintJobNameW(bad, name, _countof(name)), bad);
    }
    require(!ValidatePrintJobNameW("report.xps", name, 4), "short basename destination");
    std::puts("XPS names: accepted valid basenames and rejected invalid names");

    WCHAR part[] = LR"(C:\Users\ann.part\AppData\Local\Temp\UltraVNCPrint\a.part.xps.part)";
    require(StripPartSuffixW(part), "remove ending .part");
    require(wcscmp(part, LR"(C:\Users\ann.part\AppData\Local\Temp\UltraVNCPrint\a.part.xps)") == 0,
        "retain earlier .part components");
    WCHAR complete[] = LR"(C:\Users\ann.part\AppData\Local\Temp\UltraVNCPrint\job.xps)";
    require(!StripPartSuffixW(complete), "leave final XPS intact");
    require(wcscmp(complete, LR"(C:\Users\ann.part\AppData\Local\Temp\UltraVNCPrint\job.xps)") == 0,
        "non-.part path unchanged");
    WCHAR upper[] = L"job.xps.PART";
    require(StripPartSuffixW(upper) && wcscmp(upper, L"job.xps") == 0, "case-insensitive ending");
    std::puts("Part suffix: only the final .part was removed");

    for (auto size : {0ULL, 0xFFFFFFFFULL, kMaxPrintJobBytes + 1, 0xFFFFFFFFFFFFFFFFULL})
        require(!IsValidPrintJobSize(size), "out-of-range job size rejected");
    for (auto size : {1ULL, 65536ULL, kMaxPrintJobBytes})
        require(IsValidPrintJobSize(size), "in-range job size accepted");
    std::puts("Job size: 1 byte through 100 MiB accepted");

    std::vector<BYTE> payload(100 * 1024);
    for (size_t n = 0; n < payload.size(); ++n)
        payload[n] = static_cast<BYTE>(n ^ (n >> 8));
    const DWORD len = static_cast<DWORD>(payload.size());
    MockStream partial, stalled, failed;
    require(WriteAllToXpsStream(&partial, payload.data(), len) == S_OK, "partial writes eventually succeed");
    require(partial.received == payload, "100 KiB payload preserved byte for byte");
    stalled.limit = 0;
    require(FAILED(WriteAllToXpsStream(&stalled, payload.data(), len)), "zero-byte write rejected");
    failed.result = E_FAIL;
    require(WriteAllToXpsStream(&failed, payload.data(), len) == E_FAIL, "E_FAIL propagated");
    failed.result = E_ACCESSDENIED;
    require(WriteAllToXpsStream(&failed, payload.data(), len) == E_ACCESSDENIED, "original HRESULT propagated");
    std::puts("XPS stream: 7-byte writes, zero progress, and errors handled correctly");
    std::printf("%d native printer checks passed\n", checks);
}
'''


def check_printer_source():
    protocol = (ROOT / "rfb/rfbproto.h").read_text(encoding="utf-8-sig")
    viewer = (ROOT / "vncviewer/ClientConnection.cpp").read_text(encoding="utf-8-sig")
    server = (ROOT / "winvnc/winvnc/vncclient.cpp").read_text(encoding="utf-8-sig")
    transfer = (ROOT / "vncviewer/FileTransfer.cpp").read_text(encoding="utf-8-sig")
    assert re.search(r"(?m)^#define\s+rfbEncodingRemotePrint\s+0xFFFF8009\b", protocol), "missing Print encoding"
    encodings = function(viewer, "void ClientConnection::SetFormatAndEncodings()")
    assert "Swap32IfLE(rfbEncodingRemotePrint)" in encodings, "viewer does not advertise printing"
    offer = function(server, "bool vncClient::StartPrintJobSend(")
    assert "!m_supportsRemotePrint" in offer, "server offers print jobs without capability"
    assert "delete[] m_lpCSBuffer;" in offer and "m_lpCSBuffer = NULL;" in offer, "stale delta state"
    watcher = function(server, "DWORD WINAPI vncClient::PrintJobWatcherProc(")
    assert "SHCreateDirectoryExW(" in watcher, "drop folder must create parents"
    assert "WaitForSingleObject(m_client->m_hPrintJobThread, INFINITE)" in server, "watcher not joined"
    receive = function(transfer, "bool FileTransfer::ReceivePrintJob(")
    assert "if (m_fFileDownloadRunning || m_fFileUploadRunning || m_fDirectoryReceptionRunning" in receive, (
        "print reception does not guard active transfers"
    )
    finish = function(transfer, "bool FileTransfer::FinishPrintJobReception()")
    assert "StripPartSuffixW(" in finish and not re.search(r'wcsstr\([^)]*L"\.part"', transfer), (
        "print part suffix must only be stripped at the end"
    )
    print("Source checks: capability negotiation, delta reset, drop folder, watcher join, "
          "transfer guard, and suffix handling passed", flush=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--msbuild", type=pathlib.Path, default=MSBUILD)
    args = parser.parse_args()
    check_printer_source()
    project = r'''<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
<ItemGroup Label="ProjectConfigurations"><ProjectConfiguration Include="Debug|x64"><Configuration>Debug</Configuration><Platform>x64</Platform></ProjectConfiguration></ItemGroup>
<PropertyGroup Label="Globals"><WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion></PropertyGroup>
<Import Project="$(VCTargetsPath)\Microsoft.Cpp.Default.props" />
<PropertyGroup Label="Configuration"><ConfigurationType>Application</ConfigurationType><PlatformToolset>v143</PlatformToolset><CharacterSet>Unicode</CharacterSet><UseDebugLibraries>true</UseDebugLibraries></PropertyGroup>
<Import Project="$(VCTargetsPath)\Microsoft.Cpp.props" />
<PropertyGroup><VcpkgEnabled>false</VcpkgEnabled><OutDir>$(ProjectDir)out\</OutDir><IntDir>$(ProjectDir)obj\</IntDir><PrinterRoot>PRINTER_ROOT</PrinterRoot></PropertyGroup>
<ItemDefinitionGroup><ClCompile><LanguageStandard>stdcpp17</LanguageStandard><ExceptionHandling>Sync</ExceptionHandling><PreprocessorDefinitions>_X64;_VIEWER;UNICODE;_UNICODE;_CRT_SECURE_NO_WARNINGS</PreprocessorDefinitions><AdditionalIncludeDirectories>$(PrinterRoot);%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories><Optimization>Disabled</Optimization><DebugInformationFormat>ProgramDatabase</DebugInformationFormat></ClCompile><Link><AdditionalDependencies>comctl32.lib;%(AdditionalDependencies)</AdditionalDependencies><GenerateDebugInformation>true</GenerateDebugInformation></Link></ItemDefinitionGroup>
<ItemGroup><ClCompile Include="printer.cpp" /><ClCompile Include="$(PrinterRoot)\vncviewer\PrintJob.cpp" /><ClCompile Include="$(PrinterRoot)\common\win32_helpers.cpp" /></ItemGroup>
<Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" /></Project>'''
    with tempfile.TemporaryDirectory(prefix="uvnc-printer-") as directory:
        folder = pathlib.Path(directory)
        (folder / "printer.cpp").write_text(HARNESS, encoding="utf-8")
        (folder / "printer.vcxproj").write_text(project.replace("PRINTER_ROOT", escape(str(ROOT))), encoding="utf-8")
        subprocess.run([str(args.msbuild), str(folder / "printer.vcxproj"), "-p:Configuration=Debug",
                        "-p:Platform=x64", "-verbosity:minimal", "-nologo"], check=True)
        subprocess.run([str(folder / "out/printer.exe")], check=True)


if __name__ == "__main__":
    main()
