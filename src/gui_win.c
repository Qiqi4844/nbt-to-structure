/* gui_win.c —— Windows 单文件 GUI（Win32 自绘，无第三方依赖）
 * 只有宽屏三栏工作台一套布局：左文本 / 中 NBT 树（点值可改）/ 右生成
 */
#include <windows.h>
#include <commdlg.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>
#include "core.c"
#include <stdarg.h>

#define ID_OPEN        1001
#define ID_PARSE       1002
#define ID_GEN         1003
#define ID_OPEN_STRUCT 1004
#define ID_TREE        1010
#define ID_NAME        1011
#define ID_STATUS      1012
#define ID_TEXT        1013
#define ID_PASTE       1014
#define ID_SAMPLE      1015
#define ID_CLEAR       1016
#define ID_BATCH       1017
#define ID_MODE_TEXT   1018
#define ID_MODE_STRUCT 1019
#define ID_ABOUT       1020
#define ID_AUTO        1021
#define ID_SET         1022
#define ID_CHK_AUTO    2001
#define ID_TIMER_PARSE 1

/* ---------------- 配色（和网页版一致） ---------------- */
#define C_BG      RGB(17, 20, 25)
#define C_PANEL   RGB(23, 27, 35)
#define C_PANEL2  RGB(33, 39, 52)
#define C_LINE    RGB(42, 49, 64)
#define C_TEXT    RGB(229, 233, 240)
#define C_DIM     RGB(139, 147, 167)
#define C_ACCENT  RGB(79, 156, 240)
#define C_ACCENT2 RGB(42, 107, 196)
#define C_DEEP    RGB(12, 15, 20)
#define C_HEAD    RGB(20, 25, 34)
#define C_KEY     RGB(159, 199, 245)
#define C_STR     RGB(143, 220, 171)
#define C_NUM     RGB(243, 196, 107)
#define C_BOO     RGB(211, 165, 240)
#define C_NUL     RGB(139, 147, 167)
#define C_GREEN   RGB(143, 220, 171)
#define C_GOLD    RGB(243, 196, 107)

static HWND hWnd, hTree, hText, hName, hGen, hBatch, hExt, hStatus;
static HWND hOpen, hPaste, hSample, hClear, hModeText, hModeStruct, hAbout, hSet;
static HFONT fTitle, fBody, fSmall, fMono, fHead;
static HBRUSH brBg, brPanel, brPanel2, brDeep, brAccent;
#define BTN_H 30                       /* 按钮高度：比原来 34 小一点，看着不那么笨 */
static int g_mode = 0;                 /* 0 文本→结构，1 结构→文本 */
static char *g_text = NULL;
static char *g_txtSaved = NULL;         /* 结构模式读入文件前的那份文本，切回文本模式时原样还原 */
static wchar_t g_fileBase[300] = {0};   /* 当前文件的原名（不含扩展名），关掉自动识别时还原用 */
static int g_rowsStruct = 0;             /* 中间这棵树现在展示的是不是结构文件 */
static int g_restoring = 0;            /* 还原文本时抑制 EN_CHANGE 重解析 */
static Entries g_es;
static int g_has_es = 0;
static int g_entries_merged = 0;
static Tag *g_struct = NULL;
static wchar_t g_struct_path[MAX_PATH] = {0};
static wchar_t g_dir[MAX_PATH] = {0};
static wchar_t g_snbt_dir[MAX_PATH] = {0};
static wchar_t g_last_dir[MAX_PATH] = {0};
static wchar_t g_bigPath[MAX_PATH] = {0};   /* 超大文本路径（不整体读进内存） */
static long long g_bigCount = 0;            /* 超大文本里的条目数 */
static long long g_bigSize = 0;             /* 超大文本字节数，0 = 不是超大文本 */
static int g_autoName = 0;                 /* 自动识别盒子名字 */
static HWND hAuto = NULL;
static int g_busy = 0;                      /* 生成中，挡重复点击 */
static int g_textRO = 0;
static int g_bigTrunc = 0;   /* 文本太大，框里只显示前一段，解析用全文 */
static int g_dirtyText = 0; /* 框里的字改过还没解析 */
static wchar_t g_stat[512] = {0};

/* ---------------- 编码 ---------------- */
static char *w2u(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char *s = (char *)malloc(n + 1);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}
static wchar_t *u2w(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) { wchar_t *e = (wchar_t *)calloc(1, sizeof(wchar_t)); return e; }
    wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * (n + 1));
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}
static int is_utf8(const unsigned char *p, size_t n) {
    size_t i = 0;
    while (i < n) {
        unsigned char c = p[i];
        int extra = 0;
        if (c < 0x80) { i++; continue; }
        else if ((c & 0xE0) == 0xC0) extra = 1;
        else if ((c & 0xF0) == 0xE0) extra = 2;
        else if ((c & 0xF8) == 0xF0) extra = 3;
        else return 0;
        if (i + extra >= n) return 0;
        for (int k = 1; k <= extra; k++) if ((p[i + k] & 0xC0) != 0x80) return 0;
        i += extra + 1;
    }
    return 1;
}
static char *utf8_text(const char *raw, size_t n) {
    const unsigned char *p = (const unsigned char *)raw;
    if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) { p += 3; n -= 3; }
    if (is_utf8(p, n)) { char *s = (char *)malloc(n + 1); memcpy(s, p, n); s[n] = 0; return s; }
    int wn = MultiByteToWideChar(936, 0, (const char *)p, (int)n, NULL, 0);
    wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * (wn + 1));
    MultiByteToWideChar(936, 0, (const char *)p, (int)n, w, wn);
    w[wn] = 0;
    char *s = w2u(w);
    free(w);
    return s;
}
/* 大文本导入时用：整份不是 UTF-8 就按 GBK(936) 转一次，返回 NULL 表示不用改 */
static char *gbk_fix(const char *s, size_t n, size_t *outn) {
    if (is_utf8((const unsigned char *)s, n)) return NULL;
    int wn = MultiByteToWideChar(936, 0, s, (int)n, NULL, 0);
    if (wn <= 0) return NULL;
    wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * ((size_t)wn + 1));
    if (!w) return NULL;
    MultiByteToWideChar(936, 0, s, (int)n, w, wn);
    w[wn] = 0;
    int un = WideCharToMultiByte(CP_UTF8, 0, w, wn, NULL, 0, NULL, NULL);
    if (un <= 0) { free(w); return NULL; }
    char *o = (char *)malloc((size_t)un + 1);
    if (!o) { free(w); return NULL; }
    WideCharToMultiByte(CP_UTF8, 0, w, wn, o, un, NULL, NULL);
    o[un] = 0;
    free(w);
    *outn = (size_t)un;
    return o;
}
static char *read_file_utf8(const wchar_t *path) {
    FILE *f = _wfopen(path, L"rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    char *raw = (char *)malloc((size_t)n + 1);
    size_t got = fread(raw, 1, (size_t)n, f);
    fclose(f);
    raw[got] = 0;
    char *s = utf8_text(raw, got);
    free(raw);
    return s;
}
static unsigned char *read_file_bin(const wchar_t *path, size_t *len) {
    FILE *f = _wfopen(path, L"rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return NULL; }
    unsigned char *b = (unsigned char *)malloc((size_t)n);
    size_t got = fread(b, 1, (size_t)n, f);
    fclose(f);
    *len = got;
    return b;
}
static int write_file(const wchar_t *path, const void *data, size_t n) {
    FILE *f = _wfopen(path, L"wb");
    if (!f) return 0;
    size_t w = fwrite(data, 1, n, f);
    fclose(f);
    return w == n;
}
static void desktop_dir(wchar_t *out, size_t cap) {
    out[0] = 0;
    wchar_t tmp[MAX_PATH] = {0};
    if (SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, tmp) == S_OK) {
        wcsncpy(out, tmp, cap - 1);
        out[cap - 1] = 0;
    }
}

/* ---------------- 绘制小工具 ---------------- */
static void fill_rc(HDC dc, RECT r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}
static void round_rc(HDC dc, RECT r, int rad, COLORREF bg, COLORREF border) {
    HBRUSH b = CreateSolidBrush(bg);
    HPEN p = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, rad, rad);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(b); DeleteObject(p);
}
/* 逐像素算覆盖率的抗锯齿圆角矩形：GDI 自带 RoundRect 边缘是硬锯齿，
   在 1080p 屏上看着毛糙、有颗粒感。这里自己做混合，边缘 1px 过渡，圆润很多。 */
static void aa_round_rect(HDC dc, RECT r, int radius, COLORREF fill, COLORREF border, COLORREF base) {
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return;
    if (radius < 0) radius = 0;
    if (radius > w / 2) radius = w / 2;
    if (radius > h / 2) radius = h / 2;

    BITMAPINFO bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!mem || !bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        round_rc(dc, r, radius * 2, fill, border);   /* 兜底 */
        return;
    }
    HGDIOBJ ob = SelectObject(mem, bmp);
    /* 先把目标位置的底色拷进来，按真实底色混合：
       这样把白色滑钮画在蓝色跑道上时，圆角外面不会被刷成方块 */
    BitBlt(mem, 0, 0, w, h, dc, r.left, r.top, SRCCOPY);

    unsigned char fb = GetBValue(fill), fg = GetGValue(fill), fr = GetRValue(fill);
    unsigned char bb = GetBValue(border), bgc = GetGValue(border), br = GetRValue(border);
    unsigned char sb = GetBValue(base), sg = GetGValue(base), sr = GetRValue(base);

    double cx = w / 2.0, cy = h / 2.0;
    double hx = w / 2.0 - radius, hy = h / 2.0 - radius;
    double bw = 1.0;                       /* 边框宽度 */
    unsigned char *px = (unsigned char *)bits;
    for (int y = 0; y < h; y++) {
        double py = y + 0.5 - cy;
        double dy = (py < 0 ? -py : py) - hy;
        if (dy < 0) dy = 0;
        for (int x = 0; x < w; x++) {
            double px2 = x + 0.5 - cx;
            double dx = (px2 < 0 ? -px2 : px2) - hx;
            if (dx < 0) dx = 0;
            double d = sqrt(dx * dx + dy * dy) - radius;   /* <0 在内侧 */
            double covOut = 0.5 - d; if (covOut < 0) covOut = 0; if (covOut > 1) covOut = 1;
            double covIn = 0.5 - (d + bw); if (covIn < 0) covIn = 0; if (covIn > 1) covIn = 1;
            double aB = covOut - covIn;                    /* 边框覆盖 */
            double aF = covIn;                             /* 内部填充覆盖 */
            unsigned char *q = px + ((size_t)y * w + x) * 4;
            double R = q[2], G = q[1], B = q[0];           /* 以原图为底 */
            (void)sr; (void)sg; (void)sb;
            R = R * (1 - aB) + br * aB; G = G * (1 - aB) + bgc * aB; B = B * (1 - aB) + bb * aB;
            R = R * (1 - aF) + fr * aF; G = G * (1 - aF) + fg * aF; B = B * (1 - aF) + fb * aF;
            q[0] = (unsigned char)(B + 0.5);
            q[1] = (unsigned char)(G + 0.5);
            q[2] = (unsigned char)(R + 0.5);
            q[3] = 255;
        }
    }
    BitBlt(dc, r.left, r.top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, ob);
    DeleteObject(bmp);
    DeleteDC(mem);
}

static void draw_u8(HDC dc, const char *s, RECT r, COLORREF c, HFONT f, UINT flags) {
    wchar_t *w = u2w(s ? s : "");
    HGDIOBJ of = SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, w, -1, &r, flags);
    SelectObject(dc, of);
    free(w);
}
static void draw_w(HDC dc, const wchar_t *s, RECT r, COLORREF c, HFONT f, UINT flags) {
    HGDIOBJ of = SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s, -1, &r, flags);
    SelectObject(dc, of);
}
static void tri(HDC dc, int x, int y, int open, COLORREF c) {
    POINT p[3];
    if (open) { p[0].x = x; p[1].x = x + 9; p[2].x = x + 4; p[0].y = y + 1; p[1].y = y + 1; p[2].y = y + 6; }
    else { p[0].x = x + 1; p[1].x = x + 1; p[2].x = x + 6; p[0].y = y; p[1].y = y + 9; p[2].y = y + 4; }
    HBRUSH b = CreateSolidBrush(c); HPEN pn = CreatePen(PS_SOLID, 1, c);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, pn);
    Polygon(dc, p, 3);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(b); DeleteObject(pn);
}

/* ---------------- 值预览 / 类型名 ---------------- */
static const char *tag_type_name(int t) {
    switch (t) {
        case T_BYTE: return "字节";
        case T_SHORT: return "短整型";
        case T_INT: return "整型";
        case T_LONG: return "长整型";
        case T_FLOAT: return "浮点";
        case T_DOUBLE: return "双精度";
        case T_BYTE_ARRAY: return "字节数组";
        case T_STRING: return "字符串";
        case T_LIST: return "列表";
        case T_COMPOUND: return "复合";
        case T_INT_ARRAY: return "整型数组";
        case T_LONG_ARRAY: return "长整型数组";
        default: return "?";
    }
}
static const char *type_short(int t) {
    switch (t) {
        case T_BYTE: return "b";
        case T_SHORT: return "s";
        case T_INT: return "";
        case T_LONG: return "L";
        case T_FLOAT: return "f";
        case T_DOUBLE: return "d";
        default: return "";
    }
}
static void value_preview(const Tag *v, char *out, size_t cap) {
    char buf[320];
    out[0] = 0;
    if (!v) { snprintf(out, cap, "-"); return; }
    switch (v->t) {
        case T_BYTE: snprintf(buf, sizeof(buf), "%db", (int)v->i); break;
        case T_SHORT: snprintf(buf, sizeof(buf), "%ds", (int)v->i); break;
        case T_INT: snprintf(buf, sizeof(buf), "%d", (int)v->i); break;
        case T_LONG: snprintf(buf, sizeof(buf), "%lldL", (long long)v->i); break;
        case T_FLOAT: snprintf(buf, sizeof(buf), "%.4g", (double)(float)v->d); break;
        case T_DOUBLE: snprintf(buf, sizeof(buf), "%.6g", v->d); break;
        case T_STRING: {
            const char *s = v->s ? v->s : "";
            if (strlen(s) > 90) snprintf(buf, sizeof(buf), "\"%.90s…\"", s);
            else snprintf(buf, sizeof(buf), "\"%s\"", s);
            break;
        }
        case T_LIST: snprintf(buf, sizeof(buf), "%d 项", v->nitems); break;
        case T_COMPOUND: snprintf(buf, sizeof(buf), "%d 项", v->nkeys); break;
        case T_BYTE_ARRAY: snprintf(buf, sizeof(buf), "%d 字节", v->nia); break;
        case T_INT_ARRAY: snprintf(buf, sizeof(buf), "%d 个整数", v->nia); break;
        case T_LONG_ARRAY: snprintf(buf, sizeof(buf), "%d 个长整数", v->nia); break;
        default: snprintf(buf, sizeof(buf), "-"); break;
    }
    snprintf(out, cap, "%s", buf);
}
static int is_scalar(int t) {
    return t == T_BYTE || t == T_SHORT || t == T_INT || t == T_LONG ||
           t == T_FLOAT || t == T_DOUBLE || t == T_STRING;
}

