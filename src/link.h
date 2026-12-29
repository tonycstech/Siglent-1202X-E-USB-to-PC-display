// Background reader: asks the scope for its screen again and again, over USB (VISA) or the network (port 5025).
// Posts WM_FRAME (Frame*) and WM_LINK (LinkState) to the window; wParam is the link id.
#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <deque>
#include <memory>
#include <string>
#include <vector>
#include "bmp.h"
#include "version.h"

enum { WM_FRAME = WM_APP + 1, WM_LINK };
enum LinkState { LINK_OFF, LINK_OPENING, LINK_NO_VISA, LINK_NOT_FOUND, LINK_BUSY, LINK_NO_ANSWER, LINK_BAD_PICTURE, LINK_OK };
struct Frame { std::shared_ptr<Picture> pic; std::string model; double seconds; };

static const wchar_t USB_AUTO[] = L"USB"; // name used in config.ini for "find the scope on USB"

// ---------- VISA, loaded while running so any vendor's package works ----------
struct Visa {
    typedef INT32 St; typedef UINT32 Vi;
    St (WINAPI *openRM)(Vi*) = NULL;
    St (WINAPI *open)(Vi, const char*, UINT32, UINT32, Vi*) = NULL;
    St (WINAPI *close)(Vi) = NULL;
    St (WINAPI *findRsrc)(Vi, const char*, Vi*, UINT32*, char*) = NULL;
    St (WINAPI *findNext)(Vi, char*) = NULL;
    St (WINAPI *setAttr)(Vi, UINT32, UINT_PTR) = NULL;
    St (WINAPI *getAttr)(Vi, UINT32, void*) = NULL;
    St (WINAPI *write)(Vi, const BYTE*, UINT32, UINT32*) = NULL;
    St (WINAPI *read)(Vi, BYTE*, UINT32, UINT32*) = NULL;
    St (WINAPI *clear)(Vi) = NULL; // optional
    HMODULE dll = NULL;
    std::wstring name;

    bool load() {
        if (dll) return true;
        wchar_t dir[MAX_PATH];
        const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
        if (!n || n >= MAX_PATH) return false;
        for (const wchar_t* f : {L"visa64.dll", L"visa32.dll"}) { // 64-bit packages install one or both of these names
            HMODULE m = LoadLibraryW((std::wstring(dir) + L"\\" + f).c_str());
            if (!m) continue;
            auto get = [&](auto& p, const char* s) { p = (std::remove_reference_t<decltype(p)>)(void*)GetProcAddress(m, s); return p != NULL; };
            if (get(openRM, "viOpenDefaultRM") && get(open, "viOpen") && get(close, "viClose") && get(findRsrc, "viFindRsrc") &&
                get(findNext, "viFindNext") && get(setAttr, "viSetAttribute") && get(getAttr, "viGetAttribute") &&
                get(write, "viWrite") && get(read, "viRead")) { get(clear, "viClear"); dll = m; name = f; return true; }
            FreeLibrary(m);
        }
        return false;
    }
};
enum : INT32 { VISA_MAX_CNT = 0x3FFF0006, VISA_TMO = (INT32)0xBFFF0015, VISA_BUSY = (INT32)0xBFFF0072, VISA_LOCKED = (INT32)0xBFFF000F };

// What happened lately, to find out what a real scope does. Kept in memory, and written to
// scope-log.txt next to the program only while the log is switched on in the Help menu.
class Log {
    std::deque<std::string> lines;
    DWORD start = GetTickCount();
    bool on = false;
    SRWLOCK lock = SRWLOCK_INIT; // used by the window and the reader
    void write() {
        std::vector<wchar_t> p(32768);
        GetModuleFileNameW(NULL, p.data(), (DWORD)p.size());
        std::wstring f = p.data();
        f = f.substr(0, f.find_last_of(L'\\') + 1) + L"scope-log.txt";
        HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) return;
        std::string all = "Scope Display " APP_VERSION " log\r\n";
        for (auto& s : lines) all += s;
        DWORD n;
        WriteFile(h, all.data(), (DWORD)all.size(), &n, NULL);
        CloseHandle(h);
    }
public:
    void add(const std::string& s) {
        AcquireSRWLockExclusive(&lock);
        lines.push_back(std::to_string(GetTickCount() - start) + " ms: " + s + "\r\n");
        if (lines.size() > 300) lines.pop_front();
        if (on) write();
        ReleaseSRWLockExclusive(&lock);
    }
    void enable(bool e) {
        AcquireSRWLockExclusive(&lock);
        on = e;
        if (on && !lines.empty()) write(); // includes what led up to this moment
        ReleaseSRWLockExclusive(&lock);
    }
};
static Log log_;
inline std::string hex32(INT32 v) { char b[16]; wsprintfA(b, "0x%08X", v); return b; }
inline std::string narrow(const std::wstring& w) { std::string s; for (wchar_t c : w) s += c < 128 ? (char)c : '?'; return s; }

