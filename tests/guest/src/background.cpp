// The screen is turned, and nobody has painted the desktop for its new size yet: what was there fills it, cut as the shell cuts the wallpaper. No shell
// runs here that would paint it.
#include <windows.h>
#include <cstdio>

static constexpr int kWide = 1280, kHigh = 800, kPart = kHigh * kHigh / kWide;  // an upright screen shows the middle of a wide one, this wide

static void fill(HDC dc, int left, int top, int right, int bottom, COLORREF colour) {
    const RECT r{left, top, right, bottom};
    HBRUSH brush = CreateSolidBrush(colour);
    FillRect(dc, &r, brush);
    DeleteObject(brush);
}

static void look(const char *when) {
    const int right = GetSystemMetrics(SM_CXSCREEN) - 10, bottom = GetSystemMetrics(SM_CYSCREEN) - 10;
    HDC screen = GetDC(nullptr);
    printf("%s, in the corners: %06lx %06lx %06lx %06lx\n", when, GetPixel(screen, 10, 10), GetPixel(screen, right, 10), GetPixel(screen, 10, bottom),
           GetPixel(screen, right, bottom));
    ReleaseDC(nullptr, screen);
}

static void turn(int w, int h) {
    FILE *f = fopen("C:\\t\\background.in", "ab");
    if (!f) return;
    fprintf(f, "z %d %d\n", w, h);
    fclose(f);
    for (int i = 0; i < 1000 && GetSystemMetrics(SM_CXSCREEN) != w; ++i) Sleep(20);
}

int main() {
    SetProcessDPIAware();
    const int left = (kWide - kPart) / 2, x = kWide / 2, y = kHigh / 2;
    HDC desktop = GetDC(GetDesktopWindow());
    fill(desktop, 0, 0, kWide, kHigh, 0xFFFFFF);
    fill(desktop, left, 0, x, y, 0x0000FF);
    fill(desktop, x, 0, left + kPart, y, 0x00FF00);
    fill(desktop, left, y, x, kHigh, 0xFF0000);
    fill(desktop, x, y, left + kPart, kHigh, 0x00FFFF);
    ReleaseDC(GetDesktopWindow(), desktop);
    look("wide");
    turn(kHigh, kWide);
    look("upright");
    turn(kWide, kHigh);
    look("wide again");
}
