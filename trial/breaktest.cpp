// Adversarial test suite comparing main, fix.patch, and simple.patch across:
//   q1: second put_back (known, unknown, late folder, drag within 2s, context-menu Sort within 2s)
//   q1_overflow: more icons than fit on screen (28 folders on 1280x800 @ 216 dpi)
//   q2_quick: rapid turn-back (15, 50, 150, 350 ms) + ~1s kLook-race turn-back (950, 1000, 1050 ms), checking positions AND registry
//   q2_restart: restart pntshell while turning (count == 0 / loading), checking positions AND registry
//   q3_workarea: SPI_SETWORKAREA without a turn (fullscreen app, taskbar hide/show, taskbar height change, unsaved move + workarea, edge 80)
//   auto: LVS_AUTOARRANGE enabled across screen turns
#define UNICODE
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <algorithm>

static HWND g_list;
static HANDLE g_shell;
static POINT* g_there;

static double now_ms() {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return t.QuadPart * 1000.0 / f.QuadPart;
}

static void detach() {
    if (g_shell && g_there) VirtualFreeEx(g_shell, g_there, 0, MEM_RELEASE);
    if (g_shell) CloseHandle(g_shell);
    g_shell = nullptr;
    g_there = nullptr;
    g_list = nullptr;
}

static bool find_list() {
    HWND prog = FindWindowW(L"Progman", nullptr);
    HWND view = prog ? FindWindowExW(prog, nullptr, L"SHELLDLL_DefView", nullptr) : nullptr;
    for (HWND w = nullptr; !view && (w = FindWindowExW(nullptr, w, L"WorkerW", nullptr));)
        view = FindWindowExW(w, nullptr, L"SHELLDLL_DefView", nullptr);
    HWND list = view ? FindWindowExW(view, nullptr, L"SysListView32", nullptr) : nullptr;
    if (!list) return false;
    if (list == g_list && g_there) return true;
    detach();
    g_list = list;
    DWORD id = 0;
    GetWindowThreadProcessId(g_list, &id);
    g_shell = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, id);
    if (!g_shell) return false;
    g_there = (POINT*)VirtualAllocEx(g_shell, nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    return g_there != nullptr;
}

static int item_count() { return g_list ? (int)SendMessageW(g_list, LVM_GETITEMCOUNT, 0, 0) : 0; }

struct Item { UINT mask; int item, sub; UINT state, smask; ULONGLONG text; int max, image; ULONGLONG param, more[5]; };

static std::string name_of(int i) {
    struct { Item it; wchar_t text[64]; } r{};
    BYTE* there = (BYTE*)g_there + 256;
    r.it.text = (ULONG_PTR)(there + sizeof(Item));
    r.it.max = 64;
    WriteProcessMemory(g_shell, there, &r, sizeof r, nullptr);
    SendMessageW(g_list, LVM_GETITEMTEXTW, i, (LPARAM)there);
    ReadProcessMemory(g_shell, there, &r, sizeof r, nullptr);
    std::string n;
    for (wchar_t c : r.text) { if (!c) break; n += (char)c; }
    return n;
}

static POINT place_of(int i) {
    POINT p{};
    SendMessageW(g_list, LVM_GETITEMPOSITION, i, (LPARAM)g_there);
    ReadProcessMemory(g_shell, g_there, &p, sizeof p, nullptr);
    return p;
}

static std::vector<std::string> g_names;
static void load_names() {
    g_names.clear();
    for (int i = 0, n = item_count(); i < n; i++) g_names.push_back(name_of(i));
}

static int find_name(const char* who) {
    for (size_t i = 0; i < g_names.size(); i++)
        if (g_names[i] == who) return (int)i;
    return -1;
}

static std::string state_str(int max_k = 6) {
    load_names();
    const LRESULT g = SendMessageW(g_list, LVM_GETITEMSPACING, 0, 0);
    char b[128];
    snprintf(b, sizeof b, "n=%d gap %dx%d", (int)g_names.size(), LOWORD(g), HIWORD(g));
    std::string s = b;
    for (int k = 1; k <= max_k; k++) {
        char nm[16];
        snprintf(nm, sizeof nm, "pnt%d", k);
        int idx = find_name(nm);
        if (idx >= 0) {
            POINT p = place_of(idx);
            snprintf(b, sizeof b, " %d@%ld,%ld", k, p.x, p.y);
            s += b;
        }
    }
    return s;
}

