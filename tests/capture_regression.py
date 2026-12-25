import argparse
import pathlib
import re
import subprocess
import tempfile
from xml.sax.saxutils import escape

from native_regression import MSBUILD, ROOT, function


HARNESS = r'''
#include "vncviewer/SessionRecorder.h"
#include "avilog/avilog/AVIGenerator.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

int checks = 0;
void require(bool ok, const char* label) {
    ++checks;
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", label);
        std::exit(1);
    }
}

void requireRecording(bool ok, const char* label, const SessionRecorder& recorder) {
    if (!ok)
        std::fprintf(stderr, "Recorder error: %ls\n", recorder.GetLastError());
    require(ok, label);
}

void recordMp4(const wchar_t* path, int width, int height, int frames) {
    SessionRecorder recorder;
    requireRecording(recorder.Start(path, width, height, 10), "start MP4", recorder);
    require(recorder.WantsTopDown(), "MP4 requests top-down frames");
    require(recorder.GetWidth() == (width & ~1), "MP4 width rounded down to even");
    require(recorder.GetHeight() == (height & ~1), "MP4 height rounded down to even");
    const int w = recorder.GetWidth(), h = recorder.GetHeight();
    std::vector<BYTE> pixels(static_cast<size_t>(w) * h * 4);
    for (int n = 0; n < frames; ++n) {
        BYTE* pixel = pixels.data();
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                *pixel++ = static_cast<BYTE>(x + n * 31);
                *pixel++ = static_cast<BYTE>(y + n * 47);
                *pixel++ = static_cast<BYTE>(x ^ y ^ (n * 63));
                *pixel++ = 255;
            }
        }
        requireRecording(recorder.AddFrame(pixels.data()), "write MP4 frame", recorder);
    }
    require(recorder.GetFrameCount() == frames, "MP4 frame count");
    recorder.Stop();
    require(!recorder.IsRecording(), "MP4 stopped");
    FILE* file = nullptr;
    require(_wfopen_s(&file, path, L"rb") == 0, "MP4 output exists");
    char header[8];
    require(std::fread(header, 1, sizeof(header), file) == sizeof(header) &&
        std::memcmp(header + 4, "ftyp", 4) == 0, "MP4 ftyp header");
    require(std::fseek(file, 0, SEEK_END) == 0, "seek to end of MP4");
    const long bytes = std::ftell(file);
    require(bytes > 1024, "MP4 output exceeds 1024 bytes");
    std::fclose(file);
    std::printf("MP4 %dx%d -> %dx%d: %d frames, %ld bytes\n", width, height, w, h, frames, bytes);
}

class NamedAvi : public CAVIGenerator {
public:
    const char* Name() const { return m_sFile; }
};

int wmain() {
    SessionRecorder invalid;
    require(!invalid.Start(L"invalid.mp4", 0, 480, 10), "zero width rejected");
    require(!invalid.Start(L"invalid.mp4", 1, 480, 10), "one-pixel width rejected");
    require(!invalid.Start(L"invalid.mp4", 640, 1, 10), "one-pixel height rejected");
    require(!invalid.Start(L"invalid.mp4", 640, 480, 0), "zero FPS rejected");
    require(!invalid.Start(L"", 640, 480, 10), "empty path rejected");
    require(!invalid.Start(nullptr, 640, 480, 10), "null path rejected");
    std::puts("Invalid MP4 parameters: all six rejected");

    recordMp4(L"standard.mp4", 640, 480, 5);
    require(CoInitializeEx(nullptr, COINIT_MULTITHREADED) == S_OK, "MP4 releases its COM apartment");
    recordMp4(L"odd.mp4", 641, 481, 3);
    require(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED) == RPC_E_CHANGED_MODE,
        "MP4 leaves caller's COM apartment initialized");
    CoUninitialize();
    recordMp4(L"4k.mp4", 3840, 2160, 3);
    std::puts("COM apartment ownership: passed");

    { CAVIGenerator avi; }
    NamedAvi avi;
    avi.SetFileName(R"(C:\aviation\clip)");
    require(std::strcmp(avi.Name(), R"(C:\aviation\clip.avi)") == 0, "append .avi after an AVI-like directory");
    avi.SetFileName(R"(C:\aviation\clip.AVI)");
    require(std::strcmp(avi.Name(), R"(C:\aviation\clip.AVI)") == 0, "preserve existing uppercase .AVI");
    std::puts("AVI default lifetime and file extension: passed");
    std::printf("%d native capture checks passed\n", checks);
}
'''


