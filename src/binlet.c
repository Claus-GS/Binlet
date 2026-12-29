/* Binlet: desktop icon groups with as little resident cost as possible.
 *
 * One exe, two roles:
 *   resident  (no verb, or /boot)  draws the bins, then blocks in one wait.
 *                                  Loads only kernel32, user32 and gdi32.
 *   helper    (/icons, /menu, ...) a short-lived copy that does anything that
 *                                  needs the Windows shell, then exits.
 *
 * A bin is a real folder: %USERPROFILE%\Bins\<name>.
 * Built without a C runtime. See build.sh.
 */
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <exdisp.h>
#include <servprov.h>
#include <knownfolders.h>

static const GUID __attribute__((unused)) top_browser = { 0x4c96be40, 0x915c, 0x11cf, { 0x99, 0xd3, 0x00, 0xaa, 0x00, 0x4a, 0xe8, 0x37 } };   /* SID_STopLevelBrowser */

/* ---------- small runtime ---------- */
void *memset(void *d, int c, size_t n) { void *r = d; __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory"); return r; }
void *memcpy(void *d, const void *s, size_t n) { void *r = d; __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) :: "memory"); return r; }

static void *xalloc(SIZE_T n) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n); }
static void xfree(void *p) { if (p) HeapFree(GetProcessHeap(), 0, p); }
static BOOL same(const WCHAR *a, const WCHAR *b) { return CompareStringOrdinal(a, -1, b, -1, TRUE) == CSTR_EQUAL; }

/* The two words people see. */
#define APP        L"Binlet"
#define FOLDER     L"Bins"                 /* in the user folder; holds one folder per bin, whatever the app is called */
#define GROUP      L"bin"
#define HOST_CLASS L"BinsHost"
#define BOX_CLASS  L"BinsBox"
#define MAXF 60
#define NAMELEN 128

enum { M_ICONS = WM_APP + 1, M_UNWATCH, M_SYNC, M_CMD, M_TRAY };
enum { C_NEW = 1, C_RENAME, C_ROLL, C_REMOVE, C_FOLDER, C_BOOT, C_EXIT, C_SORT, C_UNDO, C_HIDE, C_SHOW, C_CLICK, C_BACK, C_FILL, C_TINT = 20, C_ITEM = 0x100 };
enum { T_SYNC = 1, T_ATTACH, T_REWATCH, T_LASSO };

static HINSTANCE inst;
static WCHAR exe[MAX_PATH], root[MAX_PATH], cachedir[MAX_PATH], ini[MAX_PATH];

/* ---------- paths ---------- */

/* Joins with a bound. Leaves out empty on failure, which every caller and every
 * safety check treats as "refuse". */
static BOOL join(WCHAR out[MAX_PATH], const WCHAR *dir, const WCHAR *name)
{
    int a = lstrlenW(dir), b = lstrlenW(name);
    out[0] = 0;
    if (!a || !b || a + b + 2 > MAX_PATH) return FALSE;
    memcpy(out, dir, a * 2);
    if (out[a - 1] != '\\') out[a++] = '\\';
    memcpy(out + a, name, (b + 1) * 2);
    return TRUE;
}

static const WCHAR *leaf(const WCHAR *p)
{
    const WCHAR *l = p;
    for (; *p; p++) if (*p == '\\' || *p == '/') l = p + 1;
    return l;
}

/* Splits an absolute path. Fails for anything empty, relative, a drive root,
 * not already in canonical form, or containing a wildcard. */
static BOOL split(const WCHAR *p, WCHAR parent[MAX_PATH], const WCHAR **name)
{
    WCHAR full[MAX_PATH];
    parent[0] = 0;
    if (!p || !p[0]) return FALSE;
    DWORD n = GetFullPathNameW(p, MAX_PATH, full, NULL);
    if (!n || n >= MAX_PATH || !same(full, p)) return FALSE;
    for (const WCHAR *c = p; *c; c++) if (*c == '*' || *c == '?' || *c == '/') return FALSE;
    const WCHAR *l = leaf(p);
    int len = (int)(l - p) - 1;
    if (len < 3 || !l[0]) return FALSE;               /* "C:\x" has len 2: refuse */
    memcpy(parent, p, len * 2);
    parent[len] = 0;
    *name = l;
    return TRUE;
}

/* True only for an existing real folder directly inside the Bins folder. */
static BOOL is_bin(const WCHAR *p)
{
    WCHAR parent[MAX_PATH]; const WCHAR *name;
    if (!root[0] || !split(p, parent, &name) || !same(parent, root)) return FALSE;
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
}

/* True only for an existing item directly inside a bin. */
static BOOL is_bin_item(const WCHAR *p)
{
    WCHAR parent[MAX_PATH]; const WCHAR *name;
    return split(p, parent, &name) && is_bin(parent) && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}

static BOOL init_paths(void)
{
    WCHAR b[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!n || n >= MAX_PATH) return FALSE;
    n = GetEnvironmentVariableW(L"USERPROFILE", b, MAX_PATH);
    if (n < 4 || n >= MAX_PATH || b[1] != ':' || b[2] != '\\' || !join(root, b, FOLDER)) return FALSE;
    n = GetEnvironmentVariableW(L"LOCALAPPDATA", b, MAX_PATH);
    if (n < 4 || n >= MAX_PATH || !join(cachedir, b, APP)) return FALSE;
    return join(ini, root, L"layout.ini");
}

/* Files we keep about a bin, next to the icon cache: ".icons" and ".order". */
static BOOL cache_path(WCHAR out[MAX_PATH], const WCHAR *bin, const WCHAR *ext)
{
    WCHAR n[NAMELEN + 8];
    if (lstrlenW(bin) >= NAMELEN) return FALSE;
    lstrcpyW(n, bin);
    lstrcatW(n, ext);
    return join(out, cachedir, n);
}

/* Settings live in the layout file under a section no bin can be called. */
static BOOL pref(const WCHAR *k) { return GetPrivateProfileIntW(L"*", k, 0, ini) != 0; }
static void set_pref(const WCHAR *k, BOOL on) { WritePrivateProfileStringW(L"*", k, on ? L"1" : L"0", ini); }

/* What people see under an icon. */
static void label(WCHAR out[MAX_PATH], const WCHAR *name)
{
    lstrcpynW(out, name, MAX_PATH);
    int l = lstrlenW(out);
    if (l > 4 && (same(out + l - 4, L".lnk") || same(out + l - 4, L".url"))) out[l - 4] = 0;
}

static BOOL shown(const WIN32_FIND_DATAW *d)
{
    if (d->cFileName[0] == '.' && (!d->cFileName[1] || (d->cFileName[1] == '.' && !d->cFileName[2]))) return FALSE;
    return !(d->dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) && !same(d->cFileName, L"desktop.ini");
}

/* A folder's write time changes whenever its contents do; its icon does not. */
static ULONGLONG stamp(const WIN32_FIND_DATAW *d)
{
    if (d->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return 1;
    return ((ULONGLONG)d->ftLastWriteTime.dwHighDateTime << 32) | d->ftLastWriteTime.dwLowDateTime;
}

/* ---------- starting helpers ---------- */
static void spawn(HANDLE share, DWORD prio, const WCHAR *fmt, ...)
{
    static WCHAR cmd[2048];
    WCHAR tail[1026];
    va_list v;
    va_start(v, fmt);
    wvsprintfW(tail, fmt, v);
    va_end(v);
    lstrcpyW(cmd, L"\"");
    lstrcatW(cmd, exe);
    lstrcatW(cmd, L"\" ");
    lstrcatW(cmd, tail);
    STARTUPINFOW si = { sizeof si };
    si.dwFlags = STARTF_FORCEOFFFEEDBACK;
    PROCESS_INFORMATION pi;
    if (CreateProcessW(exe, cmd, NULL, NULL, share != NULL, prio, NULL, NULL, &si, &pi)) {
        AllowSetForegroundWindow(pi.dwProcessId);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

/* Hands a DROPFILES block to a helper through inherited shared memory, so the
 * number of files is not limited by the command line. */
static void send_files(const WCHAR *bin, const void *block, DWORD size)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE m = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, size + 8, NULL);
    if (!m) return;
    void *v = MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 0);
    if (v) {
        memcpy(v, block, size);
        UnmapViewOfFile(v);
        spawn(m, 0, L"/add \"%s\" %u", bin, (UINT)(UINT_PTR)m);
    }
    CloseHandle(m);
}

/* ====================================================================== */
/* Resident                                                               */
/* ====================================================================== */

typedef struct { WCHAR *name; ULONGLONG t; DWORD *px; BOOL used; } Item;
typedef struct {
    HWND h;
    HANDLE watch;
    WCHAR name[NAMELEN];
    int x, y, w, hgt, dpi, roll, tint, scroll, hover, n, iconpx;
    DWORD cut;                                          /* which parts other bins cover, as last drawn */
    int mark;                                           /* where a dragged icon would land, or -1 */
    BOOL tried, dirty;
    BOOL peek;                                          /* rolled up, but open while the mouse is on it */
    BOOL hold;                                          /* just rolled up under the mouse: don't peek until it leaves */
    Item *it;
} Bin;

static Bin *F[MAXF];
static int nF, attach_tries;
static HWND host, desk, ghost;
static HANDLE rootwatch;
static BOOL rootdirty, attached, syncing, hidden, oneclick;
static WCHAR setup[16];                                 /* names this arrangement of monitors */
static UINT taskbar_msg;
static HWINEVENTHOOK deskhook;
static POINT lasso, lasso_end;
static BOOL lassoing;

static enum { IDLE, MOVE, SIZE_, PRESS, DRAG } mode;
static Bin *act;
static int act_item, act_edge;
static POINT act_pt;
static RECT act_r;
static BOOL act_moved;

static const struct { BYTE a, r, g, b, ink; } tints[] = {
    { 150, 18, 20, 24, 255 }, { 185, 240, 242, 245, 20 }, { 160, 22, 52, 104, 255 }, { 45, 0, 0, 0, 255 },
};
#define NTINT 4

static BOOL shut(const Bin *f) { return f->roll && !f->peek; }
static int S(const Bin *f, int v) { return MulDiv(v, f->dpi, 96); }
#define TITLE 26
#define CELLW 80
#define CELLH 92
#define PAD 6

/* ---------- layout file ---------- */
static void section(WCHAR *o, const WCHAR *n) { do *o++ = *n == ']' ? ')' : *n; while (*n++); }

/* Places are kept twice: "pos" is the latest, and one more per arrangement of
 * monitors, so docking and undocking each bring back their own layout. */
static BOOL CALLBACK add_monitor(HMONITOR m, HDC dc, LPRECT r, LPARAM out)
{
    DWORD *h = (DWORD *)out;
    (void)m; (void)dc;
    *h ^= (DWORD)(r->left * 31 + r->top * 1009 + r->right * 65599 + r->bottom * 16777619) * 2654435761u;   /* order must not matter */
    return TRUE;
}
static void name_setup(void)
{
    DWORD h = 0;
    EnumDisplayMonitors(NULL, NULL, add_monitor, (LPARAM)&h);
    wsprintfW(setup, L"at%08X", h);
}

static void save(const Bin *f)
{
    WCHAR s[NAMELEN], v[128];
    section(s, f->name);
    wsprintfW(v, L"%d,%d,%d,%d,%d,%d,%d", f->x, f->y, f->w, f->hgt, f->roll, f->tint, f->dpi);
    WritePrivateProfileStringW(s, L"pos", v, ini);
    wsprintfW(v, L"%d,%d,%d,%d,%d", f->x, f->y, f->w, f->hgt, f->dpi);
    WritePrivateProfileStringW(s, setup, v, ini);
}

static int getint(const WCHAR **p)
{
    int s = 1, v = 0;
    if (**p == '-') { s = -1; ++*p; }
    while (**p >= '0' && **p <= '9' && v < 1000000) v = v * 10 + *(*p)++ - '0';
    if (**p == ',') ++*p;
    return s * v;
}

/* True if there is no place yet for this arrangement of monitors. */
static BOOL load(Bin *f)
{
    WCHAR s[NAMELEN], v[128];
    BOOL first = FALSE;
    const WCHAR *p = v;
    section(s, f->name);
    GetPrivateProfileStringW(s, L"pos", L"", v, 128, ini);
    if (v[0]) {
        f->x = getint(&p); f->y = getint(&p); f->w = getint(&p); f->hgt = getint(&p);
        f->roll = getint(&p) != 0; f->tint = getint(&p); f->dpi = getint(&p);
        GetPrivateProfileStringW(s, setup, L"", v, 128, ini);
        p = v;
        if (v[0]) { f->x = getint(&p); f->y = getint(&p); f->w = getint(&p); f->hgt = getint(&p); f->dpi = getint(&p); }
        else first = TRUE;
    } else {
        RECT wa;
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        f->dpi = GetDpiForSystem();
        f->w = S(f, 4 * CELLW + 2 * PAD); f->hgt = S(f, TITLE + 2 * CELLH + 2 * PAD);
        /* First free spot: down the right edge, then further columns to the left. */
        int gap = S(f, 24), k, i;
        for (k = 0; k < 64; k++) {
            int rows = (wa.bottom - wa.top - gap) / (f->hgt + gap);
            if (rows < 1) rows = 1;
            f->x = wa.right - (k / rows + 1) * (f->w + gap);
            f->y = wa.top + gap + k % rows * (f->hgt + gap);
            if (f->x < wa.left) { f->x = wa.right - f->w - gap; f->y = wa.top + gap; break; }
            for (i = 0; i < nF; i++)
                if (F[i] != f && f->x < F[i]->x + F[i]->w && F[i]->x < f->x + f->w && f->y < F[i]->y + F[i]->hgt && F[i]->y < f->y + f->hgt) break;
            if (i == nF) break;
        }
        save(f);
    }
    if ((unsigned)f->tint >= NTINT) f->tint = 0;
    if (f->dpi < 48 || f->dpi > 960) f->dpi = 96;
    return first;
}

/* Where the bin goes now: the saved place, pulled onto a monitor that exists. */
static void place(const Bin *f, RECT *r)
{
    int h = shut(f) ? S(f, TITLE) : f->hgt, w = f->w;
    MONITORINFO mi = { sizeof mi };
    SetRect(r, f->x, f->y, f->x + w, f->y + h);
    GetMonitorInfoW(MonitorFromRect(r, MONITOR_DEFAULTTONEAREST), &mi);
    RECT m = f->peek ? mi.rcWork : mi.rcMonitor;        /* a peek must not end up behind the taskbar */
    if (w < S(f, CELLW + 2 * PAD)) w = S(f, CELLW + 2 * PAD);
    if (w > m.right - m.left) w = m.right - m.left;
    if (h > m.bottom - m.top) h = m.bottom - m.top;
    if (h < S(f, TITLE)) h = S(f, TITLE);
    int x = f->x, y = f->y;
    if (x + w > m.right) x = m.right - w;
    if (y + h > m.bottom) y = m.bottom - h;
    if (x < m.left) x = m.left;
    if (y < m.top) y = m.top;
    SetRect(r, x, y, x + w, y + h);
}

