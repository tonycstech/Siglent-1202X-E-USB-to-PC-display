// Scope Display: shows the screen of a Siglent SDS1202X-E oscilloscope for streaming.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <objidl.h>
#include <algorithm>
using std::min; using std::max;
#include <gdiplus.h>
#include <deque>
#include "link.h"
#include "web.h"
using namespace Gdiplus;

enum { WM_PRESENT = WM_APP + 20 };
enum {
    ID_PANEL = 100, ID_TOPMOST, ID_CLEAN, ID_PAUSE, ID_BACKCOLOR, ID_FRAMECOLOR, ID_DARK, ID_GREEN, ID_ACTUAL,
    ID_REMPOS, ID_AUTOCON, ID_DISCONNECT, ID_EXIT, ID_LOG, ID_VERSION, ID_USB, ID_LAST, ID_ADDRESS,
    ID_RATE = 200, ID_TRANS = 220, ID_OUTLINE = 240
};
static const int TRANS[] = {0, 25, 50, 75, 100};
static const wchar_t* const TRANS_NAMES[] = {L"0% (solid)", L"25%", L"50%", L"75%", L"100% (no background)"};
static const wchar_t* const OUTLINE_NAMES[] = {L"Off", L"Thin", L"Thick"};
static const int RATES[] = {0, 1000, 2000, 5000};
static const wchar_t* const RATE_NAMES[] = {L"As fast as possible", L"Every second", L"Every 2 seconds", L"Every 5 seconds"};
enum { NRATES = 4 };
static const wchar_t APP[] = L"Scope Display";

// ---------- settings ----------
struct Config {
    std::wstring file, port = USB_AUTO, address;
    bool rememberPos = true, autoConnect = true, panel = true, topmost = false, clean = false;
    int x = 0, y = 0, w = 0, h = 0;
    COLORREF back = RGB(14, 17, 22), frame = RGB(63, 169, 245);
    int transparency = 50, outline = 1, every = 0, webPort = 6162;
    bool log = false;
    bool warned = false;