// One connection to a scope. more() appends what has arrived and returns false when nothing came in time.
struct Transport {
    std::string error;
    bool confused = false; // an answer was cut short, so leftovers may still be on their way
    virtual ~Transport() {}
    virtual LinkState open(const std::wstring& addr, Log& log) = 0;
    virtual bool send(const char* s) = 0;
    virtual bool more(std::vector<uint8_t>& b, bool& end) = 0;
};

inline std::string ask(Transport& t, const char* q) {
    std::vector<uint8_t> b;
    bool end = false;
    if (!t.send(q)) return "";
    while (!end && b.size() < 1024 && (b.empty() || b.back() != '\n')) if (!t.more(b, end)) { t.confused = true; return ""; }
    std::string s(b.begin(), b.end());
    bool text = s.size() < 1024;
    for (char c : s) if ((unsigned char)c >= 127 || ((unsigned char)c < 32 && c && c != '\n' && c != '\r')) text = false;
    if (!text) { t.confused = true; t.error = "leftover data instead of a name"; return ""; }
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || !s.back())) s.pop_back();
    return s;
}

struct VisaTransport : Transport {
    Visa& v;
    Visa::Vi rm = 0, s = 0;
    std::vector<uint8_t> buf;
    VisaTransport(Visa& visa) : v(visa), buf(256 * 1024) {}
    ~VisaTransport() { shut(); if (rm) v.close(rm); }
    void shut() {
        if (s && confused && v.clear) v.clear(s); // empties the scope's outbox for the next try
        if (s) v.close(s);
        s = 0; confused = false;
    }

    Visa::St tryOpen(const char* r) {
        const Visa::St e = v.open(rm, r, 0, 3000, &s);
        if (e < 0) { s = 0; return e; }
        v.setAttr(s, 0x3FFF001A, 5000); // timeout
        v.setAttr(s, 0x3FFF0038, 0);    // a picture may contain any byte, so no end character
        return e;
    }
    static std::string noSerial(const std::string& r) { // USB0::vendor::product::serial::INSTR
        size_t p = r.find("::"), q;
        for (int i = 0; i < 2 && p != r.npos; i++) p = r.find("::", p + 2);
        if (r.compare(0, 3, "USB") || p == r.npos || (q = r.find("::", p + 2)) == r.npos) return r;
        return r.substr(0, p + 2) + "(serial)" + r.substr(q);
    }
    LinkState open(const std::wstring& addr, Log& log) override {
        if (!v.load()) { error = "no 64-bit VISA library in the Windows system folder"; return LINK_NO_VISA; }
        Visa::St e = v.openRM(&rm);
        if (e < 0) { rm = 0; error = "viOpenDefaultRM " + hex32(e); return LINK_NO_VISA; }
        char maker[512] = "";
        v.getAttr(rm, 0xBFFF0174, maker);
        maker[511] = 0;
        std::vector<std::string> list;
        const bool pick = addr == USB_AUTO;
        if (pick) {
            Visa::Vi f = 0;
            UINT32 n = 0;
            char d[512] = "";
            e = v.findRsrc(rm, "USB?*INSTR", &f, &n, d);
            if (e >= 0) {
                for (UINT32 i = 0; i < n; i++) {
                    if (i && v.findNext(f, d) < 0) break;
                    list.push_back(d);
                }
                v.close(f);
            }
            // Siglent's own USB ids first
            std::stable_partition(list.begin(), list.end(), [](std::string r) {
                CharUpperBuffA(&r[0], (DWORD)r.size());
                return r.find("0XF4EC") != r.npos || r.find("0XF4ED") != r.npos;
            });
        } else list.push_back(narrow(addr));
        std::string seen = narrow(v.name) + " (" + maker + "), devices:";
        for (auto& r : list) seen += " " + noSerial(r);
        LinkState worst = LINK_NOT_FOUND;
        for (auto& r : list) {
            e = tryOpen(r.c_str());
            if (e < 0) {
                seen += "; open " + hex32(e);
                worst = e == VISA_BUSY || e == VISA_LOCKED ? LINK_BUSY : worst;
                continue;
            }
            if (!pick) break;
            const std::string id = ask(*this, "*IDN?\n"); // skip a Siglent generator or another maker's instrument
            if (id.find("SDS") != id.npos) break;
            seen += id.empty() ? "; no answer " + error : "; not an SDS scope";
            if (id.empty()) worst = LINK_NO_ANSWER;
            shut();
        }
        if (!s) { error = seen; return worst; }
        log.add(seen);
        return LINK_OK;
    }
    bool send(const char* q) override {
        UINT32 n = 0;
        const Visa::St e = v.write(s, (const BYTE*)q, (UINT32)strlen(q), &n);
        if (e < 0) error = "viWrite " + hex32(e);
        return e >= 0;
    }
    bool more(std::vector<uint8_t>& b, bool& end) override {
        UINT32 n = 0;
        const Visa::St e = v.read(s, buf.data(), (UINT32)buf.size(), &n);
        if (e < 0) { error = "viRead " + hex32(e); return false; }
        if (!n) { error = "viRead gave no data"; return false; }
        b.insert(b.end(), buf.begin(), buf.begin() + n);
        end = e != VISA_MAX_CNT;
        return true;
    }
};

