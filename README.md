# ClickTab

Ultra-lightweight native Windows utility (C++ / Win32 API) that maps **Hold Left-Click + Right-Click** to **Alt-Tab**, with mouse wheel window navigation, per-app `.exe` exclusions, optional UAC-free Admin startup, and SHA-256 verified GitHub Releases auto-update.

**[한국어 설명 보기 ↓](#한국어)**

---

## English

### Features
- **Instant, zero-latency gesture** (modeled after `alttabxp.exe` / `~LButton & RButton::AltTab`):
  - Left-Click always passes through with zero delay or drag threshold.
  - Hold **Left-Click** + **Right-Click**: opens the Windows `Alt+Tab` switcher (and swallows the right-click so no context menu appears).
  - Press **Right-Click** again while holding Left-Click: move to the next window.
  - **Mouse Wheel Up / Down** while the switcher is open: move to the previous (`Shift+Tab`) or next (`Tab`) window.
  - Release **Left-Click**: confirm and switch to the selected window.
  - Press **Esc** (or pause/exit): safely cancels and releases `Alt` so keys never get stuck.
- **Windows Game Auto-Detection + Manual Exclusion List (`.exe`)**:
  - Automatically pauses in Windows-recognized games (enabled by default, toggleable in Settings) using two official Windows signals: the **Game Mode / Game Bar registry** (`HKCU\System\GameConfigStore\Children`) for windowed & borderless games, and `SHQueryUserNotificationState` (`QUNS_RUNNING_D3D_FULL_SCREEN`) for Direct3D exclusive fullscreen games — without false positives on YouTube or browser fullscreen.
  - Also supports a manual `.exe` exclusion list for games Windows has not categorized yet.
  - Checks both the foreground window and the window under the cursor with fast handle caching and an `NtQuerySystemInformation` fallback for protected/anti-cheat processes.
  - Add apps from a live **Running Apps** picker (with icons & window titles) or via **Browse .exe...**, and remove with one click or `Delete`.
- **Ultra-Lightweight & Portable**:
  - Pure native C++20 Win32 API with **zero external runtime dependencies**.
  - Single portable `ClickTab.exe`. Settings persist in `%APPDATA%\ClickTab\config.ini`.
- **System Tray, Startup & Admin Mode**:
  - Lives quietly in the system tray with active/paused icons and quick toggle.
  - Defaults to standard user privileges (`asInvoker`, no UAC prompt).
  - Optional **Admin mode** for interacting with elevated windows; when combined with **Start with Windows**, registers a Task Scheduler logon task so it launches elevated without a UAC prompt.
- **Bilingual UI**: Automatically follows Windows language (**English / 한국어**), switchable anytime in Settings.
- **Auto-Update with SHA-256 Verification**:
  - Background check on startup + manual **Check Updates** button via WinHTTP TLS 1.2+.
  - Downloads `ClickTab.exe` and `SHA256SUMS.txt` from [GitHub Releases](https://github.com/june58-mine/ClickTab/releases), verifies PE header & SHA-256 hash, replaces the executable in place with rollback safety, and restarts cleanly.

### Download & Usage
1. Download the latest `ClickTab.exe` from the [Releases](https://github.com/june58-mine/ClickTab/releases/latest) page.
2. Run `ClickTab.exe` anywhere — no installer required.
3. Click the tray icon to open Settings, add excluded apps (e.g., games), or configure startup/update options.

### Build from Source

```powershell
# Configure & build (MSVC or MinGW-w64)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release

# Run unit tests
ctest --test-dir build -C Release --output-on-failure
```

### Verification
Every GitHub Release includes `SHA256SUMS.txt` generated automatically by GitHub Actions:

```powershell
Get-FileHash .\ClickTab.exe -Algorithm SHA256
```

---

## 한국어

**ClickTab**은 **마우스 좌클릭 유지 + 우클릭**을 Windows **Alt-Tab**으로 매핑하는 초경량 네이티브 C++ (Win32 API) 유틸리티입니다.

### 주요 기능
- **지연 없는 직관적 제스처** (`alttabxp.exe` / `~LButton & RButton::AltTab` 동작 기반):
  - 좌클릭은 지연이나 드래그 거리 제한 없이 즉시 통과합니다.
  - **좌클릭 유지 + 우클릭**: 컨텍스트 메뉴를 띄우지 않고 Windows `Alt+Tab` 전환기를 엽니다.
  - 좌클릭을 유지한 채 **우클릭 추가 입력**: 다음 창으로 이동합니다.
  - 전환기가 열린 상태에서 **마우스 휠 위/아래**: 이전 창(`Shift+Tab`) / 다음 창(`Tab`)으로 이동합니다.
  - **좌클릭 해제**: 선택한 창으로 전환을 확정합니다.
  - **Esc** 키 또는 일시정지/종료 시 `Alt` 키를 안전하게 해제해 키 고정 현상을 방지합니다.
- **Windows 게임 자동 감지 + 수동 예외 앱 관리 (`.exe`)**:
  - **Windows가 게임으로 인식한 앱에서 자동 비활성화**(기본 켜짐, 설정에서 토글 가능): `HKCU\System\GameConfigStore\Children`(창 모드/테두리 없는 전체화면 게임)와 `SHQueryUserNotificationState`의 `QUNS_RUNNING_D3D_FULL_SCREEN`(Direct3D 독점 전체화면 게임) 두 가지 신호를 조합해 유튜브·브라우저 F11 오탐 없이 게임만 판별합니다.
  - Windows가 아직 게임으로 분류하지 않은 앱을 위한 수동 `.exe` 예외 목록도 함께 지원합니다.
  - 활성 창과 커서 아래 창의 `.exe`를 캐싱으로 빠르게 판별하며, 안티치트 등으로 `OpenProcess`가 차단된 프로세스도 `NtQuerySystemInformation` 폴백으로 확인합니다.
  - **실행 중인 앱 추가...** (아이콘/창 제목 표시) 및 **파일 찾아보기...** 지원, 목록 선택 후 제거 버튼 또는 `Delete` 키로 즉시 취소 가능.
- **초경량 포터블 단일 파일**:
  - 외부 런타임 의존성이 전혀 없는 순수 Win32 C++ 단일 `ClickTab.exe`.
  - 설정은 `%APPDATA%\ClickTab\config.ini`에 저장되어 실행파일 위치가 바뀌어도 유지됩니다.
- **트레이 상주 · 자동 실행 · 관리자 권한 모드**:
  - 시스템 트레이 아이콘으로 활성/일시정지 상태를 바로 확인하고 전환할 수 있습니다.
  - 기본값은 일반 권한(`asInvoker`, UAC 창 없음)입니다.
  - 필요 시 설정에서 **관리자 권한 모드**를 켤 수 있으며, **Windows 시작 시 자동 실행**과 함께 사용하면 작업 스케줄러를 통해 부팅 시 UAC 팝업 없이 실행됩니다.
- **한국어 / 영어 자동 지원**: Windows 시스템 언어에 따라 자동 전환되며 설정에서 직접 바꿀 수 있습니다.
- **자동 업데이트 (SHA-256 검증)**:
  - 시작 시 백그라운드 확인 + 수동 **업데이트 확인** 버튼 지원 (`WinHTTP` TLS 1.2+).
  - [GitHub Releases](https://github.com/june58-mine/ClickTab/releases)에서 `ClickTab.exe`와 `SHA256SUMS.txt`를 받아 해시 검증 후 제자리 교체·재시작합니다 (실패 시 자동 롤백).

### 설치 및 실행
1. [Releases](https://github.com/june58-mine/ClickTab/releases/latest)에서 최신 `ClickTab.exe`를 내려받습니다.
2. 별도 설치 없이 바로 실행하면 시스템 트레이에 등록됩니다.
3. 트레이 아이콘을 클릭해 예외 앱, 자동 실행, 관리자 권한 모드, 업데이트를 설정할 수 있습니다.

### 라이선스
[MIT License](LICENSE)