    int num(const wchar_t* s, const wchar_t* k, int d) { return (int)GetPrivateProfileIntW(s, k, d, file.c_str()); }
    std::wstring str(const wchar_t* s, const wchar_t* k, const wchar_t* d) {
        wchar_t b[512];
        GetPrivateProfileStringW(s, k, d, b, 512, file.c_str());
        return b;
    }
    COLORREF color(const wchar_t* k, COLORREF d) {
        unsigned r, g, b;
        return swscanf(str(L"Display", k, L"").c_str(), L"#%2x%2x%2x", &r, &g, &b) == 3 ? RGB(r, g, b) : d;
    }
    void put(const wchar_t* s, const wchar_t* k, const std::wstring& v) {
        if (!WritePrivateProfileStringW(s, k, v.c_str(), file.c_str()) && !warned) {
            warned = true;
            MessageBoxW(NULL, (L"Settings can't be saved to\n" + file +
                L"\n\nMove the program to a folder you can write to, such as Documents.").c_str(), APP, MB_ICONWARNING);
        }
    }
    void put(const wchar_t* s, const wchar_t* k, int v) { put(s, k, std::to_wstring(v)); }
    static std::wstring hex(COLORREF c) {
        wchar_t b[16];
        wsprintfW(b, L"#%02X%02X%02X", GetRValue(c), GetGValue(c), GetBValue(c));
        return b;
    }
    void load() {
        std::vector<wchar_t> p(32768);
        GetModuleFileNameW(NULL, p.data(), (DWORD)p.size());
        file = p.data();
        const std::wstring dir = file.substr(0, file.find_last_of(L'\\') + 1), mine = dir + L"Siglent config.ini";
        // Version 1.0 used config.ini, a name the multimeter app used too. LastDevice is only in this app's file,
        // LastPort only in the other's. If both wrote to one file, only the connection is surely ours.
        file = mine;
        if (GetFileAttributesW(mine.c_str()) == INVALID_FILE_ATTRIBUTES) {
            file = dir + L"config.ini";
            const bool ours = !str(L"Connection", L"LastDevice", L"").empty(), shared = !str(L"Connection", L"LastPort", L"").empty();
            if (ours && !shared) read();
            else if (ours) { port = str(L"Connection", L"LastDevice", USB_AUTO); address = str(L"Connection", L"Address", L""); }
            file = mine;
            save();
        } else read();
    }
    void read() {
        port = str(L"Connection", L"LastDevice", USB_AUTO);
        address = str(L"Connection", L"Address", L"");
        log = num(L"Log", L"Enabled", 0);
        autoConnect = num(L"Connection", L"AutoConnect", 1);
        every = num(L"Connection", L"RefreshEveryMs", 0);
        if (std::find(std::begin(RATES), std::end(RATES), every) == std::end(RATES)) every = 0;
        rememberPos = num(L"Window", L"RememberPosition", 1);
        if (rememberPos) {
            x = num(L"Window", L"X", 0); y = num(L"Window", L"Y", 0);
            w = num(L"Window", L"Width", 0); h = num(L"Window", L"Height", 0);
        }
        topmost = num(L"Window", L"AlwaysOnTop", 0);
        clean = num(L"Window", L"HideFrame", 0);
        panel = num(L"Display", L"Panel", 1);
        back = color(L"BackColor", back);
        frame = color(L"FrameColor", frame);
        transparency = max(0, min(100, num(L"Display", L"Transparency", 50)));
        outline = max(0, min(2, num(L"Display", L"Outline", 1)));
        webPort = num(L"OBS", L"Port", 6162);
    }
    void save() {
        put(L"Connection", L"LastDevice", port);
        put(L"Connection", L"Address", address);
        put(L"Connection", L"AutoConnect", autoConnect);
        put(L"Connection", L"RefreshEveryMs", every);
        put(L"Window", L"RememberPosition", rememberPos);
        if (rememberPos && w > 0) {
            put(L"Window", L"X", x); put(L"Window", L"Y", y);
            put(L"Window", L"Width", w); put(L"Window", L"Height", h);
        }
        put(L"Window", L"AlwaysOnTop", topmost);
        put(L"Window", L"HideFrame", clean);
        put(L"Display", L"Panel", panel);
        put(L"Display", L"BackColor", hex(back));
        put(L"Display", L"FrameColor", hex(frame));
        put(L"Display", L"Transparency", transparency);
        put(L"Display", L"Outline", outline);
        put(L"OBS", L"Port", webPort);
        put(L"Log", L"Enabled", log);
    }
};

// ---------- state ----------
static Config cfg;
static Link link_;
static WebServer web;
static LinkState state = LINK_OFF;
static std::shared_ptr<Picture> pic;   // the newest scope screen
static std::wstring model;
static bool paused = false;
static std::deque<double> arrivals;
static HWND wnd;
static HMENU menu;
static unsigned version = 1;           // goes up whenever anything visible changes

static double now() {
    static LARGE_INTEGER f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x; }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / f.QuadPart;
}
static Color col(COLORREF c, int a = 255) { return Color((BYTE)a, GetRValue(c), GetGValue(c), GetBValue(c)); }
static COLORREF contrast(COLORREF c) {
    return GetRValue(c) * 3 + GetGValue(c) * 6 + GetBValue(c) > 1100 ? RGB(0, 0, 0) : RGB(255, 255, 255);
}

// ---------- drawing ----------
// The scope's black becomes see-through; everything drawn on it stays solid, with an optional black edge.
static std::vector<DWORD> keyed; // premultiplied
static unsigned keyedFor = 0;
static void keyPicture() {
    if (keyedFor == version || !pic) return;
    keyedFor = version;
    const int w = pic->w, h = pic->h, n = w * h, r = cfg.outline;
    std::vector<BYTE> ink(n), edge;
    for (int i = 0; i < n; i++) {
        const uint32_t p = pic->px[i];
        const int m = max(p >> 16 & 255, max(p >> 8 & 255, p & 255));
        ink[i] = (BYTE)min(255, max(0, m - 8) * 6); // black 0, the menu boxes' gray and up solid
    }
    if (r) { // spread the bright pixels sideways, then up and down
        std::vector<BYTE> a(n);
        edge.resize(n);
        for (int i = 0; i < n; i++) { const uint32_t p = pic->px[i]; edge[i] = max(p >> 16 & 255, max(p >> 8 & 255, p & 255)) > 110 ? 255 : 0; }
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            BYTE v = 0;
            for (int k = max(0, x - r); k <= min(w - 1, x + r); k++) v |= edge[y * w + k];
            a[y * w + x] = v;
        }
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            BYTE v = 0;
            for (int k = max(0, y - r); k <= min(h - 1, y + r); k++) v |= a[k * w + x];
            edge[y * w + x] = v;
        }
    }
    keyed.resize(n);
    for (int i = 0; i < n; i++) {
        const DWORD k = ink[i], p = pic->px[i], a = r ? max<DWORD>(k, edge[i]) : k;
        keyed[i] = a << 24 | (p >> 16 & 255) * k / 255 << 16 | (p >> 8 & 255) * k / 255 << 8 | (p & 255) * k / 255;
    }
}