/* ---------- drawing ---------- */
static DWORD over(DWORD d, DWORD s)
{
    DWORD k = 255 - (s >> 24);
    DWORD rb = (d & 0xff00ff) * k + 0x800080, ag = ((d >> 8) & 0xff00ff) * k + 0x800080;
    rb = ((rb + ((rb >> 8) & 0xff00ff)) >> 8) & 0xff00ff;
    ag = (ag + ((ag >> 8) & 0xff00ff)) & 0xff00ff00;
    return s + (rb | ag);
}
static DWORD pre(DWORD a, DWORD r, DWORD g, DWORD b)
{
    return a << 24 | (r * a / 255) << 16 | (g * a / 255) << 8 | (b * a / 255);
}
static DWORD fade(DWORD c, int k /* 0..16 */)
{
    return ((c >> 24) * k / 16) << 24 | ((c >> 16 & 255) * k / 16) << 16 | ((c >> 8 & 255) * k / 16) << 8 | ((c & 255) * k / 16);
}

static DWORD inked(DWORD a, DWORD ink) { return pre(a, ink >> 16 & 255, ink >> 8 & 255, ink & 255); }
static DWORD rgb(int sys) { COLORREF c = GetSysColor(sys); return GetRValue(c) << 16 | GetGValue(c) << 8 | GetBValue(c); }

/* How much of pixel (x,y) lies inside a w*h rounded rectangle, 0..16. */
static int cover(int x, int y, int w, int h, int r)
{
    int cx = x < r ? r : x >= w - r ? w - r : -1, cy = y < r ? r : y >= h - r ? h - r : -1, n = 0;
    if (cx < 0 || cy < 0) return 16;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) {
        int dx = 8 * (x - cx) + 2 * i + 1, dy = 8 * (y - cy) + 2 * j + 1;
        n += dx * dx + dy * dy <= 64 * r * r;
    }
    return n;
}

static HBITMAP dib(HDC dc, int w, int h, DWORD **bits)
{
    BITMAPINFO bi = { { sizeof bi.bmiHeader, w, -h, 1, 32 } };
    return CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)bits, NULL, 0);
}

static int columns(const Bin *f, int w) { int c = (w - 2 * S(f, PAD)) / S(f, CELLW); return c < 1 ? 1 : c; }

static int max_scroll(const Bin *f, int w, int h)
{
    int rows = (f->n + columns(f, w) - 1) / columns(f, w);
    int m = rows * S(f, CELLH) - (h - S(f, TITLE) - S(f, PAD));
    return m < 0 ? 0 : m;
}

static void cell(const Bin *f, int w, int i, RECT *r)
{
    int c = columns(f, w), cw = (w - 2 * S(f, PAD)) / c;
    r->left = S(f, PAD) + i % c * cw;
    r->top = S(f, TITLE) + i / c * S(f, CELLH) - f->scroll;
    r->right = r->left + cw;
    r->bottom = r->top + S(f, CELLH);
}

/* Bins are see-through, so one lying over another would show it. The lower one leaves
 * out the covered part instead. Finds the parts of f under other bins; returns a mark
 * that changes when they do. */
static BOOL above(const Bin *g, const Bin *f)
{
    HWND h = f->h;
    while ((h = GetWindow(h, GW_HWNDPREV)) != NULL) if (h == g->h) return TRUE;
    return FALSE;
}
static DWORD covered(const Bin *f, RECT *c, int *n)
{
    RECT me, r;
    DWORD mark = 0;
    *n = 0;
    place(f, &me);
    for (int i = 0; i < nF; i++) {
        if (F[i] == f || !F[i]->h) continue;
        place(F[i], &r);
        if (r.left < me.left) r.left = me.left;
        if (r.top < me.top) r.top = me.top;
        if (r.right > me.right) r.right = me.right;
        if (r.bottom > me.bottom) r.bottom = me.bottom;
        if (r.left >= r.right || r.top >= r.bottom || !above(F[i], f)) continue;
        SetRect(&c[*n], r.left - me.left, r.top - me.top, r.right - me.left, r.bottom - me.top);
        mark = (mark ^ (DWORD)(c[*n].left * 31 + c[*n].top * 1009 + c[*n].right * 65599 + c[*n].bottom * 16777619 + 1)) * 2654435761u;
        ++*n;
    }
    return mark;
}