/* ---------------- 树数据 ---------------- */
#define ROWH 25
typedef struct {
    Tag *tag;
    int depth;
    int hasKids;
    int open;
    int isValue;
    int kind;            /* 0 普通 1 条目头 2 分组 */
    char key[160];
    char type[24];
    char val[340];
    char path[300];
    int vx, vw;
} Row;

static Row *g_rows = NULL;
static int g_nrows = 0, g_caprows = 0;
static int g_scroll = 0;
static int g_hover = -1;
static char **g_open = NULL;
static int g_nopen = 0, g_capopen = 0;

static void apply_mode_ui(void);
static void layout(HWND hwnd);
static void layout_mode_buttons(void);
static char **g_closed = NULL;
static int g_nclosed = 0, g_capclosed = 0;

static int open_find(const char *p) {
    for (int i = 0; i < g_nopen; i++) if (strcmp(g_open[i], p) == 0) return 1;
    return 0;
}
static int closed_find(const char *p) {
    for (int i = 0; i < g_nclosed; i++) if (strcmp(g_closed[i], p) == 0) return 1;
    return 0;
}
/* 默认：前两层展开；用户点过的节点按点击结果 */
static int want_open(const char *p, int depth) {
    if (closed_find(p)) return 0;
    if (open_find(p)) return 1;
    return depth <= 1;
}
static void closed_set(const char *p, int on) {
    int idx = -1;
    for (int i = 0; i < g_nclosed; i++) if (strcmp(g_closed[i], p) == 0) { idx = i; break; }
    if (on && idx < 0) {
        if (g_nclosed == g_capclosed) {
            g_capclosed = g_capclosed ? g_capclosed * 2 : 64;
            g_closed = (char **)realloc(g_closed, sizeof(char *) * g_capclosed);
        }
        g_closed[g_nclosed++] = strdup(p);
    } else if (!on && idx >= 0) {
        free(g_closed[idx]);
        g_closed[idx] = g_closed[--g_nclosed];
    }
}
static void open_set(const char *p, int on) {
    int idx = -1;
    for (int i = 0; i < g_nopen; i++) if (strcmp(g_open[i], p) == 0) { idx = i; break; }
    if (on && idx < 0) {
        if (g_nopen == g_capopen) {
            g_capopen = g_capopen ? g_capopen * 2 : 64;
            g_open = (char **)realloc(g_open, sizeof(char *) * g_capopen);
        }
        g_open[g_nopen++] = strdup(p);
    } else if (!on && idx >= 0) {
        free(g_open[idx]);
        g_open[idx] = g_open[--g_nopen];
    }
}
static void rows_clear(void) {
    g_nrows = 0;
}
static Row *row_add(void) {
    if (g_nrows == g_caprows) {
        g_caprows = g_caprows ? g_caprows * 2 : 256;
        g_rows = (Row *)realloc(g_rows, sizeof(Row) * g_caprows);
    }
    Row *r = &g_rows[g_nrows++];
    memset(r, 0, sizeof(*r));
    return r;
}
static void walk_tag(const char *parentPath, int depth, const Tag *v, int idxInList);

static void add_tag_row(const char *parentPath, int depth, const char *key, const Tag *v) {
    if (g_nrows > 60000) return;       /* 保险丝：再大也没法看，别把内存撑爆 */
    Row *r = row_add();
    r->tag = (Tag *)v;
    r->depth = depth;
    snprintf(r->key, sizeof(r->key), "%s", key);
    snprintf(r->type, sizeof(r->type), "%s", tag_type_name(v->t));
    value_preview(v, r->val, sizeof(r->val));
    r->hasKids = (v->t == T_COMPOUND && v->nkeys > 0) || (v->t == T_LIST && v->nitems > 0);
    r->isValue = is_scalar(v->t);
    snprintf(r->path, sizeof(r->path), "%s/%s", parentPath, key);
    r->open = r->hasKids && want_open(r->path, depth);
    if (r->open) walk_tag(r->path, depth + 1, v, 0);
}

static void walk_tag(const char *parentPath, int depth, const Tag *v, int idxInList) {
    (void)idxInList;
    if (!v || depth > 14) return;
    if (v->t == T_COMPOUND) {
        for (int i = 0; i < v->nkeys; i++) add_tag_row(parentPath, depth, v->keys[i], v->vals[i]);
    } else if (v->t == T_LIST) {
        for (int i = 0; i < v->nitems && i < 4000; i++) {
            char k[24];
            snprintf(k, sizeof(k), "[%d]", i);
            const Tag *it = v->items[i];
            if (it && it->t == T_COMPOUND) {
                Row *r = row_add();
                r->tag = (Tag *)it;
                r->depth = depth;
                snprintf(r->key, sizeof(r->key), "%s", k);
                snprintf(r->type, sizeof(r->type), "复合");
                snprintf(r->val, sizeof(r->val), "%d 项", it->nkeys);
                r->hasKids = it->nkeys > 0;
                r->isValue = 0;
                snprintf(r->path, sizeof(r->path), "%s/%s", parentPath, k);
                r->open = r->hasKids && want_open(r->path, depth);
                if (r->open) walk_tag(r->path, depth + 1, it, 0);
            } else {
                add_tag_row(parentPath, depth, k, it);
            }
        }
    }
}

static const char *kind_name(int k) {
    if (k == K_ENTITY) return "实体";
    if (k == K_ITEM) return "物品";
    return "方块";
}

static void build_rows(void) {
    rows_clear();
    if (g_mode == 1) {
        if (!g_struct) return;
        Row *r = row_add();
        r->tag = g_struct;
        r->kind = 2;
        r->depth = 0;
        snprintf(r->key, sizeof(r->key), "结构根复合标签");
        snprintf(r->type, sizeof(r->type), "复合");
        snprintf(r->val, sizeof(r->val), "%d 项", g_struct->nkeys);
        snprintf(r->path, sizeof(r->path), "%s", "$root");
        r->hasKids = g_struct->nkeys > 0;
        r->open = r->hasKids && want_open("$root", 0);
        if (r->open) walk_tag("$root", 1, g_struct, 0);
        return;
    }
    if (!g_has_es) return;
    for (int i = 0; i < g_es.n; i++) {
        Entry *e = &g_es.e[i];
        Row *r = row_add();
        r->tag = e->nbt;
        r->kind = 1;
        r->depth = 0;
        char nm[120];
        if (e->kind == K_ITEM) {
            Tag *its = e->nbt ? comp_get(e->nbt, "Items") : NULL;
            int cnt = (its && its->t == T_LIST) ? its->nitems : 0;
            snprintf(nm, sizeof(nm), "%s", e->extra[0] ? e->extra : e->id);
            snprintf(r->key, sizeof(r->key), "[%d] %s", i + 1, nm);
            snprintf(r->type, sizeof(r->type), "%s", kind_name(e->kind));
            snprintf(r->val, sizeof(r->val), "×%d 件", cnt);
        } else {
            snprintf(nm, sizeof(nm), "%s", e->extra[0] ? e->extra : e->id);
            snprintf(r->key, sizeof(r->key), "[%d] %s", i + 1, nm);
            snprintf(r->type, sizeof(r->type), "%s", kind_name(e->kind));
            if (e->nbt && e->nbt->t == T_COMPOUND && e->nbt->nkeys)
                snprintf(r->val, sizeof(r->val), "{%d 项}", e->nbt->nkeys);
            else r->val[0] = 0;
        }
        snprintf(r->path, sizeof(r->path), "#%d", i);
        r->hasKids = e->nbt && e->nbt->t == T_COMPOUND && e->nbt->nkeys > 0;
        r->open = r->hasKids && want_open(r->path, 0);
        if (r->open) walk_tag(r->path, 1, e->nbt, 0);
    }
}

/* ---------------- 自绘控件：树 ---------------- */
/* 框里到底有没有东西（全空白也算空） */
static int text_has_content(const char *s) {
    if (!s) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
        if (*p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') return 1;
    return 0;
}

static void tree_paint(HWND h, HDC dc) {
    RECT rc;
    GetClientRect(h, &rc);
    fill_rc(dc, rc, C_PANEL);
    int total = g_nrows * ROWH;
    if (g_scroll > total - (rc.bottom - rc.top)) g_scroll = total - (rc.bottom - rc.top);
    if (g_scroll < 0) g_scroll = 0;

    if (g_nrows == 0) {
        RECT t = {16, 18, rc.right - 16, rc.bottom};
        const char *msg;
        if (g_mode == 1) {
            msg = g_struct ? "结构文件里没有可显示的节点" : "还没有读入结构文件";
        } else if (!text_has_content(g_text)) {
            msg = "左边贴入文本后，这里会列出每条里的 NBT";
        } else if (g_es.nwarn > 0) {
            msg = "这段 NBT 文本可能不完整或已损坏：有内容没能看懂，也没凑出完整的条目。\n检查括号/引号是否闭合、文本是否被截断。";
        } else {
            msg = "这段 NBT 文本里没解析出条目：内容可能不完整、被截断或已损坏（括号/引号没闭合是常见原因）。";
        }
        draw_u8(dc, msg, t, C_DIM, fBody, DT_LEFT | DT_TOP | DT_WORDBREAK);
        return;
    }

    HGDIOBJ of = SelectObject(dc, fBody);
    int y0 = 6;
    for (int i = 0; i < g_nrows; i++) {
        Row *r = &g_rows[i];
        int y = y0 + i * ROWH - g_scroll;
        if (y > rc.bottom || y + ROWH < 0) continue;
        RECT line = {0, y, rc.right, y + ROWH};
        if (i == g_hover) fill_rc(dc, line, C_PANEL2);

        int x = 10 + r->depth * 16;
        if (r->hasKids) tri(dc, x, y + 8, r->open, C_DIM);
        x += 16;

        COLORREF kc = r->kind == 1 ? C_ACCENT : (r->kind == 2 ? C_GOLD : C_KEY);
        SIZE sz;
        wchar_t *wk = u2w(r->key);
        SelectObject(dc, fBody);
        SetTextColor(dc, kc);
        SetBkMode(dc, TRANSPARENT);
        TextOutW(dc, x, y + 4, wk, (int)wcslen(wk));
        GetTextExtentPoint32W(dc, wk, (int)wcslen(wk), &sz);
        free(wk);
        x += sz.cx + 8;

        wchar_t *wt = u2w(r->type);
        SelectObject(dc, fSmall);
        SetTextColor(dc, C_DIM);
        TextOutW(dc, x, y + 5, wt, (int)wcslen(wt));
        GetTextExtentPoint32W(dc, wt, (int)wcslen(wt), &sz);
        free(wt);
        x += sz.cx + 8;

        r->vx = (int)x;
        SelectObject(dc, fMono);
        wchar_t *wv = u2w(r->val);
        COLORREF vc = C_TEXT;
        if (r->tag) {
            switch (r->tag->t) {
                case T_STRING: vc = C_STR; break;
                case T_BYTE: case T_SHORT: case T_INT: case T_LONG: case T_FLOAT: case T_DOUBLE: vc = C_NUM; break;
                default: vc = C_NUL; break;
            }
        }
        SetTextColor(dc, vc);
        TextOutW(dc, x, y + 4, wv, (int)wcslen(wv));
        GetTextExtentPoint32W(dc, wv, (int)wcslen(wv), &sz);
        r->vw = (int)sz.cx;
        free(wv);

        if (r->isValue) {   /* 可改的值画一条虚线下划线 */
            HPEN p = CreatePen(PS_DOT, 1, RGB(96, 106, 124));
            HGDIOBJ op = SelectObject(dc, p);
            MoveToEx(dc, x, y + 19, NULL);
            LineTo(dc, x + r->vw, y + 19);
            SelectObject(dc, op);
            DeleteObject(p);
        }
    }
    SelectObject(dc, of);

    /* 滚动条 */
    SCROLLINFO si;
    ZeroMemory(&si, sizeof(si));
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = total > 0 ? total - 1 : 0;
    si.nPage = (rc.bottom - rc.top);
    si.nPos = g_scroll;
    SetScrollInfo(h, SB_VERT, &si, TRUE);
}

static LRESULT CALLBACK TreeProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right - rc.left, rc.bottom - rc.top);
        HGDIOBJ ob = SelectObject(mem, bmp);
        tree_paint(h, mem);
        BitBlt(dc, 0, 0, rc.right - rc.left, rc.bottom - rc.top, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: InvalidateRect(h, NULL, FALSE); return 0;
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(wp);
        g_scroll -= d / WHEEL_DELTA * ROWH * 2;
        if (g_scroll < 0) g_scroll = 0;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_VSCROLL: {
        SCROLLINFO si;
        ZeroMemory(&si, sizeof(si));
        si.cbSize = sizeof(si);
        si.fMask = SIF_ALL;
        GetScrollInfo(h, SB_VERT, &si);
        int pos = si.nPos;
        switch (LOWORD(wp)) {
            case SB_LINEUP: pos -= ROWH; break;
            case SB_LINEDOWN: pos += ROWH; break;
            case SB_PAGEUP: pos -= si.nPage; break;
            case SB_PAGEDOWN: pos += si.nPage; break;
            case SB_THUMBTRACK: pos = si.nTrackPos; break;
            default: break;
        }
        if (pos < 0) pos = 0;
        if (pos > si.nMax - (int)si.nPage + 1) pos = si.nMax - (int)si.nPage + 1;
        if (pos < 0) pos = 0;
        g_scroll = pos;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE: {
        int y = GET_Y_LPARAM(lp) + g_scroll - 6;
        int idx = y / ROWH;
        if (idx < 0 || idx >= g_nrows) idx = -1;
        if (idx != g_hover) { g_hover = idx; InvalidateRect(h, NULL, FALSE); }
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, h, 0};
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (g_hover != -1) { g_hover = -1; InvalidateRect(h, NULL, FALSE); }
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

/* ---------------- 改值弹窗（资源模板 IDD_EDIT=101） ---------------- */
#define IDD_EDIT   101
#define IDC_VAL    1001
static char g_dlgOut[1024];
static char g_dlgCur[1024];

static INT_PTR CALLBACK EditDlgProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    (void)lp;
    switch (m) {
    case WM_INITDIALOG: {
        wchar_t *w = u2w(g_dlgCur);
        SetDlgItemTextW(h, IDC_VAL, w);
        free(w);
        SendDlgItemMessageW(h, IDC_VAL, EM_SETSEL, 0, -1);
        SetFocus(GetDlgItem(h, IDC_VAL));
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            wchar_t buf[1000];
            GetDlgItemTextW(h, IDC_VAL, buf, 999);
            char *u = w2u(buf);
            snprintf(g_dlgOut, sizeof(g_dlgOut), "%s", u ? u : "");
            free(u);
            EndDialog(h, 1);
            return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) { EndDialog(h, 0); return TRUE; }
        return FALSE;
    }
    return FALSE;
}

/* 返回 1 = 用户确定，0 = 取消 */
static int ask_value(HWND owner, const char *path, const char *cur, char *out, size_t cap) {
    (void)path;
    snprintf(g_dlgCur, sizeof(g_dlgCur), "%s", cur ? cur : "");
    g_dlgOut[0] = 0;
    INT_PTR r = DialogBoxParamW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDD_EDIT),
                                owner, EditDlgProc, 0);
    if (r != 1) return 0;
    snprintf(out, cap, "%s", g_dlgOut);
    return 1;
}