static float label(Graphics& g, const std::wstring& s, float px, RectF r, StringAlignment ha, COLORREF c) {
    if (px < 4 || s.empty()) return 0;
    static FontFamily segoe(L"Segoe UI");
    const FontFamily* ff = segoe.IsAvailable() ? &segoe : FontFamily::GenericSansSerif();
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(StringFormatFlagsNoClip);
    sf.SetAlignment(ha);
    sf.SetLineAlignment(StringAlignmentCenter);
    GraphicsPath p;
    p.AddString(s.c_str(), -1, ff, FontStyleBold, px, r, &sf);
    if (cfg.outline) {
        Pen pen(col(contrast(c)), max(1.6f, px * (cfg.outline == 1 ? 0.12f : 0.24f)));
        pen.SetLineJoin(LineJoinRound);
        g.DrawPath(&pen, &p);
    }
    SolidBrush b(col(c));
    g.FillPath(&b, &p);
    RectF box;
    p.GetBounds(&box);
    return box.Width;
}

static std::wstring statusText() {
    const bool usb = link_.port() == USB_AUTO;
    const std::wstring p = usb ? L"USB" : link_.port();
    const std::wstring details = cfg.log ? L"Details are in scope-log.txt" : L"Help > Write log file saves the details";
    switch (state) {
        case LINK_OPENING: return L"Connecting to the scope (" + p + L")...";
        case LINK_NO_VISA: return L"VISA was not found on this PC.\nInstall the 64-bit VISA package.";
        case LINK_NOT_FOUND: return usb ? L"No Siglent scope found on USB, retrying...\nIs it on, and plugged in at its rear USB port?"
                                        : L"Can't reach " + p + L", retrying...";
        case LINK_BUSY: return L"The scope is in use by another program";
        case LINK_NO_ANSWER: return L"The scope does not answer, retrying...\n" + details;
        case LINK_BAD_PICTURE: return L"The scope's picture can't be read.\n" + details;
        case LINK_OK: return L"";
        default: return L"Disconnected\nPick the scope in the Connection menu";
    }
}

// Sizes at 1:1: the scope picture is 800 x 480, and with its panel 820 x 526
static const float PIC_W = 800, PIC_H = 480, PANEL_W = 820, PANEL_H = 526, HEAD = 35, SIDE = 10;

