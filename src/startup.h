#pragma once

#include <windows.h>

#include <string>

namespace clicktab {

std::wstring GetCurrentExePath();
bool IsProcessElevated();
bool RelaunchElevated(HWND parent, const std::wstring& args = L"--wait-mutex");
bool RelaunchNormal(const std::wstring& args = L"--wait-mutex");

bool SyncStartupRegistration(bool start_with_windows, bool run_as_admin);

} // namespace clicktab