/* ---------------- 改值逻辑 ---------------- */
static void do_edit_row(Row *r) {
    if (!r || !r->tag || !r->isValue) return;
    char cur[400];
    value_preview(r->tag, cur, sizeof(cur));
    char out[1024];
    if (!ask_value(hWnd, r->path, cur, out, sizeof(out))) return;
    char err[200] = {0};
    Tag *nt = parse_snbt(out, err, sizeof(err));
    if (!nt) {
        wchar_t *m = u2w(err[0] ? err : "解析失败");
        MessageBoxW(hWnd, m, L"格式不对", MB_OK | MB_ICONWARNING);
        free(m);
        return;
    }
    if (nt->t != r->tag->t) {
        wchar_t buf[300];
        swprintf(buf, 300, L"类型要一致：原来是 %hs，你给的是 %hs",
                 tag_type_name(r->tag->t), tag_type_name(nt->t));
        MessageBoxW(hWnd, buf, L"不能改", MB_OK | MB_ICONWARNING);
        return;
    }
    if (nt->t == T_STRING) {
        free(r->tag->s);
        r->tag->s = strdup(nt->s ? nt->s : "");
    } else {
        r->tag->i = nt->i;
        r->tag->d = nt->d;
    }
    build_rows();
    InvalidateRect(hTree, NULL, FALSE);
    swprintf(g_stat, 512, L"已改：%hs", r->path);
    InvalidateRect(hWnd, NULL, FALSE);
}

/* ---------------- 解析 / 载入 ---------------- */
static void free_entries_local(void) {
    if (g_has_es) { free(g_es.e); g_es.e = NULL; }
    free(g_es.warn); g_es.warn = NULL;
    g_es.n = g_es.cap = 0; g_es.nwarn = 0; g_has_es = 0; g_entries_merged = 0;
}
static void free_struct_local(void) {
    g_struct = NULL;  /* 进程内释放交给系统，避免深递归释放出错 */
}

/* 用给定全文解析并重建树（接管 text 所有权） */
static void parse_and_build(char *text) {
    if (g_mode == 1) { free(text); return; }
    free_entries_local();
    free(g_text);
    g_text = text ? text : strdup("");
    if (!g_text[0]) { build_rows(); InvalidateRect(hTree, NULL, FALSE); return; }

    g_dirtyText = 0;
    Tag *sroot = parse_structure_text(g_text);
    if (sroot) {   /* 结构 NBT 文本：1:1 还原 */
        g_struct = sroot;
        g_rowsStruct = 1;
        free(g_txtSaved);
        g_txtSaved = strdup(g_text);   /* 切回文本模式时这份 SNBT 原样还在 */
        g_mode = 1;
        apply_mode_ui();
        build_rows();
        InvalidateRect(hTree, NULL, FALSE);
        swprintf(g_stat, 512, L"识别为结构 NBT 文本，会 1:1 还原（点值可改，改完重新生成）");
        SetWindowTextW(hStatus, g_stat);
        InvalidateRect(hWnd, NULL, FALSE);
        return;
    }
    g_rowsStruct = 0;
    memset(&g_es, 0, sizeof(g_es));
    parse_text(g_text, &g_es);
    g_has_es = 1;
    if (g_es.n > 0) merge_items_into_chests(&g_es);
    g_scroll = 0;
    build_rows();
    InvalidateRect(hTree, NULL, FALSE);
    swprintf(g_stat, 512, L"已解析 %d 个条目（点任意值可改）", g_es.n);
    SetWindowTextW(hStatus, g_stat);
    InvalidateRect(hWnd, NULL, FALSE);
}

/* 从左侧文本框重新解析 */
static void reparse(void) {
    if (g_mode == 1 || g_bigTrunc) return;
    int n = GetWindowTextLengthW(hText);
    if (n < 0) n = 0;
    wchar_t *wt = (wchar_t *)malloc(sizeof(wchar_t) * ((size_t)n + 2));
    if (!wt) return;
    GetWindowTextW(hText, wt, n + 1);
    wt[n] = 0;
    char *u = w2u(wt);
    free(wt);
    parse_and_build(u ? u : strdup(""));
}

/* ---------------- 按钮自绘 ---------------- */
typedef struct { int id; int style; } BtnStyle;   /* 0 ghost 1 primary 2 segment */
static BtnStyle g_bstyles[] = {
    {ID_OPEN, 0}, {ID_PASTE, 0}, {ID_SAMPLE, 0}, {ID_CLEAR, 0},
    {ID_GEN, 1}, {ID_BATCH, 0}, {ID_MODE_TEXT, 2}, {ID_MODE_STRUCT, 2}
};
static void btn_refresh(void);

static int btn_style(int id) {
    for (size_t i = 0; i < sizeof(g_bstyles) / sizeof(g_bstyles[0]); i++)
        if (g_bstyles[i].id == id) return g_bstyles[i].style;
    return 0;
}

/* ---------------- 模式 / 布局 ---------------- */


static void apply_mode_ui(void) {
    /* 直接布局，不用 30ms 定时器：定时器 + RDW_UPDATENOW 在快速点模式时
       会和自绘按钮互相触发，是之前“连点几下就闪退”的根源 */
    layout_mode_buttons();
    if (g_mode == 1) {
        SetWindowTextW(hExt, L".txt（NBT 文本）");
        SetWindowTextW(hGen, L"导出 NBT 文本");
        SetWindowTextW(hOpen, L"打开结构文件");
        ShowWindow(hBatch, SW_HIDE);
        ShowWindow(hPaste, SW_HIDE);
        ShowWindow(hSample, SW_HIDE);
        g_textRO = 1;
        SendMessageW(hText, EM_SETREADONLY, TRUE, 0);
    } else {
        SetWindowTextW(hExt, L".mcstructure");
        SetWindowTextW(hGen, L"生成结构文件");
        SetWindowTextW(hOpen, L"打开 TXT");
        ShowWindow(hBatch, SW_SHOW);
        ShowWindow(hPaste, SW_SHOW);
        ShowWindow(hSample, SW_SHOW);
        g_textRO = g_bigTrunc ? 1 : 0;
        SendMessageW(hText, EM_SETREADONLY, g_textRO ? TRUE : FALSE, 0);
    }
    InvalidateRect(hModeText, NULL, TRUE);
    InvalidateRect(hModeStruct, NULL, TRUE);
    InvalidateRect(hGen, NULL, TRUE);
    InvalidateRect(hBatch, NULL, TRUE);
    InvalidateRect(hExt, NULL, TRUE);
    InvalidateRect(hWnd, NULL, FALSE);
    btn_refresh();
}

static RECT g_rcTop, g_rcCol1, g_rcCol2, g_rcCol3;
static RECT g_rcText, g_rcName;

static void layout_mode_buttons(void) {
    if (!g_rcCol1.right) return;
    int bx = g_rcCol1.left + 12, bw = g_rcCol1.right - 12 - bx;
    int botY = g_rcCol1.bottom - 12 - BTN_H;
    int nbtn = (g_mode == 1) ? 2 : 4;
    int bbw = (bw - (nbtn - 1) * 8) / nbtn;
    if (bbw < 40) bbw = 40;
    MoveWindow(hOpen, bx, botY, bbw, BTN_H, TRUE);
    if (nbtn == 4) {
        MoveWindow(hPaste, bx + (bbw + 8), botY, bbw, BTN_H, TRUE);
        MoveWindow(hSample, bx + (bbw + 8) * 2, botY, bbw, BTN_H, TRUE);
    }
    MoveWindow(hClear, bx + (bbw + 8) * (nbtn - 1), botY, bbw, BTN_H, TRUE);
}

