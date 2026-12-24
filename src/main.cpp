// Win32 셸: 작업표시줄 위 투명 창, 트레이 메뉴, 저장, 자동 업데이트 연결
// STEAM_BUILD 에서는 Steam이 파일을 업데이트하므로 자체 업데이트 코드와 메뉴가 빠진다.
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "scene.hpp"
#ifndef STEAM_BUILD
#include "updater.hpp"
#endif

namespace {

constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT_PTR T_FRAME = 1, T_MOUSE = 2, T_SAVE = 3;
#ifndef STEAM_BUILD
constexpr UINT WM_UPDATE = WM_APP + 2;
constexpr UINT_PTR T_UPDATE = 4, T_CLEAN = 5;
constexpr UINT UPDATE_PERIOD = 6 * 60 * 60 * 1000;
#endif
enum Cmd : UINT { C_TOGGLE = 100, C_TOP, C_DESKTOP, C_AUTORUN, C_AUTOUPD, C_CHECK, C_MONITOR, C_QUIT, C_INFO, C_CENTER, C_SCALE = 200, C_WORK = 300 };

struct Settings {
    int scale = 0;            // 0 = DPI에 맞춰 자동
    bool desktopOnly = false; // true면 바탕화면이 보일 때만 표시
    bool autoUpdate = true;   // Steam판도 저장 파일의 값은 유지한다
    int monitor = 0;
    double points = 0;
    double anchor = .5;       // 집 위치 (0 왼쪽 ~ 1 오른쪽)
    int workStart = 9;        // 출근 시각 (6~11시), 퇴근은 9시간 뒤
} cfg;

HWND hwnd;
HINSTANCE inst;
Scene* scene;
Canvas frame;
HDC memDc;
HBITMAP dib;
uint32_t* dibBits;
int dibW, dibH, scalePx = 2;
RECT place{};
bool userHidden, shown, interactive, menuOpen;
#ifndef STEAM_BUILD
bool manualCheck;
LONG updating;
#endif
ULONGLONG lastTick;
UINT msgTaskbarCreated;

// ------------------------------------------------------------ 저장
std::wstring saveFile() {
    wchar_t p[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, p))) return L"namuville.ini";
    std::wstring d = std::wstring(p) + L"\\Namuville";
    CreateDirectoryW(d.c_str(), nullptr);
    return d + L"\\save.ini";
}
void load() {
    HANDLE f = CreateFileW(saveFile().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    char buf[4096];
    DWORD n = 0;
    ReadFile(f, buf, sizeof buf - 1, &n, nullptr);
    CloseHandle(f);
    buf[n] = 0;
    std::map<std::string, double> kv;  // 모르는 키는 무시하므로 버전이 바뀌어도 읽을 수 있다
    for (char* line = std::strtok(buf, "\r\n"); line; line = std::strtok(nullptr, "\r\n"))
        if (char* eq = std::strchr(line, '=')) kv[std::string(line, eq)] = std::atof(eq + 1);
    auto rd = [&](const char* k, double d) { auto i = kv.find(k); return i == kv.end() ? d : i->second; };
    cfg.points = std::clamp(rd("points", 0), 0.0, 1e9);
    cfg.scale = std::clamp(int(rd("scale", 0)), 0, 6);
    cfg.desktopOnly = rd("desktop_only", 0) != 0;
    cfg.autoUpdate = rd("auto_update", 1) != 0;
    cfg.monitor = std::max(0, int(rd("monitor", 0)));
    cfg.workStart = std::clamp(int(rd("work_start", 9)), 6, 11);
    cfg.anchor = rd("anchor", .5);
    if (!(cfg.anchor >= 0 && cfg.anchor <= 1)) cfg.anchor = .5;
}
void save() {
    char buf[512];
    int n = std::snprintf(buf, sizeof buf, "points=%.3f\nscale=%d\ndesktop_only=%d\nauto_update=%d\nmonitor=%d\nanchor=%.4f\nwork_start=%d\n",
                          scene->points(), cfg.scale, cfg.desktopOnly, cfg.autoUpdate, cfg.monitor, scene->anchor(), cfg.workStart);
    std::wstring path = saveFile(), tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD w = 0;
    bool ok = WriteFile(f, buf, DWORD(n), &w, nullptr) && w == DWORD(n);
    CloseHandle(f);
    if (ok) MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

// ------------------------------------------------------------ 자동 실행
const wchar_t* RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
bool autorun() { return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"Namuville", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS; }
void setAutorun(bool on) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, KEY_SET_VALUE, &k)) return;
    if (on) {
        wchar_t p[MAX_PATH];
        GetModuleFileNameW(nullptr, p, MAX_PATH);
        std::wstring q = L"\"" + std::wstring(p) + L"\"";
        RegSetValueExW(k, L"Namuville", 0, REG_SZ, reinterpret_cast<const BYTE*>(q.c_str()), DWORD((q.size() + 1) * sizeof(wchar_t)));
    } else RegDeleteValueW(k, L"Namuville");
    RegCloseKey(k);
}