static void draw(Bin *f)
{
    static RECT cuts[MAXF];
    int ncut;
    if (!f->h) return;
    f->cut = covered(f, cuts, &ncut);
    RECT r;
    place(f, &r);
    int w = r.right - r.left, h = r.bottom - r.top, th = S(f, TITLE), rad = S(f, 8);
    int ms = max_scroll(f, w, h);
    if (f->scroll > ms) f->scroll = ms;
    if (f->scroll < 0) f->scroll = 0;

    DWORD *px, *tx;
    HDC dc = CreateCompatibleDC(NULL), tdc = CreateCompatibleDC(NULL);
    HBITMAP bm = dib(dc, w, h, &px), tm = dib(dc, w, h, &tx);
    if (!bm || !tm) goto done;
    SelectObject(dc, bm);
    SelectObject(tdc, tm);

    DWORD ink = tints[f->tint].ink * 0x10101;
    DWORD base = pre(tints[f->tint].a, tints[f->tint].r, tints[f->tint].g, tints[f->tint].b);
    HIGHCONTRASTW hc = { sizeof hc };
    BOOL plain = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
    if (plain) { ink = rgb(COLOR_WINDOWTEXT); base = 0xff000000 | rgb(COLOR_WINDOW); }
    DWORD head = over(base, inked(28, ink)), hot = inked(40, ink);
    for (int y = 0; y < h; y++) {
        DWORD c = y < th ? head : base, *p = px + y * w;
        for (int x = 0; x < w; x++) p[x] = c;
    }

    LOGFONTW lf;
    SystemParametersInfoForDpi(SPI_GETICONTITLELOGFONT, sizeof lf, &lf, 0, f->dpi);
    lf.lfQuality = ANTIALIASED_QUALITY;
    HFONT font = CreateFontIndirectW(&lf), old = SelectObject(tdc, font);
    TEXTMETRICW tmx;
    GetTextMetricsW(tdc, &tmx);
    SetTextColor(tdc, RGB(255, 255, 255));
    SetBkMode(tdc, TRANSPARENT);

    if (!shut(f)) {
        for (int i = 0; i < f->n; i++) {
            RECT c;
            cell(f, w, i, &c);
            if (c.bottom <= th || c.top >= h) continue;
            if (i == f->hover)
                for (int y = c.top < th ? th : c.top; y < c.bottom - S(f, 2) && y < h; y++)
                    for (int x = c.left + S(f, 2); x < c.right - S(f, 2); x++) px[y * w + x] = over(px[y * w + x], hot);
            int s = f->iconpx, ix = (c.left + c.right - s) / 2, iy = c.top + S(f, 5);
            for (int y = 0; y < s; y++) {
                if (iy + y < th || iy + y >= h) continue;
                for (int x = 0; x < s; x++) {
                    if (ix + x < 0 || ix + x >= w) continue;
                    DWORD v = f->it[i].px ? f->it[i].px[y * s + x] : inked(cover(x, y, s, s, s / 6) * 3, ink);
                    if (v) px[(iy + y) * w + ix + x] = over(px[(iy + y) * w + ix + x], v);
                }
            }
            WCHAR t[MAX_PATH];
            label(t, f->it[i].name);
            RECT q = { c.left + S(f, 2), iy + s + S(f, 3), c.right - S(f, 2), 0 };
            q.bottom = q.top + 2 * tmx.tmHeight;
            DrawTextW(tdc, t, -1, &q, DT_CENTER | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        /* A name too long for two lines shows in full while the mouse is on it. */
        if (f->hover >= 0 && f->hover < f->n) {
            WCHAR t[MAX_PATH];
            RECT c, q;
            cell(f, w, f->hover, &c);
            label(t, f->it[f->hover].name);
            SetRect(&q, c.left + S(f, 2), 0, c.right - S(f, 2), 0);
            DrawTextW(tdc, t, -1, &q, DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
            int need = q.bottom, y0 = c.top + S(f, 5) + f->iconpx + S(f, 3);
            if (need > 2 * tmx.tmHeight) {
                if (y0 + need + S(f, 3) > h) y0 = h - need - S(f, 3);
                if (y0 < th) y0 = th;
                SetRect(&q, c.left + S(f, 2), y0, c.right - S(f, 2), y0 + need);
                GdiFlush();
                for (int y = y0; y < y0 + need + S(f, 2) && y < h; y++)
                    for (int x = q.left; x < q.right; x++) { tx[y * w + x] = 0; px[y * w + x] = over(over(px[y * w + x], base | 0xff000000), hot); }
                DrawTextW(tdc, t, -1, &q, DT_CENTER | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
            }
        }
        if (f->mark >= 0 && f->n) {                     /* a bar where the dragged icon would go */
            RECT c;
            BOOL end = f->mark >= f->n;
            cell(f, w, end ? f->n - 1 : f->mark, &c);
            int x0 = (end ? c.right : c.left) - S(f, 1);
            for (int y = c.top + S(f, 4) < th ? th : c.top + S(f, 4); y < c.bottom - S(f, 4) && y < h; y++)
                for (int x = x0; x < x0 + S(f, 2) && x < w; x++) px[y * w + x] = over(px[y * w + x], inked(220, ink));
        }
        if (!f->n) {
            RECT q = { S(f, PAD), (th + h) / 2 - tmx.tmHeight, w - S(f, PAD), h };
            DrawTextW(tdc, L"Drop icons here\nRight-click for more " GROUP L"s", -1, &q, DT_CENTER | DT_NOPREFIX);
        }
        if (ms) {                                       /* thin scroll mark */
            int track = h - th - rad, len = track * (h - th) / (h - th + ms), top = th + (track - len) * f->scroll / ms;
            for (int y = top; y < top + len && y < h; y++)
                for (int x = w - S(f, 4); x < w - S(f, 2); x++) if (x >= 0) px[y * w + x] = over(px[y * w + x], inked(120, ink));
        }
    }
    GdiFlush();                                         /* scrolled labels must not run under the title */
    memset(tx, 0, (SIZE_T)w * th * 4);
    RECT q = { rad, 0, w - rad, th };
    DrawTextW(tdc, f->name, -1, &q, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    GdiFlush();
    for (int i = 0; i < w * h; i++) {
        DWORD a = tx[i] >> 8 & 255;
        if (a) px[i] = over(px[i], inked(a, ink));
    }
    if (plain)
        for (int i = 0; i < w * h; i++) if (i % w == 0 || i % w == w - 1 || i / w == 0 || i / w == h - 1 || i / w == th - 1) px[i] = 0xff000000 | ink;
    for (int y = 0; y < h; y++) {
        if (y >= rad && y < h - rad) continue;
        for (int x = 0; x < w; x++) {
            int k = cover(x, y, w, h, rad);
            if (k < 16) px[y * w + x] = k ? fade(px[y * w + x], k) : 0x01000000;    /* invisible, but still takes the mouse */
        }
    }
    for (int i = 0; i < ncut; i++)
        for (int y = cuts[i].top; y < cuts[i].bottom && y < h; y++)
            for (int x = cuts[i].left; x < cuts[i].right && x < w; x++) px[y * w + x] = 0;
    POINT at = { r.left, r.top }, zero = { 0, 0 };
    SIZE sz = { w, h };
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(f->h, NULL, &at, &sz, dc, &zero, 0, &bf, ULW_ALPHA);
    SelectObject(tdc, old);
    DeleteObject(font);
done:
    DeleteDC(dc);
    DeleteDC(tdc);
    if (bm) DeleteObject(bm);
    if (tm) DeleteObject(tm);
}

/* After a bin moved, opened or closed: redraw those that are covered differently now. */
static void recut(void)
{
    static RECT c[MAXF];
    int n;
    for (int i = 0; i < nF; i++) if (F[i]->h && covered(F[i], c, &n) != F[i]->cut) draw(F[i]);
}

/* Over the other bins by lowering them, never by rising over apps. */
static void bring_up(const Bin *f)
{
    for (int i = 0; i < nF; i++)
        if (F[i] != f && F[i]->h && above(F[i], f)) SetWindowPos(F[i]->h, f->h, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

/* ---------- contents ---------- */
static void free_items(Item *it, int n)
{
    for (int i = 0; i < n; i++) { xfree(it[i].name); xfree(it[i].px); }
    xfree(it);
}

/* Cache file: DWORD magic, DWORD iconpx, then per item
 * ULONGLONG stamp, DWORD chars, WCHAR name[chars], DWORD px[iconpx*iconpx]. */
#define MAGIC 0x314b4450

static void load_cache(Bin *f)
{
    WCHAR p[MAX_PATH];
    if (!cache_path(p, f->name, L".icons")) return;
    HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD hd[2], got, cnt, bytes = f->iconpx * f->iconpx * 4;
    WCHAR nm[MAX_PATH];
    ULONGLONG t;
    if (ReadFile(h, hd, 8, &got, NULL) && got == 8 && hd[0] == MAGIC && hd[1] == (DWORD)f->iconpx)
        while (ReadFile(h, &t, 8, &got, NULL) && got == 8 && ReadFile(h, &cnt, 4, &got, NULL) && got == 4 &&
               cnt && cnt < MAX_PATH && ReadFile(h, nm, cnt * 2, &got, NULL) && got == cnt * 2) {
            Item *m = NULL;
            nm[cnt] = 0;
            for (int i = 0; i < f->n && !m; i++) if (!f->it[i].px && f->it[i].t == t && same(f->it[i].name, nm)) m = &f->it[i];
            if (!m) { if (SetFilePointer(h, bytes, NULL, FILE_CURRENT) == INVALID_SET_FILE_POINTER) break; continue; }
            m->px = xalloc(bytes);
            if (!m->px) break;
            if (!ReadFile(h, m->px, bytes, &got, NULL) || got != bytes) { xfree(m->px); m->px = NULL; break; }
        }
    CloseHandle(h);
}

static void want_icons(Bin *f)
{
    int miss = 0;
    for (int i = 0; i < f->n; i++) miss += !f->it[i].px;
    if (!miss) return;
    load_cache(f);
    for (int i = miss = 0; i < f->n; i++) miss += !f->it[i].px;
    if (miss && !f->tried) {
        f->tried = TRUE;                                /* once per change, never in a loop */
        spawn(NULL, BELOW_NORMAL_PRIORITY_CLASS, L"/icons \"%s\\%s\" %d", root, f->name, f->iconpx);
    }
}

/* A person's own order is a list of names. Anything not on it follows by name. */
static void save_order(const Bin *f)
{
    WCHAR p[MAX_PATH];
    DWORD wr;
    if (!cache_path(p, f->name, L".order")) return;
    HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    for (int i = 0; i < f->n; i++) WriteFile(h, f->it[i].name, (lstrlenW(f->it[i].name) + 1) * 2, &wr, NULL);
    CloseHandle(h);
}

/* it is sorted by name on entry. */
static Item *in_order(const Bin *f, Item *it, int n)
{
    WCHAR p[MAX_PATH], *b;
    DWORD got = 0, size;
    if (n < 2 || !cache_path(p, f->name, L".order")) return it;
    HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return it;
    size = GetFileSize(h, NULL);
    b = size < 0x400000 ? xalloc(size + 2) : NULL;
    if (b) ReadFile(h, b, size & ~1u, &got, NULL);
    CloseHandle(h);
    Item *o = b ? xalloc(n * sizeof *o) : NULL;
    if (o) {
        int k = 0;
        for (WCHAR *c = b, *e = b + got / 2; c < e; c += lstrlenW(c) + 1) {
            int lo = 0, hi = n - 1;
            while (lo < hi) { int mid = (lo + hi) / 2; if (lstrcmpiW(it[mid].name, c) < 0) lo = mid + 1; else hi = mid; }
            for (; lo < n && lstrcmpiW(it[lo].name, c) == 0; lo++)
                if (same(it[lo].name, c) && !it[lo].used) { it[lo].used = TRUE; o[k++] = it[lo]; break; }
        }
        for (int i = 0; i < n; i++) if (!it[i].used) o[k++] = it[i];
        for (int i = 0; i < n; i++) o[i].used = FALSE;
        xfree(it);
        it = o;
    }
    xfree(b);
    return it;
}

static void scan(Bin *f)
{
    WCHAR d[MAX_PATH], q[MAX_PATH];
    WIN32_FIND_DATAW fd;
    int cap = 0, n = 0, changed;
    Item *it = NULL;
    f->dirty = FALSE;
    if (!join(d, root, f->name) || !join(q, d, L"*")) return;
    HANDLE h = FindFirstFileW(q, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!shown(&fd)) continue;
        if (n == cap) {
            Item *b = xalloc((cap + 16) * sizeof *b);
            if (!b) break;
            if (it) memcpy(b, it, n * sizeof *b);
            xfree(it);
            it = b; cap += 16;
        }
        int j = n, l = lstrlenW(fd.cFileName);
        WCHAR *nm = xalloc((l + 1) * 2);
        if (!nm) break;
        memcpy(nm, fd.cFileName, l * 2);
        for (; j > 0 && lstrcmpiW(it[j - 1].name, nm) > 0; j--) it[j] = it[j - 1];
        it[j].name = nm; it[j].t = stamp(&fd); it[j].px = NULL;
        n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);

    it = in_order(f, it, n);

    /* Keep the pictures we have. Both lists are nearly always in the same order, so
     * looking on from the last match makes this one quick pass. */
    changed = n != f->n;
    for (int i = 0, j = 0; i < n; i++) {
        int k = 0;
        while (k < f->n && !same(f->it[(j + k) % f->n].name, it[i].name)) k++;
        if (k == f->n) { changed = 1; continue; }
        Item *was = &f->it[(j + k) % f->n];
        if (k || was != &f->it[i] || lstrcmpW(was->name, it[i].name)) changed = 1;
        if (was->t == it[i].t) { it[i].px = was->px; was->px = NULL; } else changed = 1;
        j = (int)(was - f->it) + 1;
    }
    free_items(f->it, f->n);
    f->it = it; f->n = n;
    if (changed) { f->tried = FALSE; f->hover = -1; if (act == f && mode >= PRESS) ReleaseCapture(); }
    want_icons(f);
    if (changed) draw(f);
}

/* ---------- bins ---------- */
static void watch(Bin *f, BOOL on)
{
    if (f->watch) { FindCloseChangeNotification(f->watch); f->watch = NULL; }
    WCHAR d[MAX_PATH];
    if (!on || !join(d, root, f->name)) return;
    f->watch = FindFirstChangeNotificationW(d, FALSE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);
    if (f->watch == INVALID_HANDLE_VALUE) f->watch = NULL;
}

static void set_dpi(Bin *f, int dpi)
{
    int px = MulDiv(48, dpi, 96);
    if (dpi != f->dpi) { f->w = MulDiv(f->w, dpi, f->dpi); f->hgt = MulDiv(f->hgt, dpi, f->dpi); f->dpi = dpi; }
    if (px == f->iconpx) return;
    f->iconpx = px;
    f->tried = FALSE;
    for (int i = 0; i < f->n; i++) { xfree(f->it[i].px); f->it[i].px = NULL; }
}

static void open_window(Bin *f)
{
    if (f->h || !attached) return;
    RECT r;
    place(f, &r);
    f->h = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_ACCEPTFILES, BOX_CLASS, f->name, WS_POPUP,
                           r.left, r.top, r.right - r.left, r.bottom - r.top, desk, NULL, inst, f);
    if (!f->h) return;
    set_dpi(f, GetDpiForWindow(f->h));
    want_icons(f);
    draw(f);
    /* Directly above the desktop, below every ordinary window. */
    HWND after = desk ? GetWindow(desk, GW_HWNDPREV) : HWND_BOTTOM;
    if (desk && (!after || (GetWindowLongPtrW(after, GWL_EXSTYLE) & WS_EX_TOPMOST))) after = HWND_TOP;
    SetWindowPos(f->h, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | (hidden ? 0 : SWP_SHOWWINDOW));
}

static void add_bin(const WCHAR *name)
{
    if (nF >= MAXF) return;
    Bin *f = xalloc(sizeof *f);
    if (!f) return;
    lstrcpynW(f->name, name, NAMELEN);
    if (load(f)) save(f);
    f->hover = f->mark = -1;
    f->iconpx = MulDiv(48, f->dpi, 96);
    F[nF++] = f;
    watch(f, TRUE);
    open_window(f);
    scan(f);
}

static void drop_bin(int i)
{
    Bin *f = F[i];
    if (act == f) { ReleaseCapture(); act = NULL; mode = IDLE; }
    watch(f, FALSE);
    if (f->h) DestroyWindow(f->h);
    free_items(f->it, f->n);
    xfree(f);
    F[i] = F[--nF];
}

static void sync_root(void)
{
    WCHAR q[MAX_PATH];
    WIN32_FIND_DATAW fd;
    static BOOL seen[MAXF];
    rootdirty = FALSE;
    if (!rootwatch) {
        rootwatch = FindFirstChangeNotificationW(root, FALSE, FILE_NOTIFY_CHANGE_DIR_NAME);
        if (rootwatch == INVALID_HANDLE_VALUE) rootwatch = NULL;
    }
    memset(seen, 0, sizeof seen);
    int had = nF;
    join(q, root, L"*");
    HANDLE h = FindFirstFileW(q, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!shown(&fd) || !(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || lstrlenW(fd.cFileName) >= NAMELEN) continue;
            int i = 0;
            while (i < had && !same(F[i]->name, fd.cFileName)) i++;
            if (i < had) {
                seen[i] = TRUE;
                if (lstrcmpW(F[i]->name, fd.cFileName)) { lstrcpyW(F[i]->name, fd.cFileName); draw(F[i]); }   /* only the capitals changed */
            } else add_bin(fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    for (int i = had - 1; i >= 0; i--) if (!seen[i]) drop_bin(i);
    recut();
}

static void sync_all(void)
{
    sync_root();
    for (int i = 0; i < nF; i++) { if (!F[i]->watch) watch(F[i], TRUE); scan(F[i]); }
}

static void unwatch_all(void)
{
    if (rootwatch) { FindCloseChangeNotification(rootwatch); rootwatch = NULL; }
    for (int i = 0; i < nF; i++) watch(F[i], FALSE);
}

/* The icon by the clock. Adding one needs shell32, so a helper adds it on
 * behalf of our window and exits; the taskbar then keeps it and posts clicks here. */
static void add_tray(void) { spawn(NULL, BELOW_NORMAL_PRIORITY_CLASS, L"/trayadd %u", (UINT)(UINT_PTR)host); }

/* ---------- attaching to the desktop ---------- */
static BOOL CALLBACK find_view(HWND h, LPARAM out)
{
    if (!FindWindowExW(h, NULL, L"SHELLDLL_DefView", NULL)) return TRUE;
    *(HWND *)out = h;
    return FALSE;
}

static HWND find_desktop(void)
{
    HWND p = FindWindowW(L"Progman", NULL), r = NULL;
    if (p && FindWindowExW(p, NULL, L"SHELLDLL_DefView", NULL)) return p;
    EnumWindows(find_view, (LPARAM)&r);
    return r;
}

/* Dragging a box on the empty desktop. Explorer's icon list takes the mouse
 * capture when such a drag starts and lets go when it ends. Windows can report just
 * those two moments, for just that one thread, so nothing of ours runs while the
 * mouse moves. Dragging an icon lets go almost at once, with the button still down,
 * so it never makes a box. */
static void CALLBACK desk_event(HWINEVENTHOOK k, DWORD ev, HWND h, LONG obj, LONG child, DWORD tid, DWORD time)
{
    WCHAR c[32];
    (void)k; (void)obj; (void)child; (void)tid; (void)time;
    if (!h || GetAncestor(h, GA_ROOT) != desk || !GetClassNameW(h, c, 32) || !same(c, L"SysListView32")) return;
    if (ev == EVENT_SYSTEM_CAPTURESTART) {
        GetCursorPos(&lasso);
        lassoing = GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_LBUTTON : VK_RBUTTON) >= 0;
    } else if (lassoing) {
        lassoing = FALSE;
        GetCursorPos(&lasso_end);
        SetTimer(host, T_LASSO, 60, NULL);
    }
}

static void lasso_done(void)
{
    int l = lasso.x, t = lasso.y, w = lasso_end.x - l, h = lasso_end.y - t, dpi = GetDpiForSystem();
    if (w < 0) { l += w; w = -w; }
    if (h < 0) { t += h; h = -h; }
    if (w < MulDiv(80, dpi, 96) || h < MulDiv(60, dpi, 96)) return;
    if (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) < 0) return;
    spawn(NULL, 0, L"/lasso %d %d %d %d %d %d", lasso_end.x, lasso_end.y, l, t, w, h);
}

static void watch_desktop(void)
{
    DWORD pid, tid;
    if (deskhook) { UnhookWinEvent(deskhook); deskhook = NULL; }
    lassoing = FALSE;
    if (desk && (tid = GetWindowThreadProcessId(desk, &pid)) != 0)
        for (int whole = 0; whole < 2 && !deskhook; whole++)   /* the desktop's thread; failing that, its process */
            deskhook = SetWinEventHook(EVENT_SYSTEM_CAPTURESTART, EVENT_SYSTEM_CAPTUREEND, NULL, desk_event, pid, whole ? 0 : tid, WINEVENT_OUTOFCONTEXT);
}

static void attach(void)
{
    HWND d = find_desktop();
    if (!d && ++attach_tries < 20) { attached = FALSE; SetTimer(host, T_ATTACH, 500, NULL); return; }
    KillTimer(host, T_ATTACH);                          /* no Explorer desktop after 10 s: stay at the bottom */
    if (attached && d == desk && (!nF || F[0]->h)) return;
    attached = FALSE;
    for (int i = 0; i < nF; i++) if (F[i]->h) DestroyWindow(F[i]->h);
    desk = d;
    attached = TRUE;
    watch_desktop();
    for (int i = 0; i < nF; i++) open_window(F[i]);
    recut();
}

/* ---------- mouse ---------- */
static int item_at(const Bin *f, int x, int y)
{
    RECT r, c;
    if (shut(f) || y < S(f, TITLE)) return -1;
    GetClientRect(f->h, &r);
    for (int i = 0; i < f->n; i++) {
        cell(f, r.right, i, &c);
        if (x >= c.left && x < c.right && y >= c.top && y < c.bottom) return i;
    }
    return -1;
}

enum { E_L = 1, E_R = 2, E_B = 4 };
static int edge_at(const Bin *f, int x, int y)
{
    RECT r;
    GetClientRect(f->h, &r);
    int g = S(f, 5), k = S(f, 14), e = 0;
    if (x < g) e |= E_L;
    if (x >= r.right - g) e |= E_R;
    if (shut(f)) return e;
    if (y >= r.bottom - g) e |= E_B;
    if (y >= r.bottom - k && x < k) e = E_B | E_L;
    if (y >= r.bottom - k && x >= r.right - k) e = E_B | E_R;
    return e;
}

static void show_ghost(const Item *it, int s)
{
    if (!it->px) return;
    DWORD *px;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bm = dib(dc, s, s, &px);
    if (bm) {
        memcpy(px, it->px, s * s * 4);
        SelectObject(dc, bm);
        ghost = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                L"Static", NULL, WS_POPUP, 0, 0, s, s, NULL, NULL, inst, NULL);
        POINT p, z = { 0, 0 };
        SIZE sz = { s, s };
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, 190, AC_SRC_ALPHA };
        GetCursorPos(&p);
        UpdateLayeredWindow(ghost, NULL, &p, &sz, dc, &z, 0, &bf, ULW_ALPHA);
        ShowWindow(ghost, SW_SHOWNOACTIVATE);
    }
    DeleteDC(dc);
    if (bm) DeleteObject(bm);
}

/* The bin under a screen point, or whether it is the bare desktop. */
static Bin *target(POINT p, BOOL *on_desk)
{
    HWND h = WindowFromPoint(p), top = h ? GetAncestor(h, GA_ROOT) : NULL;
    for (int i = 0; i < nF; i++) if (F[i]->h && F[i]->h == h) { *on_desk = FALSE; return F[i]; }
    *on_desk = desk && top == desk;
    return NULL;
}

enum { P_OPEN = 1, P_CLOSE };
#define P_OPEN_MS 120
#define P_CLOSE_MS 300

static void end_action(void)
{
    if (ghost) { DestroyWindow(ghost); ghost = NULL; }
    mode = IDLE;
    if (act && act->mark >= 0) { act->mark = -1; draw(act); }
    if (act && act->h && act->peek) SetTimer(act->h, P_CLOSE, P_CLOSE_MS, NULL);
    act = NULL;
}

/* The gap between icons nearest to a screen point. */
static int gap_at(const Bin *f, POINT p)
{
    RECT r, c;
    ScreenToClient(f->h, &p);
    GetClientRect(f->h, &r);
    if (!f->n || p.y < S(f, TITLE)) return -1;
    int per = columns(f, r.right);
    cell(f, r.right, 0, &c);
    int cw = c.right - c.left, col = (p.x - c.left + cw / 2) / cw, k = (p.y - c.top) / S(f, CELLH) * per;
    k += col < 0 ? 0 : col > per ? per : col;
    return k > f->n ? f->n : k;
}

static void reorder(Bin *f, int i, POINT p)
{
    int k = gap_at(f, p);
    if (k > i) k--;
    if (k < 0 || k == i || i >= f->n) return;
    Item it = f->it[i];
    for (; i < k; i++) f->it[i] = f->it[i + 1];
    for (; i > k; i--) f->it[i] = f->it[i - 1];
    f->it[k] = it;
    f->hover = -1;
    save_order(f);
    draw(f);
}

static void drop_item(Bin *f, int i, POINT p)
{
    WCHAR d[MAX_PATH], full[MAX_PATH];
    BOOL bare;
    Bin *t = target(p, &bare);
    if (t == f) { reorder(f, i, p); return; }
    if (!t && !bare) {                                  /* Explorer may have moved the desktop to another window */
        if (desk && find_desktop() != desk) { attach_tries = 0; attach(); }
        return;
    }
    if (!join(d, root, f->name) || !join(full, d, f->it[i].name)) return;
    if (bare) { spawn(NULL, 0, L"/todesk \"%s\"", full); return; }
    struct { DROPFILES h; WCHAR p[MAX_PATH + 2]; } b;
    memset(&b, 0, sizeof b);
    b.h.pFiles = sizeof b.h;
    b.h.fWide = TRUE;
    lstrcpyW(b.p, full);
    if (join(d, root, t->name)) send_files(d, &b, sizeof b);
}

static int snap(int v, int g) { return (v + (v < 0 ? -g / 2 : g / 2)) / g * g; }

/* Snaps one edge to the grid, or to line up with or sit beside a nearby bin.
 * size is the length that hangs off the edge, or 0 for a single edge. */
static int magnet(const Bin *f, int v, int size, BOOL vert)
{
    int g = S(f, 8), best = snap(v, g), dist = g + 1;
    for (int i = 0; i < nF; i++) {
        RECT r, me;
        if (F[i] == f || !F[i]->h) continue;
        place(F[i], &r);
        place(f, &me);
        if (vert ? me.left > r.right + 4 * g || me.right < r.left - 4 * g : me.top > r.bottom + 4 * g || me.bottom < r.top - 4 * g) continue;
        int a = vert ? r.top : r.left, b = vert ? r.bottom : r.right, to[4] = { a, b + g, a - g - size, b - size };
        for (int k = 0; k < 4; k++) {
            int d = to[k] < v ? v - to[k] : to[k] - v;
            if (d < dist) { dist = d; best = to[k]; }
        }
    }
    return best;
}

static void track(Bin *f)
{
    POINT p;
    BOOL bare;
    GetCursorPos(&p);
    int dx = p.x - act_pt.x, dy = p.y - act_pt.y;
    if (mode == PRESS && (dx > 4 || dx < -4 || dy > 4 || dy < -4)) { mode = DRAG; show_ghost(&f->it[act_item], f->iconpx); }
    if (mode == DRAG) {
        if (ghost) SetWindowPos(ghost, NULL, p.x - f->iconpx / 2, p.y - f->iconpx / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        Bin *t = target(p, &bare);
        int k = t == f ? gap_at(f, p) : -1;
        if (k == act_item || k == act_item + 1) k = -1;
        if (k != f->mark) { f->mark = k; draw(f); }
        SetCursor(LoadCursorW(NULL, t || bare ? IDC_ARROW : IDC_NO));
    } else if (mode == MOVE) {
        int x = magnet(f, act_r.left + dx, act_r.right - act_r.left, FALSE), y = magnet(f, act_r.top + dy, act_r.bottom - act_r.top, TRUE);
        if ((!dx && !dy) || (x == f->x && y == f->y)) return;
        if (!act_moved) bring_up(f);
        act_moved = TRUE;
        f->x = x; f->y = y;
        SetWindowPos(f->h, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        recut();
    } else if (mode == SIZE_) {
        int l = act_r.left, r = act_r.right, b = act_r.top + f->hgt, mw = S(f, CELLW + 2 * PAD), mh = S(f, TITLE + CELLH + PAD);
        if (act_edge & E_B) b = magnet(f, act_r.bottom + dy, 0, TRUE);
        if (act_edge & E_R) r = magnet(f, r + dx, 0, FALSE);
        if (act_edge & E_L) l = magnet(f, l + dx, 0, FALSE);
        if (r - l < mw) { if (act_edge & E_L) l = r - mw; else r = l + mw; }
        if (b - act_r.top < mh) b = act_r.top + mh;
        if ((!dx && !dy) || (f->x == l && f->w == r - l && f->hgt == b - act_r.top)) return;
        if (!act_moved) bring_up(f);
        act_moved = TRUE;
        f->x = l; f->y = act_r.top; f->w = r - l; f->hgt = b - act_r.top;
        draw(f);
        recut();
    }
}

/* Peeking. The two timers are one-shots that exist only while the mouse is arriving
 * at or leaving a rolled-up bin. */

static BOOL mouse_in(const Bin *f)
{
    POINT p;
    GetCursorPos(&p);
    return WindowFromPoint(p) == f->h;
}

static void track_leave(HWND h) { TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t); }

static void set_peek(Bin *f, BOOL on)
{
    if (f->peek == on) return;
    f->peek = on;
    f->hover = -1;
    if (on) bring_up(f);
    draw(f);
    recut();
}

static void hover(Bin *f, int i) { if (i != f->hover) { f->hover = i; draw(f); } }

static void open_item(const Bin *f, int i) { if (i < f->n) spawn(NULL, 0, L"/open \"%s\\%s\\%s\"", root, f->name, f->it[i].name); }

static LRESULT CALLBACK box_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    Bin *f = (Bin *)GetWindowLongPtrW(h, GWLP_USERDATA);
    int x = (short)LOWORD(l), y = (short)HIWORD(l), i;
    POINT p;
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW *)l)->lpCreateParams);
    if (!f) return DefWindowProcW(h, m, w, l);
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_NCHITTEST: return HTCLIENT;
    case WM_SETCURSOR:
        if (mode != IDLE) return TRUE;
        GetCursorPos(&p);
        ScreenToClient(h, &p);
        i = edge_at(f, p.x, p.y);
        SetCursor(LoadCursorW(NULL, i == (E_B | E_L) ? IDC_SIZENESW : i == (E_B | E_R) ? IDC_SIZENWSE : i == E_B ? IDC_SIZENS : i ? IDC_SIZEWE : IDC_ARROW));
        return TRUE;
    case WM_LBUTTONDOWN:
        if (mode != IDLE) return 0;
        act_edge = edge_at(f, x, y);
        act_item = item_at(f, x, y);
        if (act_edge) mode = SIZE_;
        else if (act_item >= 0) mode = PRESS;
        else mode = MOVE;
        act = f;
        GetCursorPos(&act_pt);
        GetWindowRect(h, &act_r);
        act_moved = FALSE;
        SetCapture(h);
        return 0;
    case WM_MOUSEMOVE:
        if (mode != IDLE) { if (act == f) track(f); return 0; }
        if (f->roll) {
            KillTimer(h, P_CLOSE);
            if (!f->peek && !f->hold && f->hover != -2) { f->hover = -2; SetTimer(h, P_OPEN, P_OPEN_MS, NULL); }
            track_leave(h);
            if (!f->peek) return 0;
        }
        hover(f, item_at(f, x, y));
        if (f->hover >= 0) track_leave(h);
        return 0;
    case WM_MOUSELEAVE:
        KillTimer(h, P_OPEN);
        f->hold = FALSE;
        if (f->peek) SetTimer(h, P_CLOSE, P_CLOSE_MS, NULL);
        if (f->hover == -2) f->hover = -1; else hover(f, -1);
        return 0;
    case WM_TIMER:
        KillTimer(h, w);
        if (w == P_OPEN && f->roll && !f->hold && mode == IDLE && mouse_in(f)) set_peek(f, TRUE);
        if (w == P_CLOSE && f->peek && act != f) { if (mouse_in(f)) track_leave(h); else set_peek(f, FALSE); }
        return 0;
    case WM_LBUTTONUP:
        if (act != f) return 0;
        i = mode;
        if (i == DRAG) { GetCursorPos(&p); if (ghost) { DestroyWindow(ghost); ghost = NULL; } drop_item(f, act_item, p); }
        else if (i == PRESS && oneclick) open_item(f, act_item);
        ReleaseCapture();
        if (act_moved) { set_dpi(f, GetDpiForWindow(h)); want_icons(f); save(f); draw(f); recut(); }
        return 0;
    case WM_CAPTURECHANGED: end_action(); return 0;
    case WM_LBUTTONDBLCLK:
        i = item_at(f, x, y);
        if (i >= 0) { if (!oneclick) open_item(f, i); }
        else if (y < S(f, TITLE)) PostMessageW(host, M_CMD, (WPARAM)h, C_ROLL);
        return 0;
    case WM_RBUTTONUP:
        if (mode != IDLE) return 0;
        i = item_at(f, x, y);
        GetCursorPos(&p);
        if (i >= 0) spawn(NULL, 0, L"/menu \"%s\\%s\\%s\" %d %d", root, f->name, f->it[i].name, p.x, p.y);
        else spawn(NULL, 0, L"/bin \"%s\\%s\" %d %d %u %d %d", root, f->name, p.x, p.y, (UINT)(UINT_PTR)h, f->roll, f->tint);
        return 0;
    case WM_MOUSEWHEEL:
        i = f->scroll;
        f->scroll -= (short)HIWORD(w) * S(f, CELLH) / WHEEL_DELTA;
        { RECT r; GetClientRect(h, &r); int ms = max_scroll(f, r.right, r.bottom); if (f->scroll > ms) f->scroll = ms; if (f->scroll < 0) f->scroll = 0; }
        if (i != f->scroll && !shut(f)) { f->hover = -1; draw(f); }
        return 0;
    case WM_DROPFILES: {
        WCHAR d[MAX_PATH];
        void *b = GlobalLock((HGLOBAL)w);
        if (b) {
            SIZE_T n = GlobalSize((HGLOBAL)w);
            if (n > sizeof(DROPFILES) && n < 0x4000000 && join(d, root, f->name)) send_files(d, b, (DWORD)n);
            GlobalUnlock((HGLOBAL)w);
        }
        GlobalFree((HGLOBAL)w);
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)l;
        if (act == f && mode == MOVE) return 0;         /* resizing under the mouse could bounce it back: wait for the drop */
        set_dpi(f, LOWORD(w));
        if (act != f) { f->x = r->left; f->y = r->top; }
        want_icons(f);
        draw(f);
        recut();
        return 0;
    }
    case WM_NCDESTROY:
        if (act == f) end_action();
        f->h = NULL;                                    /* also when Explorer dies and takes us with it */
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        break;
    }
    return DefWindowProcW(h, m, w, l);
}