static void layout(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int W = rc.right, H = rc.bottom;
    int pad = 16, gap = 14;
    int topH = 58;
    int c3w = W * 24 / 100;
    if (c3w < 300) c3w = 300;
    if (c3w > 360) c3w = 360;
    int c1w = W * 30 / 100;
    if (c1w < 340) c1w = 340;
    if (c1w > 520) c1w = 520;
    int c2w = W - pad * 2 - gap * 2 - c1w - c3w;
    if (c2w < 220) c2w = 220;

    g_rcTop = (RECT){0, 0, W, topH};
    int py = topH + 10;
    int ph = H - py - pad;
    g_rcCol1 = (RECT){pad, py, pad + c1w, py + ph};
    g_rcCol2 = (RECT){g_rcCol1.right + gap, py, g_rcCol1.right + gap + c2w, py + ph};
    g_rcCol3 = (RECT){g_rcCol2.right + gap, py, g_rcCol2.right + gap + c3w, py + ph};

    /* 顶栏模式按钮 */
    int segW = 172, segH = BTN_H;
    int sx = W - pad - segW * 2;
    int segY = (topH - segH) / 2;
    if (hSet) MoveWindow(hSet, sx - 10 - 56 - 8 - 56, segY, 56, BTN_H, TRUE);
    if (hAbout) MoveWindow(hAbout, sx - 10 - 56, segY, 56, BTN_H, TRUE);
    MoveWindow(hModeText, sx, segY, segW, segH, TRUE);
    MoveWindow(hModeStruct, sx + segW, segY, segW, segH, TRUE);

    /* 第一栏 */
    int bx = g_rcCol1.left + 12, bw = g_rcCol1.right - 12 - bx;
    int botY = g_rcCol1.bottom - 12 - BTN_H;
    int nbtn = (g_mode == 1) ? 2 : 4;
    int bbw = (bw - (nbtn - 1) * 8) / nbtn;
    MoveWindow(hOpen, bx, botY, bbw, 34, TRUE);
    if (nbtn == 4) {
        MoveWindow(hPaste, bx + (bbw + 8), botY, bbw, 34, TRUE);
        MoveWindow(hSample, bx + (bbw + 8) * 2, botY, bbw, 34, TRUE);
    }
    MoveWindow(hClear, bx + (bbw + 8) * (nbtn - 1), botY, bbw, 34, TRUE);
    int ttop = g_rcCol1.top + 49, thgt = botY - 10 - ttop;
    g_rcText = (RECT){bx, ttop, bx + bw, ttop + thgt};
    MoveWindow(hText, bx + 1, ttop + 1, bw - 2, thgt - 2, TRUE);
    { RECT fr = {8, 7, bw - 26, thgt - 9};
      SendMessageW(hText, EM_SETRECT, 0, (LPARAM)&fr); }

    /* 第二栏 */
    MoveWindow(hTree, g_rcCol2.left + 1, g_rcCol2.top + 45,
               g_rcCol2.right - g_rcCol2.left - 2,
               g_rcCol2.bottom - g_rcCol2.top - 57, TRUE);

    /* 第三栏 */
    int cx = g_rcCol3.left + 14, cw = g_rcCol3.right - 14 - cx;
    g_rcName = (RECT){cx, g_rcCol3.top + 52, cx + cw - 126, g_rcCol3.top + 84};
    MoveWindow(hName, cx + 1, g_rcCol3.top + 53, cw - 128, 30, TRUE);
    { DWORD mg = 6; SendMessageW(hName, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(mg, mg)); }
    MoveWindow(hExt, cx + cw - 122, g_rcCol3.top + 59, 122, 22, TRUE);
    MoveWindow(hGen, cx, g_rcCol3.top + 96, cw, 36, TRUE);
    MoveWindow(hBatch, cx, g_rcCol3.top + 140, cw, BTN_H, TRUE);
    MoveWindow(hStatus, cx, g_rcCol3.top + 186, cw, 64, TRUE);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* 第三栏底部说明 */
static void paint_hint(HDC dc) {
    RECT r = {g_rcCol3.left + 14, g_rcCol3.top + 268,
              g_rcCol3.right - 14, g_rcCol3.bottom - 14};
    if (g_mode == 1) {
        draw_u8(dc, "支持的输入", r, C_DIM, fSmall, DT_LEFT | DT_TOP | DT_SINGLELINE);
        r.top += 20;
        draw_u8(dc, ".mcstructure 结构文件（支持基岩版 1.21.130 及以下版本）",
                r, C_TEXT, fSmall, DT_LEFT | DT_TOP | DT_WORDBREAK);
        r.top += 56;
        draw_u8(dc, "输出", r, C_DIM, fSmall, DT_LEFT | DT_TOP | DT_SINGLELINE);
        r.top += 20;
        draw_u8(dc, "NBT 文本（SNBT），可直接贴进 NBT 编辑器或结构文本",
                r, C_TEXT, fSmall, DT_LEFT | DT_TOP | DT_WORDBREAK);
        return;
    }
    draw_u8(dc, "支持的文本", r, C_DIM, fSmall, DT_LEFT | DT_TOP | DT_SINGLELINE);
    r.top += 20;
    draw_u8(dc, "NBT 预设（Mojangson）、结构 NBT 文本、/setblock /summon /give 指令、箱子物品文本",
            r, C_TEXT, fSmall, DT_LEFT | DT_TOP | DT_WORDBREAK);
    r.top += 56;
    draw_u8(dc, "输出", r, C_DIM, fSmall, DT_LEFT | DT_TOP | DT_SINGLELINE);
    r.top += 20;
    draw_u8(dc, ".mcstructure 结构文件（支持基岩版 1.21.130 及以下版本）",
            r, C_TEXT, fSmall, DT_LEFT | DT_TOP | DT_WORDBREAK);
}

static HDC g_mdc = NULL;
static HBITMAP g_mbmp = NULL;
static HGDIOBJ g_oldbmp = NULL;
static int g_mw = 0, g_mh = 0;

static void paint_main(HDC dc) {
    RECT rc;
    GetClientRect(hWnd, &rc);
    fill_rc(dc, rc, C_BG);

    /* 顶栏 */
    fill_rc(dc, g_rcTop, C_HEAD);
    RECT line = {0, g_rcTop.bottom - 1, rc.right, g_rcTop.bottom};
    fill_rc(dc, line, C_LINE);
    int rightLimit = rc.right - 16 - 172 * 2 - 20;   /* 别被右上角那排按钮压住 */
    if (rightLimit < 300) rightLimit = 300;
    RECT t = {16, 8, rightLimit < 600 ? rightLimit : 600, 34};
    draw_u8(dc, "NBT文本互转结构文件", t, C_TEXT, fTitle, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    {   /* 标题后面挂一枚「免费 · 开源」小胶囊 */
        const wchar_t *bt = L"免费 · 开源";
        HGDIOBJ of = SelectObject(dc, fSmall);
        SIZE sz = {0, 0};
        GetTextExtentPoint32W(dc, bt, (int)wcslen(bt), &sz);
        SelectObject(dc, of);
        int bw = sz.cx + 16, bh = 18;
        int bx = t.left + sz.cx + 0;    /* 用标题宽度重算 */
        {
            HGDIOBJ of2 = SelectObject(dc, fTitle);
            SIZE ts = {0, 0};
            GetTextExtentPoint32W(dc, L"NBT文本互转结构文件", (int)wcslen(L"NBT文本互转结构文件"), &ts);
            SelectObject(dc, of2);
            bx = 16 + ts.cx + 12;
        }
        RECT br = {bx, 12, bx + bw, 12 + bh};
        aa_round_rect(dc, br, bh / 2, RGB(0x16, 0x2C, 0x42), RGB(0x2A, 0x6B, 0xA8), C_HEAD);
        draw_u8(dc, "免费 · 开源", br, RGB(0x7C, 0xC4, 0xFF), fSmall, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    t = (RECT){16, 33, rightLimit < 700 ? rightLimit : 700, 52};
    draw_u8(dc, "Minecraft 基岩版 · Mojang NBT 文本 ⇄ .mcstructure", t, C_DIM, fSmall, DT_LEFT | DT_SINGLELINE);

    /* 三栏面板 */
    RECT pr[3] = {g_rcCol1, g_rcCol2, g_rcCol3};
    const char *titles[3] = {g_mode == 1 ? "1. 选择结构文件" : "1. 选择文本", "NBT 文件树",
                             g_mode == 1 ? "2. 导出文本" : "2. 生成结构文件"};
    for (int i = 0; i < 3; i++) {
        round_rc(dc, pr[i], 16, C_PANEL, C_LINE);
        RECT hb = pr[i];
        hb.bottom = pr[i].top + 45;
        HBRUSH b = CreateSolidBrush(RGB(29, 35, 46));
        HRGN rg = CreateRoundRectRgn(hb.left, hb.top, hb.right, hb.bottom + 16, 16, 16);
        SelectClipRgn(dc, rg);
        FillRect(dc, &hb, b);
        SelectClipRgn(dc, NULL);
        DeleteObject(rg); DeleteObject(b);
        RECT hline = {pr[i].left + 14, pr[i].top + 44, pr[i].right - 14, pr[i].top + 45};
        fill_rc(dc, hline, C_LINE);
        RECT tt = {pr[i].left + 18, pr[i].top + 12, pr[i].right - 96, pr[i].top + 36};
        draw_u8(dc, titles[i], tt, C_TEXT, fBody, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

        RECT ct = {pr[i].right - 98, pr[i].top + 15, pr[i].right - 18, pr[i].top + 34};
        if (i == 0) {
            char cnt[64];
            if (g_mode == 1) {
                snprintf(cnt, sizeof(cnt), "%s", g_struct ? "已载入" : "未载入");
            } else {
                int n = GetWindowTextLengthW(hText);
                snprintf(cnt, sizeof(cnt), "%d 字符", n);
            }
            draw_u8(dc, cnt, ct, C_DIM, fSmall, DT_RIGHT | DT_SINGLELINE);
        } else if (i == 1) {
            char cnt[96];
            if (g_mode == 1) snprintf(cnt, sizeof(cnt), "结构 %d 项", g_struct ? g_struct->nkeys : 0);
            else snprintf(cnt, sizeof(cnt), "%d 条", g_has_es ? g_es.n : 0);
            draw_u8(dc, cnt, ct, C_DIM, fSmall, DT_RIGHT | DT_SINGLELINE);
        } else {
            draw_u8(dc, "文件名", ct, C_DIM, fSmall, DT_RIGHT | DT_SINGLELINE);
        }
    }
    /* 输入框的圆角边框 */
    round_rc(dc, g_rcText, 12, C_DEEP, C_LINE);
    round_rc(dc, g_rcName, 12, C_DEEP, C_LINE);
    paint_hint(dc);
}

/* ---------------- 生成 ---------------- */
/* 去掉名字里的广告词：大神 / 114514 / 代刷 / 点MOD … */
static void clean_box_name(char *s) {
    static const char *junk[] = {
        "大神", "代刷", "点MOD", "点mod", "点 MOD", "MOD版", "mod版", "外挂", "免费",
        "无敌", "加强版", "极限版", "整版", "测试版", "测试", "最新版", "定制", "专属",
        "刷物品", "刷物", "作弊", "破解", "内部版", "内部", 0
    };
    /* 1. 干掉 §x 颜色码（§ 是 C2 A7，后面还跟一个格式字符） */
    {
        char *r = s, *w = s;
        while (*r) {
            if ((unsigned char)r[0] == 0xC2 && (unsigned char)r[1] == 0xA7) {
                r += 2;
                if (*r) r += 1;          /* 连同 k/l/m/n/o/r/0-9/a-f 一起吃掉 */
                continue;
            }
            *w++ = *r++;
        }
        *w = 0;
    }
    /* 2. 删广告词 */
    int changed = 1;
    while (changed) {
        changed = 0;
        for (int i = 0; junk[i]; i++) {
            char *hit = strstr(s, junk[i]);
            if (hit) {
                size_t L = strlen(junk[i]);
                memmove(hit, hit + L, strlen(hit + L) + 1);
                changed = 1;
            }
        }
    }
    /* 3. 删连续 4 位以上的数字（114514 这种） */
    {
        char *r = s, *w = s;
        while (*r) {
            if (*r >= '0' && *r <= '9') {
                char *e = r;
                while (*e >= '0' && *e <= '9') e++;
                if (e - r >= 4) { r = e; continue; }
                while (r < e) *w++ = *r++;
                continue;
            }
            *w++ = *r++;
        }
        *w = 0;
    }
    /* 4. 收尾：去掉两端空格、下划线和零宽字符 */
    {
        size_t n = strlen(s);
        while (n && (s[n-1] == ' ' || s[n-1] == '\t' || s[n-1] == '_' || s[n-1] == '-')) s[--n] = 0;
        char *p2 = s;
        while (*p2 == ' ' || *p2 == '\t' || *p2 == '_' || *p2 == '-') p2++;
        if (p2 != s) memmove(s, p2, strlen(p2) + 1);
    }
}

/* 从文本里找盒子名字：优先 CustomName，其次 Name；找完统一清洗 */
static char *detect_box_name(const char *text) {
    if (!text) return NULL;
    const char *val = NULL;
    /* 1) CustomName（最靠谱，游戏里显示的就是它） */
    const char *p = text;
    while ((p = strstr(p, "CustomName")) != NULL) {
        const char *q = strchr(p, ':');
        if (q) {
            const char *r = strchr(q, '"');
            if (r && r - q < 24) { val = r + 1; break; }
        }
        p += 10;
    }
    /* 2) 退而求其次：Name / display 里的 Name */
    if (!val) {
        p = text;
        while ((p = strstr(p, "Name")) != NULL) {
            const char *q = strchr(p, ':');
            if (q && q - p < 24) {
                const char *r = strchr(q, '"');
                if (r && r - q < 16) { val = r + 1; break; }
            }
            p += 4;
        }
    }
    if (!val) return NULL;
    const char *e = strchr(val, '"');
    if (!e || e == val) return NULL;
    size_t n = (size_t)(e - val);
    if (n > 200) n = 200;

    /* 3) 只留可做文件名的字符（§颜色码交给 clean_box_name 处理） */
    char buf[240]; size_t k = 0;
    for (size_t i = 0; i < n && k < sizeof(buf) - 1; i++) {
        unsigned char c = (unsigned char)val[i];
        if (c == '\r' || c == '\n' || c == '\t') continue;
        if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' ||
            c == '<' || c == '>' || c == '|') { buf[k++] = '_'; continue; }
        buf[k++] = (char)c;
    }
    buf[k] = 0;

    /* 4) 去掉 §颜色码、广告词、长数字串 */
    clean_box_name(buf);
    if (!buf[0]) return NULL;
    char *res = (char *)malloc(strlen(buf) + 1);
    if (!res) return NULL;
    strcpy(res, buf);
    return res;
}

/* 设置存注册表，关掉程序再打开还是原来的开关状态 */
static void load_settings(void) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\NBTTextToStructure", 0, KEY_READ, &k) == ERROR_SUCCESS) {
        DWORD v = 0, sz = sizeof(v), ty = 0;
        if (RegQueryValueExW(k, L"AutoName", NULL, &ty, (LPBYTE)&v, &sz) == ERROR_SUCCESS) g_autoName = v ? 1 : 0;
        RegCloseKey(k);
    }
}

static void save_settings(void) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\NBTTextToStructure", 0, NULL, 0,
                        KEY_WRITE, NULL, &k, NULL) == ERROR_SUCCESS) {
        DWORD v = (DWORD)(g_autoName ? 1 : 0);
        RegSetValueExW(k, L"AutoName", 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
        RegCloseKey(k);
    }
}

/* 按 UTF-8 字符边界截断，绝不让半个汉字进文本框（半个字会变成一串乱码） */
static size_t utf8_clip(const char *s, size_t maxbytes) {
    size_t n = strlen(s);
    if (n <= maxbytes) return n;
    size_t k = maxbytes;
    while (k > 0 && ((unsigned char)s[k] & 0xC0) == 0x80) k--;
    return k;
}

#define TEXT_SHOW_MAX   16000     /* 超过这么多字节才截断显示 */
#define TEXT_SHOW_KEEP  8000      /* 截断时框里留前多少字节 */

/* 把 UTF-8 全文放进左边文本框：小文本原样，大文本截在字符边界并加提示、置只读。
   解析/生成始终用 g_text 全文，不受影响。 */
static void show_text_in_box(const char *utf8) {
    const char *s = utf8 ? utf8 : "";
    size_t n = strlen(s);
    int trunc = (n > TEXT_SHOW_MAX);
    size_t keep = trunc ? utf8_clip(s, TEXT_SHOW_KEEP) : n;
    const char *note = "\n\n……（文件较大，这里只显示前 8000 字符；解析和生成都用全文，改值请在中间的树里点）";
    size_t nl = trunc ? strlen(note) : 0;
    char *buf = (char *)malloc(keep + nl + 1);
    if (!buf) return;
    if (keep) memcpy(buf, s, keep);
    if (nl) memcpy(buf + keep, note, nl);
    buf[keep + nl] = 0;

    wchar_t *w = u2w(buf);
    free(buf);
    if (!w) return;
    g_restoring = 1;
    SendMessageW(hText, WM_SETTEXT, 0, (LPARAM)w);
    g_restoring = 0;
    free(w);

    g_bigTrunc = trunc;
    g_textRO = trunc;
    SendMessageW(hText, EM_SETREADONLY, trunc ? TRUE : FALSE, 0);
    if (trunc) SendMessageW(hText, EM_SETSEL, 0, 0);
    InvalidateRect(hText, NULL, FALSE);
}

static void apply_auto_name(void) {
    if (!g_autoName) return;
    char *nm = detect_box_name(g_text ? g_text : "");
    if (!nm) return;
    wchar_t *w = u2w(nm);
    if (w) { SetWindowTextW(hName, w); free(w); }
    free(nm);
}