static void draw(Graphics& g, int w, int h, bool panel) {
    const float bw = panel ? PANEL_W : PIC_W, bh = panel ? PANEL_H : PIC_H;
    const float k = min(w / bw, h / bh);
    const RectF all(floorf((w - bw * k) / 2), floorf((h - bh * k) / 2), bw * k, bh * k);
    RectF p = all;
    SolidBrush fill(col(cfg.back, 255 - cfg.transparency * 255 / 100));
    if (panel) {
        const float line = max(1.5f, 2.2f * k), o = line / 2 + 0.5f, d = 26 * k;
        const RectF r(all.X + o, all.Y + o, all.Width - 2 * o, all.Height - 2 * o);
        GraphicsPath path;
        path.AddArc(r.X, r.Y, d, d, 180, 90);
        path.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
        path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
        path.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
        path.CloseFigure();
        if (cfg.transparency < 100) g.FillPath(&fill, &path);
        Pen pen(col(cfg.frame), line);
        g.DrawPath(&pen, &path);
        p = RectF(all.X + roundf(SIDE * k), all.Y + roundf(HEAD * k), PIC_W * k, PIC_H * k);
        const RectF head(all.X + 16 * k, all.Y + 3 * k, all.Width - 32 * k, (HEAD - 4) * k);
        label(g, L"OSCILLOSCOPE", 17 * k, head, StringAlignmentNear, cfg.frame);
        label(g, paused && pic ? L"PAUSED" : model, 13 * k, head, StringAlignmentFar, cfg.frame);
    } else if (cfg.transparency < 100) g.FillRectangle(&fill, p);

    if (!pic) {
        label(g, statusText(), 22 * k, p, StringAlignmentCenter, contrast(cfg.back) == RGB(0, 0, 0) ? RGB(20, 24, 30) : RGB(235, 240, 246));
        return;
    }
    keyPicture();
    Bitmap b(pic->w, pic->h, pic->w * 4, PixelFormat32bppPARGB, (BYTE*)keyed.data());
    // Keep the shape of the picture, should another model send a different size
    const float s = min(p.Width / pic->w, p.Height / pic->h);
    RectF to(p.X + (p.Width - pic->w * s) / 2, p.Y + (p.Height - pic->h * s) / 2, pic->w * s, pic->h * s);
    if (fabsf(s - 1) < 0.002f) { // 1:1 stays pixel for pixel
        to.X = roundf(to.X); to.Y = roundf(to.Y); to.Width = (float)pic->w; to.Height = (float)pic->h;
        g.SetInterpolationMode(InterpolationModeNearestNeighbor);
    } else g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    ImageAttributes at;
    at.SetWrapMode(WrapModeTileFlipXY); // no pale edge around the scaled picture
    g.DrawImage(&b, to, 0, 0, (float)pic->w, (float)pic->h, UnitPixel, &at);
}

struct Surface { // off-screen picture with transparency (premultiplied)
    HDC dc = NULL; HBITMAP bmp = NULL; HGDIOBJ old = NULL; DWORD* bits = NULL; int w = 0, h = 0;
    unsigned drawn = 0;
    void fit(int nw, int nh) {
        if (w == nw && h == nh) return;
        if (dc) { SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc); }
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = w = nw; bi.bmiHeader.biHeight = -(h = nh);
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
        dc = CreateCompatibleDC(NULL);
        bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void**)&bits, NULL, 0);
        old = SelectObject(dc, bmp);
        drawn = 0;
    }
    // backdrop: checkerboard, which stands for "see-through" in a normal window
    void render(int nw, int nh, bool panel, bool backdrop) {
        fit(nw, nh);
        if (!bits || drawn == version) return;
        Bitmap b(w, h, w * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Graphics g(&b);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        g.Clear(cfg.transparency ? Color(0, 0, 0, 0) : col(cfg.back));
        if (backdrop && cfg.transparency) {
            HatchBrush hb(HatchStyleLargeCheckerBoard, Color(255, 70, 74, 80), Color(255, 92, 96, 102));
            g.FillRectangle(&hb, 0, 0, w, h);
        }
        draw(g, w, h, panel);
        g.Flush(FlushIntentionSync);
        drawn = version;
    }
};
static Surface winSurface, webSurface[2];

// Without title bar and menu the window itself is see-through
static void presentLayered() {
    RECT r;
    GetWindowRect(wnd, &r);
    const int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0 || IsIconic(wnd)) return;
    winSurface.render(w, h, cfg.panel, false);
    DWORD* p = winSurface.bits;
    if (!p) return;
    for (int i = 0; i < w * h; i++) if (!(p[i] >> 24)) p[i] = 0x01000000; // fully clear pixels would let clicks through
    POINT zero = {0, 0};
    SIZE sz = {w, h};
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(wnd, NULL, NULL, &sz, winSurface.dc, &zero, 0, &bf, ULW_ALPHA);
}
static void renderJob(RenderJob& j) {
    j.version = version;
    if (j.have == version) return;
    Surface& c = webSurface[j.view];
    c.render(j.w, j.h, j.view == VIEW_PANEL, false);
    if (!c.bits) return;
    const size_t n = (size_t)j.w * j.h;
    j.rgba.resize(n * 4);
    BYTE* o = j.rgba.data();
    for (size_t i = 0; i < n; i++, o += 4) {
        const DWORD p = c.bits[i], a = p >> 24;
        DWORD R = p >> 16 & 255, G = p >> 8 & 255, B = p & 255;
        if (a && a < 255) { R = min(255ul, (R * 255 + a / 2) / a); G = min(255ul, (G * 255 + a / 2) / a); B = min(255ul, (B * 255 + a / 2) / a); }
        o[0] = (BYTE)R; o[1] = (BYTE)G; o[2] = (BYTE)B; o[3] = (BYTE)a;
    }
    j.changed = true;
}