static LRESULT CALLBACK host_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == taskbar_msg && m) { attach_tries = 0; attached = FALSE; attach(); add_tray(); return 0; }
    switch (m) {
    case WM_TIMER:
        if (w == T_ATTACH) { attach(); return 0; }
        KillTimer(h, w);
        if (w == T_REWATCH) sync_all();
        if (w == T_LASSO) lasso_done();
        if (w == T_SYNC) {
            syncing = FALSE;
            if (rootdirty) sync_root();
            for (int i = 0; i < nF; i++) if (F[i]->dirty) { if (!F[i]->watch) watch(F[i], TRUE); scan(F[i]); }
        }
        return 0;
    case M_ICONS: for (int i = 0; i < nF; i++) { want_icons(F[i]); draw(F[i]); } return 0;
    case M_TRAY:
        if (l == WM_LBUTTONUP || l == WM_RBUTTONUP) { POINT p; GetCursorPos(&p); spawn(NULL, 0, L"/tray %d %d %d", p.x, p.y, hidden); }
        return 0;
    case M_UNWATCH: unwatch_all(); SetTimer(h, T_REWATCH, 15000, NULL); return 0;
    case M_SYNC: KillTimer(h, T_REWATCH); sync_all(); return 0;
    case M_CMD:
        if (l == C_HIDE || l == C_SHOW) {
            hidden = l == C_HIDE;
            for (int i = 0; i < nF; i++) if (F[i]->h) ShowWindow(F[i]->h, hidden ? SW_HIDE : SW_SHOWNOACTIVATE);
        }
        if (l == C_CLICK) { oneclick = w != 0; return 0; }
        for (int i = 0; i < nF; i++) if (F[i]->h == (HWND)w) {
            if (l == C_ROLL) {
                F[i]->roll = !F[i]->roll;
                F[i]->hold = F[i]->roll && mouse_in(F[i]);
                F[i]->peek = FALSE;
                F[i]->hover = -1;
                if (!F[i]->roll) bring_up(F[i]);
                if (F[i]->hold) track_leave(F[i]->h);
            }
            else if (l >= C_TINT && l < C_TINT + NTINT) F[i]->tint = (int)l - C_TINT;
            else {
                WCHAR p[MAX_PATH];
                if (l == C_SORT && cache_path(p, F[i]->name, L".order")) { DeleteFileW(p); scan(F[i]); }
                return 0;
            }
            save(F[i]);
            draw(F[i]);
            recut();
            break;
        }
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
        attach_tries = 0;
        if (m == WM_DISPLAYCHANGE) name_setup();
        if (w == SPI_SETHIGHCONTRAST) for (int i = 0; i < nF; i++) draw(F[i]);
        if (m == WM_DISPLAYCHANGE || w == SPI_SETDESKWALLPAPER) attach();
        if (m == WM_DISPLAYCHANGE) for (int i = 0; i < nF; i++) { load(F[i]); if (F[i]->h) set_dpi(F[i], GetDpiForWindow(F[i]->h)); want_icons(F[i]); draw(F[i]); }
        recut();
        return 0;
    case WM_SYSCOLORCHANGE: for (int i = 0; i < nF; i++) draw(F[i]); return 0;
    case WM_CLOSE: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void resident(BOOL boot)
{
    WNDCLASSW c = { 0 };
    WCHAR p[MAX_PATH];
    c.hInstance = inst;
    c.lpfnWndProc = host_proc;
    c.lpszClassName = HOST_CLASS;
    RegisterClassW(&c);
    c.style = CS_DBLCLKS;
    c.lpfnWndProc = box_proc;
    c.lpszClassName = BOX_CLASS;
    RegisterClassW(&c);
    taskbar_msg = RegisterWindowMessageW(L"TaskbarCreated");

    CreateDirectoryW(cachedir, NULL);
    CreateDirectoryW(root, NULL);
    HANDLE h = CreateFileW(ini, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {                    /* a UTF-16 mark makes the ini functions keep any name */
        DWORD n;
        WriteFile(h, "\xff\xfe", 2, &n, NULL);
        CloseHandle(h);
    }
    host = CreateWindowExW(WS_EX_TOOLWINDOW, HOST_CLASS, NULL, WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    if (!host) return;
    name_setup();
    oneclick = pref(L"oneclick");
    sync_root();
    if (!nF && !boot && join(p, root, L"Apps")) { CreateDirectoryW(p, NULL); sync_root(); }
    attach();
    add_tray();

    for (;;) {
        HANDLE hs[MAXF + 1];
        Bin *who[MAXF + 1];
        DWORD n = 0;
        if (rootwatch) { who[n] = NULL; hs[n++] = rootwatch; }
        for (int i = 0; i < nF; i++) if (F[i]->watch) { who[n] = F[i]; hs[n++] = F[i]->watch; }
        DWORD r = MsgWaitForMultipleObjectsEx(n, hs, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (r < n) {
            if (who[r]) who[r]->dirty = TRUE; else rootdirty = TRUE;
            if (!FindNextChangeNotification(hs[r])) {   /* the folder is gone: a dead handle would wake us for ever */
                FindCloseChangeNotification(hs[r]);
                if (who[r]) who[r]->watch = NULL; else rootwatch = NULL;
                rootdirty = TRUE;
            }
            if (!syncing) { syncing = TRUE; SetTimer(host, T_SYNC, 150, NULL); }
        } else if (r == WAIT_FAILED) {
            unwatch_all();
            SetTimer(host, T_REWATCH, 5000, NULL);
        }
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { spawn(NULL, 0, L"/traydel %u", (UINT)(UINT_PTR)host); return; }
            DispatchMessageW(&m);
        }
    }
}

/* ====================================================================== */
/* Helpers: each runs in its own short-lived process                      */
/* ====================================================================== */

#define API(dll, ret, name, args) typedef ret (WINAPI *P_##name) args; static P_##name p_##name;
API(shell32, HRESULT, SHGetKnownFolderPath, (REFKNOWNFOLDERID, DWORD, HANDLE, PWSTR *))
API(shell32, int, SHFileOperationW, (LPSHFILEOPSTRUCTW))
API(shell32, BOOL, ShellExecuteExW, (SHELLEXECUTEINFOW *))
API(shell32, DWORD_PTR, SHGetFileInfoW, (LPCWSTR, DWORD, SHFILEINFOW *, UINT, UINT))
API(shell32, HRESULT, SHCreateItemFromParsingName, (PCWSTR, IBindCtx *, REFIID, void **))
API(shell32, HRESULT, SHParseDisplayName, (PCWSTR, IBindCtx *, PIDLIST_ABSOLUTE *, SFGAOF, SFGAOF *))
API(shell32, HRESULT, SHBindToParent, (PCIDLIST_ABSOLUTE, REFIID, void **, PCUITEMID_CHILD *))
API(shell32, BOOL, Shell_NotifyIconW, (DWORD, NOTIFYICONDATAW *))
API(ole32, HRESULT, OleInitialize, (void *))
API(ole32, HRESULT, OleFlushClipboard, (void))
API(ole32, HRESULT, CoCreateInstance, (REFCLSID, IUnknown *, DWORD, REFIID, void **))
API(advapi32, LSTATUS, RegGetValueW, (HKEY, LPCWSTR, LPCWSTR, DWORD, DWORD *, void *, DWORD *))
API(advapi32, LSTATUS, RegSetKeyValueW, (HKEY, LPCWSTR, LPCWSTR, DWORD, const void *, DWORD))
API(advapi32, LSTATUS, RegDeleteKeyValueW, (HKEY, LPCWSTR, LPCWSTR))

static WCHAR desktop[MAX_PATH], pubdesk[MAX_PATH];
#define GET(m, n) (p_##n = (P_##n)(void *)GetProcAddress(m, #n))

static void known(REFKNOWNFOLDERID id, WCHAR out[MAX_PATH])
{
    PWSTR s = NULL;
    out[0] = 0;
    if (SUCCEEDED(p_SHGetKnownFolderPath(id, 0, NULL, &s)) && s && lstrlenW(s) < MAX_PATH) lstrcpyW(out, s);
}

static BOOL load_shell(void)
{
    HMODULE s = LoadLibraryExW(L"shell32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE o = LoadLibraryExW(L"ole32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!s || !o || !GET(s, SHGetKnownFolderPath) || !GET(s, SHFileOperationW) || !GET(s, ShellExecuteExW) || !GET(s, SHGetFileInfoW) ||
        !GET(s, SHCreateItemFromParsingName) || !GET(s, SHParseDisplayName) || !GET(s, SHBindToParent) || !GET(s, Shell_NotifyIconW) ||
        !GET(o, OleInitialize) || !GET(o, OleFlushClipboard) || !GET(o, CoCreateInstance)) return FALSE;
    p_OleInitialize(NULL);
    known(&FOLDERID_Desktop, desktop);
    known(&FOLDERID_PublicDesktop, pubdesk);
    return lstrlenW(desktop) > 3;
}

static HWND find_host(void) { return FindWindowW(HOST_CLASS, NULL); }
static void tell(UINT m) { DWORD_PTR r; HWND h = find_host(); if (h) SendMessageTimeoutW(h, m, 0, 0, SMTO_ABORTIFHUNG, 3000, &r); }

/* ---------- boxes ---------- */

/* Nothing we show may stay over the person's apps: every menu and box closes as
 * soon as they click or switch to anything that is not ours. Windows does that
 * for menus only when we hold the foreground, so this check covers the rest. It
 * runs on a timer only while something is open, and only in the helper. */
static HWND front;
static BOOL held;
static BOOL any_button(void) { return GetAsyncKeyState(VK_LBUTTON) < 0 || GetAsyncKeyState(VK_RBUTTON) < 0 || GetAsyncKeyState(VK_MBUTTON) < 0; }
static void click_watch(HWND h)
{
    held = any_button();
    front = GetForegroundWindow();
    SetTimer(h, 1, 20, NULL);
}
static BOOL ours(HWND h) { DWORD pid = 0; GetWindowThreadProcessId(h, &pid); return pid == GetCurrentProcessId(); }
static BOOL clicked_off(void)
{
    POINT p;
    BOOL now = any_button(), hit = now && !held;
    held = now;
    HWND f = GetForegroundWindow();
    if (f != front) { if (front && ours(front) && f && !ours(f)) return TRUE; front = f; }
    GetCursorPos(&p);
    return hit && !ours(WindowFromPoint(p));
}

static WCHAR boxtext[NAMELEN];
static INT_PTR CALLBACK box_dlg(HWND h, UINT m, WPARAM w, LPARAM l)
{
    HWND edit = GetDlgItem(h, 10);
    (void)l;
    switch (m) {
    case WM_INITDIALOG:
        SetForegroundWindow(h);
        click_watch(h);
        if (!edit) return TRUE;
        SendMessageW(edit, EM_LIMITTEXT, 60, 0);
        SetWindowTextW(edit, boxtext);
        SendMessageW(edit, EM_SETSEL, 0, -1);
        SetFocus(edit);
        return FALSE;
    case WM_TIMER:
        if (clicked_off()) EndDialog(h, 0);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) != IDOK && LOWORD(w) != IDCANCEL) return FALSE;
        if (edit) GetWindowTextW(edit, boxtext, NAMELEN);
        EndDialog(h, LOWORD(w) == IDOK);
        return TRUE;
    }
    return FALSE;
}

static WORD *put(WORD *p, const WCHAR *s) { do *p++ = *s; while (*s++); return p; }
static WORD *ctl(WORD *p, DWORD style, int x, int y, int cx, int cy, WORD id, WORD cls, const WCHAR *t)
{
    p = (WORD *)(((ULONG_PTR)p + 3) & ~(ULONG_PTR)3);
    DLGITEMTEMPLATE d = { style | WS_CHILD | WS_VISIBLE, 0, x, y, cx, cy, id };
    memcpy(p, &d, sizeof d);
    p = (WORD *)((BYTE *)p + sizeof d);
    *p++ = 0xffff; *p++ = cls;
    p = put(p, t);
    *p++ = 0;
    return p;
}

/* One small dialog for everything: a name field when title is given, else text.
 * Opens at the mouse, never on top of other windows. */
static BOOL show_box(const WCHAR *title, const WCHAR *text, BOOL cancel)
{
    static DWORD buf[1024];                             /* text must stay under about 900 characters */
    memset(buf, 0, sizeof buf);
    DLGTEMPLATE t = { DS_SETFONT | DS_MODALFRAME | DS_CENTERMOUSE | WS_POPUP | WS_CAPTION | WS_SYSMENU, WS_EX_TOOLWINDOW, cancel ? 4 : 3, 0, 0, title ? 180 : 220, title ? 58 : lstrlenW(text) > 190 ? 124 : 84 };
    if (!title) t.cdit--;
    memcpy(buf, &t, sizeof t);
    WORD *p = (WORD *)((BYTE *)buf + sizeof t);
    *p++ = 0; *p++ = 0;
    p = put(p, title ? title : APP);
    *p++ = 9;
    p = put(p, L"Segoe UI");
    int y = t.cy - 22, x = t.cx - 58;
    if (title) {
        p = ctl(p, SS_LEFT, 8, 11, 26, 10, 11, 0x82, L"Name:");
        p = ctl(p, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 36, 9, 136, 13, 10, 0x81, L"");
    } else p = ctl(p, SS_LEFT | SS_NOPREFIX, 8, 9, 204, t.cy - 36, 11, 0x82, text);
    p = ctl(p, BS_DEFPUSHBUTTON | WS_TABSTOP, cancel ? x - 54 : x, y, 50, 14, IDOK, 0x80, L"OK");
    if (cancel) ctl(p, WS_TABSTOP, x, y, 50, 14, IDCANCEL, 0x80, L"Cancel");
    return DialogBoxIndirectParamW(inst, (DLGTEMPLATE *)buf, NULL, box_dlg, 0) == 1;
}
static BOOL confirm(const WCHAR *t) { return show_box(NULL, t, TRUE); }
static void warn(const WCHAR *t) { show_box(NULL, t, FALSE); }


/* A name in dir that nothing uses yet: "a.txt", "a (2).txt", ... */
static BOOL unique(WCHAR out[MAX_PATH], const WCHAR *dir, const WCHAR *name)
{
    WCHAR stem[MAX_PATH], n[MAX_PATH + 16];
    int l = lstrlenW(name), dot = l;
    if (!join(out, dir, name)) return FALSE;
    if (GetFileAttributesW(out) == INVALID_FILE_ATTRIBUTES) return TRUE;
    for (int i = l - 1; i > 0; i--) if (name[i] == '.') { dot = i; break; }
    lstrcpynW(stem, name, dot + 1);
    for (int k = 2; k < 1000; k++) {
        wsprintfW(n, L"%s (%d)%s", stem, k, name + dot);
        if (!join(out, dir, n)) return FALSE;
        if (GetFileAttributesW(out) == INVALID_FILE_ATTRIBUTES) return TRUE;
    }
    return FALSE;
}

/* ---------- undo ---------- */

/* What the last helper that moved anything did, one line each:
 *   M <from> <to>     an item was moved
 *   B <name> <place>  a bin was removed
 * Undoing plays it backwards through move_item, so it can go no further than a
 * drag could and never overwrites. */
static HANDLE ulog;
static BOOL undoing;
static BOOL undo_path(WCHAR out[MAX_PATH]) { return join(out, cachedir, L"undo.txt"); }
static void forget_undo(void) { WCHAR p[MAX_PATH]; if (!ulog && !undoing && undo_path(p)) DeleteFileW(p); }
static BOOL can_undo(void) { WCHAR p[MAX_PATH]; return undo_path(p) && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }

static void note(const WCHAR *kind, const WCHAR *a, const WCHAR *b)
{
    WCHAR p[MAX_PATH];
    const WCHAR *part[] = { kind, L"\t", a, L"\t", b, L"\n" };
    DWORD n;
    if (undoing || !undo_path(p)) return;
    if (!ulog) ulog = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    if (ulog != INVALID_HANDLE_VALUE) for (int i = 0; i < 6; i++) WriteFile(ulog, part[i], lstrlenW(part[i]) * 2, &n, NULL);
}

/* Helpers that move things take turns, so that two drops in a row can't mix up
 * their undo notes. Held until the work is reported or the helper exits. */
static HANDLE turn;
static void take_turn(void) { if (!turn && (turn = CreateMutexW(NULL, FALSE, L"Local\\BinsMoving")) != NULL) WaitForSingleObject(turn, INFINITE); }
static void end_turn(void)
{
    if (ulog && ulog != INVALID_HANDLE_VALUE) CloseHandle(ulog);
    ulog = NULL;
    if (turn) { ReleaseMutex(turn); CloseHandle(turn); turn = NULL; }
}

static BOOL on_desktop(const WCHAR *parent) { return same(parent, desktop) || (pubdesk[0] && same(parent, pubdesk)); }

/* The only function that moves anything. It refuses every source that is not
 * directly on the desktop or directly inside a bin, and every destination
 * that is not the desktop or a bin. It never overwrites. "as" is the name to
 * give it there, or NULL to keep its own. */
static BOOL halfway;                                    /* a move to another drive stopped part of the way */
static BOOL stuck;                                      /* an emptied bin's folder is still in use */
static BOOL move_item(const WCHAR *src, const WCHAR *dstdir, const WCHAR *as)
{
    WCHAR parent[MAX_PATH], dst[MAX_PATH]; const WCHAR *name;
    if (!split(src, parent, &name) || GetFileAttributesW(src) == INVALID_FILE_ATTRIBUTES) return FALSE;
    if (!on_desktop(parent) && !is_bin(parent)) return FALSE;
    if (!same(dstdir, desktop) && !is_bin(dstdir)) return FALSE;
    if (same(parent, dstdir) || same(src, root) || same(src, dstdir) || same(name, L"desktop.ini")) return FALSE;
    if (same(src, exe) && !same(dstdir, desktop)) return FALSE;     /* the running app would lose itself */
    if (!as) as = name;
    take_turn();
    if (leaf(as) != as || !unique(dst, dstdir, as)) return FALSE;
    if (!split(dst, parent, &name) || !same(parent, dstdir)) return FALSE;
    if (MoveFileW(src, dst)) { note(L"M", src, dst); return TRUE; }
    if (GetLastError() == ERROR_SHARING_VIOLATION || GetLastError() == ERROR_LOCK_VIOLATION) return FALSE;    /* in use: our own notice will do */
    /* Another drive, or the shared desktop, which needs the shell's consent prompt. */
    WCHAR a[MAX_PATH + 1], b[MAX_PATH + 1];
    memset(a, 0, sizeof a); memset(b, 0, sizeof b);
    lstrcpyW(a, src); lstrcpyW(b, dst);
    SHFILEOPSTRUCTW op = { NULL, FO_MOVE, a, b, FOF_ALLOWUNDO | FOF_RENAMEONCOLLISION | FOF_NOCONFIRMATION };
    BOOL ok = !p_SHFileOperationW(&op) && !op.fAnyOperationsAborted;
    if (ok) note(L"M", src, dst);
    else if (GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES) halfway = TRUE;
    return ok;
}

/* Says how many stayed behind, if any did. */
static void report(int failed, int hiddenones, const WCHAR *where)
{
    WCHAR t[700], *o = t;
    end_turn();
    if (failed) o += wsprintfW(o, L"%d item(s) could not be moved. They are still %s.\n\n", failed, where);
    if (halfway) o += wsprintfW(o, L"One move stopped partway, so its files may be in both places. Nothing was deleted.\n\n");
    if (stuck) o += wsprintfW(o, L"An open program is still using the folder, so the empty " GROUP L" was kept. Close the program and remove it again.\n\n");
    if (hiddenones) wsprintfW(o, L"%d hidden item(s) stayed where they were, because a " GROUP L" would not show them.", hiddenones);
    if (failed || halfway || stuck || hiddenones) warn(t);
}

/* Once, before the first icon leaves the desktop: say where it goes. */
static BOOL explained(void)
{
    static const WCHAR *const vars[] = { L"OneDrive", L"OneDriveConsumer", L"OneDriveCommercial" };
    WCHAR t[900], v[MAX_PATH];
    BOOL cloud = FALSE;
    if (pref(L"told")) return TRUE;
    for (int i = 0; i < 3; i++) {
        DWORD n = GetEnvironmentVariableW(vars[i], v, MAX_PATH);
        if (n > 3 && n < MAX_PATH && CompareStringOrdinal(desktop, n, v, n, TRUE) == CSTR_EQUAL && (desktop[n] == '\\' || !desktop[n])) cloud = TRUE;
    }
    lstrcpyW(t, L"Icons you put in a " GROUP L" move off your desktop into this folder:\n");
    lstrcatW(t, root);
    lstrcatW(t, L"\n\nYou can drag them back at any time, or use \"Undo last move\".");
    if (cloud) lstrcatW(t, L"\n\nOneDrive backs up your desktop, but not that folder. Files you put in a " GROUP L" are no longer backed up.");
    if (!confirm(t)) return FALSE;
    set_pref(L"told", TRUE);
    return TRUE;
}

static BOOL make_link(const WCHAR *src, const WCHAR *bin)
{
    WCHAR out[MAX_PATH], n[MAX_PATH + 8], parent[MAX_PATH]; const WCHAR *name;
    int l = lstrlenW(src);
    if (l > 4 && (same(src + l - 4, L".lnk") || same(src + l - 4, L".url"))) {
        return unique(out, bin, leaf(src)) && CopyFileW(src, out, TRUE);
    }
    if (!split(src, parent, &name)) { parent[0] = 0; name = leaf(src); }
    if (!name[0]) { n[0] = src[0]; n[1] = 0; lstrcatW(n, L" drive"); } else lstrcpyW(n, name);
    int e = lstrlenW(n);
    if (e > 4 && same(n + e - 4, L".exe")) n[e - 4] = 0;
    lstrcatW(n, L".lnk");
    IShellLinkW *sl;
    IPersistFile *pf;
    if (!unique(out, bin, n) || FAILED(p_CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&sl))) return FALSE;
    BOOL ok = FALSE;
    IShellLinkW_SetPath(sl, src);
    if (parent[0]) IShellLinkW_SetWorkingDirectory(sl, parent);
    if (SUCCEEDED(IShellLinkW_QueryInterface(sl, &IID_IPersistFile, (void **)&pf))) {
        ok = SUCCEEDED(IPersistFile_Save(pf, out, TRUE));
        IPersistFile_Release(pf);
    }
    IShellLinkW_Release(sl);
    return ok;
}

