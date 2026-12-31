// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include <iostream>

#include "Application.h"

#if defined Q_OS_WIN32
#include "console/WindowsConsole.h"

#include <windows.h>
#include <string>

namespace {
// Older builds were called freesmlauncher.exe. Updating from one of those leaves a copy of the new program under
// the old name (so the old updater can restart it). That copy hands over to brthrhd.exe straight away, and
// brthrhd.exe removes the old files once they are no longer running.
std::wstring exeDir(std::wstring& exeName)
{
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, DWORD(std::size(buf)));
    std::wstring path(buf, n);
    auto slash = path.find_last_of(L"\\/");
    exeName = path.substr(slash + 1);
    return path.substr(0, slash + 1);
}

bool handOverFromOldName()
{
    std::wstring name;
    const std::wstring dir = exeDir(name);
    if (_wcsicmp(name.c_str(), L"freesmlauncher.exe") != 0)
        return false;
    const std::wstring target = dir + L"brthrhd.exe";
    if (GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES)
        return false;
    // keep the original arguments (everything after the program name)
    std::wstring cmd = GetCommandLineW();
    std::wstring rest;
    if (!cmd.empty() && cmd[0] == L'"') {
        auto end = cmd.find(L'"', 1);
        rest = end == std::wstring::npos ? L"" : cmd.substr(end + 1);
    } else {
        auto sp = cmd.find(L' ');
        rest = sp == std::wstring::npos ? L"" : cmd.substr(sp);
    }
    std::wstring line = L"\"" + target + L"\"" + rest;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(target.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

void removeOldNames()
{
    std::wstring name;
    const std::wstring dir = exeDir(name);
    for (const wchar_t* old : { L"freesmlauncher.exe", L"freesmlauncher_filelink.exe", L"freesmlauncher_updater.exe" }) {
        const std::wstring f = dir + old;
        // the hand-over copy may still be closing: try for a couple of seconds
        for (int i = 0; i < 20 && GetFileAttributesW(f.c_str()) != INVALID_FILE_ATTRIBUTES; ++i) {
            if (DeleteFileW(f.c_str()))
                break;
            Sleep(100);
        }
    }
}
}  // namespace
#endif

int main(int argc, char* argv[])
{
#if defined Q_OS_WIN32
    // used on Windows to attach the standard IO streams
    console::WindowsConsoleGuard _consoleGuard;
    if (handOverFromOldName())
        return 0;
    removeOldNames();
#endif

    // initialize Qt
    Application app(argc, argv);
    switch (app.status()) {
        case Application::StartingUp:
        case Application::Initialized: {
            Q_INIT_RESOURCE(multimc);
            Q_INIT_RESOURCE(backgrounds);
            Q_INIT_RESOURCE(brthrhd_art);
            Q_INIT_RESOURCE(cosmetics);
            Q_INIT_RESOURCE(vconfig);
            Q_INIT_RESOURCE(emotes);
            Q_INIT_RESOURCE(documents);
            Q_INIT_RESOURCE(brthrhd);

            Q_INIT_RESOURCE(pe_dark);
            Q_INIT_RESOURCE(pe_light);
            Q_INIT_RESOURCE(pe_blue);
            Q_INIT_RESOURCE(pe_colored);
            Q_INIT_RESOURCE(breeze_dark);
            Q_INIT_RESOURCE(breeze_light);
            Q_INIT_RESOURCE(OSX);
            Q_INIT_RESOURCE(iOS);
            Q_INIT_RESOURCE(fluent);
            Q_INIT_RESOURCE(fluent_dark);
            Q_INIT_RESOURCE(flat);
            Q_INIT_RESOURCE(flat_white);

            Q_INIT_RESOURCE(shaders);
            return app.exec();
        }
        case Application::Failed:
            return 1;
        case Application::Succeeded:
            return 0;
        default:
            return -1;
    }
}