// ---------- actions ----------
static bool presentPosted = false;
static void redraw() {
    version++;
    if (!cfg.clean) InvalidateRect(wnd, NULL, FALSE);
    else if (!presentPosted) presentPosted = PostMessageW(wnd, WM_PRESENT, 0, 0);
}
static void applyRate() { *link_.interval = paused ? -1 : cfg.every; }
static void showTitle(double seconds) { // measured rate, averaged over the last few pictures
    if (state != LINK_OK || arrivals.size() < 2) { SetWindowTextW(wnd, paused ? L"Scope Display - paused" : APP); return; }
    const double rate = (arrivals.size() - 1) / max(0.001, arrivals.back() - arrivals.front());
    wchar_t b[120];
    swprintf(b, 120, L"%ls - %.1f pictures/s (each takes %.2f s)", APP, rate, seconds);
    SetWindowTextW(wnd, b);
}
static void setState(LinkState s) {
    state = s;
    if (s != LINK_OK) { pic.reset(); arrivals.clear(); model.clear(); showTitle(0); }
    redraw();
}
static void onFrame(Frame& f) {
    state = LINK_OK;
    arrivals.push_back(now());
    while (arrivals.size() > 8) arrivals.pop_front();
    if (paused) return; // was on its way when Pause was pressed
    pic = f.pic;
    model = std::wstring(f.model.begin(), f.model.end());
    showTitle(f.seconds);
    redraw();
}
static void connectTo(const std::wstring& port) {
    if (port != cfg.port) { cfg.port = port; cfg.save(); }
    paused = false;
    applyRate();
    const HCURSOR c = SetCursor(LoadCursor(NULL, IDC_WAIT));
    link_.open(wnd, port);
    SetCursor(c);
    setState(LINK_OPENING);
}
static void capturePos() {
    WINDOWPLACEMENT p = {sizeof p};
    if (!GetWindowPlacement(wnd, &p)) return;
    RECT r = p.rcNormalPosition;
    cfg.x = r.left; cfg.y = r.top; cfg.w = r.right - r.left; cfg.h = r.bottom - r.top;
}
static void applyFrame() {
    const LONG frame = WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    LONG st = GetWindowLongW(wnd, GWL_STYLE);
    SetWindowLongW(wnd, GWL_STYLE, cfg.clean ? (st & ~frame) | WS_POPUP : (st & ~WS_POPUP) | frame);
    LONG ex = GetWindowLongW(wnd, GWL_EXSTYLE);
    SetWindowLongW(wnd, GWL_EXSTYLE, cfg.clean ? ex | WS_EX_LAYERED : ex & ~WS_EX_LAYERED);
    SetMenu(wnd, cfg.clean ? NULL : menu);
    SetWindowPos(wnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    redraw();
}
static void applyTopmost() {
    SetWindowPos(wnd, cfg.topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}
static void actualSize() { // scope pixels 1:1
    RECT r = {0, 0, (LONG)(cfg.panel ? PANEL_W : PIC_W), (LONG)(cfg.panel ? PANEL_H : PIC_H)};
    if (!cfg.clean) AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, TRUE);
    ShowWindow(wnd, SW_RESTORE);
    SetWindowPos(wnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}
static bool pickColor(COLORREF& c) {
    static COLORREF custom[16];
    CHOOSECOLORW cc = {sizeof cc};
    cc.hwndOwner = wnd; cc.rgbResult = c; cc.lpCustColors = custom; cc.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (!ChooseColorW(&cc)) return false;
    c = cc.rgbResult;
    return true;
}
static INT_PTR CALLBACK addressProc(HWND d, UINT m, WPARAM w, LPARAM) {
    if (m == WM_INITDIALOG) { SetDlgItemTextW(d, 10, cfg.address.c_str()); return TRUE; }
    if (m != WM_COMMAND) return FALSE;
    if (LOWORD(w) == IDCANCEL) { EndDialog(d, 0); return TRUE; }
    if (LOWORD(w) != IDOK) return FALSE;
    wchar_t b[256];
    GetDlgItemTextW(d, 10, b, 256);
    std::wstring s = b;
    while (!s.empty() && iswspace(s.back())) s.pop_back();
    while (!s.empty() && iswspace(s.front())) s.erase(0, 1);
    if (s.empty()) return TRUE;
    cfg.address = s;
    EndDialog(d, 1);
    return TRUE;
}

static void buildMenu() {
    menu = CreateMenu();
    HMENU con = CreatePopupMenu(), view = CreatePopupMenu(), opt = CreatePopupMenu(), help = CreatePopupMenu();
    HMENU trans = CreatePopupMenu(), outl = CreatePopupMenu(), rate = CreatePopupMenu();
    AppendMenuW(con, MF_STRING, ID_USB, L"&USB (finds the scope)");
    AppendMenuW(con, MF_STRING, ID_LAST, L"-");
    AppendMenuW(con, MF_STRING, ID_ADDRESS, L"&Network or other address...");
    AppendMenuW(con, MF_SEPARATOR, 0, NULL);
    AppendMenuW(con, MF_STRING, ID_DISCONNECT, L"&Disconnect");
    AppendMenuW(con, MF_STRING, ID_EXIT, L"E&xit");
    for (int i = 0; i < 5; i++) AppendMenuW(trans, MF_STRING, ID_TRANS + i, TRANS_NAMES[i]);
    for (int i = 0; i < 3; i++) AppendMenuW(outl, MF_STRING, ID_OUTLINE + i, OUTLINE_NAMES[i]);
    for (int i = 0; i < NRATES; i++) AppendMenuW(rate, MF_STRING, ID_RATE + i, RATE_NAMES[i]);
    AppendMenuW(view, MF_STRING, ID_PAUSE, L"&Pause\tSpace");
    AppendMenuW(view, MF_POPUP, (UINT_PTR)rate, L"&Refresh");
    AppendMenuW(view, MF_SEPARATOR, 0, NULL);
    AppendMenuW(view, MF_STRING, ID_PANEL, L"Show &frame and title\tF");
    AppendMenuW(view, MF_STRING, ID_ACTUAL, L"&Actual size\t1");
    AppendMenuW(view, MF_STRING, ID_CLEAN, L"&Hide title bar and menu\tF11");
    AppendMenuW(view, MF_STRING, ID_TOPMOST, L"Always on &top\tT");
    AppendMenuW(view, MF_SEPARATOR, 0, NULL);
    AppendMenuW(view, MF_POPUP, (UINT_PTR)trans, L"Background trans&parency");
    AppendMenuW(view, MF_POPUP, (UINT_PTR)outl, L"&Outline");
    AppendMenuW(view, MF_STRING, ID_BACKCOLOR, L"&Background color...");
    AppendMenuW(view, MF_STRING, ID_FRAMECOLOR, L"Fra&me color...");
    AppendMenuW(view, MF_STRING, ID_DARK, L"&Dark colors");
    AppendMenuW(view, MF_STRING, ID_GREEN, L"Gr&een screen colors");
    AppendMenuW(opt, MF_STRING, ID_REMPOS, L"Remember window &position");
    AppendMenuW(opt, MF_STRING, ID_AUTOCON, L"&Auto-connect to last scope");
    AppendMenuW(help, MF_STRING, ID_LOG, L"Write &log file (scope-log.txt)");
    AppendMenuW(help, MF_SEPARATOR, 0, NULL);
    AppendMenuW(help, MF_STRING | MF_GRAYED, ID_VERSION, L"Scope Display, version " APP_VERSION);
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)con, L"&Connection");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)view, L"&View");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)opt, L"&Options");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)help, L"&Help");
}
static void refreshMenu() {
    auto check = [](int id, bool on) { CheckMenuItem(menu, id, on ? MF_CHECKED : MF_UNCHECKED); };
    const std::wstring active = link_.port();
    ModifyMenuW(menu, ID_LAST, MF_BYCOMMAND | MF_STRING | (cfg.address.empty() ? MF_GRAYED : 0), ID_LAST,
                cfg.address.empty() ? L"(no other address yet)" : cfg.address.c_str());
    check(ID_USB, active == USB_AUTO);
    check(ID_LAST, !active.empty() && active == cfg.address);
    EnableMenuItem(menu, ID_DISCONNECT, active.empty() ? MF_GRAYED : MF_ENABLED);
    EnableMenuItem(menu, ID_PAUSE, state == LINK_OK ? MF_ENABLED : MF_GRAYED);
    check(ID_PAUSE, paused); check(ID_PANEL, cfg.panel); check(ID_TOPMOST, cfg.topmost); check(ID_CLEAN, cfg.clean);
    check(ID_LOG, cfg.log); check(ID_REMPOS, cfg.rememberPos); check(ID_AUTOCON, cfg.autoConnect);
    for (int i = 0; i < 5; i++) check(ID_TRANS + i, cfg.transparency == TRANS[i]);
    for (int i = 0; i < 3; i++) check(ID_OUTLINE + i, cfg.outline == i);
    for (int i = 0; i < NRATES; i++) check(ID_RATE + i, cfg.every == RATES[i]);
}
static void contextMenu(int x, int y) {
    HMENU m = CreatePopupMenu();
    static const wchar_t* const names[] = {L"&Connection", L"&View", L"&Options", L"&Help"};
    for (int i = 0; i < 4; i++) AppendMenuW(m, MF_POPUP, (UINT_PTR)GetSubMenu(menu, i), names[i]);
    TrackPopupMenu(m, TPM_RIGHTBUTTON, x, y, 0, wnd, NULL);
    for (int i = 0; i < 4; i++) RemoveMenu(m, 0, MF_BYPOSITION); // the submenus belong to the menu bar
    DestroyMenu(m);
}
static void command(int id) {
    if (id >= ID_TRANS && id < ID_TRANS + 5) cfg.transparency = TRANS[id - ID_TRANS];
    else if (id >= ID_OUTLINE && id < ID_OUTLINE + 3) cfg.outline = id - ID_OUTLINE;
    else if (id >= ID_RATE && id < ID_RATE + NRATES) { cfg.every = RATES[id - ID_RATE]; applyRate(); arrivals.clear(); }
    else switch (id) {
        case ID_USB: connectTo(USB_AUTO); return;
        case ID_LAST: if (!cfg.address.empty()) connectTo(cfg.address); return;
        case ID_ADDRESS:
            if (DialogBoxParamW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(2), wnd, addressProc, 0) == 1) connectTo(cfg.address);
            return;
        case ID_PAUSE:
            if (state != LINK_OK) return;
            paused = !paused; applyRate(); arrivals.clear(); showTitle(0); redraw();
            return;
        case ID_PANEL: cfg.panel = !cfg.panel; break;
        case ID_ACTUAL: actualSize(); break;
        case ID_TOPMOST: cfg.topmost = !cfg.topmost; applyTopmost(); break;
        case ID_CLEAN: cfg.clean = !cfg.clean; applyFrame(); break;
        case ID_BACKCOLOR: if (!pickColor(cfg.back)) return; break;
        case ID_FRAMECOLOR: if (!pickColor(cfg.frame)) return; break;
        case ID_LOG: cfg.log = !cfg.log; log_.enable(cfg.log); break;
        case ID_DARK: cfg.back = RGB(14, 17, 22); cfg.frame = RGB(63, 169, 245); break;
        case ID_GREEN: cfg.back = RGB(0, 255, 0); cfg.frame = RGB(255, 255, 255); cfg.transparency = 0; break; // for a chroma key
        case ID_REMPOS: cfg.rememberPos = !cfg.rememberPos; break;
        case ID_AUTOCON: cfg.autoConnect = !cfg.autoConnect; break;
        case ID_DISCONNECT: paused = false; link_.close(); setState(LINK_OFF); return;
        case ID_EXIT: SendMessageW(wnd, WM_CLOSE, 0, 0); return;
        default: return;
    }
    capturePos();
    cfg.save();
    redraw();
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_FRAME: {
            std::unique_ptr<Frame> f((Frame*)l);
            if (w == link_.id()) onFrame(*f);
            return 0;
        }
        case WM_LINK:
            if (w == link_.id()) { if (paused) { paused = false; applyRate(); } setState((LinkState)l); }
            return 0;
        case WM_PRESENT: presentPosted = false; if (cfg.clean) presentLayered(); return 0;
        case WM_RENDER: renderJob(*(RenderJob*)l); return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT r;
            GetClientRect(h, &r);
            if (!cfg.clean && r.right > 0 && r.bottom > 0) {
                winSurface.render(r.right, r.bottom, cfg.panel, true);
                BitBlt(dc, 0, 0, r.right, r.bottom, winSurface.dc, 0, 0, SRCCOPY);
            }
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_SIZE: redraw(); return 0;
        case WM_GETMINMAXINFO: ((MINMAXINFO*)l)->ptMinTrackSize = {240, 160}; return 0;
        case WM_INITMENUPOPUP: refreshMenu(); return 0;
        case WM_COMMAND: command(LOWORD(w)); return 0;
        case WM_CONTEXTMENU: {
            POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (l == -1) { p = {20, 20}; ClientToScreen(h, &p); }
            contextMenu(p.x, p.y);
            return 0;
        }
        case WM_KEYDOWN:
            switch (w) {
                case VK_SPACE: command(ID_PAUSE); break;
                case 'F': command(ID_PANEL); break;
                case 'T': command(ID_TOPMOST); break;
                case '1': command(ID_ACTUAL); break;
                case VK_F11: command(ID_CLEAN); break;
                case VK_ESCAPE: if (cfg.clean) command(ID_CLEAN); break;
            }
            return 0;
        case WM_LBUTTONDBLCLK: command(ID_CLEAN); return 0;
        case WM_LBUTTONDOWN: // drag the window from anywhere
            ReleaseCapture();
            SendMessageW(h, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            return 0;
        case WM_NCLBUTTONDBLCLK:
            if (cfg.clean) { command(ID_CLEAN); return 0; }
            break;
        case WM_NCHITTEST:
            if (cfg.clean) { // edges still resize without a frame
                RECT r;
                GetWindowRect(h, &r);
                const int e = 8, x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
                const int cx = x < r.left + e ? 0 : x >= r.right - e ? 2 : 1, cy = y < r.top + e ? 0 : y >= r.bottom - e ? 2 : 1;
                static const int hit[3][3] = {{HTTOPLEFT, HTTOP, HTTOPRIGHT}, {HTLEFT, HTCLIENT, HTRIGHT}, {HTBOTTOMLEFT, HTBOTTOM, HTBOTTOMRIGHT}};
                return hit[cy][cx];
            }
            break;
        case WM_EXITSIZEMOVE: capturePos(); cfg.save(); return 0;
        case WM_ENDSESSION: if (w) { capturePos(); cfg.save(); } return 0;
        case WM_CLOSE:
            capturePos();
            cfg.save();
            ShowWindow(h, SW_HIDE); // gone at once; the last picture finishes first
            link_.close();
            DestroyWindow(h);
            return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int show) {
    GdiplusStartupInput gi;
    ULONG_PTR tok;
    GdiplusStartup(&tok, &gi, NULL);
    cfg.load();
    log_.enable(cfg.log);
    buildMenu();

    WNDCLASSEXW wc = {sizeof wc};
    wc.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = L"ScopeDisplay";
    RegisterClassExW(&wc);

    RECT r = {0, 0, (LONG)PANEL_W, (LONG)PANEL_H};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, TRUE);
    wnd = CreateWindowExW(0, wc.lpszClassName, APP, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                          r.right - r.left, r.bottom - r.top, NULL, menu, inst, NULL);
    if (!wnd) return 1;
    if (cfg.clean) applyFrame();
    if (cfg.w >= 200 && cfg.h >= 120) {
        WINDOWPLACEMENT p = {sizeof p};
        p.showCmd = SW_HIDE;
        p.rcNormalPosition = {cfg.x, cfg.y, cfg.x + cfg.w, cfg.y + cfg.h};
        // Ignore a saved position on a monitor that is no longer there
        if (MonitorFromRect(&p.rcNormalPosition, MONITOR_DEFAULTTONULL)) SetWindowPlacement(wnd, &p);
    }
    if (cfg.topmost) applyTopmost();
    ShowWindow(wnd, show);
    web.start(wnd, cfg.webPort);
    redraw();
    if (cfg.autoConnect) connectTo(cfg.port);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    GdiplusShutdown(tok);
    return 0;
}