static void do_add(const WCHAR *bin, HANDLE m)
{
    MEMORY_BASIC_INFORMATION mi;
    WCHAR p[MAX_PATH], parent[MAX_PATH]; const WCHAR *name;
    if (!is_bin(bin)) return;
    const BYTE *b = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
    if (!b || !VirtualQuery(b, &mi, sizeof mi)) return;
    const DROPFILES *d = (const DROPFILES *)b;
    SIZE_T end = mi.RegionSize, at = d->pFiles;
    int failed = 0, unseen = 0;
    while (at + 2 <= end) {
        int n = 0, k = 0;
        if (d->fWide) for (; at + 2 <= end && *(const WCHAR *)(b + at); at += 2) { if (n < MAX_PATH - 1) p[n] = *(const WCHAR *)(b + at); n++; }
        else {
            while (at + k < end && b[at + k]) k++;
            if (k) n = MultiByteToWideChar(CP_ACP, 0, (const char *)b + at, k, p, MAX_PATH - 1);
            at += k;
        }
        at += d->fWide ? 2 : 1;
        if (!n && !k) break;
        if (!n || n >= MAX_PATH) { failed++; continue; }
        p[n] = 0;
        DWORD attr = GetFileAttributesW(p);
        if (attr == INVALID_FILE_ATTRIBUTES) failed++;
        else if (split(p, parent, &name) && (on_desktop(parent) || is_bin(parent))) {
            if (same(parent, bin)) continue;
            if (attr & FILE_ATTRIBUTE_HIDDEN) { unseen++; continue; }
            if (on_desktop(parent) && !explained()) return;
            if (!move_item(p, bin, NULL)) failed++;
        } else if (make_link(p, bin)) forget_undo();    /* a shortcut is not a move: don't offer to undo an older one */
        else failed++;
    }
    report(failed, unseen, L"where they were");
}