// ------------------------------------------------------------ 배치
std::vector<HMONITOR> monitors() {
    std::vector<HMONITOR> v;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM p) -> BOOL {
        reinterpret_cast<std::vector<HMONITOR>*>(p)->push_back(m); return TRUE; }, LPARAM(&v));
    std::stable_partition(v.begin(), v.end(), [](HMONITOR m) { MONITORINFO i{}; i.cbSize = sizeof i; GetMonitorInfoW(m, &i); return i.dwFlags & MONITORINFOF_PRIMARY; });
    return v;
}
HMONITOR currentMonitor() {
    auto v = monitors();
    if (v.empty()) return MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    return v[cfg.monitor < int(v.size()) ? cfg.monitor : 0];
}
int dpiOf(HMONITOR m) {
    using Fn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static Fn fn = [] { HMODULE l = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return l ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(l, "GetDpiForMonitor"))) : nullptr; }();
    UINT x = 96, y = 96;
    if (fn) fn(m, 0, &x, &y);
    return int(x);
}
void layout() {
    HMONITOR m = currentMonitor();
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(m, &mi)) return;
    scalePx = cfg.scale ? cfg.scale : std::max(1, (dpiOf(m) * 2 + 48) / 96);
    int w = (mi.rcWork.right - mi.rcWork.left) / scalePx * scalePx, h = Scene::H * scalePx;
    if (w <= 0) return;
    RECT r{mi.rcWork.left, mi.rcWork.bottom - h, mi.rcWork.left + w, mi.rcWork.bottom};
    if (EqualRect(&r, &place) && w == dibW && h == dibH) return;
    place = r;
    if (w != dibW || h != dibH) {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP nb = CreateDIBSection(memDc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!nb) return;
        SelectObject(memDc, nb);
        if (dib) DeleteObject(dib);
        dib = nb; dibBits = static_cast<uint32_t*>(bits); dibW = w; dibH = h;
    }
    scene->setWidth(w / scalePx);
}

