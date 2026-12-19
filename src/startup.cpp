#include "startup.h"

#include <shellapi.h>

#include <sstream>

namespace clicktab {

namespace {

constexpr const wchar_t* kRunKeyPath = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kRunValueName = L"ClickTab";
constexpr const wchar_t* kTaskName = L"ClickTab";

std::wstring EscapeXml(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t ch : s) {
        switch (ch) {
        case L'&': out += L"&amp;"; break;
        case L'<': out += L"&lt;"; break;
        case L'>': out += L"&gt;"; break;
        case L'"': out += L"&quot;"; break;
        case L'\'': out += L"&apos;"; break;
        default: out.push_back(ch); break;
        }
    }
    return out;
}

bool RunHiddenProcess(std::wstring cmd_line, DWORD* out_exit_code) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd_line.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }

    WaitForSingleObject(pi.hProcess, 10000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (out_exit_code) {
        *out_exit_code = code;
    }
    return true;
}

bool SetRegistryRun(bool enable, const std::wstring& exe_path) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return !enable;
    }

    bool ok = false;
    if (enable) {
        const std::wstring value = L"\"" + exe_path + L"\" --minimized";
        const DWORD bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
        ok = RegSetValueExW(key, kRunValueName, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(value.c_str()), bytes) == ERROR_SUCCESS;
    } else {
        const LONG rc = RegDeleteValueW(key, kRunValueName);
        ok = (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
    }

    RegCloseKey(key);
    return ok;
}

bool DeleteScheduledTask() {
    DWORD code = 0;
    const std::wstring cmd = std::wstring(L"schtasks.exe /Delete /TN \"") + kTaskName + L"\" /F";
    if (!RunHiddenProcess(cmd, &code)) {
        return false;
    }
    // schtasks returns 0 on delete, 1 if task didn't exist.
    return code == 0 || code == 1;
}

bool CreateElevatedScheduledTask(const std::wstring& exe_path) {
    wchar_t temp_dir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, temp_dir) == 0) {
        return false;
    }
    const std::wstring xml_path = std::wstring(temp_dir) + L"ClickTab_task.xml";

    std::wstring user_id;
    wchar_t user_buf[256]{};
    DWORD user_len = static_cast<DWORD>(std::size(user_buf));
    if (GetUserNameW(user_buf, &user_len)) {
        wchar_t domain_buf[256]{};
        DWORD domain_len = static_cast<DWORD>(std::size(domain_buf));
        if (GetEnvironmentVariableW(L"USERDOMAIN", domain_buf, domain_len) > 0) {
            user_id = std::wstring(domain_buf) + L"\\" + user_buf;
        } else {
            user_id = user_buf;
        }
    }

    const size_t slash = exe_path.find_last_of(L"\\/");
    const std::wstring work_dir = (slash == std::wstring::npos) ? L"" : exe_path.substr(0, slash);

    std::wostringstream xml;
    xml << L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
        << L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n"
        << L"  <Triggers>\r\n"
        << L"    <LogonTrigger>\r\n"
        << L"      <Enabled>true</Enabled>\r\n";
    if (!user_id.empty()) {
        xml << L"      <UserId>" << EscapeXml(user_id) << L"</UserId>\r\n";
    }
    xml << L"    </LogonTrigger>\r\n"
        << L"  </Triggers>\r\n"
        << L"  <Principals>\r\n"
        << L"    <Principal id=\"Author\">\r\n"
        << L"      <LogonType>InteractiveToken</LogonType>\r\n"
        << L"      <RunLevel>HighestAvailable</RunLevel>\r\n"
        << L"    </Principal>\r\n"
        << L"  </Principals>\r\n"
        << L"  <Settings>\r\n"
        << L"    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>\r\n"
        << L"    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>\r\n"
        << L"    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>\r\n"
        << L"    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>\r\n"
        << L"    <Priority>5</Priority>\r\n"
        << L"  </Settings>\r\n"
        << L"  <Actions Context=\"Author\">\r\n"
        << L"    <Exec>\r\n"
        << L"      <Command>" << EscapeXml(exe_path) << L"</Command>\r\n"
        << L"      <Arguments>--minimized</Arguments>\r\n";
    if (!work_dir.empty()) {
        xml << L"      <WorkingDirectory>" << EscapeXml(work_dir) << L"</WorkingDirectory>\r\n";
    }
    xml << L"    </Exec>\r\n"
        << L"  </Actions>\r\n"
        << L"</Task>\r\n";

    const std::wstring xml_str = xml.str();
    HANDLE hFile = CreateFileW(xml_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    const unsigned char bom[2] = { 0xFF, 0xFE };
    DWORD written = 0;
    BOOL ok = WriteFile(hFile, bom, sizeof(bom), &written, nullptr);
    if (ok) {
        ok = WriteFile(hFile, xml_str.data(), static_cast<DWORD>(xml_str.size() * sizeof(wchar_t)), &written, nullptr);
    }
    CloseHandle(hFile);
    if (!ok) {
        DeleteFileW(xml_path.c_str());
        return false;
    }

    DWORD code = 1;
    const std::wstring cmd = std::wstring(L"schtasks.exe /Create /TN \"") + kTaskName + L"\" /XML \"" + xml_path + L"\" /F";
    const bool ran = RunHiddenProcess(cmd, &code);
    DeleteFileW(xml_path.c_str());
    return ran && code == 0;
}

} // namespace

std::wstring GetCurrentExePath() {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return {};
        if (len < buf.size() - 1) {
            buf.resize(len);
            return buf;
        }
        buf.resize(buf.size() * 2);
    }
}

bool IsProcessElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }
    TOKEN_ELEVATION elev{};
    DWORD ret_len = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elev, sizeof(elev), &ret_len);
    CloseHandle(token);
    return ok && elev.TokenIsElevated != 0;
}

bool RelaunchElevated(HWND parent, const std::wstring& args) {
    const std::wstring exe = GetCurrentExePath();
    if (exe.empty()) return false;
    const HINSTANCE res = ShellExecuteW(parent, L"runas", exe.c_str(), args.c_str(), nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(res) > 32;
}

bool RelaunchNormal(const std::wstring& args) {
    const std::wstring exe = GetCurrentExePath();
    if (exe.empty()) return false;
    std::wstring cmd = L"\"" + exe + L"\"";
    if (!args.empty()) {
        cmd += L" " + args;
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool SyncStartupRegistration(bool start_with_windows, bool run_as_admin) {
    const std::wstring exe = GetCurrentExePath();
    if (exe.empty()) return false;

    if (!start_with_windows) {
        const bool reg_ok = SetRegistryRun(false, exe);
        const bool task_ok = DeleteScheduledTask();
        return reg_ok && task_ok;
    }

    if (run_as_admin) {
        SetRegistryRun(false, exe);
        if (!IsProcessElevated()) {
            return false;
        }
        return CreateElevatedScheduledTask(exe);
    }

    DeleteScheduledTask();
    return SetRegistryRun(true, exe);
}

} // namespace clicktab