/* Moves everything in a bin to the desktop, then removes the empty folder.
 * Returns how many items stayed. */
static int empty_bin(const WCHAR *bin)
{
    WCHAR q[MAX_PATH], p[MAX_PATH], s[NAMELEN], v[128];
    WIN32_FIND_DATAW fd;
    int n = 0, left = 0;
    if (!is_bin(bin) || !join(q, bin, L"*")) return 0;
    /* Collect first: moving while listing can skip entries. */
    WCHAR (*list)[MAX_PATH] = NULL;
    int cap = 0;
    HANDLE h = FindFirstFileW(q, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (same(fd.cFileName, L".") || same(fd.cFileName, L"..") || same(fd.cFileName, L"desktop.ini")) continue;
            if (n == cap) {
                WCHAR (*b)[MAX_PATH] = xalloc((cap + 64) * sizeof *b);
                if (!b) { left++; break; }
                if (n) memcpy(b, list, n * sizeof *b);
                xfree(list);
                list = b; cap += 64;
            }
            lstrcpynW(list[n++], fd.cFileName, MAX_PATH);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    } else left++;
    for (int i = 0; i < n; i++) if (!join(p, bin, list[i]) || !is_bin_item(p) || !move_item(p, desktop, NULL)) left++;
    xfree(list);
    if (left) return left;
    if (join(p, bin, L"desktop.ini")) { SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL); DeleteFileW(p); }
    SetFileAttributesW(bin, FILE_ATTRIBUTE_NORMAL);
    if (!RemoveDirectoryW(bin) || GetFileAttributesW(bin) != INVALID_FILE_ATTRIBUTES) stuck = TRUE;           /* only ever succeeds on an empty folder */
    else if (lstrlenW(leaf(bin)) < NAMELEN) {
        section(s, leaf(bin));
        GetPrivateProfileStringW(s, L"pos", L"", v, 128, ini);
        note(L"B", leaf(bin), v);
        WritePrivateProfileStringW(s, NULL, NULL, ini);
        if (cache_path(p, leaf(bin), L".icons")) DeleteFileW(p);
    }
    return 0;
}

static void do_remove(const WCHAR *bin)
{
    WCHAR t[512];
    if (!is_bin(bin)) return;
    wsprintfW(t, L"Remove the " GROUP L" \"%s\"?\n\nEverything in it goes back to your desktop. Nothing is deleted.", leaf(bin));
    if (!confirm(t)) return;
    tell(M_UNWATCH);
    int left = empty_bin(bin);
    tell(M_SYNC);
    report(left, 0, L"in the " GROUP L", so it was kept");
}

/* Asks for a bin name and cleans it. False on cancel or an unusable name. */
static BOOL name_box(const WCHAR *title, const WCHAR *start)
{
    lstrcpynW(boxtext, start, NAMELEN);
    if (!show_box(title, NULL, TRUE)) return FALSE;
    int n = 0;
    for (WCHAR *c = boxtext; *c; c++) {
        BOOL bad = *c < 32;
        for (const WCHAR *b = L"\\/:*?\"<>|[]"; *b; b++) bad |= *c == *b;
        if (!bad && (n || *c != ' ')) boxtext[n++] = *c;
    }
    while (n && (boxtext[n - 1] == ' ' || boxtext[n - 1] == '.')) n--;
    boxtext[n] = 0;
    return n > 0;
}

static int count_bins(void)
{
    WCHAR q[MAX_PATH];
    WIN32_FIND_DATAW fd;
    int n = 0;
    HANDLE h = join(q, root, L"*") ? FindFirstFileW(q, &fd) : INVALID_HANDLE_VALUE;
    if (h == INVALID_HANDLE_VALUE) return 0;
    do n += shown(&fd) && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0; while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

/* The icons selected on the desktop, as full paths. Selecting is what Explorer does
 * with a box drawn around icons. Things that are not files, such as the Recycle Bin,
 * and hidden files are left out. */
static WCHAR (*picked)[MAX_PATH];
static int npicked;
static void pick(const WCHAR *path)
{
    WCHAR parent[MAX_PATH]; const WCHAR *name;
    static int cap;
    DWORD a = GetFileAttributesW(path);
    if (lstrlenW(path) >= MAX_PATH || a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_HIDDEN) || !split(path, parent, &name) || !on_desktop(parent) || same(path, root)) return;
    if (npicked == cap) {
        WCHAR (*b)[MAX_PATH] = xalloc((cap + 64) * sizeof *b);
        if (!b) return;
        if (npicked) memcpy(b, picked, npicked * sizeof *b);
        xfree(picked);
        picked = b; cap += 64;
    }
    lstrcpyW(picked[npicked++], path);
}

static void pick_selected(void)
{
#ifdef TEST_SELECTION                                   /* no Explorer in the test sandbox: read a list instead */
    WCHAR k[8], v[MAX_PATH];
    for (int i = 1; wsprintfW(k, L"%d", i), GetPrivateProfileStringW(L"sel", k, L"", v, MAX_PATH, L"C:\\pk\\sel.ini"); i++) pick(v);
#else
    IShellWindows *sw;
    IDispatch *d = NULL;
    IServiceProvider *sp;
    IShellBrowser *sb = NULL;
    IShellView *view = NULL;
    IFolderView *fv = NULL;
    IShellItemArray *all = NULL;
    VARIANT where, none;
    LONG wnd;
    DWORD n = 0;
    memset(&where, 0, sizeof where); memset(&none, 0, sizeof none);
    where.vt = VT_I4;                                   /* CSIDL_DESKTOP is 0 */
    if (FAILED(p_CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER, &IID_IShellWindows, (void **)&sw))) return;
    if (IShellWindows_FindWindowSW(sw, &where, &none, SWC_DESKTOP, &wnd, SWFO_NEEDDISPATCH, &d) == S_OK && d) {
        if (SUCCEEDED(IDispatch_QueryInterface(d, &IID_IServiceProvider, (void **)&sp))) {
            IServiceProvider_QueryService(sp, &top_browser, &IID_IShellBrowser, (void **)&sb);
            IServiceProvider_Release(sp);
        }
        IDispatch_Release(d);
    }
    IShellWindows_Release(sw);
    if (sb) { IShellBrowser_QueryActiveShellView(sb, &view); IShellBrowser_Release(sb); }
    if (view) { IShellView_QueryInterface(view, &IID_IFolderView, (void **)&fv); IShellView_Release(view); }
    if (fv) { IFolderView_Items(fv, SVGIO_SELECTION, &IID_IShellItemArray, (void **)&all); IFolderView_Release(fv); }
    if (!all) return;
    IShellItemArray_GetCount(all, &n);
    for (DWORD i = 0; i < n; i++) {
        IShellItem *it;
        PWSTR p = NULL;
        if (FAILED(IShellItemArray_GetItemAt(all, i, &it))) continue;
        if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p)) && p) pick(p);
        IShellItem_Release(it);
    }
    IShellItemArray_Release(all);
#endif
}

/* at: "x,y,w,h" for a bin drawn on the desktop, or NULL for the next free spot.
 * fill: put the picked icons in it. */