// ------------------------------------------------------------ 표시 상태
bool isDesktop(HWND w) {
    wchar_t c[64] = L"";
    if (w) GetClassNameW(w, c, 64);
    return !lstrcmpW(c, L"Progman") || !lstrcmpW(c, L"WorkerW");
}
bool fullscreenOnOurMonitor() {
    HWND f = GetForegroundWindow();
    if (!f || f == hwnd || isDesktop(f) || f == GetDesktopWindow() || !IsWindowVisible(f)) return false;
    HMONITOR m = currentMonitor();
    if (MonitorFromWindow(f, MONITOR_DEFAULTTONEAREST) != m) return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    RECT r;
    if (!GetMonitorInfoW(m, &mi) || !GetWindowRect(f, &r)) return false;
    // 최대화 창은 작업 영역만 덮으므로 모니터 전체를 덮는 창만 전체 화면으로 본다.
    // 작업표시줄이 자동 숨김이면 최대화 창도 모니터 전체를 덮으므로 제목 표시줄로 구분한다.
    if ((GetWindowLongW(f, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) return false;
    return r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom;
}
void setInteractive(bool on) {
    if (on == interactive) return;
    interactive = on;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, on ? ex & ~LONG_PTR(WS_EX_TRANSPARENT) : ex | WS_EX_TRANSPARENT);
}
void applyVisibility() {
    bool want = !userHidden && !fullscreenOnOurMonitor();
    if (want != shown) {
        shown = want;
        ShowWindow(hwnd, want ? SW_SHOWNOACTIVATE : SW_HIDE);
    }
    if (!shown) return;
    // 바탕화면 모드: 평소에는 모든 창 뒤, 바탕화면이 활성일 때(Win+D 포함)만 앞으로
    static HWND above;
    static int refresh;
    HWND z = !cfg.desktopOnly || isDesktop(GetForegroundWindow()) ? HWND_TOPMOST : HWND_BOTTOM;
    if (z != above || ++refresh >= 20) {
        above = z; refresh = 0;
        if (z == HWND_BOTTOM) SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(hwnd, z, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void present() {
    if (!dibBits) return;
    scene->render(frame);
    const int s = scalePx;
    for (int y = 0; y < frame.h; y++) {  // 정수배 확대: 한 줄 만들고 복사
        uint32_t* d = dibBits + size_t(y) * s * dibW;
        const uint32_t* src = &frame.px[size_t(y) * frame.w];
        for (int x = 0; x < frame.w; x++) for (int k = 0; k < s; k++) d[x * s + k] = src[x];
        for (int k = 1; k < s; k++) std::copy(d, d + dibW, d + size_t(k) * dibW);
    }
    POINT dst{place.left, place.top}, org{0, 0};
    SIZE sz{dibW, dibH};
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd, nullptr, &dst, &sz, memDc, &org, 0, &bf, ULW_ALPHA);
}

void tick() {
    ULONGLONG now = GetTickCount64();
    float dt = std::min(1000ULL, now - lastTick) / 1000.f;  // 절전에서 깨어나도 한 번에 건너뛰지 않음
    lastTick = now;
    SYSTEMTIME st;
    GetLocalTime(&st);
    FILETIME ft;
    SystemTimeToFileTime(&st, &ft);
    int day = int((ULONGLONG(ft.dwHighDateTime) << 32 | ft.dwLowDateTime) / 864000000000ULL);  // 1601년부터의 날짜 수
    scene->setClock({st.wMonth, st.wHour, st.wMinute, st.wDayOfWeek, day});
    // 마지막 입력 시각만 읽는다. 무엇을 눌렀는지는 알 수 없고 저장하지도 않는다.
    LASTINPUTINFO li{sizeof li, 0};
    if (GetLastInputInfo(&li)) scene->setIdle((GetTickCount() - li.dwTime) / 1000.f);
    for (; dt > 0; dt -= .25f) scene->update(std::min(dt, .25f));
    if (!menuOpen) applyVisibility();  // 메뉴가 열린 동안 창 순서를 바꾸면 메뉴를 가리거나 닫아 버린다
    if (shown) present();
}

// ------------------------------------------------------------ 트레이
NOTIFYICONDATAW trayData() {
    NOTIFYICONDATAW n{};
    n.cbSize = sizeof n;
    n.hWnd = hwnd;
    n.uID = 1;
    return n;
}
void trayAdd() {
    auto n = trayData();
    n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    n.uCallbackMessage = WM_TRAY;
    n.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    lstrcpynW(n.szTip, L"나무마을", 128);
    Shell_NotifyIconW(NIM_ADD, &n);
}
#ifndef STEAM_BUILD
void balloon(const std::wstring& text) {
    auto n = trayData();
    n.uFlags = NIF_INFO;
    n.dwInfoFlags = NIIF_INFO;
    lstrcpynW(n.szInfoTitle, L"나무마을", 64);
    lstrcpynW(n.szInfo, text.c_str(), 256);
    Shell_NotifyIconW(NIM_MODIFY, &n);
}
#endif
std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

void menu() {
    if (menuOpen) return;
    menuOpen = true;
    HMENU m = CreatePopupMenu(), sz = CreatePopupMenu(), wk = CreatePopupMenu();
    auto add = [&](UINT id, const std::wstring& t, bool check = false, bool gray = false) {
        AppendMenuW(m, MF_STRING | (check ? MF_CHECKED : 0) | (gray ? MF_GRAYED : 0), id, t.c_str());
    };
    int left = std::max(0, int(scene->nextNeed() - scene->points() + .999));
    add(C_INFO, L"집 레벨 " + std::to_wstring(scene->level()) + L"  ·  다음까지 약 " + std::to_wstring(left) + L"분", false, true);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    add(C_TOGGLE, userHidden ? L"보이기" : L"숨기기");
    add(C_TOP, L"항상 위에 표시", !cfg.desktopOnly);
    add(C_DESKTOP, L"바탕화면에서만 표시", cfg.desktopOnly);
    AppendMenuW(sz, MF_STRING | (cfg.scale == 0 ? MF_CHECKED : 0), C_SCALE, L"자동");
    for (int i = 1; i <= 4; i++) AppendMenuW(sz, MF_STRING | (cfg.scale == i ? MF_CHECKED : 0), C_SCALE + i, (std::to_wstring(i) + L"배").c_str());
    AppendMenuW(m, MF_POPUP, UINT_PTR(sz), L"크기");
    for (int i = 6; i <= 11; i++) AppendMenuW(wk, MF_STRING | (cfg.workStart == i ? MF_CHECKED : 0), C_WORK + i, (std::to_wstring(i) + L"시 출근, " + std::to_wstring(i + 9) + L"시 퇴근").c_str());
    AppendMenuW(m, MF_POPUP, UINT_PTR(wk), L"근무 시간");
    add(C_CENTER, L"집을 가운데로");
    if (monitors().size() > 1) add(C_MONITOR, L"다음 모니터로 이동");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    add(C_AUTORUN, L"Windows 시작 시 실행", autorun());
#ifndef STEAM_BUILD
    bool off = !*UPDATE_BASE_URL;
    add(C_AUTOUPD, L"자동 업데이트", cfg.autoUpdate && !off, off);
    add(C_CHECK, off ? L"업데이트 주소가 없는 빌드" : L"지금 업데이트 확인", false, off || updating);
#endif
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    add(C_INFO, L"버전 " + wide(APP_VERSION), false, true);
    add(C_QUIT, L"종료");
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(hwnd);  // 메뉴 바깥을 눌렀을 때 닫히게 하는 데 필요
    UINT id = UINT(TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, hwnd, nullptr));
    menuOpen = false;
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (id) PostMessageW(hwnd, WM_COMMAND, id, 0);
}

#ifndef STEAM_BUILD
// ------------------------------------------------------------ 업데이트
DWORD WINAPI updateThread(LPVOID) {
    auto* o = new updater::Outcome(updater::checkAndInstall());
    if (!PostMessageW(hwnd, WM_UPDATE, 0, LPARAM(o))) delete o;
    return 0;
}
void startUpdate(bool manual) {
    if (!*UPDATE_BASE_URL || InterlockedCompareExchange(&updating, 1, 0)) return;
    manualCheck = manual;
    HANDLE t = CreateThread(nullptr, 0, updateThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t); else updating = 0;
}
void onUpdate(updater::Outcome* o) {
    using R = updater::Result;
    if (o->result == R::Installed) {
        save();
        if (updater::restart()) { delete o; DestroyWindow(hwnd); return; }
        balloon(L"새 버전을 실행하지 못해 이전 버전으로 되돌렸습니다.");
    } else if (manualCheck) {
        balloon(o->result == R::UpToDate ? L"최신 버전입니다."
              : o->result == R::NetworkError ? L"업데이트 서버에 연결하지 못했습니다."
              : o->result == R::WriteError ? L"프로그램 폴더에 쓸 수 없습니다. 다른 폴더로 옮긴 뒤 다시 시도하세요."
              : L"받은 업데이트가 올바르지 않아 설치하지 않았습니다.");
    }
    delete o;
    updating = 0;
}
#endif

void command(UINT id) {
    switch (id) {
        case C_TOGGLE: userHidden = !userHidden; break;
        case C_TOP: cfg.desktopOnly = false; break;
        case C_DESKTOP: cfg.desktopOnly = true; break;
        case C_AUTORUN: setAutorun(!autorun()); break;
#ifndef STEAM_BUILD
        case C_AUTOUPD: cfg.autoUpdate = !cfg.autoUpdate; if (cfg.autoUpdate) startUpdate(false); break;
        case C_CHECK: startUpdate(true); return;
#endif
        case C_MONITOR: { int n = int(monitors().size()); cfg.monitor = n ? (cfg.monitor + 1) % n : 0; layout(); break; }
        case C_CENTER: scene->setAnchor(.5); break;
        case C_QUIT: DestroyWindow(hwnd); return;
        default:
            if (id >= C_SCALE && id <= C_SCALE + 4) { cfg.scale = int(id - C_SCALE); layout(); }
            else if (id >= C_WORK + 6 && id <= C_WORK + 11) { cfg.workStart = int(id - C_WORK); scene->setWorkStart(cfg.workStart); }
            else return;
    }
    save();
    tick();
}

LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msgTaskbarCreated && msg == msgTaskbarCreated) { trayAdd(); layout(); return 0; }  // 탐색기 재시작
    auto lx = [&] { return int(short(LOWORD(l))) / scalePx; };
    auto ly = [&] { return int(short(HIWORD(l))) / scalePx; };
    switch (msg) {
        case WM_TIMER:
            if (w == T_FRAME) tick();
            else if (w == T_MOUSE && shown && !menuOpen && !scene->dragging()) {
                POINT p;
                bool in = GetCursorPos(&p) && PtInRect(&place, p);
                setInteractive(in && scene->hitTest((p.x - place.left) / scalePx, (p.y - place.top) / scalePx) != Hit::None);
            } else if (w == T_SAVE) { save(); layout(); }
#ifndef STEAM_BUILD
            else if (w == T_UPDATE) { SetTimer(h, T_UPDATE, UPDATE_PERIOD, nullptr); if (cfg.autoUpdate) startUpdate(false); }
            else if (w == T_CLEAN) { KillTimer(h, T_CLEAN); updater::cleanupOld(); }
#endif
            return 0;
        case WM_LBUTTONDOWN: scene->press(lx(), ly()); if (scene->dragging()) SetCapture(h); return 0;
        case WM_MOUSEMOVE: if (scene->dragging()) { scene->drag(lx(), ly()); present(); } return 0;
        case WM_LBUTTONUP: if (scene->dragging()) ReleaseCapture(); return 0;
        case WM_CAPTURECHANGED: scene->release(); save(); return 0;
        case WM_RBUTTONUP: menu(); return 0;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE;
        case WM_TRAY:
            if (LOWORD(l) == WM_RBUTTONUP) menu();
            else if (LOWORD(l) == WM_LBUTTONDBLCLK) command(C_TOGGLE);
            return 0;
        case WM_COMMAND: command(LOWORD(w)); return 0;
#ifndef STEAM_BUILD
        case WM_UPDATE: onUpdate(reinterpret_cast<updater::Outcome*>(l)); return 0;
#endif
        case WM_DISPLAYCHANGE: case WM_SETTINGCHANGE: case WM_DPICHANGED: layout(); return 0;
        case WM_ENDSESSION: if (w) save(); return 0;
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY: {
            save();
            auto n = trayData();
            Shell_NotifyIconW(NIM_DELETE, &n);
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(h, msg, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, [[maybe_unused]] PWSTR args, int) {
    inst = hi;
    DWORD wait = 0;
#ifndef STEAM_BUILD
    bool updated = args && wcsstr(args, L"--updated");
    if (updated) wait = 15000;  // 업데이트 직후에는 이전 프로세스가 끝날 때까지 기다렸다가 이어받는다.
#endif
    HANDLE mtx = CreateMutexW(nullptr, FALSE, L"Local\\Namuville.SingleInstance");
    DWORD got = WaitForSingleObject(mtx, wait);
    if (got != WAIT_OBJECT_0 && got != WAIT_ABANDONED) return 0;

    load();
    Scene sc(GetTickCount());
    scene = &sc;
    sc.setPoints(cfg.points);
    sc.setAnchor(cfg.anchor);
    sc.setWorkStart(cfg.workStart);
    memDc = CreateCompatibleDC(nullptr);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = proc;
    wc.hInstance = hi;
    wc.lpszClassName = L"NamuvilleStrip";
    wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1));
    RegisterClassExW(&wc);
    hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
                           wc.lpszClassName, L"나무마을", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, hi, nullptr);
    if (!hwnd) return 1;
    msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    lastTick = GetTickCount64();
    layout();
    trayAdd();
    tick();
    SetTimer(hwnd, T_FRAME, 100, nullptr);        // 10 fps
    SetTimer(hwnd, T_MOUSE, 30, nullptr);
    SetTimer(hwnd, T_SAVE, 30 * 1000, nullptr);
#ifndef STEAM_BUILD
    SetTimer(hwnd, T_UPDATE, 5 * 1000, nullptr);  // 시작 5초 뒤, 이후 6시간마다
    SetTimer(hwnd, T_CLEAN, 10 * 1000, nullptr);
    if (updated) balloon(L"버전 " + wide(APP_VERSION) + L"(으)로 업데이트했습니다.");
#endif

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    ReleaseMutex(mtx);
    return 0;
}