/* 所有弹窗（MessageBox / DialogBox）都居中到主窗口 */
static HHOOK g_cbt = NULL;
static LRESULT CALLBACK cbt_proc(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_ACTIVATE) {
        HWND h = (HWND)wp;
        wchar_t cls[32] = {0};
        GetClassNameW(h, cls, 31);
        if (wcscmp(cls, L"#32770") == 0) {
            RECT r, o;
            if (GetWindowRect(h, &r)) {
                HWND owner = GetWindow(h, GW_OWNER);
                int w = r.right - r.left, hh = r.bottom - r.top, x, y;
                if (owner && GetWindowRect(owner, &o)) {
                    x = o.left + ((o.right - o.left) - w) / 2;
                    y = o.top + ((o.bottom - o.top) - hh) / 2;
                } else {
                    x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
                    y = (GetSystemMetrics(SM_CYSCREEN) - hh) / 2;
                }
                SetWindowPos(h, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
    }
    return CallNextHookEx(g_cbt, code, wp, lp);
}

/* 项目仓库地址：换仓库就改这一行 */
#define GITEE_URL L"https://gitee.com/cvzsfb/nbt-to-mcstructure"

/* 设置窗口：自绘滑动开关 + 跳转按钮 */
static int g_tgAnim = 0;          /* 开关滑块位置 0..100 由状态推 */
/* 设置里的开关：整块自绘子窗口，彻底不用按钮控件（避免系统给按钮画的方框）
   造型和网页/安卓的开关一致：胶囊轨道 + 白色圆钮 */
static HWND g_setSwitch = NULL;

static void switch_paint(HWND h) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    COLORREF face = GetSysColor(COLOR_BTNFACE);
    HBRUSH bgb = CreateSolidBrush(face);
    FillRect(dc, &rc, bgb);
    DeleteObject(bgb);
    int w = rc.right, ht = rc.bottom;
    if (w > 6 && ht > 6) {
        RECT tr = {1, 1, w - 1, ht - 1};
        int rad = (tr.bottom - tr.top) / 2;
        COLORREF tk = g_autoName ? RGB(0x34, 0x8A, 0xE8) : RGB(0xC3, 0xC9, 0xD4);
        COLORREF bd = g_autoName ? RGB(0x2A, 0x72, 0xC2) : RGB(0x9A, 0xA2, 0xB2);
        aa_round_rect(dc, tr, rad, tk, bd, face);
        int d = (tr.bottom - tr.top) - 6;
        if (d < 6) d = 6;
        int ky = (tr.top + tr.bottom - d) / 2;
        int kx = g_autoName ? (tr.right - d - 4) : (tr.left + 4);
        RECT kr = {kx, ky, kx + d, ky + d};
        aa_round_rect(dc, kr, d / 2, RGB(0xFF, 0xFF, 0xFF), RGB(0xF2, 0xF4, 0xF8), tk);
    }
    EndPaint(h, &ps);
}

static LRESULT CALLBACK SwitchProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_PAINT:
        switch_paint(h);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN:
        SetCapture(h);
        return 0;
    case WM_LBUTTONUP: {
        int was = (GetCapture() == h);
        if (was) ReleaseCapture();
        POINT p;
        p.x = GET_X_LPARAM(lp);
        p.y = GET_Y_LPARAM(lp);
        RECT rc;
        GetClientRect(h, &rc);
        if (was && PtInRect(&rc, p)) {
            g_autoName = g_autoName ? 0 : 1;
            save_settings();
            InvalidateRect(h, NULL, FALSE);
            if (g_autoName) apply_auto_name();
            else if (g_fileBase[0]) SetWindowTextW(hName, g_fileBase);
        }
        return 0;
    }
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(NULL, IDC_HAND));
        return TRUE;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static void register_switch(void) {
    static int done = 0;
    if (done) return;
    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = SwitchProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, IDC_HAND);
    wc.lpszClassName = L"NBTSwitch";
    RegisterClassExW(&wc);
    done = 1;
}

static HFONT g_linkFont = NULL;
static HFONT link_font(void) {
    if (!g_linkFont) {
        LOGFONTW lf; ZeroMemory(&lf, sizeof(lf));
        lf.lfHeight = -13;
        lf.lfWeight = FW_NORMAL;
        lf.lfUnderline = TRUE;
        lf.lfCharSet = DEFAULT_CHARSET;
        wcscpy(lf.lfFaceName, L"Microsoft YaHei UI");
        g_linkFont = CreateFontIndirectW(&lf);
    }
    return g_linkFont;
}

static WNDPROC g_linkOld = NULL;
static int g_linkHover = 0;

static LRESULT CALLBACK LinkProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(NULL, IDC_HAND));
        return TRUE;
    case WM_MOUSEMOVE:
        if (!g_linkHover) {
            g_linkHover = 1;
            TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            SetCursor(LoadCursorW(NULL, IDC_HAND));
            InvalidateRect(h, NULL, TRUE);
        }
        return 0;
    case WM_MOUSELEAVE:
        g_linkHover = 0;
        InvalidateRect(h, NULL, TRUE);
        return 0;
    case WM_LBUTTONUP: {
        HWND dlg = GetParent(h);
        ShellExecuteW(dlg ? dlg : h, L"open", GITEE_URL, NULL, NULL, SW_SHOWNORMAL);
        return 0;
    }
    }
    if (g_linkOld) return CallWindowProcW(g_linkOld, h, m, wp, lp);
    return DefWindowProcW(h, m, wp, lp);
}

static void hook_link(HWND dlg, int id) {
    HWND h = GetDlgItem(dlg, id);
    if (!h) return;
    g_linkHover = 0;
    g_linkOld = (WNDPROC)SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)LinkProc);
}

static void style_link(HWND dlg, int id) {
    HWND h = GetDlgItem(dlg, id);
    if (h) SendMessageW(h, WM_SETFONT, (WPARAM)link_font(), TRUE);
}

static void draw_toggle(HDC dc, RECT r, int on) {
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w < 12 || h < 10) return;
    COLORREF face = GetSysColor(COLOR_BTNFACE);
    COLORREF track = on ? RGB(0x1E, 0x9C, 0xFF) : RGB(0xC9, 0xCF, 0xDA);
    COLORREF edge  = on ? RGB(0x10, 0x84, 0xE0) : RGB(0xA9, 0xB1, 0xC1);
    aa_round_rect(dc, r, h / 2, track, edge, face);          /* 胶囊跑道 */
    int d = h - 8;                                           /* 白色圆钮 */
    int ky = r.top + 4;
    int kx = on ? (r.right - 4 - d) : (r.left + 4);
    RECT kr = {kx, ky, kx + d, ky + d};
    aa_round_rect(dc, kr, d / 2, RGB(0xFF, 0xFF, 0xFF), RGB(0xD5, 0xDB, 0xE7), face);
}


/* 设置里的开关直接在对话框上画，不走 owner-draw 按钮（那个在部分系统上会显示成方框） */
static RECT g_swRc;

static INT_PTR CALLBACK SettingsProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_INITDIALOG: {
        RECT r = {10, 26, 10, 26};          /* 先拿到左上角像素坐标 */
        MapDialogRect(dlg, &r);
        HDC dc = GetDC(dlg);
        int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
        if (dc) ReleaseDC(dlg, dc);
        double sc = dpi / 96.0;
        int w = (int)(52 * sc + 0.5), h = (int)(28 * sc + 0.5);
        SetRect(&g_swRc, r.left, r.top, r.left + w, r.top + h);
        return TRUE;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(dlg, &ps);
        RECT rc;
        GetClientRect(dlg, &rc);
        HBRUSH bg = GetSysColorBrush(COLOR_BTNFACE);
        FillRect(dc, &rc, bg);
        draw_toggle(dc, g_swRc, g_autoName);
        EndPaint(dlg, &ps);
        return TRUE;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(dlg, &p);
            if (PtInRect(&g_swRc, p)) { SetCursor(LoadCursorW(NULL, IDC_HAND)); return TRUE; }
        }
        break;
    case WM_LBUTTONUP: {
        POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (PtInRect(&g_swRc, p)) {
            g_autoName = g_autoName ? 0 : 1;
            save_settings();
            InvalidateRect(dlg, &g_swRc, FALSE);
            if (g_autoName) apply_auto_name();
            else if (g_fileBase[0]) SetWindowTextW(hName, g_fileBase);   /* 关掉就还原成 TXT 原名 */
        }
        return TRUE;
    }
    case WM_KEYDOWN:
        if (wp == VK_SPACE) {
            g_autoName = g_autoName ? 0 : 1;
            save_settings();
            InvalidateRect(dlg, &g_swRc, FALSE);
            if (g_autoName) apply_auto_name();
            else if (g_fileBase[0]) SetWindowTextW(hName, g_fileBase);
            return TRUE;
        }
        break;
    case WM_CTLCOLORSTATIC:
        if ((HWND)lp == GetDlgItem(dlg, 2002) || (HWND)lp == GetDlgItem(dlg, 2101)) {
            SetTextColor((HDC)wp, g_linkHover ? RGB(0x0B, 0x3F, 0x8C) : RGB(0x1A, 0x5F, 0xB4));
            SetBkMode((HDC)wp, TRANSPARENT);
            return (INT_PTR)GetSysColorBrush(COLOR_BTNFACE);
        }
        break;
    case WM_COMMAND:
        if (LOWORD(wp) == 2002 && HIWORD(wp) == STN_CLICKED) {
            ShellExecuteW(dlg, L"open", GITEE_URL, NULL, NULL, SW_SHOWNORMAL);
            return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) { EndDialog(dlg, 0); return TRUE; }
        return TRUE;
    case WM_CLOSE:
        EndDialog(dlg, 0);
        return TRUE;
    }
    return FALSE;
}

static void sanitize_name(char *dst, size_t n) {
    wchar_t wbuf[256] = {0};
    GetWindowTextW(hName, wbuf, 255);
    char *u = w2u(wbuf);
    size_t k = 0;
    if (u) {
        for (size_t i = 0; u[i] && k + 4 < n; i++) {
            unsigned char c = (unsigned char)u[i];
            /* 大小写原样保留：以前统一转小写，用户导出的 ABC.mcstructure 会变成 abc */
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-') dst[k++] = (char)c;
            else if (c == ' ' || c == '.') dst[k++] = '_';
            else if (c >= 0x80) dst[k++] = (char)c;
        }
        free(u);
    }
    dst[k] = 0;   /* 允许为空：上层会提示用户取名，绝不偷偷用 box */
}

static void set_name_from_path(const wchar_t *path) {
    const wchar_t *base = wcsrchr(path, L'\\');
    const wchar_t *alt = wcsrchr(path, L'/');
    if (!base || (alt && alt > base)) base = alt;
    base = base ? base + 1 : path;
    wchar_t nm[256];
    wcsncpy(nm, base, 255); nm[255] = 0;
    wchar_t *dot = wcsrchr(nm, L'.');
    if (dot) *dot = 0;
    wcsncpy(g_fileBase, nm, 299); g_fileBase[299] = 0;
    SetWindowTextW(hName, nm);
}

/* 生成当前内容到一个内存缓冲；返回 0 成功 */
static int gen_current(GenResult *r) {
    char name[256];
    sanitize_name(name, sizeof(name));
    wchar_t cur[256] = {0};
    GetWindowTextW(hName, cur, 255);
    if (!cur[0]) {                     /* 名字框是空的：提示，返回 1（已提示，不是错误） */
        MessageBoxW(hWnd, L"先给结构文件起个名字（右上角那个框）。\n也可以在「设置」里打开自动识别，让程序从文本里取名字。",
                    L"还没填文件名", MB_OK | MB_ICONINFORMATION);
        SetFocus(hName);
        return 1;
    }
    if (!name[0]) {                    /* 名字里全是不能做文件名的字符 */
        MessageBoxW(hWnd, L"这个文件名里没有可用的字符，请换一个（字母、数字、汉字、下划线都可以）。",
                    L"文件名不可用", MB_OK | MB_ICONINFORMATION);
        SetFocus(hName);
        return 1;
    }
    if (g_mode == 1) {
        if (!g_struct) { snprintf(r->err, sizeof(r->err), "还没有读入结构文件。"); return -1; }
        return generate_from_struct_tag(g_struct, r);
    }
    if (!g_has_es || g_es.n == 0) {
        snprintf(r->err, sizeof(r->err), "这段 NBT 文本可能不完整或已损坏，没解析出可用条目。");
        return -1;
    }
    return generate_from_entries(&g_es, 1, 8, 1, name, r);
}

static void do_export_snbt(void) {
    if (!g_struct) {
        MessageBoxW(hWnd, L"请先点顶栏「结构文件 → NBT 文本」并选一个 .mcstructure。", L"提示", MB_OK | MB_ICONINFORMATION);
        return;
    }
    char name[256];
    sanitize_name(name, sizeof(name));
    if (!name[0]) snprintf(name, sizeof(name), "%s", "结构");
    Buf out = {0};
    nbt_to_snbt(g_struct, &out);

    wchar_t wname[300];
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 300);
    wchar_t path[MAX_PATH] = {0};
    swprintf(path, MAX_PATH, L"%ls_NBT.txt", wname);
    if (!g_snbt_dir[0]) desktop_dir(g_snbt_dir, MAX_PATH);

    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hWnd;
    ofn.lpstrFilter = L"NBT 文本 (*.txt)\0*.txt\0所有文件\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrInitialDir = g_snbt_dir[0] ? g_snbt_dir : NULL;
    ofn.lpstrDefExt = L"txt";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!GetSaveFileNameW(&ofn)) { free(out.p); return; }

    {
        unsigned char *withbom = (unsigned char *)malloc(out.n + 3);
        if (withbom) {
            withbom[0] = 0xEF; withbom[1] = 0xBB; withbom[2] = 0xBF;
            memcpy(withbom + 3, out.p, out.n);
            write_file(path, withbom, out.n + 3);
            free(withbom);
        } else {
            write_file(path, out.p, out.n);
        }
    }
    wcsncpy(g_snbt_dir, path, MAX_PATH - 1);
    wchar_t *slash = wcsrchr(g_snbt_dir, L'\\');
    if (slash) *slash = 0;

    swprintf(g_stat, 512, L"已导出 NBT 文本：%.1f KB\n%ls", out.n / 1024.0, path);
    SetWindowTextW(hStatus, g_stat);
    free(out.p);
    MessageBoxW(hWnd, g_stat, L"导出成功", MB_OK | MB_ICONINFORMATION);
}

/* ---------------- 通用工具 ---------------- */
static long long file_size_w(const wchar_t *path) {
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fad)) return -1;
    return ((long long)fad.nFileSizeHigh << 32) | (long long)fad.nFileSizeLow;
}