def check_capture_source():
    header = (ROOT / "vncviewer/ClientConnection.h").read_text(encoding="utf-8-sig")
    cpp = (ROOT / "vncviewer/ClientConnection.cpp").read_text(encoding="utf-8-sig")
    record = re.search(r"(?m)^\s*#define\s+IDT_RECORD_TIMER\s+(\d+)", header)
    clipboard = re.search(r"\bClipboardRetryTimer\s*=\s*(\d+)", header)
    assert record and clipboard and int(record[1]) != int(clipboard[1]), "recording and clipboard timer collision"
    for api in ("SetTimer", "KillTimer"):
        targets = re.findall(rf"\b{api}\(\s*([^,]+),\s*IDT_RECORD_TIMER\b", cpp)
        assert targets and all(target.strip() in ("m_hwndcn", "_this->m_hwndcn") for target in targets), (
            f"{api} must use the recording window m_hwndcn"
        )
    capture = function(cpp, "void ClientConnection::CaptureRecordFrame()")
    assert re.search(r"\bw\s*!=\s*m_pSessionRecorder->GetWidth\(\)", capture), "missing recording width check"
    assert re.search(r"\bh\s*!=\s*m_pSessionRecorder->GetHeight\(\)", capture), "missing recording height check"
    print("Viewer source checks: timer IDs, timer window, and resize guard passed", flush=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--msbuild", type=pathlib.Path, default=MSBUILD)
    args = parser.parse_args()
    check_capture_source()
    project = r'''<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
<ItemGroup Label="ProjectConfigurations"><ProjectConfiguration Include="Debug|x64"><Configuration>Debug</Configuration><Platform>x64</Platform></ProjectConfiguration></ItemGroup>
<PropertyGroup Label="Globals"><WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion></PropertyGroup>
<Import Project="$(VCTargetsPath)\Microsoft.Cpp.Default.props" />
<PropertyGroup Label="Configuration"><ConfigurationType>Application</ConfigurationType><PlatformToolset>v143</PlatformToolset><CharacterSet>Unicode</CharacterSet><UseDebugLibraries>true</UseDebugLibraries></PropertyGroup>
<Import Project="$(VCTargetsPath)\Microsoft.Cpp.props" />
<PropertyGroup><VcpkgEnabled>false</VcpkgEnabled><OutDir>$(ProjectDir)out\</OutDir><IntDir>$(ProjectDir)obj\</IntDir><CaptureRoot>CAPTURE_ROOT</CaptureRoot></PropertyGroup>
<ItemDefinitionGroup><ClCompile><LanguageStandard>stdcpp17</LanguageStandard><ExceptionHandling>Sync</ExceptionHandling><PreprocessorDefinitions>_X64;UNICODE;_UNICODE;_CRT_SECURE_NO_WARNINGS</PreprocessorDefinitions><AdditionalIncludeDirectories>$(CaptureRoot);%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories><Optimization>Disabled</Optimization><DebugInformationFormat>ProgramDatabase</DebugInformationFormat></ClCompile><Link><GenerateDebugInformation>true</GenerateDebugInformation></Link></ItemDefinitionGroup>
<ItemGroup><ClCompile Include="capture.cpp" /><ClCompile Include="$(CaptureRoot)\vncviewer\SessionRecorder.cpp" /><ClCompile Include="$(CaptureRoot)\avilog\avilog\AVIGenerator.cpp" /></ItemGroup>
<Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" /></Project>'''
    with tempfile.TemporaryDirectory(prefix="uvnc-capture-") as directory:
        folder = pathlib.Path(directory)
        (folder / "capture.cpp").write_text(HARNESS, encoding="utf-8")
        (folder / "capture.vcxproj").write_text(project.replace("CAPTURE_ROOT", escape(str(ROOT))), encoding="utf-8")
        subprocess.run([str(args.msbuild), str(folder / "capture.vcxproj"), "-p:Configuration=Debug",
                        "-p:Platform=x64", "-verbosity:minimal", "-nologo"], check=True)
        subprocess.run([str(folder / "out/capture.exe")], cwd=folder, check=True)


if __name__ == "__main__":
    main()
