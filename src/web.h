// Serves the overlay to an OBS Browser source on this computer only (127.0.0.1).
//   /        scope screen in its panel      /screen   scope screen only
// The page asks for frames at its own size; the window thread renders them (WM_RENDER).
#pragma once
#include <winsock2.h>
#include <windows.h>
#include <string>
#include <vector>

enum { WM_RENDER = WM_APP + 10 };
enum { VIEW_PANEL, VIEW_SCREEN };
struct RenderJob {
    int view, w, h;
    unsigned have;            // version the page already shows
    unsigned version = 0;
    bool changed = false;
    std::vector<BYTE> rgba;
};

static const char WEB_PAGE[] = R"(<!DOCTYPE html><html><head><meta charset="utf-8"><title>Scope overlay</title>
<style>html,body{margin:0;height:100%;overflow:hidden;background:transparent}canvas{display:block;width:100vw;height:100vh}</style>
</head><body><canvas id="c"></canvas><script>
const c=document.getElementById('c'),x=c.getContext('2d'),view=location.pathname.slice(1)||'panel';let v=0;
const wait=ms=>new Promise(r=>setTimeout(r,ms));
(async()=>{for(;;){try{
 const w=Math.max(40,Math.round(innerWidth*devicePixelRatio)),h=Math.max(40,Math.round(innerHeight*devicePixelRatio));
 if(c.width!==w||c.height!==h){c.width=w;c.height=h;v=0}
 const r=await fetch(`/frame?view=${view}&w=${w}&h=${h}&v=${v}`,{cache:'no-store'});
 if(r.status===200){const b=new Uint8ClampedArray(await r.arrayBuffer());
  if(b.length===w*h*4){x.putImageData(new ImageData(b,w,h),0,0);v=r.headers.get('X-Version')}
  await new Promise(requestAnimationFrame)}
 else await wait(30)
}catch(e){x.clearRect(0,0,c.width,c.height);v=0;await wait(1000)}}})()
</script></body></html>)";

class WebServer {
    struct Conn { SOCKET s; HWND wnd; int port; };
    SOCKET ls = INVALID_SOCKET;
    HWND wnd = NULL;

    static bool sendAll(SOCKET s, const char* p, size_t n) {
        while (n) {
            int k = send(s, p, (int)min(n, (size_t)65536), 0);
            if (k <= 0) return false;
            p += k; n -= k;
        }
        return true;
    }
    static bool reply(SOCKET s, const char* status, const char* type, const char* body, size_t n, unsigned version = 0) {
        std::string h = std::string("HTTP/1.1 ") + status + "\r\nContent-Type: " + type + "\r\nCache-Control: no-store\r\n";
        if (version) h += "X-Version: " + std::to_string(version) + "\r\n";
        if (strncmp(status, "204", 3)) h += "Content-Length: " + std::to_string(n) + "\r\n";
        h += "\r\n";
        return sendAll(s, h.data(), h.size()) && sendAll(s, body, n);
    }
    static int arg(const std::string& url, const char* key) {
        size_t p = url.find(key);
        return p == url.npos ? 0 : atoi(url.c_str() + p + strlen(key));
    }

    static DWORD WINAPI serve(LPVOID a) {
        Conn c = *(Conn*)a;
        delete (Conn*)a;
        std::string in;
        char b[4096];
        for (;;) {
            size_t e;
            while ((e = in.find("\r\n\r\n")) == in.npos) {
                int k = in.size() > 32768 ? 0 : recv(c.s, b, sizeof b, 0);
                if (k <= 0) { closesocket(c.s); return 0; }
                in.append(b, k);
            }
            std::string head = in.substr(0, e + 2);
            in.erase(0, e + 4);
            const size_t sp = head.find(' '), sp2 = head.find(' ', sp + 1);
            const std::string url = sp2 == head.npos ? "" : head.substr(sp + 1, sp2 - sp - 1);
            // Only answer when addressed as this computer, so websites can't reach the scope by a trick host name
            std::string low = head;
            for (char& ch : low) ch = (char)tolower((unsigned char)ch);
            const std::string port = ":" + std::to_string(c.port) + "\r\n";
            const bool local = low.find("\r\nhost: 127.0.0.1" + port) != low.npos || low.find("\r\nhost: localhost" + port) != low.npos;
            const std::string path = url.substr(0, url.find('?'));
            bool ok;
            if (head.compare(0, 4, "GET ") || !local) ok = reply(c.s, "403 Forbidden", "text/plain", "", 0);
            else if (path == "/" || path == "/screen")
                ok = reply(c.s, "200 OK", "text/html; charset=utf-8", WEB_PAGE, sizeof WEB_PAGE - 1);
            else if (path == "/frame") {
                RenderJob j;
                j.view = url.find("view=screen") != url.npos ? VIEW_SCREEN : VIEW_PANEL;
                j.w = arg(url, "&w="); j.h = arg(url, "&h="); j.have = (unsigned)arg(url, "&v=");
                if (j.w < 40 || j.h < 40 || j.w > 3840 || j.h > 2160) ok = reply(c.s, "400 Bad Request", "text/plain", "", 0);
                else {
                    SendMessageW(c.wnd, WM_RENDER, 0, (LPARAM)&j);
                    ok = j.changed ? reply(c.s, "200 OK", "application/octet-stream", (char*)j.rgba.data(), j.rgba.size(), j.version)
                                   : reply(c.s, "204 No Content", "text/plain", "", 0);
                }
            } else ok = reply(c.s, "404 Not Found", "text/plain", "", 0);
            if (!ok) { closesocket(c.s); return 0; }
        }
    }
    static DWORD WINAPI accept_(LPVOID a) {
        WebServer& w = *(WebServer*)a;
        for (;;) {
            SOCKET s = accept(w.ls, NULL, NULL);
            if (s == INVALID_SOCKET) return 0;
            BOOL one = TRUE;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char*)&one, sizeof one);
            Conn* c = new Conn{s, w.wnd, w.port};
            HANDLE t = CreateThread(NULL, 0, serve, c, 0, NULL);
            if (t) CloseHandle(t); else { closesocket(s); delete c; }
        }
    }
public:
    int port = 0; // 0 when not running
    bool start(HWND h, int p) {
        WSADATA d;
        if (WSAStartup(MAKEWORD(2, 2), &d)) return false;
        ls = socket(AF_INET, SOCK_STREAM, 0);
        BOOL one = TRUE;
        setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char*)&one, sizeof one);
        sockaddr_in a = {};
        a.sin_family = AF_INET; a.sin_port = htons((u_short)p); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(ls, (sockaddr*)&a, sizeof a) || listen(ls, 16)) { closesocket(ls); return false; }
        wnd = h; port = p;
        HANDLE t = CreateThread(NULL, 0, accept_, this, 0, NULL);
        if (t) CloseHandle(t);
        return true;
    }
};