static void pump_msgs(void) {
    MSG m;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

static void do_generate(void) {
    if (g_mode == 1) { do_export_snbt(); return; }
    /* 打字后 600ms 才解析：点生成前先把框里的最新文本解析掉，免得生成的是上一版内容。
       没改过字就不重复解析（不然每点一次生成都白解析一遍，大文本会明显卡） */
    if (g_dirtyText && !g_textRO && !g_bigTrunc) {
        KillTimer(hWnd, ID_TIMER_PARSE);
        reparse();
    }
    if (!g_has_es || g_es.n == 0) {
        if (!text_has_content(g_text)) {
            MessageBoxW(hWnd, L"还未选择文本。\n\n点「打开 TXT」选一个文件，或者把文本粘到左边的框里，再点生成。",
                        L"还未选择文本", MB_OK | MB_ICONINFORMATION);
        } else {
            wchar_t m[700];
            if (g_es.nwarn > 0)
                swprintf(m, 700, L"这段 NBT 文本可能不完整或已损坏：其中有 %d 处没能看懂，也没能凑出一条完整的条目，所以生成不出结构文件。\n\n"
                                 L"常见原因：文本被截断、括号或引号没闭合、复制时漏了后半段。检查源文本后再贴一次。", g_es.nwarn);
            else
                swprintf(m, 700, L"这段 NBT 文本可能不完整或已损坏：一个可用的条目都没解析出来，所以生成不出结构文件。\n\n"
                                 L"常见原因：文本被截断、括号或引号没闭合、复制时漏了后半段。检查源文本后再贴一次。");
            MessageBoxW(hWnd, m, L"NBT 文本可能不完整", MB_OK | MB_ICONWARNING);
        }
        return;
    }
    apply_auto_name();
    GenResult r;
    memset(&r, 0, sizeof(r));
    int rc = gen_current(&r);
    if (rc == 1) return;               /* 已经在 gen_current 里提示过了 */
    if (rc != 0) {
        wchar_t *m = u2w(r.err[0] ? r.err : "生成失败。");
        MessageBoxW(hWnd, m, L"生成失败", MB_OK | MB_ICONWARNING);
        free(m);
        return;
    }
    char name[256];
    sanitize_name(name, sizeof(name));
    wchar_t wname[300];
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 300);
    wchar_t path[MAX_PATH] = {0};
    swprintf(path, MAX_PATH, L"%ls.mcstructure", wname);

    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hWnd;
    ofn.lpstrFilter = L"结构文件 (*.mcstructure)\0*.mcstructure\0所有文件\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrInitialDir = g_last_dir[0] ? g_last_dir : (g_dir[0] ? g_dir : NULL);
    ofn.lpstrDefExt = L"mcstructure";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!GetSaveFileNameW(&ofn)) { free(r.data); return; }

    if (!write_file(path, r.data, r.len)) {
        MessageBoxW(hWnd, L"写入文件失败，换个目录再试。", L"错误", MB_OK | MB_ICONERROR);
        free(r.data);
        return;
    }
    wcsncpy(g_last_dir, path, MAX_PATH - 1);
    wchar_t *slash = wcsrchr(g_last_dir, L'\\');
    if (slash) *slash = 0;

    swprintf(g_stat, 512, L"已生成：%d 方块 / %d 实体，尺寸 %d×%d×%d，%.1f KB\n%ls",
             r.blocks, r.entities, r.sx, r.sy, r.sz, r.len / 1024.0, path);
    SetWindowTextW(hStatus, g_stat);
    InvalidateRect(hWnd, NULL, FALSE);
    MessageBoxW(hWnd, g_stat, L"生成成功", MB_OK | MB_ICONINFORMATION);
    free(r.data);
}

static int pick_folder(wchar_t *out, size_t cap) {
    BROWSEINFOW bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.hwndOwner = hWnd;
    bi.lpszTitle = L"批量生成的结构文件放到哪个文件夹";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return 0;
    int ok = SHGetPathFromIDListW(pidl, out) ? 1 : 0;
    CoTaskMemFree(pidl);
    return ok;
}

static void batch_from_files(const wchar_t *dir, wchar_t (*names)[MAX_PATH], int n);

/* 批量生成：选多个文本，一个文本出一个 .mcstructure */
static void do_batch(void) {
    if (g_mode == 1) return;
    static wchar_t buf[64 * MAX_PATH];
    buf[0] = 0;
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hWnd;
    ofn.lpstrFilter = L"文本文件 (*.txt;*.json;*.log;*.mcfunction)\0*.txt;*.json;*.log;*.mcfunction\0所有文件\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = 64 * MAX_PATH;
    ofn.lpstrInitialDir = g_dir[0] ? g_dir : NULL;
    ofn.lpstrTitle = L"选要批量转换的文本（按住 Ctrl 或 Shift 可以多选）";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_ALLOWMULTISELECT;
    if (!GetOpenFileNameW(&ofn)) return;

    static wchar_t names[200][MAX_PATH];
    wchar_t first[MAX_PATH];
    wcsncpy(first, buf, MAX_PATH - 1);
    first[MAX_PATH - 1] = 0;
    wchar_t *p = buf + wcslen(buf) + 1;
    int n = 0;
    if (!*p) {                     /* 只选了一个 */
        wcsncpy(names[0], first, MAX_PATH - 1);
        names[0][MAX_PATH - 1] = 0;
        n = 1;
    } else {                       /* first 是目录，后面是文件名 */
        while (*p && n < 200) {
            swprintf(names[n], MAX_PATH, L"%ls\\%ls", first, p);
            p += wcslen(p) + 1;
            n++;
        }
    }
    if (n <= 0) return;
    wcsncpy(g_dir, first, MAX_PATH - 1);
    g_dir[MAX_PATH - 1] = 0;
    {
        wchar_t *s = wcsrchr(g_dir, L'\\');
        if (s) *s = 0;
    }

    wchar_t dir[MAX_PATH] = {0};
    if (g_last_dir[0]) wcsncpy(dir, g_last_dir, MAX_PATH - 1);
    if (!pick_folder(dir, MAX_PATH)) return;
    wcsncpy(g_last_dir, dir, MAX_PATH - 1);
    g_last_dir[MAX_PATH - 1] = 0;

    g_busy = 1;
    batch_from_files(dir, names, n);
    g_busy = 0;
    InvalidateRect(hWnd, NULL, FALSE);
}

/* ---------------- 载入 ---------------- */
static void load_path(const wchar_t *path) {
    long long fsz = file_size_w(path);
    long long nent = 0;
    if (fsz > 4000000) {
        FILE *tf = _wfopen(path, L"rb");
        if (tf) {
            VolCtx vc0; memset(&vc0, 0, sizeof(vc0));
            char e0[128];
            if (vol_open(&vc0, tf, fsz, 100000, e0, sizeof(e0)) == 0) nent = vc0.count;
            vol_free(&vc0);
            fclose(tf);
        }
        /* 只做一个文件：10 万条以内照常生成；超过就明确不支持 */
        if (nent > 100000 || fsz > (long long)64 * 1024 * 1024) {
            wchar_t m[900];
            if (nent > 100000) {
                swprintf(m, 900,
                    L"这个文本里有 %lld 条 NBT，超过上限，不支持。\n\n"
                    L"· 实测：4 万条以内能正常进游戏\n"
                    L"· 上限：10 万条（超过这个量，游戏里基本刷不出来，转换也可能失败）\n"
                    L"· 2000 万条那种：明确不支持\n\n"
                    L"要用就把文本拆成 10 万条以内再导入。",
                    nent);
            } else {
                swprintf(m, 900,
                    L"这个文件有 %.0f MB，太大了，不支持。\n\n"
                    L"只处理 10 万条以内的 NBT 文本。", fsz / 1048576.0);
            }
            MessageBoxW(hWnd, m, L"不支持这个文本", MB_OK | MB_ICONWARNING);
            return;
        }
    }
    g_bigCount = nent;
    g_bigSize = 0;
    g_bigPath[0] = 0;
    char *text = read_file_utf8(path);
    if (!text) {
        MessageBoxW(hWnd, L"读取文件失败（可能是权限或路径问题）。", L"错误", MB_OK | MB_ICONERROR);
        return;
    }
    g_mode = 0;
    g_bigTrunc = 0;
    size_t len = strlen(text);
    show_text_in_box(text);          /* 只在字符边界截断，不会切出乱码 */
    parse_and_build(text);           /* 接管 text 所有权；解析始终用全文 */
    if (g_bigTrunc) {
        swprintf(g_stat, 512, L"已载入 %.1f KB 文本，解析出 %d 个条目（框里只显示前段）", len / 1024.0, g_es.n);
        SetWindowTextW(hStatus, g_stat);
    }
    apply_mode_ui();
    set_name_from_path(path);
    apply_auto_name();          /* 设置里打开了「自动识别名字」才生效 */
    InvalidateRect(hWnd, NULL, FALSE);
}

static void load_struct(const wchar_t *path) {
    g_bigSize = 0;
    g_bigPath[0] = 0;
    size_t len = 0;
    unsigned char *buf = read_file_bin(path, &len);
    if (!buf) {
        MessageBoxW(hWnd, L"读取结构文件失败（文件为空或被占用）。", L"错误", MB_OK | MB_ICONERROR);
        return;
    }
    char *root_name = NULL;
    Tag *t = read_structure_file(buf, len, &root_name);
    free(buf);
    free(root_name);
    if (!t) {
        MessageBoxW(hWnd, L"这个文件不是有效的 .mcstructure（NBT 解析失败）。", L"解析失败", MB_OK | MB_ICONWARNING);
        return;
    }
    /* 读结构前先把「文本模式」那份文本原样存一份：切回文本模式要一字不差地还回来 */
    if (!g_rowsStruct) {
        free(g_txtSaved);
        g_txtSaved = g_text ? strdup(g_text) : NULL;
    }
    g_struct = t;
    g_rowsStruct = 1;
    g_mode = 1;
    apply_mode_ui();
    wcsncpy(g_struct_path, path, MAX_PATH - 1);
    g_struct_path[MAX_PATH - 1] = 0;
    set_name_from_path(path);

    Buf out = {0};
    nbt_to_snbt(t, &out);
    free(g_text);
    g_text = (char *)malloc(out.n + 1);
    if (g_text) {
        if (out.n) memcpy(g_text, out.p, out.n);
        g_text[out.n] = 0;
    } else {
        g_text = strdup("");
    }
    free(out.p);
    show_text_in_box(g_text);        /* 显示按字符边界截断，g_text 里始终是完整 SNBT */

    build_rows();
    InvalidateRect(hTree, NULL, FALSE);
    swprintf(g_stat, 512, L"已读入结构文件，共 %d 个顶层标签；可「导出 NBT 文本」", t->nkeys);
    SetWindowTextW(hStatus, g_stat);
    InvalidateRect(hWnd, NULL, FALSE);
}

/* 文件名清洗：非法字符换成下划线，去掉结尾空格和点 */
static void w_clean_name(wchar_t *s) {
    for (wchar_t *p = s; *p; p++)
        if (wcschr(L"\\/:*?\"<>|", *p)) *p = L'_';
    size_t L = wcslen(s);
    while (L && (s[L - 1] == L' ' || s[L - 1] == L'.')) s[--L] = 0;
    if (!L) wcscpy(s, L"box");
}

/* 批量：多个文本各生成一个 .mcstructure 到 dir；重名自动加 _2、_3 */
static void batch_from_files(const wchar_t *dir, wchar_t (*names)[MAX_PATH], int n) {
    int ok = 0, bad = 0, gfail = 0, over = 0;
    size_t total = 0;
    wchar_t line[512];
    for (int i = 0; i < n; i++) {
        char *text = read_file_utf8(names[i]);
        if (!text) { bad++; continue; }
        size_t len = strlen(text);
        if (len > 8 * 1024 * 1024) { free(text); over++; continue; }
        Entries es;
        memset(&es, 0, sizeof(es));
        parse_text(text, &es);
        if (es.n == 0) { entries_free_ex(&es, 1); free(text); bad++; continue; }
        if (es.n > 100000) { entries_free_ex(&es, 1); free(text); over++; continue; }  /* 10 万条上限 */

        wchar_t base[260];
        base[0] = 0;
        if (g_autoName) {                        /* 设置里开了自动识别就用盒子名 */
            char *dn = detect_box_name(text);
            if (dn && dn[0]) MultiByteToWideChar(CP_UTF8, 0, dn, -1, base, 259);
            free(dn);
        }
        if (!base[0]) {                          /* 否则用 TXT 自己的文件名 */
            wcsncpy(base, names[i], 259);
            base[259] = 0;
            wchar_t *bs = wcsrchr(base, L'\\');
            if (bs) memmove(base, bs + 1, (wcslen(bs + 1) + 1) * sizeof(wchar_t));
            wchar_t *dot = wcsrchr(base, L'.');
            if (dot && dot != base) *dot = 0;
        }
        free(text);
        w_clean_name(base);

        merge_items_into_chests(&es);
        GenResult r;
        memset(&r, 0, sizeof(r));
        int rc = generate_from_entries(&es, 1, 8, 1, "box", &r);
        entries_free_ex(&es, 1);
        if (rc != 0) { gfail++; continue; }

        wchar_t out[MAX_PATH];
        swprintf(out, MAX_PATH, L"%ls\\%ls.mcstructure", dir, base);
        int k = 2;
        while (GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES && k < 1000) {
            swprintf(out, MAX_PATH, L"%ls\\%ls_%d.mcstructure", dir, base, k);
            k++;
        }
        if (write_file(out, r.data, r.len)) { ok++; total += r.len; }
        else gfail++;
        free(r.data);
        swprintf(line, 512, L"批量生成中… %d / %d（成功 %d）", i + 1, n, ok);
        SetWindowTextW(hStatus, line);
        UpdateWindow(hStatus);
    }
    swprintf(g_stat, 512, L"批量完成：成功 %d / 共 %d 个文本，合计 %.1f KB\n%ls",
             ok, n, total / 1024.0, dir);
    {
        wchar_t tail[256] = {0};
        if (bad) swprintf(tail + wcslen(tail), 256 - wcslen(tail), L"%d 个解析不出条目；", bad);
        if (over) swprintf(tail + wcslen(tail), 256 - wcslen(tail), L"%d 个太大或超 10 万条；", over);
        if (gfail) swprintf(tail + wcslen(tail), 256 - wcslen(tail), L"%d 个生成失败；", gfail);
        if (tail[0]) {
            wchar_t msg[512];
            swprintf(msg, 512, L"%ls\n\n%ls", g_stat, tail);
            wcsncpy(g_stat, msg, 511);
            g_stat[511] = 0;
        }
    }
    SetWindowTextW(hStatus, g_stat);
    MessageBoxW(hWnd, g_stat, L"批量生成完成", MB_OK | MB_ICONINFORMATION);
}