static int count_overlaps() {
    load_names();
    const LRESULT g = SendMessageW(g_list, LVM_GETITEMSPACING, 0, 0);
    const int cx = std::max<int>(LOWORD(g), 1), cy = std::max<int>(HIWORD(g), 1);
    std::vector<POINT> pts;
    for (size_t i = 0; i < g_names.size(); i++) pts.push_back(place_of((int)i));
    int ov = 0;
    for (size_t i = 0; i < pts.size(); i++)
        for (size_t k = 0; k < i; k++)
            if (std::abs(pts[i].x - pts[k].x) < cx / 2 && std::abs(pts[i].y - pts[k].y) < cy / 2) ov++;
    return ov;
}

static std::string reg_snap(const wchar_t* subkey, int max_k = 6) {
    std::wstring key = std::wstring(L"Software\\PocketNT\\Icons\\") + subkey;
    std::string s;
    for (int k = 1; k <= max_k; k++) {
        wchar_t nm[16];
        wsprintfW(nm, L"pnt%d", k);
        LONG v[2]{};
        DWORD sz = sizeof v;
        if (!RegGetValueW(HKEY_CURRENT_USER, key.c_str(), nm, RRF_RT_REG_BINARY, nullptr, v, &sz) && sz == sizeof v) {
            char b[64];
            snprintf(b, sizeof b, " %d=%ld,%ld", k, v[0], v[1]);
            s += b;
        } else {
            char b[32];
            snprintf(b, sizeof b, " %d=NONE", k);
            s += b;
        }
    }
    return s;
}

static void drag(const char* who, int col, int row) {
    load_names();
    int idx = find_name(who);
    if (idx < 0) { printf("WARN drag missing %s\n", who); return; }
    const LRESULT s = SendMessageW(g_list, LVM_GETITEMSPACING, 0, 0);
    const int cx = LOWORD(s), cy = HIWORD(s);
    const POINT at = place_of(idx);
    const int in = std::max(12, cx / 6);
    POINT p{at.x + in, at.y + in};
    POINT q{at.x % cx + col * cx + in, at.y % cy + row * cy + in};
    ClientToScreen(g_list, &p);
    ClientToScreen(g_list, &q);
    SetCursorPos(p.x, p.y);
    Sleep(150);
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    Sleep(150);
    for (int z = 1; z <= 20; z++) {
        SetCursorPos(p.x + (q.x - p.x) * z / 20, p.y + (q.y - p.y) * z / 20);
        mouse_event(MOUSEEVENTF_MOVE, 0, 0, 0, 0);
        Sleep(20);
    }
    Sleep(150);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    Sleep(400);
}

static void send_size(const char* path, int w, int h, int dpi = 0) {
    if (FILE* f = fopen(path, "ab")) {
        if (dpi) fprintf(f, "z %d %d %d\n", w, h, dpi);
        else fprintf(f, "z %d %d\n", w, h);
        fclose(f);
    }
}

static void make_folder(int k) {
    wchar_t* p = nullptr;
    SHGetKnownFolderPath(FOLDERID_Desktop, KF_FLAG_CREATE, nullptr, &p);
    const std::wstring f = std::wstring(p ? p : L"") + L"\\pnt" + std::to_wstring(k);
    CreateDirectoryW(f.c_str(), nullptr);
    SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW | SHCNF_FLUSH, f.c_str(), nullptr);
}

static void watch_changes(const char* tag, double zero, int dur_ms, int max_k = 6) {
    std::string last;
    while (now_ms() - zero < dur_ms) {
        std::string cur = state_str(max_k);
        double t = now_ms() - zero;
        if (cur != last) {
            printf("%s %7.1f ms: %s\n", tag, t, cur.c_str());
            last = cur;
        }
        Sleep(25);
    }
}