static void do_new(const WCHAR *at, BOOL fill)
{
    WCHAR p[MAX_PATH], v2[MAX_PATH], n[NAMELEN], v[128];
    int failed = 0;
    if (count_bins() >= MAXF) { warn(L"There are already 60 " GROUP L"s, which is the most there can be."); return; }
    lstrcpyW(n, L"New " GROUP);
    for (int k = 2; k < 100 && join(p, root, n) && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; k++) wsprintfW(n, L"New " GROUP L" %d", k);
    if (!name_box(L"New " GROUP, n)) return;
    CreateDirectoryW(root, NULL);
    if (!join(p, root, boxtext) || GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) { warn(L"There is already a " GROUP L" with that name."); return; }
    if (fill && !explained()) return;
    section(n, boxtext);                                /* the place goes in before the folder exists, so the first look finds it */
    WritePrivateProfileStringW(n, NULL, NULL, ini);
    if (cache_path(v2, boxtext, L".order")) DeleteFileW(v2);        /* left by a removed bin, for undo */
    if (at) { lstrcpyW(v, at); WritePrivateProfileStringW(n, L"pos", v, ini); }
    if (!CreateDirectoryW(p, NULL)) { warn(L"That name can't be used."); return; }
    PostMessageW(find_host(), M_CMD, 0, C_SHOW);
    for (int i = 0; fill && i < npicked; i++) if (!move_item(picked[i], p, NULL)) failed++;
    tell(M_SYNC);
    report(failed, 0, L"on the desktop");
}

/* Everything back on the desktop, for good: also what to do before uninstalling. */
static BOOL boot_state(int set);
static void toggle_boot(BOOL on);
static BOOL packaged(void);
static void do_back(void)
{
    WCHAR q[MAX_PATH], p[MAX_PATH];
    WCHAR (*names)[NAMELEN] = xalloc(MAXF * 4 * sizeof *names);
    WIN32_FIND_DATAW fd;
    int n = 0, left = 0;
    static const WCHAR ask[] = L"Put everything back on the desktop?\n\nEvery " GROUP L" is emptied onto your desktop and removed. Nothing is deleted. " APP L" then closes";
    WCHAR t[400];
    lstrcpyW(t, ask);
    lstrcatW(t, packaged() ? L", and Windows Settings opens so that you can turn off its startup." : L", and Start with Windows is turned off.");
    if (!names || !confirm(t)) return;
    HANDLE h = join(q, root, L"*") ? FindFirstFileW(q, &fd) : INVALID_HANDLE_VALUE;
    if (h == INVALID_HANDLE_VALUE) return;
    do if (shown(&fd) && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && lstrlenW(fd.cFileName) < NAMELEN && n < MAXF * 4) lstrcpyW(names[n++], fd.cFileName);
    while (FindNextFileW(h, &fd));
    FindClose(h);
    tell(M_UNWATCH);
    for (int i = 0; i < n; i++) if (join(p, root, names[i])) left += empty_bin(p);
    tell(M_SYNC);
    report(left, 0, L"in their " GROUP L"s, so " APP L" stays open");
    if (left || stuck) return;
    toggle_boot(TRUE);
    PostMessageW(find_host(), WM_CLOSE, 0, 0);
}

static void do_undo(void)
{
    WCHAR p[MAX_PATH], dir[MAX_PATH], *b, *line[3], **again; const WCHAR *name;
    DWORD got = 0, size;
    int done = 0, failed = 0, keep = 0;
    if (!undo_path(p)) return;
    take_turn();
    HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    size = GetFileSize(h, NULL);
    b = size < 0x2000000 ? xalloc(size + 2) : NULL;
    if (b) ReadFile(h, b, size & ~1u, &got, NULL);
    CloseHandle(h);
    again = xalloc((size / 4 + 2) * sizeof *again);     /* a line has at least 4 characters and gives 2 pointers */
    if (!b || !again) return;
    undoing = TRUE;
    tell(M_UNWATCH);
    for (WCHAR *e = b + got / 2; e > b;) {              /* last line first */
        while (e > b && e[-1] == '\n') *--e = 0;
        while (e > b && e[-1] != '\n') e--;
        int k = 0;
        line[0] = line[1] = line[2] = e;
        for (WCHAR *c = e; *c && k < 2; c++) if (*c == '\t') { *c = 0; line[++k] = c + 1; }
        if (k < 2) continue;
        if (line[0][0] == 'B' && leaf(line[1]) == line[1] && lstrlenW(line[1]) < NAMELEN && join(p, root, line[1]) && split(p, dir, &name) && same(dir, root)) {
            WCHAR s[NAMELEN];
            if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) continue;
            section(s, line[1]);
            if (line[2][0]) WritePrivateProfileStringW(s, L"pos", line[2], ini);
            CreateDirectoryW(p, NULL);
        }
        if (line[0][0] == 'M') {
            if (split(line[1], dir, &name) && move_item(line[2], on_desktop(dir) ? desktop : dir, name)) done++;
            else {
                if (GetFileAttributesW(line[2]) != INVALID_FILE_ATTRIBUTES) { again[2 * keep] = line[1]; again[2 * keep++ + 1] = line[2]; }
                failed++;
            }
        }
    }
    undoing = FALSE;
    forget_undo();
    while (keep-- > 0) note(L"M", again[2 * keep], again[2 * keep + 1]);    /* perhaps open in a program: can be tried again */
    tell(M_SYNC);
    if (failed) report(failed, 0, done ? L"where you last put them" : L"where you last put them, or have been renamed or deleted");
}

static void do_rename(const WCHAR *bin)
{
    WCHAR p[MAX_PATH], a[NAMELEN], b[NAMELEN];
    WCHAR *v = xalloc(4096 * 2);
    if (!v || !is_bin(bin) || !name_box(L"Rename " GROUP, leaf(bin)) || lstrcmpW(boxtext, leaf(bin)) == 0) return;
    if (!join(p, root, boxtext)) return;
    section(a, leaf(bin)); section(b, boxtext);
    GetPrivateProfileSectionW(a, v, 4096, ini);
    tell(M_UNWATCH);
    if (MoveFileW(bin, p)) {
        WCHAR c1[MAX_PATH], c2[MAX_PATH];
        WritePrivateProfileStringW(a, NULL, NULL, ini);
        if (v[0]) WritePrivateProfileSectionW(b, v, ini);
        if (cache_path(c1, leaf(bin), L".icons") && cache_path(c2, boxtext, L".icons")) MoveFileExW(c1, c2, MOVEFILE_REPLACE_EXISTING);
        if (cache_path(c1, leaf(bin), L".order") && cache_path(c2, boxtext, L".order")) MoveFileExW(c1, c2, MOVEFILE_REPLACE_EXISTING);
        forget_undo();                                  /* it names the old folder */
    } else warn(GetLastError() == ERROR_ALREADY_EXISTS ? L"There is already a " GROUP L" with that name." : L"That name can't be used.");
    tell(M_SYNC);
}

/* ---------- start with Windows ---------- */
#define RUNKEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define OKKEY  L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run"

/* Installed from the Store, the registry entry would go to a private copy that
 * Windows never reads. The package declares a startup entry instead, which people
 * switch on in Settings. */
static BOOL packaged(void)
{
    UINT32 n = 0;
    LONG (WINAPI *f)(UINT32 *, PWSTR) = (void *)GetProcAddress(GetModuleHandleW(L"kernel32"), "GetCurrentPackageFullName");
    return f && f(&n, NULL) == ERROR_INSUFFICIENT_BUFFER;
}

static BOOL boot_state(int set /* -1 reads */)
{
    if (packaged()) return FALSE;
    WCHAR want[MAX_PATH + 16], v[MAX_PATH + 16];
    DWORD n = sizeof v;
    HMODULE a = LoadLibraryExW(L"advapi32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!a || !GET(a, RegGetValueW) || !GET(a, RegSetKeyValueW) || !GET(a, RegDeleteKeyValueW)) return FALSE;
    lstrcpyW(want, L"\""); lstrcatW(want, exe); lstrcatW(want, L"\" /boot");
    if (set == 1) {
        p_RegSetKeyValueW(HKEY_CURRENT_USER, RUNKEY, APP, REG_SZ, want, (lstrlenW(want) + 1) * 2);
        p_RegDeleteKeyValueW(HKEY_CURRENT_USER, OKKEY, APP);        /* clears an earlier "Disabled" in Task Manager */
    }
    if (set == 0) p_RegDeleteKeyValueW(HKEY_CURRENT_USER, RUNKEY, APP);
    if (p_RegGetValueW(HKEY_CURRENT_USER, RUNKEY, APP, RRF_RT_REG_SZ, NULL, v, &n) || !same(v, want)) return FALSE;
    BYTE ok[64];                                        /* Task Manager notes "Disabled" here as an odd first byte */
    n = sizeof ok;
    return p_RegGetValueW(HKEY_CURRENT_USER, OKKEY, APP, RRF_RT_REG_BINARY, NULL, ok, &n) || !n || !(ok[0] & 1);
}

/* ---------- menus ---------- */
static IContextMenu2 *cm2;
static LRESULT CALLBACK menu_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_TIMER && w == 1) { if (clicked_off()) EndMenu(); return 0; }
    if (cm2 && (m == WM_INITMENUPOPUP || m == WM_DRAWITEM || m == WM_MEASUREITEM) && SUCCEEDED(IContextMenu2_HandleMenuMsg(cm2, m, w, l))) return 0;
    return DefWindowProcW(h, m, w, l);
}

static HWND menu_window(int x, int y)
{
    WNDCLASSW c = { 0 };
    c.lpfnWndProc = menu_proc; c.hInstance = inst; c.lpszClassName = L"BinsMenu";
    RegisterClassW(&c);
    HWND h = CreateWindowExW(WS_EX_TOOLWINDOW, c.lpszClassName, NULL, WS_POPUP, x, y, 0, 0, NULL, NULL, inst, NULL);
    SetForegroundWindow(h);
    click_watch(h);
    return h;
}

static void shell_open(const WCHAR *what, const WCHAR *dir)
{
    SHELLEXECUTEINFOW s = { sizeof s, SEE_MASK_NOASYNC };
    s.lpFile = what; s.lpDirectory = dir; s.nShow = SW_SHOWNORMAL;
    p_ShellExecuteExW(&s);
}

static void do_open(const WCHAR *item)
{
    WCHAR dir[MAX_PATH]; const WCHAR *n;
    if (is_bin_item(item) && split(item, dir, &n) && load_shell()) shell_open(item, dir);
}

static void toggle_boot(BOOL on)
{
    if (!packaged()) boot_state(!on);
    else if (load_shell()) shell_open(L"ms-settings:startupapps", NULL);
}

/* The choices that both menus have. */
static void common_choice(int c, BOOL boot)
{
    HWND h = find_host();
    if (c == C_NEW) do_new(NULL, FALSE);
    else if (c == C_BOOT) toggle_boot(boot);
    else if (c == C_EXIT) PostMessageW(h, WM_CLOSE, 0, 0);
    else if (c == C_UNDO) { if (load_shell()) do_undo(); }
}

static void do_bin_menu(const WCHAR *bin, int x, int y, WPARAM box, int roll, int tint)
{
    static const WCHAR *const names[] = { L"Dark", L"Light", L"Blue", L"Clear" };
    WCHAR p[MAX_PATH];
    if (!is_bin(bin)) return;
    BOOL boot = boot_state(-1);
    HWND h = menu_window(x, y);
    HMENU m = CreatePopupMenu(), t = CreatePopupMenu();
    for (int i = 0; i < NTINT; i++) AppendMenuW(t, i == tint ? MF_CHECKED : 0, C_TINT + i, names[i]);
    AppendMenuW(m, 0, C_NEW, L"New " GROUP L"...");
    AppendMenuW(m, 0, C_RENAME, L"Rename...");
    AppendMenuW(m, roll ? MF_CHECKED : 0, C_ROLL, L"Rolled up");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)t, L"Color");
    AppendMenuW(m, cache_path(p, leaf(bin), L".order") && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES ? 0 : MF_GRAYED, C_SORT, L"Sort by name");
    AppendMenuW(m, 0, C_FOLDER, L"Open as folder");
    AppendMenuW(m, 0, C_REMOVE, L"Remove " GROUP L"...");
    AppendMenuW(m, can_undo() ? 0 : MF_GRAYED, C_UNDO, L"Undo last move");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, boot ? MF_CHECKED : 0, C_BOOT, L"Start with Windows");
    AppendMenuW(m, 0, C_EXIT, L"Exit " APP);
    int c = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, h, NULL);
    DestroyWindow(h);
    switch (c) {
    case 0: break;
    case C_NEW: case C_BOOT: case C_EXIT: case C_UNDO: common_choice(c, boot); break;
    case C_RENAME: do_rename(bin); break;
    case C_REMOVE: if (load_shell()) do_remove(bin); break;
    case C_FOLDER: if (load_shell()) shell_open(bin, NULL); break;
    default: PostMessageW(find_host(), M_CMD, box, c);
    }
}

static void do_tray_icon(HWND h, BOOL add)
{
    NOTIFYICONDATAW n;
    memset(&n, 0, sizeof n);
    n.cbSize = sizeof n;
    n.hWnd = h;
    n.uID = 1;
    if (!add) { p_Shell_NotifyIconW(NIM_DELETE, &n); return; }
    n.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    n.uCallbackMessage = M_TRAY;
    n.hIcon = LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    lstrcpyW(n.szTip, APP);
    for (int i = 0; i < 10 && IsWindow(h); i++) {       /* the taskbar can still be starting at sign-in */
        if (p_Shell_NotifyIconW(NIM_ADD, &n) || p_Shell_NotifyIconW(NIM_MODIFY, &n)) break;
        Sleep(1000);
    }
}

/* Every bin with what is in it, so that everything can be reached from the
 * keyboard and by a screen reader. */
static WCHAR (*reach)[MAX_PATH];
#define MAXREACH 2000
static HMENU open_menu(void)
{
    HMENU all = CreatePopupMenu();
    WCHAR q[MAX_PATH], d[MAX_PATH], t[MAX_PATH], esc[MAX_PATH * 2];
    WIN32_FIND_DATAW b, i;
    int n = 0;
    reach = VirtualAlloc(NULL, MAXREACH * sizeof *reach, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);   /* only touched pages cost anything */
    HANDLE hb = reach && join(q, root, L"*") ? FindFirstFileW(q, &b) : INVALID_HANDLE_VALUE;
    if (hb == INVALID_HANDLE_VALUE) return all;
    do {
        if (!shown(&b) || !join(d, root, b.cFileName) || !is_bin(d) || !join(q, d, L"*")) continue;
        HMENU m = CreatePopupMenu();
        int had = n;
        HANDLE hi = FindFirstFileW(q, &i);
        if (hi != INVALID_HANDLE_VALUE) {
            do {
                if (!shown(&i) || n >= MAXREACH || !join(reach[n], d, i.cFileName)) continue;
                label(t, i.cFileName);
                WCHAR *o = esc;
                for (WCHAR *c = t; *c; c++) { if (*c == '&') *o++ = '&'; *o++ = *c; }
                *o = 0;
                AppendMenuW(m, 0, C_ITEM + n++, esc);
            } while (FindNextFileW(hi, &i));
            FindClose(hi);
        }
        if (n == had) AppendMenuW(m, MF_GRAYED, 0, L"Empty");
        WCHAR *o = esc;
        for (WCHAR *c = b.cFileName; *c; c++) { if (*c == '&') *o++ = '&'; *o++ = *c; }
        *o = 0;
        AppendMenuW(all, MF_POPUP, (UINT_PTR)m, esc);
    } while (FindNextFileW(hb, &b));
    FindClose(hb);
    return all;
}