static void open_txt(void) {
    static wchar_t buf[64 * MAX_PATH];
    buf[0] = 0;
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hWnd;
    ofn.lpstrFilter = L"文本文件 (*.txt;*.json;*.log;*.mcfunction)\0*.txt;*.json;*.log;*.mcfunction\0所有文件\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = 64 * MAX_PATH;
    ofn.lpstrInitialDir = g_dir[0] ? g_dir : NULL;
    /* 允许多选：选一个=普通打开；选多个=批量生成 */
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_ALLOWMULTISELECT;
    if (!GetOpenFileNameW(&ofn)) return;

    /* 解析多选结果：目录\0文件1\0文件2\0\0 */
    wchar_t *p = buf;
    wchar_t first[MAX_PATH];
    wcsncpy(first, p, MAX_PATH - 1); first[MAX_PATH - 1] = 0;
    p += wcslen(p) + 1;
    if (!*p) {   /* 只选了一个 */
        wcsncpy(g_dir, first, MAX_PATH - 1);
        wchar_t *s = wcsrchr(g_dir, L'\\');
        if (s) *s = 0;
        load_path(first);
        return;
    }
    /* 多个：first 是目录，后面每个是文件名 */
    static wchar_t names[64][MAX_PATH];
    int n = 0;
    while (*p && n < 64) {
        swprintf(names[n], MAX_PATH, L"%ls\\%ls", first, p);
        p += wcslen(p) + 1;
        n++;
    }
    if (n == 0) return;
    wcsncpy(g_dir, first, MAX_PATH - 1);

    wchar_t dir[MAX_PATH]; dir[0] = 0;
    BROWSEINFOW bi; memset(&bi, 0, sizeof(bi));
    bi.hwndOwner = hWnd;
    bi.lpszTitle = L"选择批量生成的结构文件保存到哪个文件夹";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_USENEWUI;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;
    SHGetPathFromIDListW(pidl, dir);
    CoTaskMemFree(pidl);
    if (!dir[0]) return;

    g_busy = 1;
    batch_from_files(dir, names, n);
    g_busy = 0;
}

static void open_struct(void) {
    wchar_t path[MAX_PATH] = {0};
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hWnd;
    ofn.lpstrFilter = L"结构文件 (*.mcstructure)\0*.mcstructure\0所有文件\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrInitialDir = g_dir[0] ? g_dir : NULL;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!GetOpenFileNameW(&ofn)) return;
    wcsncpy(g_dir, path, MAX_PATH - 1);
    wchar_t *s = wcsrchr(g_dir, L'\\');
    if (s) *s = 0;
    load_struct(path);
}

static void paste_clip(void) {
    if (!OpenClipboard(hWnd)) return;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        wchar_t *p = (wchar_t *)GlobalLock(h);
        if (p) {
            g_mode = 0;
            g_bigTrunc = 0;
            g_rowsStruct = 0;
            apply_mode_ui();
            show_text_in_box(NULL);
            SendMessageW(hText, WM_SETTEXT, 0, (LPARAM)p);
            GlobalUnlock(h);
            KillTimer(hWnd, ID_TIMER_PARSE);
            reparse();
        }
    }
    CloseClipboard();
}

static const char *SAMPLE =
    "{\"Name\":\"minecraft:lime_shulker_box\",\"Count\":1b,\"Damage\":0s,\"tag\":{\"Items\":["
    "{\"Name\":\"minecraft:diamond\",\"Count\":5b,\"Slot\":0b}],\"display\":{\"Name\":\"§a装满的盒子\"}}}\n"
    "{Name:\"minecraft:blast_furnace\",Count:1b,Damage:0s}\n";

static void load_sample(void) {
    g_mode = 0;
    g_bigTrunc = 0;
    apply_mode_ui();
    wchar_t *w = u2w(SAMPLE);
    SendMessageW(hText, WM_SETTEXT, 0, (LPARAM)w);
    free(w);
    SetWindowTextW(hName, L"");
    KillTimer(hWnd, ID_TIMER_PARSE);
    reparse();
    apply_auto_name();
}

/* ---------------- 按钮自绘 ---------------- */
static void draw_button(const DRAWITEMSTRUCT *di) {
    int id = (int)di->CtlID;
    int st = btn_style(id);
    RECT r = di->rcItem;
    int pressed = (di->itemState & ODS_SELECTED) ? 1 : 0;
    COLORREF bg, bd, fg;
    if (st == 1) {
        bg = pressed ? C_ACCENT2 : C_ACCENT;
        bd = C_ACCENT2;
        fg = RGB(255, 255, 255);
    } else if (st == 2) {
        int on = (id == ID_MODE_TEXT && g_mode == 0) || (id == ID_MODE_STRUCT && g_mode == 1);
        bg = on ? C_ACCENT : (pressed ? C_PANEL : C_PANEL2);
        bd = on ? C_ACCENT : C_LINE;
        fg = on ? RGB(255, 255, 255) : C_DIM;
        if (on) fg = RGB(255, 255, 255);
    } else {
        bg = pressed ? C_PANEL : C_PANEL2;
        bd = C_LINE;
        fg = C_TEXT;
    }
    HDC dc = di->hDC;
    round_rc(dc, r, 12, bg, bd);
    wchar_t txt[128];
    GetWindowTextW(di->hwndItem, txt, 127);
    HGDIOBJ of = SelectObject(dc, fBody);
    SetTextColor(dc, fg);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, txt, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, of);
}


/* ---------------- 自绘按钮（自定义类，避免系统擦白/方角） ---------------- */
typedef struct { int id, style; COLORREF bg; int hover, press; } Btn;

static void btn_data(HWND h, Btn **out) { *out = (Btn *)GetWindowLongPtrW(h, GWLP_USERDATA); }

static LRESULT CALLBACK BtnProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    Btn *b;
    btn_data(h, &b);
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        if (rc.right <= 0 || rc.bottom <= 0) { EndPaint(h, &ps); return 0; }
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ ob = SelectObject(mem, bmp);
        int id = b ? b->id : 0, st = b ? b->style : 0;
        int pressed = b ? b->press : 0, hover = b ? b->hover : 0;
        int en = IsWindowEnabled(h);
        COLORREF base = b ? b->bg : C_PANEL;
        fill_rc(mem, rc, base);
        COLORREF bg, bd, fg;
        int on = (id == ID_MODE_TEXT && g_mode == 0) || (id == ID_MODE_STRUCT && g_mode == 1);
        if (st == 2) {
            bg = on ? C_ACCENT : (pressed ? base : (hover ? RGB(38, 45, 59) : base));
            bd = on ? C_ACCENT : (hover ? RGB(68, 78, 98) : C_LINE);
            fg = on ? RGB(255, 255, 255) : (hover ? C_TEXT : C_DIM);
        } else if (st == 1) {
            bg = pressed ? C_ACCENT2 : (hover ? RGB(92, 166, 246) : C_ACCENT);
            bd = bg;
            fg = RGB(255, 255, 255);
        } else {
            bg = pressed ? C_PANEL : (hover ? RGB(38, 45, 59) : C_PANEL2);
            bd = hover ? RGB(66, 76, 96) : C_LINE;
            fg = C_TEXT;
        }
        if (!en) { fg = RGB(110, 118, 134); bg = base; bd = C_LINE; }
        RECT rr = rc;
        rr.right -= 1; rr.bottom -= 1;
        aa_round_rect(mem, rr, (rc.bottom - 1) / 2, bg, bd, base);   /* 胶囊形，和安卓设置里的开关同一套圆角 */
        wchar_t txt[128];
        GetWindowTextW(h, txt, 128);
        HGDIOBJ of = SelectObject(mem, fBody);
        SetTextColor(mem, fg);
        SetBkMode(mem, TRANSPARENT);
        DrawTextW(mem, txt, -1, &rr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(mem, of);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE:
        if (b && !b->hover) {
            b->hover = 1;
            TRACKMOUSEEVENT t;
            t.cbSize = sizeof(t); t.dwFlags = TME_LEAVE; t.hwndTrack = h; t.dwHoverTime = 0;
            TrackMouseEvent(&t);
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    case WM_MOUSELEAVE:
        if (b) { b->hover = 0; b->press = 0; InvalidateRect(h, NULL, FALSE); }
        return 0;
    case WM_LBUTTONDOWN:
        if (b && IsWindowEnabled(h)) { b->press = 1; SetCapture(h); InvalidateRect(h, NULL, FALSE); }
        return 0;
    case WM_LBUTTONUP: {
        int was = b ? b->press : 0;
        if (b) { b->press = 0; if (GetCapture() == h) ReleaseCapture(); InvalidateRect(h, NULL, FALSE); }
        POINT p;
        p.x = GET_X_LPARAM(lp); p.y = GET_Y_LPARAM(lp);
        RECT rc;
        GetClientRect(h, &rc);
        if (was && PtInRect(&rc, p)) SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(b->id, 0), (LPARAM)h);
        return 0;
    }
    case WM_SETCURSOR:
        SetCursor(LoadCursor(NULL, IDC_HAND));
        return TRUE;
    case WM_ENABLE:
        if (b) { b->hover = 0; b->press = 0; InvalidateRect(h, NULL, FALSE); }
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static HWND make_btn(HWND parent, const wchar_t *txt, int id, int style, COLORREF bg) {
    HWND h = CreateWindowExW(0, L"McBtn", txt, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0,
                             parent, (HMENU)(INT_PTR)id, NULL, NULL);
    Btn *b = (Btn *)calloc(1, sizeof(Btn));
    b->id = id; b->style = style; b->bg = bg;
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)b);
    return h;
}

static void btn_refresh(void) {
    HWND all[11] = {hModeText, hModeStruct, hOpen, hPaste, hSample, hClear, hGen, hBatch, hAbout, hSet, hAuto};
    for (int i = 0; i < 9; i++) if (all[i]) InvalidateRect(all[i], NULL, FALSE);
}


/* ---------------- 关于 ---------------- */
static INT_PTR CALLBACK AboutProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_INITDIALOG: {
        HICON ic = (HICON)LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
        if (ic) SendMessageW(dlg, WM_SETICON, ICON_SMALL, (LPARAM)ic);
        style_link(dlg, 2101);
        hook_link(dlg, 2101);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC:
        if ((HWND)lp == GetDlgItem(dlg, 2101)) {
            SetTextColor((HDC)wp, RGB(0x1A, 0x5F, 0xB4));
            SetBkMode((HDC)wp, TRANSPARENT);
            return (INT_PTR)GetSysColorBrush(COLOR_BTNFACE);
        }
        break;
    case WM_CLOSE:
        EndDialog(dlg, 0);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == 2101 && HIWORD(wp) == STN_CLICKED) {
            ShellExecuteW(dlg, L"open", GITEE_URL, NULL, NULL, SW_SHOWNORMAL);
            return TRUE;
        }
        if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) { EndDialog(dlg, 0); return TRUE; }
        return FALSE;
    }
    return FALSE;
}