struct NetTransport : Transport {
    SOCKET s = INVALID_SOCKET;
    std::vector<uint8_t> buf;
    NetTransport() : buf(256 * 1024) { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); }
    ~NetTransport() { if (s != INVALID_SOCKET) closesocket(s); WSACleanup(); }
    LinkState open(const std::wstring& addr, Log& log) override {
        std::wstring host = addr, port = L"5025";
        const size_t c = host.find(L':');
        if (c != host.npos) { port = host.substr(c + 1); host.resize(c); }
        ADDRINFOW hint = {}, *ai = NULL;
        hint.ai_family = AF_INET; hint.ai_socktype = SOCK_STREAM;
        if (GetAddrInfoW(host.c_str(), port.c_str(), &hint, &ai) || !ai) { error = "address not found"; return LINK_NOT_FOUND; }
        s = socket(AF_INET, SOCK_STREAM, 0);
        u_long on = 1, off = 0;
        ioctlsocket(s, FIONBIO, &on);
        connect(s, ai->ai_addr, (int)ai->ai_addrlen);
        FreeAddrInfoW(ai);
        fd_set w, x;
        FD_ZERO(&w); FD_SET(s, &w); FD_ZERO(&x); FD_SET(s, &x);
        timeval t = {3, 0};
        if (select(0, NULL, &w, &x, &t) <= 0 || !FD_ISSET(s, &w)) { error = "no connection on port " + narrow(port); return LINK_NOT_FOUND; }
        ioctlsocket(s, FIONBIO, &off);
        DWORD ms = 5000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&ms, sizeof ms);
        BOOL one = TRUE;
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char*)&one, sizeof one);
        log.add("network connection open");
        return LINK_OK;
    }
    bool send(const char* q) override {
        const int n = (int)strlen(q);
        if (::send(s, q, n, 0) == n) return true;
        error = "send " + std::to_string(WSAGetLastError());
        return false;
    }
    bool more(std::vector<uint8_t>& b, bool& end) override {
        const int n = recv(s, (char*)buf.data(), (int)buf.size(), 0);
        if (n <= 0) { error = n ? "recv " + std::to_string(WSAGetLastError()) : "the scope closed the connection"; return false; }
        b.insert(b.end(), buf.begin(), buf.begin() + n);
        end = false; // a socket has no message ends; sizes come from the picture's header
        return true;
    }
};

class Link {
    struct State {
        HWND wnd; WPARAM id; std::wstring port; HANDLE stop;
        std::shared_ptr<std::atomic<int>> interval; // ms between pictures, 0 = as fast as possible, -1 = paused
        ~State() { CloseHandle(stop); }
        bool stopped(DWORD ms) { return WaitForSingleObject(stop, ms) == WAIT_OBJECT_0; }
    };
    std::shared_ptr<State> st;
    HANDLE thread = NULL;
    WPARAM nextId = 0;