static void do_tray_menu(int x, int y, BOOL hid)
{
    BOOL boot = boot_state(-1), one = pref(L"oneclick");
    HWND h = menu_window(x, y);
    HMENU m = CreatePopupMenu(), all = open_menu();
    AppendMenuW(m, 0, C_NEW, L"New " GROUP L"...");
    AppendMenuW(m, GetMenuItemCount(all) ? MF_POPUP : MF_POPUP | MF_GRAYED, (UINT_PTR)all, L"Open");
    AppendMenuW(m, 0, hid ? C_SHOW : C_HIDE, hid ? L"Show all " GROUP L"s" : L"Hide all " GROUP L"s");
    AppendMenuW(m, can_undo() ? 0 : MF_GRAYED, C_UNDO, L"Undo last move");
    AppendMenuW(m, 0, C_FOLDER, L"Open " GROUP L"s folder");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, one ? MF_CHECKED : 0, C_CLICK, L"Open icons with one click");
    AppendMenuW(m, boot ? MF_CHECKED : 0, C_BOOT, packaged() ? L"Start with Windows..." : L"Start with Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, 0, C_BACK, L"Put everything back and exit...");
    AppendMenuW(m, 0, C_EXIT, L"Exit " APP);
    int c = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, x, y, h, NULL);
    DestroyWindow(h);
    if (c >= C_ITEM && c < C_ITEM + MAXREACH) do_open(reach[c - C_ITEM]);
    else if (c == C_HIDE || c == C_SHOW) PostMessageW(find_host(), M_CMD, 0, c);
    else if (c == C_CLICK) { set_pref(L"oneclick", !one); PostMessageW(find_host(), M_CMD, !one, C_CLICK); }
    else if (c == C_FOLDER) { if (load_shell()) shell_open(root, NULL); }
    else if (c == C_BACK) { if (load_shell()) do_back(); }
    else common_choice(c, boot);
}

/* Offered after a box is dragged on the empty desktop. */
static void do_lasso(int x, int y, int l, int t, int w, int b)
{
    WCHAR at[128], q[128];
    if (load_shell()) pick_selected();                  /* before our menu can change anything */
    HWND h = menu_window(x, y);
    HMENU m = CreatePopupMenu();
    wsprintfW(at, L"%d,%d,%d,%d,0,0,%d", l, t, w, b, GetDpiForWindow(h));
    wsprintfW(q, npicked == 1 ? L"Create " GROUP L" with this icon..." : L"Create " GROUP L" with these %d icons...", npicked);
    if (npicked) AppendMenuW(m, 0, C_FILL, q);
    AppendMenuW(m, 0, C_NEW, npicked ? L"Create empty " GROUP L" here..." : L"Create " GROUP L" here...");
    int c = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, h, NULL);
    DestroyWindow(h);
    if (c) do_new(at, c == C_FILL);
}

static BOOL CALLBACK own_window(HWND h, LPARAM out)
{
    DWORD pid;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(h)) { *(BOOL *)out = TRUE; return FALSE; }
    return TRUE;
}

static void do_item_menu(const WCHAR *item, int x, int y)
{
    PIDLIST_ABSOLUTE pidl = NULL;
    PCUITEMID_CHILD child;
    IShellFolder *sf;
    IContextMenu *cm = NULL;
    if (!is_bin_item(item)) return;
    HWND h = menu_window(x, y);
    HMENU m = CreatePopupMenu();
    if (SUCCEEDED(p_SHParseDisplayName(item, NULL, &pidl, 0, NULL)) && SUCCEEDED(p_SHBindToParent(pidl, &IID_IShellFolder, (void **)&sf, &child))) {
        IShellFolder_GetUIObjectOf(sf, h, 1, &child, &IID_IContextMenu, NULL, (void **)&cm);
        IShellFolder_Release(sf);
    }
    if (cm) {
        IContextMenu_QueryContextMenu(cm, m, 0, 1, 0x6fff, CMF_NORMAL | (GetKeyState(VK_SHIFT) < 0 ? CMF_EXTENDEDVERBS : 0));
        IContextMenu_QueryInterface(cm, &IID_IContextMenu2, (void **)&cm2);
    }
    InsertMenuW(m, 0, MF_BYPOSITION, 0x7000, L"Move back to desktop");
    InsertMenuW(m, 1, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
    int c = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, h, NULL);
    KillTimer(h, 1);
    if (c == 0x7000) { if (!move_item(item, desktop, NULL)) report(1, 0, L"in the " GROUP); return; }
    if (c < 1 || !cm) return;
    CMINVOKECOMMANDINFOEX ci = { sizeof ci };
    ci.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE | CMIC_MASK_NOASYNC;
    ci.hwnd = h;
    ci.lpVerb = (LPCSTR)MAKEINTRESOURCEA(c - 1);
    ci.lpVerbW = MAKEINTRESOURCEW(c - 1);
    ci.nShow = SW_SHOWNORMAL;
    ci.ptInvoke.x = x; ci.ptInvoke.y = y;
    IContextMenu_InvokeCommand(cm, (CMINVOKECOMMANDINFO *)&ci);
    /* Windows such as Properties live in this process: stay until they close. */
    ULONGLONG t0 = GetTickCount64();
    for (;;) {
        MSG g;
        BOOL open = FALSE;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 250, QS_ALLINPUT);
        while (PeekMessageW(&g, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&g); DispatchMessageW(&g); }
        EnumWindows(own_window, (LPARAM)&open);
        if (!open && GetTickCount64() - t0 > 2000) break;
    }
    p_OleFlushClipboard();                              /* Copy and Cut must outlive this process */
}

/* ---------- icons ---------- */
static BOOL bitmap_pixels(HBITMAP b, int s, DWORD *out)
{
    BITMAP bm;
    if (!GetObjectW(b, sizeof bm, &bm) || bm.bmWidth < 1 || bm.bmHeight < 1 || bm.bmWidth > s || bm.bmHeight > s) return FALSE;
    if (bm.bmWidth < 16 && bm.bmHeight < 16) return FALSE;    /* not a usable image: take the plain icon instead */
    int w = bm.bmWidth, h = bm.bmHeight, ox = (s - w) / 2, oy = (s - h) / 2;
    DWORD *t = xalloc(w * h * 4), any = 0;
    BITMAPINFO bi = { { sizeof bi.bmiHeader, w, -h, 1, 32 } };
    HDC dc = CreateCompatibleDC(NULL);
    BOOL ok = t && GetDIBits(dc, b, 0, h, t, &bi, DIB_RGB_COLORS) == h;
    DeleteDC(dc);
    if (ok) {
        for (int i = 0; i < w * h; i++) any |= t[i] >> 24;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            DWORD v = t[y * w + x], a = any ? v >> 24 : 255, r = v >> 16 & 255, g = v >> 8 & 255, c = v & 255;
            if (r > a) r = a;                           /* keep it valid premultiplied colour */
            if (g > a) g = a;
            if (c > a) c = a;
            out[(y + oy) * s + x + ox] = a << 24 | r << 16 | g << 8 | c;
        }
    }
    xfree(t);
    return ok;
}

/* Draws the icon on black and on white; the difference gives its transparency. */
static BOOL icon_pixels(HICON ic, int s, DWORD *out)
{
    DWORD *a, *b;
    HDC dc = CreateCompatibleDC(NULL), dw = CreateCompatibleDC(NULL);
    HBITMAP x = dib(dc, s, s, &a), y = dib(dc, s, s, &b);
    BOOL ok = x && y;
    if (ok) {
        SelectObject(dc, x); SelectObject(dw, y);
        for (int i = 0; i < s * s; i++) b[i] = 0xffffff;
        ok = DrawIconEx(dc, 0, 0, ic, s, s, 0, NULL, DI_NORMAL) && DrawIconEx(dw, 0, 0, ic, s, s, 0, NULL, DI_NORMAL);
        GdiFlush();
        for (int i = 0; ok && i < s * s; i++) {
            int al = 255 - ((int)(b[i] >> 8 & 255) - (int)(a[i] >> 8 & 255));
            if (al < 0) al = 0;
            if (al > 255) al = 255;
            DWORD r = a[i] >> 16 & 255, g = a[i] >> 8 & 255, c = a[i] & 255, A = al;
            out[i] = A << 24 | (r > A ? A : r) << 16 | (g > A ? A : g) << 8 | (c > A ? A : c);
        }
    }
    DeleteDC(dc); DeleteDC(dw);
    if (x) DeleteObject(x);
    if (y) DeleteObject(y);
    return ok;
}

static void do_icons(const WCHAR *bin, int s)
{
    WCHAR out[MAX_PATH], tmp[MAX_PATH], q[MAX_PATH], p[MAX_PATH];
    WIN32_FIND_DATAW fd;
    DWORD hd[2] = { MAGIC, s }, wr, n;
    if (!is_bin(bin) || s < 16 || s > 512 || !cache_path(out, leaf(bin), L".icons") || !join(q, bin, L"*")) return;
    wsprintfW(p, L"%u.tmp", GetCurrentProcessId());
    if (!join(tmp, cachedir, p)) return;
    DWORD *px = xalloc(s * s * 4);
    HANDLE o = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (!px || o == INVALID_HANDLE_VALUE) return;
    WriteFile(o, hd, 8, &wr, NULL);
    HANDLE h = FindFirstFileW(q, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            IShellItemImageFactory *im;
            HBITMAP b = NULL;
            SHFILEINFOW si;
            BOOL ok = FALSE;
            if (!shown(&fd) || !join(p, bin, fd.cFileName)) continue;
            memset(px, 0, s * s * 4);
            if (SUCCEEDED(p_SHCreateItemFromParsingName(p, NULL, &IID_IShellItemImageFactory, (void **)&im))) {
                SIZE z = { s, s };
                if (SUCCEEDED(IShellItemImageFactory_GetImage(im, z, SIIGBF_RESIZETOFIT, &b)) && b) { ok = bitmap_pixels(b, s, px); DeleteObject(b); }
                IShellItemImageFactory_Release(im);
            }
            if (!ok && p_SHGetFileInfoW(p, 0, &si, sizeof si, SHGFI_ICON | SHGFI_LARGEICON) && si.hIcon) { ok = icon_pixels(si.hIcon, s, px); DestroyIcon(si.hIcon); }
            if (!ok) continue;
            ULONGLONG t = stamp(&fd);
            n = lstrlenW(fd.cFileName);
            WriteFile(o, &t, 8, &wr, NULL);
            WriteFile(o, &n, 4, &wr, NULL);
            WriteFile(o, fd.cFileName, n * 2, &wr, NULL);
            WriteFile(o, px, s * s * 4, &wr, NULL);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    CloseHandle(o);
    if (!MoveFileExW(tmp, out, MOVEFILE_REPLACE_EXISTING)) DeleteFileW(tmp);
    PostMessageW(find_host(), M_ICONS, 0, 0);
}

/* ---------- entry ---------- */
static int arg_int(const WCHAR *p) { return getint(&p); }
static UINT arg_uint(const WCHAR *p) { UINT v = 0; while (*p >= '0' && *p <= '9') v = v * 10 + *p++ - '0'; return v; }

void start(void)
{
    /* Quotes only group words. File names cannot contain them, so nothing else needs escaping. */
    WCHAR *av[8] = { L"", L"", L"", L"", L"", L"", L"", L"" }, *s = GetCommandLineW();
    int ac = 0;
    WCHAR *buf = xalloc((lstrlenW(s) + 2) * 2), *o = buf;
    inst = GetModuleHandleW(NULL);
    if (!buf) ExitProcess(1);
    while (*s && ac < 8) {
        BOOL q = FALSE;
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        av[ac++] = o;
        for (; *s && (q || (*s != ' ' && *s != '\t')); s++) if (*s == '"') q = !q; else *o++ = *s;
        *o++ = 0;
    }
    const WCHAR *v = av[1];
    BOOL run = !v[0] || same(v, L"/boot");
    if (run) {
        CreateMutexW(NULL, FALSE, L"Local\\BinsResident");
        if (GetLastError() == ERROR_ALREADY_EXISTS) { if (v[0]) ExitProcess(0); run = FALSE; }
    }
    if (!init_paths()) ExitProcess(2);

    if (run) resident(v[0] != 0);
    else if (!v[0]) do_new(NULL, FALSE);                       /* opened again: offer another bin */
    else if (same(v, L"/bin")) do_bin_menu(av[2], arg_int(av[3]), arg_int(av[4]), arg_uint(av[5]), arg_int(av[6]), arg_int(av[7]));
    else if (same(v, L"/tray")) do_tray_menu(arg_int(av[2]), arg_int(av[3]), arg_int(av[4]));
    else if (same(v, L"/open")) do_open(av[2]);
    else if (same(v, L"/lasso")) do_lasso(arg_int(av[2]), arg_int(av[3]), arg_int(av[4]), arg_int(av[5]), arg_int(av[6]), arg_int(av[7]));
    else if (!load_shell()) ExitProcess(3);
    else if (same(v, L"/trayadd")) do_tray_icon((HWND)(UINT_PTR)arg_uint(av[2]), TRUE);
    else if (same(v, L"/traydel")) do_tray_icon((HWND)(UINT_PTR)arg_uint(av[2]), FALSE);
    else if (same(v, L"/icons")) do_icons(av[2], arg_int(av[3]));
    else if (same(v, L"/menu")) do_item_menu(av[2], arg_int(av[3]), arg_int(av[4]));
    else if (same(v, L"/add")) do_add(av[2], (HANDLE)(UINT_PTR)arg_uint(av[3]));
    else if (same(v, L"/remove")) do_remove(av[2]);
    else if (same(v, L"/todesk")) { if (is_bin_item(av[2]) && !move_item(av[2], desktop, NULL)) report(1, 0, L"in the " GROUP); }
    else if (same(v, L"/back")) do_back();
    else if (same(v, L"/undo")) do_undo();
    ExitProcess(0);
}