/* ---------------- 窗口过程 ---------------- */
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        hWnd = hwnd;
        load_settings();
        g_enc_fix = gbk_fix;
        fTitle = CreateFontW(-19, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        fBody = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        fSmall = CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        fMono = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
        fHead = fBody;

        brBg = CreateSolidBrush(C_BG);
        brPanel = CreateSolidBrush(C_PANEL);
        brPanel2 = CreateSolidBrush(C_PANEL2);
        brDeep = CreateSolidBrush(C_DEEP);
        brAccent = CreateSolidBrush(C_ACCENT);

        hModeText = hModeText = make_btn(hwnd, L"文本 → 结构文件", ID_MODE_TEXT, 2, C_BG);
        hModeStruct = hModeStruct = make_btn(hwnd, L"结构 → NBT 文本", ID_MODE_STRUCT, 2, C_BG);
        hOpen = hOpen = make_btn(hwnd, L"打开 TXT", ID_OPEN, 0, C_PANEL);
        hPaste = hPaste = make_btn(hwnd, L"粘贴", ID_PASTE, 0, C_PANEL);
        hSample = hSample = make_btn(hwnd, L"示例", ID_SAMPLE, 0, C_PANEL);
        hClear = hClear = make_btn(hwnd, L"清空", ID_CLEAR, 0, C_PANEL);
        hText = CreateWindowExW(0, L"EDIT", L"",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE |
                                ES_AUTOVSCROLL | ES_WANTRETURN | ES_NOHIDESEL,
                                0, 0, 0, 0, hwnd, (HMENU)ID_TEXT, NULL, NULL);
        hTree = CreateWindowExW(0, L"McTreeView", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL,
                                0, 0, 0, 0, hwnd, (HMENU)ID_TREE, NULL, NULL);
        hName = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                0, 0, 0, 0, hwnd, (HMENU)ID_NAME, NULL, NULL);
        hExt = CreateWindowW(L"STATIC", L".mcstructure", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                             0, 0, 0, 0, hwnd, NULL, NULL, NULL);
        hGen = hGen = make_btn(hwnd, L"生成结构文件", ID_GEN, 1, C_PANEL);
        hBatch = hBatch = make_btn(hwnd, L"批量生成（多选 TXT）", ID_BATCH, 0, C_PANEL);
        hAbout = make_btn(hwnd, L"关于", ID_ABOUT, 0, C_BG);
        hSet = make_btn(hwnd, L"设置", ID_SET, 0, C_BG);
        hStatus = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                                0, 0, 0, 0, hwnd, (HMENU)ID_STATUS, NULL, NULL);

        SendMessageW(hText, WM_SETFONT, (WPARAM)fMono, TRUE);
        SendMessageW(hName, WM_SETFONT, (WPARAM)fBody, TRUE);
        SendMessageW(hExt, WM_SETFONT, (WPARAM)fSmall, TRUE);
        SendMessageW(hStatus, WM_SETFONT, (WPARAM)fSmall, TRUE);

        if (!g_cbt) g_cbt = SetWindowsHookExW(WH_CBT, cbt_proc, NULL, GetCurrentThreadId());
        DragAcceptFiles(hwnd, TRUE);
        layout(hwnd);
        return 0;
    }
    case WM_APP + 7:
        layout(hwnd);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_SIZE:
        layout(hwnd);
        InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        if (w > 0 && h > 0) {
            if (!g_mdc) g_mdc = CreateCompatibleDC(dc);
            if (g_mbmp && (g_mw != w || g_mh != h)) {
                SelectObject(g_mdc, g_oldbmp);
                DeleteObject(g_mbmp);
                g_mbmp = NULL;
            }
            if (!g_mbmp) {
                g_mbmp = CreateCompatibleBitmap(dc, w, h);
                g_oldbmp = SelectObject(g_mdc, g_mbmp);
                g_mw = w; g_mh = h;
            }
            paint_main(g_mdc);
            BitBlt(dc, 0, 0, w, h, g_mdc, 0, 0, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND: {
        HDC dc = (HDC)wp;
        RECT rc;
        GetClientRect(hwnd, &rc);
        fill_rc(dc, rc, C_BG);
        return 1;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        mm->ptMinTrackSize.x = 1040;
        mm->ptMinTrackSize.y = 620;
        return 0;
    }
    case WM_DRAWITEM: {
        draw_button((const DRAWITEMSTRUCT *)lp);
        return TRUE;
    }
    case WM_CTLCOLOREDIT: {
        SetTextColor((HDC)wp, C_TEXT);
        SetBkColor((HDC)wp, C_DEEP);
        return (LRESULT)brDeep;
    }
    case WM_CTLCOLORSTATIC: {
        SetTextColor((HDC)wp, C_DIM);
        SetBkColor((HDC)wp, C_PANEL);
        return (LRESULT)brPanel;
    }
    case WM_TIMER:
        if (wp == ID_TIMER_PARSE) {
            KillTimer(hwnd, ID_TIMER_PARSE);
            if (!g_textRO) reparse();
        }
        return 0;
    case WM_DROPFILES: {
        wchar_t path[MAX_PATH];
        HDROP drop = (HDROP)wp;
        if (DragQueryFileW(drop, 0, path, MAX_PATH)) {
            size_t L = wcslen(path);
            if (L > 12 && _wcsicmp(path + L - 12, L".mcstructure") == 0) {
                g_mode = 1;
                apply_mode_ui();
                load_struct(path);
            } else {
                g_mode = 0;
                apply_mode_ui();
                load_path(path);
            }
        }
        DragFinish(drop);
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_OPEN:
            if (g_mode == 1) open_struct(); else open_txt();
            return 0;
        case ID_PASTE: paste_clip(); return 0;
        case ID_SAMPLE: load_sample(); return 0;
        case ID_CLEAR:
            g_bigSize = 0;
            g_bigPath[0] = 0;
            if (g_mode == 1) {
                g_struct = NULL;
                g_rowsStruct = 0;
                rows_clear();
                g_struct_path[0] = 0;
                free(g_text); g_text = NULL;
                free(g_txtSaved); g_txtSaved = NULL;
                g_bigTrunc = 0;
                g_dirtyText = 0;
                SetWindowTextW(hText, L"");
                SendMessageW(hText, EM_SETREADONLY, TRUE, 0);
                g_textRO = 1;
                SetWindowTextW(hStatus, L"已清空结构");
                InvalidateRect(hTree, NULL, FALSE);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            g_mode = 0;
            g_bigTrunc = 0;
            g_rowsStruct = 0;
            free(g_text); g_text = NULL;
            free(g_txtSaved); g_txtSaved = NULL;
            apply_mode_ui();
            show_text_in_box("");
            free_entries_local();
            rows_clear();
            InvalidateRect(hTree, NULL, FALSE);
            SetWindowTextW(hStatus, L"已清空");
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case ID_ABOUT:
            DialogBoxW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(102), hwnd, AboutProc);
            return 0;
        case ID_GEN: do_generate(); return 0;
        case ID_SET:
            DialogBoxW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(103), hwnd, SettingsProc);
            return 0;
        case ID_BATCH: do_batch(); return 0;
        case ID_MODE_TEXT:
            /* 只是切模式：先把「文本模式的那份文本」放回框里，
               绝不在这里解析、也绝不在这里 free 任何解析结果。
               之前切回文本会 free(g_text) 再重解析，连点几下就会踩到已释放的内存 → 崩溃。 */
            if (g_mode == 1) {
                g_mode = 0;
                if (g_rowsStruct) {          /* 结构模式下读过结构：把原来的文本还回来 */
                    free(g_text);
                    g_text = strdup(g_txtSaved ? g_txtSaved : "");
                    g_bigTrunc = 0;
                    show_text_in_box(g_text);
                }
                apply_mode_ui();
                build_rows();                /* 树按文本条目重建（不重新解析） */
                SetWindowTextW(hStatus, L"把文本粘到左边，会自动解析成树");
                InvalidateRect(hTree, NULL, FALSE);
                InvalidateRect(hWnd, NULL, FALSE);
                return 0;
            }
            g_mode = 0;
            apply_mode_ui();
            SetWindowTextW(hStatus, L"把文本粘到左边，会自动解析成树");
            InvalidateRect(hWnd, NULL, FALSE);
            return 0;
        case ID_MODE_STRUCT:
            /* 进结构模式同样只换界面和树，文本框保持原样（不会再被写一遍，
               所以不会出现切几下文本变乱码/变空的问题） */
            if (g_mode == 0) {
                if (g_dirtyText && !g_textRO && !g_bigTrunc) {   /* 最后 600ms 内打的字别丢 */
                    KillTimer(hWnd, ID_TIMER_PARSE);
                    reparse();
                }
                g_mode = 1;
                apply_mode_ui();
                build_rows();
                SetWindowTextW(hStatus, g_struct
                               ? L"结构模式：中间是结构树，可点「导出 NBT 文本」"
                               : L"结构模式：点「打开结构文件」，或把 .mcstructure 拖进来");
                InvalidateRect(hTree, NULL, FALSE);
                InvalidateRect(hWnd, NULL, FALSE);
                return 0;
            }
            return 0;
        case ID_PARSE:
            reparse();
            return 0;
        case ID_TEXT:
            if (HIWORD(wp) == EN_CHANGE) {
                if (g_restoring) return 0;
                g_dirtyText = 1;
                if (!g_textRO && !g_bigTrunc) SetTimer(hwnd, ID_TIMER_PARSE, 600, NULL);
            }
            return 0;
        }
        return 0;
    case WM_DESTROY:
        if (g_mdc) {
            if (g_mbmp) SelectObject(g_mdc, g_oldbmp);
            if (g_mbmp) DeleteObject(g_mbmp);
            DeleteDC(g_mdc);
            g_mdc = NULL; g_mbmp = NULL;
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* 树控件里点值 -> 改值 */
static void tree_click(int mx, int my) {
    int y = my + g_scroll - 6;
    int idx = y / ROWH;
    if (idx < 0 || idx >= g_nrows) return;
    Row *r = &g_rows[idx];
    int x0 = 10 + r->depth * 16;
    if (r->hasKids && mx >= x0 - 4 && mx <= x0 + 16) {
        open_set(r->path, !r->open);
        closed_set(r->path, r->open);
        build_rows();
        InvalidateRect(hTree, NULL, FALSE);
        return;
    }
    if (r->isValue && mx >= r->vx - 10) do_edit_row(r);
}

static LRESULT CALLBACK TreeSub(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_LBUTTONDOWN) {
        SetFocus(h);
        tree_click(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    }
    if (m == WM_LBUTTONDBLCLK) {
        tree_click(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    }
    if (m == WM_SETCURSOR) {
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(h, &p);
        int y = p.y + g_scroll - 6;
        int idx = y / ROWH;
        int hand = 0;
        if (idx >= 0 && idx < g_nrows) {
            Row *r = &g_rows[idx];
            if (r->isValue && p.x >= r->vx - 10) hand = 1;
        }
        SetCursor(LoadCursor(NULL, hand ? IDC_HAND : IDC_ARROW));
        return TRUE;
    }
    return TreeProc(h, m, wp, lp);
}

/* ---------------- 入口 ---------------- */
static int cli_generate(const wchar_t *in, const wchar_t *out) {
    char *text = read_file_utf8(in);
    if (!text) return 2;
    GenResult r;
    Buf pack = {0};
    if (generate_from_text(text, 1, 8, 1, 0, "box", &r, &pack) != 0) { free(text); return 3; }
    int ok = write_file(out, r.data, r.len);
    free(text);
    return ok ? 0 : 4;
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE prev, LPSTR cmd, int show) {
    (void)prev; (void)cmd;
    SetProcessDPIAware();
    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"ZhcaiBoxTool";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.hbrBackground = brBg ? brBg : (HBRUSH)(COLOR_WINDOW + 1);
    wc.hIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
    if (!wc.hIcon) wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.hIconSm = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
    if (!wc.hIconSm) wc.hIconSm = LoadIcon(NULL, IDI_APPLICATION);
    RegisterClassExW(&wc);

    WNDCLASSEXW bc;
    ZeroMemory(&bc, sizeof(bc));
    bc.cbSize = sizeof(bc);
    bc.lpfnWndProc = BtnProc;
    bc.hInstance = hInst;
    bc.lpszClassName = L"McBtn";
    bc.hCursor = LoadCursor(NULL, IDC_HAND);
    bc.style = CS_DBLCLKS;
    RegisterClassExW(&bc);

    WNDCLASSEXW tc;
    ZeroMemory(&tc, sizeof(tc));
    tc.cbSize = sizeof(tc);
    tc.lpfnWndProc = TreeSub;
    tc.hInstance = hInst;
    tc.lpszClassName = L"McTreeView";
    tc.hCursor = LoadCursor(NULL, IDC_ARROW);
    tc.hbrBackground = brPanel;
    tc.style = CS_DBLCLKS;
    RegisterClassExW(&tc);

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argc >= 4 && wcscmp(argv[1], L"--snbt") == 0) {
        size_t len = 0;
        unsigned char *buf = read_file_bin(argv[2], &len);
        if (!buf) { LocalFree(argv); return 2; }
        Tag *t = read_structure_file(buf, len, NULL);
        free(buf);
        if (!t) { LocalFree(argv); return 3; }
        Buf out = {0};
        nbt_to_snbt(t, &out);
        int okw = write_file(argv[3], out.p, out.n);
        free(out.p);
        LocalFree(argv);
        return okw ? 0 : 4;
    }
    if (argc >= 5 && wcscmp(argv[1], L"--split") == 0) {
        /* 命令行分卷：--split 输入.txt 输出目录 每卷条数 */
        FILE *sf = _wfopen(argv[2], L"rb");
        if (!sf) { LocalFree(argv); return 2; }
        _fseeki64(sf, 0, SEEK_END);
        long long ssz = _ftelli64(sf);
        _fseeki64(sf, 0, SEEK_SET);
        VolCtx vc; char verr[256] = {0};
        long vchunk = _wtoi(argv[4]);
        if (vchunk < 1) vchunk = 100000;
        if (vol_open(&vc, sf, ssz, vchunk, verr, sizeof(verr)) != 0) {
            printf("scan failed: %s\n", verr);
            fclose(sf); LocalFree(argv); return 3;
        }
        printf("count=%lld volumes=%d\n", vc.count, vc.nvol);
        CreateDirectoryW(argv[3], NULL);
        int vok = 0;
        for (int i = 0; i < vc.nvol; i++) {
            GenResult vr; Buf vo = {0};
            if (vol_gen(&vc, i, &vr, &vo) == 0) {
                wchar_t vp[MAX_PATH];
                swprintf(vp, MAX_PATH, L"%ls\\vol%02d.mcstructure", argv[3], i + 1);
                if (write_file(vp, vo.p, vo.n)) vok++;
                printf("vol%02d %zu bytes\n", i + 1, vo.n);
                free(vo.p);
            } else {
                printf("vol%02d failed: %s\n", i + 1, vr.err);
            }
        }
        printf("done %d/%d\n", vok, vc.nvol);
        fclose(sf);
        vol_free(&vc);
        LocalFree(argv);
        return vok == vc.nvol ? 0 : 4;
    }
    if (argc >= 4 && wcscmp(argv[1], L"--merge") == 0) {
        /* 命令行合并：--merge 输入.txt 输出.mcstructure [每卷条数] */
        FILE *mf = _wfopen(argv[2], L"rb");
        if (!mf) { LocalFree(argv); return 2; }
        _fseeki64(mf, 0, SEEK_END);
        long long msz = _ftelli64(mf);
        _fseeki64(mf, 0, SEEK_SET);
        VolCtx vc; char verr[256] = {0};
        long mchunk = argc >= 5 ? _wtoi(argv[4]) : 50000;
        if (mchunk < 1) mchunk = 50000;
        if (vol_open(&vc, mf, msz, mchunk, verr, sizeof(verr)) != 0) {
            printf("scan failed: %s\n", verr);
            fclose(mf); LocalFree(argv); return 3;
        }
        printf("count=%lld volumes=%d\n", vc.count, vc.nvol);
        char merr[256] = {0};
        int mrc = 1;
        FILE *of = _wfopen(argv[3], L"wb");
        if (!of) snprintf(merr, sizeof(merr), "写不了输出文件");
        else {
            mrc = vol_merge(&vc, of, merr, sizeof(merr), NULL, NULL);
            fclose(of);
            if (mrc != 0) _wremove(argv[3]);
        }
        if (mrc == 0) printf("merged ok\n");
        else printf("merge failed: %s\n", merr);
        fclose(mf);
        vol_free(&vc);
        LocalFree(argv);
        return mrc == 0 ? 0 : 4;
    }
    if (argc >= 4 && wcscmp(argv[1], L"--gen") == 0) {
        int rc = cli_generate(argv[2], argv[3]);
        LocalFree(argv);
        return rc;
    }

    HWND hwnd = CreateWindowExW(0, L"ZhcaiBoxTool", L"NBT文本互转结构文件",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, 1180, 760,
                                NULL, NULL, hInst, NULL);
    if (!hwnd) return 1;
    {
        HICON big = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
        HICON sml = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
        if (big) SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)big);
        if (sml) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)sml);
    }
    {   /* 主窗口居中：以工作区（去掉任务栏）为基准算位置 */
        RECT wa, wr;
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0) && GetWindowRect(hwnd, &wr)) {
            int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
            int aw = wa.right - wa.left, ah = wa.bottom - wa.top;
            if (ww > aw - 40) ww = aw - 40;      /* 小屏幕（1366×768）别超出工作区 */
            if (wh > ah - 40) wh = ah - 40;
            if (ww < 900) ww = aw - 40 > 900 ? 900 : aw;
            if (wh < 620) wh = ah - 40 > 620 ? 620 : ah;
            int x = wa.left + (aw - ww) / 2;
            int y = wa.top + (ah - wh) / 2;
            if (x < wa.left) x = wa.left;
            if (y < wa.top) y = wa.top;
            SetWindowPos(hwnd, NULL, x, y, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    /* 树根默认全展开：先塞一个空标记，让 build_rows 展开一层 */
    open_set("__all__", 0);

    if (argc >= 2 && argv[1][0] && argv[1][0] != L'-') {
        size_t L = wcslen(argv[1]);
        if (L > 12 && _wcsicmp(argv[1] + L - 12, L".mcstructure") == 0) load_struct(argv[1]);
        else load_path(argv[1]);
    }
    LocalFree(argv);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