    static double clock() {
        LARGE_INTEGER f, t;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&t);
        return (double)t.QuadPart / f.QuadPart;
    }

    static LinkState grab(Transport& t, std::vector<uint8_t>& b, BmpInfo& f) {
        b.clear();
        if (!t.send("SCDP\n")) return LINK_NO_ANSWER;
        bool end = false;
        for (;;) {
            if (!t.more(b, end)) return LINK_NO_ANSWER; // times out if the picture is cut short
            const BmpState h = bmpHeader(b, f);
            if (h == BMP_BAD) {
                std::string s = "not a picture this program knows, first bytes:";
                char x[4];
                for (size_t i = 0; i < b.size() && i < 80; i++) { wsprintfA(x, " %02X", b[i]); s += x; }
                t.error = s;
                return LINK_BAD_PICTURE;
            }
            if (h == BMP_OK && b.size() >= f.total) break;
        }
        // A line feed follows the picture. If it did not come along, the next picture's header search skips it;
        // over VISA the message must be read to its end first.
        if (dynamic_cast<VisaTransport*>(&t)) while (!end && b.size() < f.total + 1024) if (!t.more(b, end)) return LINK_NO_ANSWER;
        return LINK_OK;
    }

    // Returns the reason it ended.
    static LinkState session(State& s, Visa& visa, Log& log, std::string& why, bool& worked) {
        std::unique_ptr<Transport> t;
        if (s.port == USB_AUTO || s.port.find(L"::") != s.port.npos) t.reset(new VisaTransport(visa));
        else t.reset(new NetTransport);
        LinkState e = t->open(s.port, log);
        if (e != LINK_OK) { why = t->error; return e; }
        if (s.stopped(0)) return LINK_OFF;
        // "Siglent Technologies,SDS1202X-E,serial,firmware"
        std::string id = ask(*t, "*IDN?\n"), model, fw;
        if (id.empty()) { why = "*IDN?: " + t->error; return LINK_NO_ANSWER; }
        std::vector<std::string> part(1);
        for (char c : id) if (c == ',') part.emplace_back(); else part.back() += c;
        if (part.size() > 1) model = part[1];
        if (part.size() > 3) fw = part[3];
        log.add("scope: " + model + ", firmware " + fw);
        std::vector<uint8_t> b;
        int frames = 0;
        double next = clock();
        while (!s.stopped(0)) {
            const int every = *s.interval;
            if (every < 0) { s.stopped(50); continue; }
            const double wait = next - clock();
            if (every && wait > 0) { s.stopped((DWORD)std::min(50.0, wait * 1000 + 1)); continue; }
            const double a = clock();
            next = a + every / 1000.0;
            BmpInfo f;
            e = grab(*t, b, f);
            if (e != LINK_OK) { t->confused = true; why = "SCDP: " + t->error + " after " + std::to_string(b.size()) + " bytes"; return e; }
            auto pic = bmpDecode(b, f);
            const double c = clock();
            if (frames < 20) log.add("picture " + std::to_string(f.w) + "x" + std::to_string(f.h) + "x" + std::to_string(f.bits) + ", " +
                                     std::to_string(b.size()) + " bytes in " + std::to_string((int)((c - a) * 1000)) + " ms");
            frames++;
            worked = true;
            if (s.stopped(0)) break;
            Frame* fr = new Frame{pic, model, c - a};
            if (!PostMessageW(s.wnd, WM_FRAME, s.id, (LPARAM)fr)) delete fr;
        }
        return LINK_OFF;
    }

    static DWORD WINAPI main(LPVOID arg) {
        std::unique_ptr<std::shared_ptr<State>> own((std::shared_ptr<State>*)arg);
        State& s = **own;
        static Visa visa; // stays loaded
        Log& log = log_;
        std::string last;
        int fails = 0;
        while (!s.stopped(0)) {
            std::string why;
            bool worked = false;
            const LinkState e = session(s, visa, log, why, worked);
            if (s.stopped(0) || e == LINK_OFF) break;
            if (why != last || worked) log.add("failed: " + (last = why));
            fails = worked ? 1 : fails + 1;
            if (!worked || fails > 1) PostMessageW(s.wnd, WM_LINK, s.id, e); // a single hiccup keeps the last picture
            if (s.stopped(fails == 1 ? 200 : 1500)) break;
        }
        return 0;
    }

public:
    std::shared_ptr<std::atomic<int>> interval = std::make_shared<std::atomic<int>>(0);
    WPARAM id() const { return st ? st->id : 0; }
    std::wstring port() const { return st ? st->port : L""; }
    // Lets the picture on its way finish, so the scope is not left in the middle of an answer
    void close(DWORD wait = 6000) {
        if (st) SetEvent(st->stop);
        st.reset();
        if (thread) { WaitForSingleObject(thread, wait); CloseHandle(thread); thread = NULL; }
    }
    void open(HWND wnd, const std::wstring& port) {
        close();
        st = std::make_shared<State>();
        st->wnd = wnd; st->id = ++nextId; st->port = port; st->interval = interval;
        st->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
        auto* arg = new std::shared_ptr<State>(st);
        thread = CreateThread(NULL, 0, main, arg, 0, NULL);
        if (!thread) delete arg;
    }
};
