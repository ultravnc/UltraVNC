# SPDX-License-Identifier: GPL-3.0-or-later
"""Run with Python 3 from an x64 MSVC developer prompt with the Windows SDK."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
viewer = root / 'vncviewer'
english = viewer / 'res'
chinese = root / 'translations/vncviewer/ChineseTW'


def strings(folder):
    rc = (folder / 'vncviewer.rc').read_text(encoding='utf-8-sig')
    return dict(re.findall(r'^    (\w+)\s+"([^"]*)"', rc, re.M))


en, zh = strings(english), strings(chinese)
keys = set()
for file in ('ClientConnection.cpp', 'FileTransfer.cpp'):
    source = (viewer / file).read_text(encoding='utf-8-sig')
    keys.update(re.findall(r'ViewerText\((IDS_\w+)\)', source))
keys.update(['IDS_VIEWER_VM_OFF', 'IDS_VIEWER_VM_REBOOT', 'IDS_VIEWER_VM_RESET'])
keys.update(['IDR_TRAY', 'IDC_OPTIONBUTTON', 'IDS_STRING50295', 'IDS_N7'])
keys.update('IDS_H' + str(n) for n in (1, 2, 3, 5, 6, 7, 8, 9, 37, 38, 40, 41, 42, 43, 44, 45, 46, 52, 56, 58))

# Build actual resources and compare each loaded value, including escaped
# newlines. A second DLL deliberately lacks every prompt to exercise fallback.
checks = []
for key in sorted(keys):
    assert en[key] and zh[key] and en[key] != zh[key], key
    assert re.findall(r'%.', en[key]) == re.findall(r'%.', zh[key]), key
    checks.append(f'    check({key}, L"{en[key]}", L"{zh[key]}");')

program = r"""
#include "ViewerText.h"
#include "res/resource.h"
#include <cassert>

HINSTANCE m_hInstResDLL;
HMODULE translated, legacy;

void check(UINT id, LPCWSTR english, LPCWSTR chinese)
{
    m_hInstResDLL = translated;
    assert(ViewerText(id) == chinese);
    m_hInstResDLL = legacy;
    assert(ViewerText(id) == english);
}

int main()
{
    translated = LoadLibraryExW(L".\\zh.dll", nullptr, LOAD_LIBRARY_AS_DATAFILE);
    legacy = LoadLibraryExW(L".\\legacy.dll", nullptr, LOAD_LIBRARY_AS_DATAFILE);
    assert(translated && legacy);
    CHECKS
    FreeLibrary(legacy);
    FreeLibrary(translated);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    # These RC files use only SDK definitions. Do not require MFC for this test.
    (work / 'afxres.h').write_text('#include <winres.h>\n#ifndef IDC_STATIC\n#define IDC_STATIC (-1)\n#endif\n')
    (work / 'legacy.rc').write_text('STRINGTABLE\nBEGIN\n    42 "Legacy"\nEND\n')
    (work / 'test.cpp').write_text(program.replace('    CHECKS', '\n'.join(checks)), encoding='utf-8')
    for folder, name in [(english, 'en'), (chinese, 'zh'), (work, 'legacy')]:
        rc = 'legacy.rc' if folder == work else 'vncviewer.rc'
        res = work / (name + '.res')
        subprocess.run(['rc', '/nologo', '/i', english, '/i', work, '/fo', res, rc], cwd=folder, check=True)
        if name != 'en':
            subprocess.run(['link', '/nologo', '/dll', '/noentry', '/machine:x64',
                            '/out:' + name + '.dll', res], cwd=work, check=True)
    subprocess.run(['cl', '/nologo', '/std:c++17', '/EHsc', '/utf-8', '/I', viewer,
                    'test.cpp', 'en.res', 'user32.lib'], cwd=work, check=True)
    subprocess.run([work / 'test.exe'], cwd=work, check=True)
print(f'Loaded {len(keys)} zh-TW strings and verified English fallback.')