static void wait_sized(int w) {
    for (int i = 0; i < 400; i++) {
        RECT c{};
        GetClientRect(g_list, &c);
        if (GetSystemMetrics(0) == w && c.right == w) break;
        Sleep(10);
    }
    SendMessageW(g_list, WM_NULL, 0, 0);
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetProcessDPIAware();
    if (argc < 3) return 2;
    const std::string mode = argv[1];
    const char* in_file = argv[2];

    for (int i = 0; i < 600 && !find_list(); i++) Sleep(100);
    if (!g_list) { printf("ERROR no list\n"); return 1; }

    int init_n = (mode == "q1_overflow") ? 28 : 6;
    for (int k = 1; k <= init_n; k++) make_folder(k);
    Sleep(19000);
    find_list();
    printf("INIT %s screen %dx%d: %s\n", mode.c_str(), GetSystemMetrics(0), GetSystemMetrics(1), state_str(6).c_str());

    if (mode == "q1") {
        // Setup known places in wide (2304x1440) and upright (1440x2304) at 216 dpi.
        drag("pnt1", 5, 1); drag("pnt2", 6, 3); drag("pnt3", 4, 2);
        Sleep(2500);
        printf("Q1 wide-setup: %s\n", state_str(6).c_str());

        send_size(in_file, 1440, 2304);
        Sleep(4500);
        drag("pnt1", 2, 5); drag("pnt2", 4, 4); drag("pnt3", 3, 1);
        Sleep(2500);
        printf("Q1 up-setup: %s\n", state_str(6).c_str());

        send_size(in_file, 2304, 1440);
        Sleep(4500);

        // 1a: Known icons - check if anything changes between ~100ms and 4000ms.
        double z = now_ms();
        send_size(in_file, 1440, 2304);
        watch_changes("Q1A-known", z, 4000, 6);

        // 1b: Unknown icons for wide (delete wide registry key + add brand-new pnt7 before turning).
        RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\PocketNT\\Icons\\1024x640");
        make_folder(7);
        Sleep(1500);
        printf("Q1B before-turn: %s\n", state_str(7).c_str());
        z = now_ms();
        send_size(in_file, 2304, 1440);
        watch_changes("Q1B-unknown", z, 4500, 7);
        printf("Q1B overlaps=%d\n", count_overlaps());

        // Re-establish wide places for pnt1..3 so next tests have known wide places.
        drag("pnt1", 5, 1); drag("pnt2", 6, 3); drag("pnt3", 4, 2);
        Sleep(2500);

        // 1c: New folder pnt8 arrives 400ms after turn (within 2s window).
        z = now_ms();
        send_size(in_file, 1440, 2304);
        Sleep(400);
        make_folder(8);
        printf("Q1C made-pnt8 at %.1f ms: %s\n", now_ms() - z, state_str(8).c_str());
        watch_changes("Q1C-latefolder", z, 4500, 8);
        printf("Q1C overlaps=%d\n", count_overlaps());

        // 1d: Drag pnt2 within 2s after turning upright -> wide.
        z = now_ms();
        send_size(in_file, 2304, 1440);
        Sleep(450);
        printf("Q1D before-drag at %.1f ms: %s\n", now_ms() - z, state_str(6).c_str());
        drag("pnt2", 8, 2);
        printf("Q1D after-drag at %.1f ms: %s\n", now_ms() - z, state_str(6).c_str());
        watch_changes("Q1D-drag2s", z, 5000, 6);

        // 1e: Context-menu Sort by Name within 2s after turning wide -> upright!
        z = now_ms();
        send_size(in_file, 1440, 2304);
        Sleep(450);
        printf("Q1E before-sort at %.1f ms: %s\n", now_ms() - z, state_str(6).c_str());
        // Right-click empty space on desktop, then press O (Sort by) -> N (Name).
        SetCursorPos(1250, 1500);
        Sleep(50);
        mouse_event(MOUSEEVENTF_RIGHTDOWN, 0, 0, 0, 0);
        Sleep(50);
        mouse_event(MOUSEEVENTF_RIGHTUP, 0, 0, 0, 0);
        Sleep(350);
        HWND menu = FindWindowW(L"#32768", nullptr);
        printf("Q1E menu=%p at %.1f ms\n", menu, now_ms() - z);
        keybd_event('O', 0, 0, 0); Sleep(30); keybd_event('O', 0, KEYEVENTF_KEYUP, 0);
        Sleep(250);
        keybd_event('N', 0, 0, 0); Sleep(30); keybd_event('N', 0, KEYEVENTF_KEYUP, 0);
        Sleep(300);
        printf("Q1E after-sort at %.1f ms: %s\n", now_ms() - z, state_str(6).c_str());
        watch_changes("Q1E-sort2s", z, 5500, 6);
        return 0;
    }

    if (mode == "q1_overflow") {
        // 28 folders + Recycle Bin = 29 items on 1280x800 @ 216 dpi (~20 cells fit).
        // Swap pnt1 and pnt2 via LVM_SETITEMPOSITION (never drops a folder into another folder).
        load_names();
        int i1 = find_name("pnt1"), i2 = find_name("pnt2");
        POINT p1 = place_of(i1), p2 = place_of(i2);
        SendMessageW(g_list, LVM_SETITEMPOSITION, i1, MAKELPARAM(p2.x, p2.y));
        SendMessageW(g_list, LVM_SETITEMPOSITION, i2, MAKELPARAM(p1.x, p1.y));
        InvalidateRect(g_list, nullptr, FALSE);
        Sleep(3500);
        printf("OVF wide-setup: %s overlaps=%d\n", state_str(6).c_str(), count_overlaps());
        send_size(in_file, 800, 1280);
        Sleep(4500);
        load_names();
        i1 = find_name("pnt1"); int i3 = find_name("pnt3");
        p1 = place_of(i1); POINT p3 = place_of(i3);
        SendMessageW(g_list, LVM_SETITEMPOSITION, i1, MAKELPARAM(p3.x, p3.y));
        SendMessageW(g_list, LVM_SETITEMPOSITION, i3, MAKELPARAM(p1.x, p1.y));
        InvalidateRect(g_list, nullptr, FALSE);
        Sleep(3500);
        printf("OVF up-setup: %s overlaps=%d\n", state_str(6).c_str(), count_overlaps());
        for (int turn = 1; turn <= 2; turn++) {
            int tw = (turn % 2) ? 1280 : 800, th = (turn % 2) ? 800 : 1280;
            double z = now_ms();
            send_size(in_file, tw, th);
            char tag[32];
            snprintf(tag, sizeof tag, "OVF-turn%d", turn);
            watch_changes(tag, z, 4500, 6);
            printf("%s overlaps=%d\n", tag, count_overlaps());
        }
        return 0;
    }

    if (mode == "q2_quick") {
        // Put pnt1 at col 10 (x ~ 1783 > 1440!) so upright cannot fit wide's pnt1!
        drag("pnt1", 10, 1); drag("pnt2", 9, 3); drag("pnt3", 4, 2);
        Sleep(2500);
        std::string wantA = state_str(6);
        std::string regA0 = reg_snap(L"1024x640");
        printf("Q2 wide-setup: %s | regA:%s\n", wantA.c_str(), regA0.c_str());

        send_size(in_file, 1440, 2304);
        Sleep(4500);
        drag("pnt1", 2, 5); drag("pnt2", 4, 4); drag("pnt3", 3, 1);
        Sleep(2500);
        std::string wantB = state_str(6);
        std::string regB0 = reg_snap(L"640x1024");
        printf("Q2 up-setup: %s | regB:%s\n", wantB.c_str(), regB0.c_str());

        send_size(in_file, 2304, 1440);
        Sleep(4500);
        // Refresh baseline reg snapshots after clean roundtrip.
        regA0 = reg_snap(L"1024x640");
        regB0 = reg_snap(L"640x1024");
        LONG savedA[7][2]{}, savedB[7][2]{};
        for (int k = 1; k <= 6; k++) {
            wchar_t nm[16]; wsprintfW(nm, L"pnt%d", k);
            DWORD sz = sizeof savedA[k];
            RegGetValueW(HKEY_CURRENT_USER, L"Software\\PocketNT\\Icons\\1024x640", nm, RRF_RT_REG_BINARY, nullptr, savedA[k], &sz);
            sz = sizeof savedB[k];
            RegGetValueW(HKEY_CURRENT_USER, L"Software\\PocketNT\\Icons\\640x1024", nm, RRF_RT_REG_BINARY, nullptr, savedB[k], &sz);
        }
        printf("Q2 baseline regA:%s | regB:%s\n", regA0.c_str(), regB0.c_str());

        for (int delay : {15, 50, 150, 350, 950, 1000, 1050}) {
            send_size(in_file, 1440, 2304);
            Sleep(delay);
            send_size(in_file, 2304, 1440);
            Sleep(4500);
            std::string nowA = state_str(6);
            std::string regA = reg_snap(L"1024x640");
            std::string regB = reg_snap(L"640x1024");
            bool posA_ok = (nowA == wantA);
            bool regA_ok = (regA == regA0);
            bool regB_ok = (regB == regB0);
            printf("Q2 delay=%dms backA: posA_ok=%d regA_ok=%d regB_ok=%d | nowA: %s\n",
                   delay, posA_ok, regA_ok, regB_ok, nowA.c_str());
            if (!regA_ok) printf("  CORRUPT regA: was%s -> now%s\n", regA0.c_str(), regA.c_str());
            if (!regB_ok) printf("  CORRUPT regB: was%s -> now%s\n", regB0.c_str(), regB.c_str());

            // Also verify turning to B still restores B cleanly.
            send_size(in_file, 1440, 2304);
            Sleep(4500);
            std::string nowB = state_str(6);
            bool posB_ok = (nowB == wantB);
            printf("Q2 delay=%dms checkB: posB_ok=%d | nowB: %s\n", delay, posB_ok, nowB.c_str());

            // Restore clean registry values if corrupted so next delay is measured independently.
            if (!regA_ok || !regB_ok) {
                for (int k = 1; k <= 6; k++) {
                    wchar_t nm[16]; wsprintfW(nm, L"pnt%d", k);
                    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\PocketNT\\Icons\\1024x640", nm, REG_BINARY, savedA[k], sizeof savedA[k]);
                    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\PocketNT\\Icons\\640x1024", nm, REG_BINARY, savedB[k], sizeof savedB[k]);
                }
            }
            send_size(in_file, 2304, 1440);
            Sleep(4500);
        }
        return 0;
    }

    if (mode == "q2_restart") {
        drag("pnt1", 5, 1); drag("pnt2", 6, 3); drag("pnt3", 4, 2);
        Sleep(2500);
        std::string regA0 = reg_snap(L"1024x640");
        send_size(in_file, 1440, 2304);
        Sleep(4500);
        drag("pnt1", 2, 5); drag("pnt2", 4, 4); drag("pnt3", 3, 1);
        Sleep(2500);
        std::string wantB = state_str(6);
        std::string regB0 = reg_snap(L"640x1024");
        send_size(in_file, 2304, 1440);
        Sleep(4500);
        std::string wantA = state_str(6);
        printf("Q2R wantA: %s | wantB: %s\n", wantA.c_str(), wantB.c_str());

        // Kill pntshell, restart it, and immediately turn screen as soon as list exists (count==0 or loading).
        TerminateProcess(g_shell, 0);
        WaitForSingleObject(g_shell, 5000);
        detach();
        Sleep(400);
        ShellExecuteW(nullptr, nullptr, L"C:\\Windows\\System32\\pntshell.exe", nullptr, nullptr, SW_SHOWNORMAL);
        for (int i = 0; i < 600 && !find_list(); i++) Sleep(20);
        int cnt0 = item_count();
        printf("Q2R list-found count=%d, turning now\n", cnt0);
        send_size(in_file, 1440, 2304);
        Sleep(19000);
        std::string gotB = state_str(6);
        printf("Q2R after-settle-B: ok=%d %s | regA_ok=%d regB_ok=%d\n",
               gotB == wantB, gotB.c_str(), reg_snap(L"1024x640") == regA0, reg_snap(L"640x1024") == regB0);
        send_size(in_file, 2304, 1440);
        Sleep(4500);
        std::string gotA = state_str(6);
        printf("Q2R back-A: ok=%d %s | regA_ok=%d regB_ok=%d\n",
               gotA == wantA, gotA.c_str(), reg_snap(L"1024x640") == regA0, reg_snap(L"640x1024") == regB0);
        return 0;
    }

    if (mode == "q3_workarea") {
        // Place icons including one in bottom row (row 4, y=886) and column 0 (pnt4..6 at x=33).
        drag("pnt1", 5, 1); drag("pnt2", 6, 3); drag("pnt3", 4, 4);
        Sleep(2500);
        printf("Q3 settled: %s\n", state_str(6).c_str());

        // 3a: Fullscreen topmost window comes and goes (taskbar hides/shows via g_away).
        WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"PntFsTest";
        RegisterClassW(&wc);
        HWND fs = CreateWindowExW(WS_EX_TOPMOST, L"PntFsTest", L"FS", WS_POPUP | WS_VISIBLE, 0, 0, 2304, 1440, nullptr, nullptr, wc.hInstance, nullptr);
        SetForegroundWindow(fs);
        Sleep(2500);
        printf("Q3A fs-open bar_vis=%d: %s\n", IsWindowVisible(FindWindowW(L"Shell_TrayWnd", nullptr)), state_str(6).c_str());
        DestroyWindow(fs);
        Sleep(2500);
        printf("Q3A fs-closed bar_vis=%d: %s\n", IsWindowVisible(FindWindowW(L"Shell_TrayWnd", nullptr)), state_str(6).c_str());

        // 3b: SPI_SETWORKAREA to full screen (as another shell / fullscreen app), then back to normal taskbar height,
        // then small taskbar height (tall=72 -> 1368), then back to normal (tall=99 -> 1341).
        RECT full{0, 0, 2304, 1440}, small_bar{0, 0, 2304, 1368}, norm_bar{0, 0, 2304, 1341};
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &full, SPIF_SENDCHANGE);
        Sleep(2500);
        printf("Q3B work-full: %s\n", state_str(6).c_str());
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &norm_bar, SPIF_SENDCHANGE);
        Sleep(2500);
        printf("Q3B work-norm: %s\n", state_str(6).c_str());
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &small_bar, SPIF_SENDCHANGE);
        Sleep(2500);
        printf("Q3B work-small: %s\n", state_str(6).c_str());
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &norm_bar, SPIF_SENDCHANGE);
        Sleep(2500);
        printf("Q3B work-norm2: %s\n", state_str(6).c_str());

        // 3c: Move pnt1 programmatically (not yet saved by kLook!), then 300ms later toggle taskbar height (SPI_SETWORKAREA).
        load_names();
        int idx1 = find_name("pnt1");
        SendMessageW(g_list, LVM_SETITEMPOSITION, idx1, MAKELPARAM(1258, 223));
        Sleep(300);
        printf("Q3C moved-unsaved: %s\n", state_str(6).c_str());
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &small_bar, SPIF_SENDCHANGE);
        Sleep(3000);
        printf("Q3C after-workarea: %s\n", state_str(6).c_str());
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &norm_bar, SPIF_SENDCHANGE);
        Sleep(3000);

        // 3d: pntshell.exe edge 80 (rounded corners: work.left=80, work.right=2224), then edge 0.
        ShellExecuteW(nullptr, nullptr, L"C:\\Windows\\System32\\pntshell.exe", L"edge 80", nullptr, SW_HIDE);
        Sleep(3500);
        printf("Q3D edge-80: %s\n", state_str(6).c_str());
        ShellExecuteW(nullptr, nullptr, L"C:\\Windows\\System32\\pntshell.exe", L"edge 0", nullptr, SW_HIDE);
        Sleep(3500);
        printf("Q3D edge-0: %s\n", state_str(6).c_str());
        return 0;
    }

    if (mode == "auto") {
        // Enable LVS_AUTOARRANGE and turn 4 times.
        LONG st = GetWindowLongW(g_list, GWL_STYLE);
        SetWindowLongW(g_list, GWL_STYLE, st | LVS_AUTOARRANGE);
        SendMessageW(g_list, LVM_ARRANGE, LVA_DEFAULT, 0);
        Sleep(2500);
        printf("AUTO enabled style=0x%lx: %s overlaps=%d\n", GetWindowLongW(g_list, GWL_STYLE) & LVS_AUTOARRANGE, state_str(6).c_str(), count_overlaps());
        for (int t = 1; t <= 4; t++) {
            int tw = (t % 2) ? 1440 : 2304, th = (t % 2) ? 2304 : 1440;
            double z = now_ms();
            send_size(in_file, tw, th);
            Sleep(3500);
            printf("AUTO turn%d (%dx%d) style=0x%lx overlaps=%d: %s\n",
                   t, tw, th, GetWindowLongW(g_list, GWL_STYLE) & LVS_AUTOARRANGE, count_overlaps(), state_str(6).c_str());
        }
        return 0;
    }

    return 2;
}
