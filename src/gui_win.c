/* gui_win.c —— Windows 单文件 GUI（Win32 自绘，无第三方依赖）
 * 只有宽屏三栏工作台一套布局：左文本 / 中 NBT 树（点值可改）/ 右生成
 */
#include <windows.h>
#include <commdlg.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>
#include <uxtheme.h>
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
#define ID_PACK        1025
#define ID_PACK_BATCH  1026
#define ID_ABOUT       1020
#define ID_AUTO        1021
#define ID_SET         1022
#define ID_CHK_AUTO    2001
#define ID_TIMER_PARSE 1
#define ID_TIMER_FADE  2
#define ID_TIMER_TBAR  3
#define ID_TIMER_MENU  5   /* 弹出菜单的淡入 */
#define ID_TBAR        1030
#define EBAR_W         14     /* 左侧文本框自绘滚动条的宽（和树的观感对齐） */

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
#define C_SELROW  RGB(28, 44, 68)     /* 选中的那一行（比 hover 更沉、更蓝） */

static HWND hWnd, hTree, hText, hName, hGen, hBatch, hExt, hStatus;
static HWND hOpen, hPaste, hSample, hClear, hModeText, hModeStruct, hAbout, hSet;
static HWND hPack = NULL, hPackBatch = NULL;
static HFONT fTitle, fBody, fSmall, fMono, fHead;
/* Beta：自绘弹层（不依赖系统对话框 / MessageBox） */
static int ui_msg(HWND owner, const wchar_t *text, const wchar_t *title, UINT flags);
static int ui_value(HWND owner, const wchar_t *hint, const char *cur, char *out, size_t cap);
static int ui_add(HWND owner, int isList, char *key, size_t kcap, char *val, size_t vcap);
static void ui_settings(HWND owner);
static void bs_fit(void);
static void ui_logf(const char *fmt, ...);
static int bs_menu(HWND owner, const wchar_t **items, int n, int cur, int x, int y, int rx);
static void *g_menuWin = NULL;
static void ui_about(HWND owner);
void apply_auto_name(void);
static char *struct_info_utf8(const wchar_t *path, const Tag *t);
static void set_name_from_path(const wchar_t *path);

static HBRUSH brBg, brPanel, brPanel2, brDeep, brAccent;
#define BTN_H 30                       /* 按钮高度：比原来 34 小一点，看着不那么笨 */
static int g_mode = 0;                 /* 0 文本→结构，1 结构→文本 */
static int g_modeEdit = 0;             /* 文本模式下的 NBT 编辑器：保存 txt / 生成结构 */
static int g_modePack = 0;             /* 文本 → .mcpack 模组 */
static char *g_text = NULL;
static int g_textChars = 0;   /* 全文 UTF-8 字符数（角标用） */
static int utf8_chars(const char *s) {
    int cc = 0;
    if (s) for (const unsigned char *p = (const unsigned char *)s; *p; p++)
        if ((*p & 0xC0) != 0x80) cc++;
    return cc;
}
static char *g_txtSaved = NULL;         /* 结构模式读入文件前的那份文本，切回文本模式时原样还原 */
static wchar_t g_txtNameSaved[300] = {0};   /* 同上：切结构模式前名字框里的文件名，切回来还它 */
static wchar_t g_fileBase[300] = {0};   /* 当前文件的原名（不含扩展名），关掉自动识别时还原用 */
static int g_rowsStruct = 0;             /* 中间这棵树现在展示的是不是结构文件 */
static int g_textIsStruct = 0;           /* 正文 g_text 是结构导出的 SNBT，不是用户自己的文本 */
static int g_restoring = 0;            /* 还原文本时抑制 EN_CHANGE 重解析 */
static Entries g_es;
static int g_has_es = 0;
static int g_textKind = 0;   /* 0 空 / 1 国际文本 / 2 网易文本 */
void core_set_netease(int v);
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
            double covOut = (0.75 - d) / 1.5; if (covOut < 0) covOut = 0; if (covOut > 1) covOut = 1;
            double covIn = (0.75 - (d + bw)) / 1.5; if (covIn < 0) covIn = 0; if (covIn > 1) covIn = 1;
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
/* 展开小三角：用字体自带的 ▾ / ▸（本身就是抗锯齿的），画不丢也圆润；
   万一系统字体缺这个字形，才退回硬边三角形 */
static void tri_legacy(HDC dc, int x, int y, int open, COLORREF c) {
    POINT p[3];
    if (open) { p[0].x = x; p[1].x = x + 9; p[2].x = x + 4; p[0].y = y + 1; p[1].y = y + 1; p[2].y = y + 6; }
    else { p[0].x = x + 1; p[1].x = x + 1; p[2].x = x + 6; p[0].y = y; p[1].y = y + 9; p[2].y = y + 4; }
    HBRUSH b = CreateSolidBrush(c); HPEN pn = CreatePen(PS_SOLID, 1, c);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, pn);
    Polygon(dc, p, 3);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(b); DeleteObject(pn);
}
static void tri(HDC dc, int x, int y, int open, COLORREF c) {
    static int hasDown = -1, hasRight = -1;
    if (hasDown < 0) {
        HGDIOBJ of = SelectObject(dc, fSmall);
        WORD gi[1];
        wchar_t ch[1];
        ch[0] = 0x25BE;
        if (GetGlyphIndicesW(dc, ch, 1, gi, GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR && gi[0] != 0xFFFF) hasDown = 1; else hasDown = 0;
        ch[0] = 0x25B8;
        if (GetGlyphIndicesW(dc, ch, 1, gi, GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR && gi[0] != 0xFFFF) hasRight = 1; else hasRight = 0;
        SelectObject(dc, of);
    }
    if (!(open ? hasDown : hasRight)) { tri_legacy(dc, x, y, open, c); return; }
    wchar_t t[2];
    t[0] = open ? 0x25BE : 0x25B8;
    t[1] = 0;
    HGDIOBJ of = SelectObject(dc, fSmall);
    COLORREF oc = SetTextColor(dc, c);
    int ob = SetBkMode(dc, TRANSPARENT);
    RECT r = {x - 2, y - 4, x + 14, y + 14};
    DrawTextW(dc, t, 1, &r, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOCLIP);
    SetBkMode(dc, ob);
    SetTextColor(dc, oc);
    SelectObject(dc, of);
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
    Tag *pt;             /* 父容器（删项/定位用） */
    int seg;             /* 在父容器里的下标；条目行 = 条目序号 */
    int vx, vw;          /* 值的绘制起点/宽度（每次绘制填） */
    int kw, tw;          /* key / 类型 的文字宽度（build_rows 后算一次，别每帧重测） */
} Row;

static Row *g_rows = NULL;
static int g_nrows = 0, g_caprows = 0;
static int g_scroll = 0;
static int g_hscroll = 0;      /* 树里左右拖动的位置 */
static int g_hmax = 0;         /* 树内容最大宽度（只增不减，同一份内容里不会自己缩回去） */
#define SBAR_W   14            /* 右侧竖滚动条轨道宽 */
#define SBAR_H   14            /* 底部横滚动条轨道高 */
#define SBAR_MINV 44           /* 竖滑块最短 */
#define SBAR_MINH 64           /* 横滑块最短 */
static HDC g_tdc = NULL;       /* 树的常驻双缓冲，别每帧新建位图 */
static HBITMAP g_tbmp = NULL;
static HGDIOBJ g_told = NULL;
static int g_tw = 0, g_th = 0;
static int g_sbDrag = 0;       /* 正在拖 1=竖 2=横 */
static int g_sbGrab = 0;       /* 按下点相对滑块起点的偏移 */
static int g_sbHover = 0;      /* 鼠标压在哪个滑块上 1=竖 2=横 */
static int g_hdrag = 0;
static int g_sbTv = -1, g_sbTh = -1;   /* 拖动中的滑块像素位置：拖动时只动它，不重建行 */
static int g_fadeA = 0;
static DWORD g_fadeT0 = 0;      /* 启动淡入的起点时刻，用来算缓动曲线 */
static HWND hTbar = NULL;          /* 文本框右侧的自绘滚动条 */
static WNDPROC g_textOldProc = NULL;
static int g_tbDrag = 0, g_tbGrab = 0, g_tbHover = 0;
static int g_lineH = 18;
static void sbar_refresh(void);      /* 启动淡入的当前不透明度 0..255 */        /* 正在拖横向滚动条：这期间别用旧位置覆盖滑块 */
static int g_hover = -1;
static int g_menuA = 255;     /* 弹出菜单淡入进度 */
static int g_selRow = -1;    /* 选中行（绝对行号，跨分段重建也指得准） */
static int g_nopen = 0;   /* 展开记录条数（只用来判断是否退化成全量建行） */

static void do_edit_row(Row *r);
static void do_add_row(Row *r);
static void do_del_row(Row *r);
static void do_rename_row(Row *r);
static void do_retype_row(Row *r);
static void do_copy_row(Row *r);
static void do_paste_row(Row *r);
static void do_move_row(Row *r, int delta);
static Tag *g_clip = NULL;      /* NBT 编辑器剪贴板（深拷贝，粘贴时再克隆一份） */

static void apply_mode_ui(void);
static void do_undo(void);
static void do_redo(void);
static void do_clear_list(Row *r);
static void show_text_in_box(const char *utf8);
static void w_clean_name(wchar_t *s);
static void layout(HWND hwnd);
static void layout_mode_buttons(void);
static int g_nclosed = 0;

/* 展开 / 折叠状态：用哈希集合存。
   原来是一条一条线性 strcmp，1 万项全展开时每次重建要几千万次比较，
   点一下删除或展开都要卡上好几秒，看着就像“删了没反应”。 */
typedef struct { char **slot; int cap, n; } StrSet;
static StrSet g_setOpen, g_setClosed;

static unsigned set_hash(const char *s) {
    unsigned h = 2166136261u;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; }
    return h;
}
static void set_rehash(StrSet *st, int ncap) {
    char **ns = (char **)calloc((size_t)ncap, sizeof(char *));
    if (!ns) return;
    for (int i = 0; i < st->cap; i++) {
        char *k = st->slot ? st->slot[i] : NULL;
        if (!k || k == (char *)-1) continue;
        unsigned j = set_hash(k) & (unsigned)(ncap - 1);
        while (ns[j]) j = (j + 1) & (unsigned)(ncap - 1);
        ns[j] = k;
    }
    free(st->slot);
    st->slot = ns;
    st->cap = ncap;
}
static char *set_find(StrSet *st, const char *p) {
    if (!st->cap) return NULL;
    unsigned i = set_hash(p) & (unsigned)(st->cap - 1);
    for (int guard = 0; guard <= st->cap; guard++) {
        char *k = st->slot[i];
        if (!k) return NULL;
        if (k != (char *)-1 && strcmp(k, p) == 0) return k;
        i = (i + 1) & (unsigned)(st->cap - 1);
    }
    return NULL;
}
static void set_add(StrSet *st, const char *p) {
    if (!st->cap || (st->n + 1) * 4 >= st->cap * 3) set_rehash(st, st->cap ? st->cap * 2 : 512);
    if (!st->cap) return;
    unsigned i = set_hash(p) & (unsigned)(st->cap - 1);
    while (st->slot[i] && st->slot[i] != (char *)-1) i = (i + 1) & (unsigned)(st->cap - 1);
    if (!st->slot[i]) st->slot[i] = strdup(p);
    else { st->slot[i] = strdup(p); }        /* 复用墓碑 */
    st->n++;
}
static void set_del(StrSet *st, const char *p) {
    if (!st->cap) return;
    unsigned i = set_hash(p) & (unsigned)(st->cap - 1);
    for (int guard = 0; guard <= st->cap; guard++) {
        char *k = st->slot[i];
        if (!k) return;
        if (k != (char *)-1 && strcmp(k, p) == 0) {
            free(k);
            st->slot[i] = (char *)-1;
            st->n--;
            return;
        }
        i = (i + 1) & (unsigned)(st->cap - 1);
    }
}
static void set_clear(StrSet *st) {
    if (!st->slot) { st->cap = 0; st->n = 0; return; }
    for (int i = 0; i < st->cap; i++) {
        char *k = st->slot[i];
        if (k && k != (char *)-1) free(k);
    }
    free(st->slot);
    st->slot = NULL; st->cap = 0; st->n = 0;
}
static int open_find(const char *p) { return set_find(&g_setOpen, p) != NULL; }
static int closed_find(const char *p) { return set_find(&g_setClosed, p) != NULL; }
static void closed_set(const char *p, int on) {
    int had = closed_find(p);
    if (on) { if (!had) { set_add(&g_setClosed, p); g_nclosed++; } }
    else if (had) { set_del(&g_setClosed, p); g_nclosed--; }
}
static void open_set(const char *p, int on) {
    int had = open_find(p);
    if (on) { if (!had) { set_add(&g_setOpen, p); g_nopen++; } }
    else if (had) { set_del(&g_setOpen, p); g_nopen--; }
}

/* 默认：小文本前两层展开；条目很多时默认收起，需要哪条点哪条 */
static int g_entryShown = 500;
static int g_editedModel = 0;
static int g_expandAll = 0;            /* 设置里的「全部展开」：默认关 */
static int g_vpos = 0;                 /* 遍历时的虚拟行号 */
static int g_vtotal = 0;               /* 整棵树一共多少行（虚拟总数） */
static int g_rowBase = 0;              /* 当前实体化窗口的第一行 */
static int want_open(const char *p, int depth) {
    if (closed_find(p)) return 0;
    if (open_find(p)) return 1;
    if (g_expandAll) return 1;          /* 全展开：逻辑上都铺开，实际只实体化窗口那段 */
    if (g_mode == 0 && g_has_es && g_es.n > 50) return 0;
    return depth <= 1;
}
static void rows_clear(void) {
    g_nrows = 0;
}
static Row *row_add(void) {
    if (g_nrows == g_caprows) {
        int nc = g_caprows ? g_caprows * 2 : 256;
        Row *nr = (Row *)realloc(g_rows, sizeof(Row) * nc);
        if (!nr) return NULL;                    /* 内存不够就当窗口外的行，不崩 */
        g_rows = nr;
        g_caprows = nc;
    }
    Row *r = &g_rows[g_nrows++];
    memset(r, 0, sizeof(*r));
    r->seg = -1;
    r->kw = r->tw = r->vw = -1;      /* -1 = 还没量过，绘制到这一行时再量 */
    return r;
}
static void walk_tag(const char *parentPath, int depth, const Tag *v, int idxInList);
static int cnt_open(int kids, int depth);

/* 只实体化眼前这一段（窗口外的只计数）：滚到多远都能到，不会把整棵树截断 */
#define WIN_ROWS 16000
static int g_buildStop = 0;   /* 这一段已经铺满，后面的行走都不用走 */
static int g_fastMode = 0;    /* 没有任何手动展开/折叠时，行数可以不算路径直接数出来 */

/* 拼 "父/子"：比 snprintf 快一个数量级，路径内容与 snprintf("%s/%s") 一致 */
static void path_join(char *dst, size_t sz, const char *parent, const char *key) {
    size_t kl = key ? strlen(key) : 0;
    size_t maxk = sz > 2 ? sz - 2 : 0;
    if (kl > maxk) kl = maxk;
    size_t pl = strlen(parent);
    if (pl + 1 + kl >= sz) pl = sz - 2 - kl;
    memcpy(dst, parent, pl);
    dst[pl] = '/';
    memcpy(dst + pl + 1, key, kl);
    dst[pl + 1 + kl] = 0;
}

static Row *row_take(void) {
    int idx = g_vpos++;
    if (idx >= g_rowBase + WIN_ROWS) {
        if (g_fastMode) g_buildStop = 1;
        return NULL;
    }
    if (idx < g_rowBase) return NULL;
    return row_add();
}

static void add_tag_row(const char *parentPath, int depth, const char *key, const Tag *v, Tag *pt, int seg) {
    if (g_buildStop) return;
    int kids = (v->t == T_COMPOUND && v->nkeys > 0) || (v->t == T_LIST && v->nitems > 0);
    int inWin = (g_vpos >= g_rowBase && g_vpos < g_rowBase + WIN_ROWS);
    char path[300];
    const char *pp = parentPath;
    if (inWin || kids) {          /* 窗口外的叶子行没人看，路径都不用拼 */
        path_join(path, sizeof(path), parentPath, key);
        pp = path;
    }
    int open = kids && want_open(pp, depth);
    Row *r = row_take();
    if (r) {
        r->tag = (Tag *)v;
        r->pt = pt;
        r->seg = seg;
        r->depth = depth;
        snprintf(r->key, sizeof(r->key), "%s", key);
        snprintf(r->type, sizeof(r->type), "%s", tag_type_name(v->t));
        value_preview(v, r->val, sizeof(r->val));
        r->hasKids = kids;
        r->isValue = is_scalar(v->t);
        strncpy(r->path, pp, sizeof(r->path) - 1);
        r->path[sizeof(r->path) - 1] = 0;
        r->open = open;
    }
    if (open) walk_tag(pp, depth + 1, v, 0);
}

static void walk_tag(const char *parentPath, int depth, const Tag *v, int idxInList) {
    (void)idxInList;
    if (!v || depth > 24 || g_buildStop) return;
    if (v->t == T_COMPOUND) {
        for (int i = 0; i < v->nkeys; i++) {
            if (g_buildStop) return;
            add_tag_row(parentPath, depth, v->keys[i], v->vals[i], (Tag *)v, i);
        }
    } else if (v->t == T_LIST) {
        int lim = v->nitems < 20000 ? v->nitems : 20000;
        for (int i = 0; i < lim; i++) {
            if (g_buildStop) return;
            char k[24];
            snprintf(k, sizeof(k), "[%d]", i);
            const Tag *it = v->items[i];
            if (it && it->t == T_COMPOUND) {
                char path[300];
                int khas = it->nkeys > 0;
                int inWin = (g_vpos >= g_rowBase && g_vpos < g_rowBase + WIN_ROWS);
                int open;
                if (g_fastMode) {
                    open = cnt_open(khas, depth);
                    if (open || inWin) path_join(path, sizeof(path), parentPath, k);
                } else {
                    path_join(path, sizeof(path), parentPath, k);
                    open = khas && want_open(path, depth);
                }
                Row *r = row_take();
                if (r) {
                    r->tag = (Tag *)it;
                    r->pt = (Tag *)v;
                    r->seg = i;
                    r->depth = depth;
                    snprintf(r->key, sizeof(r->key), "%s", k);
                    snprintf(r->type, sizeof(r->type), "复合");
                    snprintf(r->val, sizeof(r->val), "%d 项", it->nkeys);
                    r->hasKids = it->nkeys > 0;
                    r->isValue = 0;
                    strncpy(r->path, path, sizeof(r->path) - 1);
                    r->path[sizeof(r->path) - 1] = 0;
                    r->open = open;
                }
                if (open) walk_tag(path, depth + 1, it, 0);
            } else {
                add_tag_row(parentPath, depth, k, it, (Tag *)v, i);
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
    g_vpos = 0;
    g_buildStop = 0;
    if (!g_fastMode) g_vtotal = 0;
    if (g_mode == 1) {
        if (!g_struct) return;
        int kids = g_struct->nkeys > 0;
        int open = kids && want_open("$root", 0);
        Row *r = row_take();
        if (r) {
            r->tag = g_struct;
            r->kind = 2;
            r->depth = 0;
            snprintf(r->key, sizeof(r->key), "结构根复合标签");
            snprintf(r->type, sizeof(r->type), "复合");
            snprintf(r->val, sizeof(r->val), "%d 项", g_struct->nkeys);
            snprintf(r->path, sizeof(r->path), "%s", "$root");
            r->hasKids = kids;
            r->open = open;
        }
        if (open) walk_tag("$root", 1, g_struct, 0);
        if (!g_fastMode) g_vtotal = g_vpos;
        return;
    }
    if (!g_has_es) return;
    for (int i = 0; i < g_es.n; i++) {
        Entry *e = &g_es.e[i];
        int kids = e->nbt && e->nbt->t == T_COMPOUND && e->nbt->nkeys > 0;
        char rp[300];
        snprintf(rp, sizeof(rp), "#%d", i);
        int open = kids && want_open(rp, 0);
        Row *r = row_take();
        if (r) {
            r->tag = e->nbt;
            r->kind = 1;
            r->seg = i;
            r->depth = 0;
            char nm[120];
            if (e->kind == K_ITEM) {
                Tag *its = e->nbt ? comp_get(e->nbt, "Items") : NULL;
                int cnt = (its && its->t == T_LIST) ? its->nitems : 0;
                snprintf(nm, sizeof(nm), "%s", e->id);   /* 实际摆出来的是箱子 */
                snprintf(r->key, sizeof(r->key), "[%d] %s", i + 1, nm);
                snprintf(r->type, sizeof(r->type), "箱子");
                snprintf(r->val, sizeof(r->val), "×%d 件", cnt);
            } else {
                snprintf(nm, sizeof(nm), "%s", e->extra[0] ? e->extra : e->id);
                snprintf(r->key, sizeof(r->key), "[%d] %s", i + 1, nm);
                snprintf(r->type, sizeof(r->type), "%s", kind_name(e->kind));
                if (e->nbt && e->nbt->t == T_COMPOUND && e->nbt->nkeys)
                    snprintf(r->val, sizeof(r->val), "{%d 项}", e->nbt->nkeys);
                else r->val[0] = 0;
            }
            snprintf(r->path, sizeof(r->path), "%s", rp);
            r->hasKids = kids;
            r->open = open;
        }
        if (open) walk_tag(rp, 1, e->nbt, 0);
        if (g_buildStop) break;
    }
    if (!g_fastMode) g_vtotal = g_vpos;
}

/* 与 want_open 同规则（此刻没有任何手动展开/折叠，返回值只跟深度和全展开开关有关） */
static int cnt_open(int kids, int depth) {
    if (!kids) return 0;
    if (g_expandAll) return 1;
    if (g_mode == 0 && g_has_es && g_es.n > 50) return 0;
    return depth <= 1;
}
static int cnt_tag(const Tag *v, int depth) {   /* depth = 父深度，与 want_open 的用法一致 */
    if (!v || depth > 24) return 0;
    int kids = (v->t == T_COMPOUND && v->nkeys > 0) || (v->t == T_LIST && v->nitems > 0);
    if (!cnt_open(kids, depth)) return 1;
    int n = 1;
    if (v->t == T_COMPOUND) {
        for (int i = 0; i < v->nkeys; i++) n += cnt_tag(v->vals[i], depth + 1);
    } else {
        int lim = v->nitems < 20000 ? v->nitems : 20000;
        for (int i = 0; i < lim; i++) n += cnt_tag(v->items[i], depth + 1);
    }
    return n;
}
static int fast_count_all(void) {
    if (g_mode == 1) {
        if (!g_struct) return 0;
        int kids = g_struct->nkeys > 0;
        return 1 + (cnt_open(kids, 0) ? cnt_tag(g_struct, 0) : 0);
    }
    if (!g_has_es) return 0;
    int n = 0;
    for (int i = 0; i < g_es.n; i++) {
        Entry *e = &g_es.e[i];
        int kids = e->nbt && e->nbt->t == T_COMPOUND && e->nbt->nkeys > 0;
        n += 1 + (cnt_open(kids, 0) ? cnt_tag(e->nbt, 0) : 0);
    }
    return n;
}

/* 一次量好每行的 key/类型宽度，画的时候直接加减，不用每帧再调 GDI 量字 */
/* 建行 + 量宽度，一起做完 */
/* 折叠之后总行数会变少，滚动位置得跟着收回来，否则视口会停在空白处 */
static void tree_clamp_scroll(void) {
    int maxs = g_vtotal * ROWH - ROWH;
    if (maxs < 0) maxs = 0;
    if (g_scroll > maxs) g_scroll = maxs;
    if (g_scroll < 0) g_scroll = 0;
}

static void rows_refresh(void) {
    /* 没有手动展开/折叠时，总行数可以直接数出来（不拼路径、不建行），
       建行只建眼前这一段——这样拖到再深的地方也只要几十毫秒 */
    g_fastMode = (g_nopen == 0 && g_nclosed == 0);
    if (g_fastMode) g_vtotal = fast_count_all();
    build_rows();
    tree_clamp_scroll();
}

/* 视口还在当前这块里就只重画；滑出去了才把这块重新铺到眼前（8000 行一段） */
static void ensure_window(HWND hTreeWnd) {
    RECT rc;
    GetClientRect(hTreeWnd, &rc);
    int viewRows = (rc.bottom - rc.top) / ROWH + 2;
    if (viewRows < 4) viewRows = 4;
    {   /* 兜底：滚动量别越界（换内容、切换模式时最容易出现） */
        int totalH = g_vtotal * ROWH + 12;
        int maxs = totalH - (rc.bottom - rc.top);
        if (maxs < 0) maxs = 0;
        if (g_scroll > maxs) g_scroll = maxs;
        if (g_scroll < 0) g_scroll = 0;
    }
    int first = (g_scroll - 6) / ROWH;
    if (first < 0) first = 0;
    /* 段内就只重画。判断两头都留余量，而且段已经顶到 0（或已经铺到末尾）那头不再反复重铺，
       否则往上滑的时候每 40 行就要重铺一次，看着就是一卡一卡 */
    int margin = 200;
    int okLo = (g_rowBase == 0) || (first >= g_rowBase + margin);
    int okHi = (g_rowBase + WIN_ROWS >= g_vtotal) || (first + viewRows + margin <= g_rowBase + WIN_ROWS);
    if (okLo && okHi) {
        InvalidateRect(hTreeWnd, NULL, FALSE);
        return;
    }
    /* 重铺时把当前视口放到这段的中间：上滑、下滑后面都还有半段余量，不会滑几行就再铺一次 */
    int head = (WIN_ROWS - viewRows) / 2;
    if (head < margin * 2) head = margin * 2;
    int base = first - head;
    if (base < 0) base = 0;
    g_rowBase = base;
    if (g_fastMode) build_rows();            /* 总数已经算过，这里只把这一段铺出来 */
    else rows_refresh();
    if (g_nrows == 0 && g_vtotal > 0) {      /* 兜底：算飞了就从头来 */
        g_rowBase = 0;
        if (g_fastMode) build_rows(); else rows_refresh();
    }
    InvalidateRect(hTreeWnd, NULL, FALSE);
}

/* ---------------- 自绘控件：树 ---------------- */
/* 框里到底有没有东西（全空白也算空） */
static int text_has_content(const char *s) {
    if (!s) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
        if (*p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') return 1;
    return 0;
}

/* 文本里连 Name / Block / Items 这类物品字段都没有，那多半不是物品文本（配置、存档设置、日志…） */
static int text_looks_itemlike(const char *t) {
    if (!t) return 0;
    return strstr(t, "Name") || strstr(t, "Block") || strstr(t, "Items") ||
           strstr(t, "newItemName") || strstr(t, "Item:");
}

static void tree_paint(HWND h, HDC dc) {
    RECT rc;
    GetClientRect(h, &rc);
    fill_rc(dc, rc, C_PANEL);
    int viewH0 = rc.bottom - rc.top - SBAR_H;
    if (viewH0 < ROWH) viewH0 = ROWH;
    int total = g_vtotal * ROWH + 12;
    if (g_scroll > total - viewH0) g_scroll = total - viewH0;
    if (g_scroll < 0) g_scroll = 0;

    if (g_nrows == 0 && g_vtotal == 0) {
        RECT t = {16, 18, rc.right - 16, rc.bottom};
        const char *msg;
        if (g_mode == 1) {
            msg = g_struct ? "结构文件里没有可显示的节点" : "还没有读入结构文件";
        } else if (!text_has_content(g_text)) {
            msg = "左边贴入文本后，这里会列出每条里的 NBT";
        } else if (!text_looks_itemlike(g_text)) {
            msg = "这段文本里没有 Name / Block / Items 这类物品字段，看着不是物品 NBT。\n多半是 mod 的设置/配置文件，刷不出东西；换真正的物品文本再试。";
        } else if (g_es.nwarn > 0) {
            int allskip = 1;
            for (int i = 0; i < g_es.nwarn; i++)
                if (!strstr(g_es.warn[i], "已跳过")) { allskip = 0; break; }
            msg = allskip
                ? "这不是 NBT 文本：里面只有游戏指令。指令在游戏里直接敲就行。"
                : "这段 NBT 文本可能不完整或已损坏：有内容没能看懂，也没凑出完整的条目。\n检查括号/引号是否闭合、文本是否被截断。";
        } else if (g_text && (strstr(g_text, "format_version") || strstr(g_text, "block_indices"))) {
            msg = "这看着像结构 NBT 文本（带 format_version / block_indices）：请到「结构文件 → NBT 文本」里打开它。\n编辑器模式只编辑箱子/物品条目文本。";
        } else {
            msg = "这段 NBT 文本里没解析出条目：内容可能不完整、被截断或已损坏（括号/引号没闭合是常见原因）。";
        }
        draw_u8(dc, msg, t, C_DIM, fBody, DT_LEFT | DT_TOP | DT_WORDBREAK);
        g_hscroll = 0;
        g_hmax = 0;
        return;
    }

    HGDIOBJ of = SelectObject(dc, fBody);
    int maxw = 0;
    int y0 = 6;
    int firstRow = (g_scroll - y0) / ROWH;
    if (firstRow < 0) firstRow = 0;
    int lastRow = (g_scroll - y0 + rc.bottom) / ROWH + 1;
    if (firstRow < g_rowBase) firstRow = g_rowBase;
    if (lastRow > g_rowBase + g_nrows - 1) lastRow = g_rowBase + g_nrows - 1;
    for (int ai = firstRow; ai <= lastRow; ai++) {
        int i = ai - g_rowBase;
        if (i < 0 || i >= g_nrows) continue;
        Row *r = &g_rows[i];
        int y = y0 + ai * ROWH - g_scroll;
        if (y > rc.bottom || y + ROWH < 0) continue;
        RECT line = {0, y, rc.right, y + ROWH};
        if (ai == g_selRow) fill_rc(dc, line, C_SELROW);
        else if (ai == g_hover) fill_rc(dc, line, C_PANEL2);

        int x = 10 + r->depth * 16 - g_hscroll;
        if (r->hasKids) tri(dc, x, y + 8, r->open, C_DIM);
        x += 16;

        COLORREF kc = r->kind == 1 ? C_ACCENT : (r->kind == 2 ? C_GOLD : (r->kind == 3 ? C_DIM : C_KEY));
        SIZE sz;
        SelectObject(dc, fBody);
        if (r->kw < 0) { SIZE m = {0, 0}; wchar_t *wm = u2w(r->key); if (wm) { GetTextExtentPoint32W(dc, wm, (int)wcslen(wm), &m); free(wm); } r->kw = m.cx; }
        wchar_t *wk = u2w(r->key);
        SetTextColor(dc, kc);
        SetBkMode(dc, TRANSPARENT);
        TextOutW(dc, x, y + 4, wk, (int)wcslen(wk));
        free(wk);
        x += r->kw + 8;

        SelectObject(dc, fSmall);
        if (r->tw < 0) { SIZE m = {0, 0}; wchar_t *wm = u2w(r->type); if (wm) { GetTextExtentPoint32W(dc, wm, (int)wcslen(wm), &m); free(wm); } r->tw = m.cx; }
        wchar_t *wt = u2w(r->type);
        SetTextColor(dc, C_DIM);
        TextOutW(dc, x, y + 5, wt, (int)wcslen(wt));
        free(wt);
        x += r->tw + 8;

        r->vx = (int)x + g_hscroll;
        SelectObject(dc, fMono);
        if (r->vw < 0) { SIZE m = {0, 0}; wchar_t *wm = u2w(r->val); if (wm) { GetTextExtentPoint32W(dc, wm, (int)wcslen(wm), &m); free(wm); } r->vw = m.cx; }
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
        {   /* 值比可视区宽时裁到边界并补三个点，用户一眼能看出「这里还有，拖横条看」 */
            int limx = rc.right - SBAR_W - 2;
            if (x + r->vw > limx && limx - x > 24) {
                int sv = SaveDC(dc);
                IntersectClipRect(dc, x, y, limx - 14, y + ROWH);
                TextOutW(dc, x, y + 4, wv, (int)wcslen(wv));
                RestoreDC(dc, sv);
                SetTextColor(dc, C_DIM);
                TextOutW(dc, limx - 13, y + 4, L"...", 3);
            } else {
                TextOutW(dc, x, y + 4, wv, (int)wcslen(wv));
            }
        }
        free(wv);
        int roww = 10 + r->depth * 16 + 16 + r->kw + 8 + r->tw + 8 + r->vw + 28;
        if (roww > maxw) maxw = roww;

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

    if (maxw > g_hmax) g_hmax = maxw;      /* 只增不减：同一份内容里范围不自己缩回去 */
    if (g_hmax < 1) g_hmax = 1;

    /* ---- 自绘滚动条（不用系统那根白条）：竖的贴右边，横的贴底边，圆角胶囊 ---- */
    int cwid = rc.right, chgt = rc.bottom;
    int viewW = cwid - SBAR_W;
    int viewH = chgt - SBAR_H;
    if (viewW < 60) viewW = 60;
    if (viewH < ROWH) viewH = ROWH;
    if (g_hscroll > g_hmax - viewW) { g_hscroll = g_hmax - viewW; if (g_hscroll < 0) g_hscroll = 0; }

    int totalH = g_vtotal * ROWH + 12;
    int needV = (totalH > viewH);
    int needH = (g_hmax > viewW);

    if (needV) {
        RECT tr = {cwid - SBAR_W, 0, cwid, chgt - SBAR_H};
        fill_rc(dc, tr, C_PANEL);          /* 轨道区盖住溢出来的字 */
        int barH = viewH * viewH / totalH;
        if (barH < SBAR_MINV) barH = SBAR_MINV;
        if (barH > viewH) barH = viewH;
        int range = viewH - barH - 8;
        if (range < 1) range = 1;
        int maxs = totalH - viewH;
        int pos = (g_sbDrag == 1 && g_sbTv >= 0) ? g_sbTv
                : (maxs > 0 ? (int)((long long)g_scroll * range / maxs) : 0);
        if (pos < 0) pos = 0;
        if (pos > range) pos = range;
        RECT br = {cwid - SBAR_W + 2, 4 + pos, cwid - 2, 4 + pos + barH};
        COLORREF bc = (g_sbHover == 1 || g_sbDrag == 1) ? RGB(146, 164, 196) : RGB(100, 112, 136);
        aa_round_rect(dc, br, (br.right - br.left) / 2, bc, bc, C_PANEL);
    }
    if (needH) {
        RECT tr = {0, chgt - SBAR_H, cwid - (needV ? SBAR_W : 0), chgt};
        fill_rc(dc, tr, C_PANEL);
        int barW = viewW * viewW / g_hmax;
        if (barW < SBAR_MINH) barW = SBAR_MINH;
        if (barW > viewW) barW = viewW;
        int range = viewW - barW - 8;
        if (range < 1) range = 1;
        int maxs = g_hmax - viewW;
        int pos = maxs > 0 ? (int)((long long)g_hscroll * range / maxs) : 0;
        if (pos < 0) pos = 0;
        if (pos > range) pos = range;
        RECT br = {4 + pos, chgt - SBAR_H + 2, 4 + pos + barW, chgt - 2};
        COLORREF bc = (g_sbHover == 2 || g_sbDrag == 2) ? RGB(146, 164, 196) : RGB(100, 112, 136);
        aa_round_rect(dc, br, (br.bottom - br.top) / 2, bc, bc, C_PANEL);
    }
}


/* ---------------- 自绘滚动条：几何 / 命中 / 拖动 ---------------- */
static void tree_sbar_geom(HWND h, RECT *vb, RECT *hb, int *nv, int *nh) {
    RECT rc;
    GetClientRect(h, &rc);
    int cwid = rc.right, chgt = rc.bottom;
    int viewW = cwid - SBAR_W, viewH = chgt - SBAR_H;
    if (viewW < 60) viewW = 60;
    if (viewH < ROWH) viewH = ROWH;
    int totalH = g_vtotal * ROWH + 12;
    int hm = g_hmax < 1 ? 1 : g_hmax;
    *nv = totalH > viewH;
    *nh = hm > viewW;
    vb->left = vb->right = vb->top = vb->bottom = 0;
    hb->left = hb->right = hb->top = hb->bottom = 0;
    if (*nv) {
        int barH = viewH * viewH / totalH;
        if (barH < SBAR_MINV) barH = SBAR_MINV;
        if (barH > viewH) barH = viewH;
        int range = viewH - barH - 8;
        if (range < 1) range = 1;
        int maxs = totalH - viewH;
        int pos = (g_sbDrag == 1 && g_sbTv >= 0) ? g_sbTv
                : (maxs > 0 ? (int)((long long)g_scroll * range / maxs) : 0);
        if (pos < 0) pos = 0;
        if (pos > range) pos = range;
        vb->left = cwid - SBAR_W + 2;
        vb->right = cwid - 2;
        vb->top = 4 + pos;
        vb->bottom = 4 + pos + barH;
    }
    if (*nh) {
        int barW = viewW * viewW / hm;
        if (barW < SBAR_MINH) barW = SBAR_MINH;
        if (barW > viewW) barW = viewW;
        int range = viewW - barW - 8;
        if (range < 1) range = 1;
        int maxs = hm - viewW;
        int pos = (g_sbDrag == 2 && g_sbTh >= 0) ? g_sbTh
                : (maxs > 0 ? (int)((long long)g_hscroll * range / maxs) : 0);
        if (pos < 0) pos = 0;
        if (pos > range) pos = range;
        hb->left = 4 + pos;
        hb->right = 4 + pos + barW;
        hb->top = chgt - SBAR_H + 2;
        hb->bottom = chgt - 2;
    }
}

/* 0 没命中 1 竖滑块 2 横滑块 3 竖轨道 4 横轨道 */
static int tree_sbar_hit(HWND h, int mx, int my) {
    RECT rc, vb, hb;
    int nv = 0, nh = 0;
    GetClientRect(h, &rc);
    tree_sbar_geom(h, &vb, &hb, &nv, &nh);
    if (nv && mx >= rc.right - SBAR_W)
        return (my >= vb.top && my < vb.bottom) ? 1 : 3;
    if (nh && my >= rc.bottom - SBAR_H)
        return (mx >= hb.left && mx < hb.right) ? 2 : 4;
    return 0;
}

static void tree_sbar_drag(HWND h, int mx, int my) {
    RECT rc;
    GetClientRect(h, &rc);
    int viewW = rc.right - SBAR_W, viewH = rc.bottom - SBAR_H;
    if (viewW < 60) viewW = 60;
    if (viewH < ROWH) viewH = ROWH;
    /* 拖动时内容逐像素跟着滑块滚：只重绘可见的那几十行，不重建整棵树 */
    if (g_sbDrag == 1) {
        int totalH = g_vtotal * ROWH + 12;
        if (totalH <= viewH) return;
        int barH = viewH * viewH / totalH;
        if (barH < SBAR_MINV) barH = SBAR_MINV;
        if (barH > viewH) barH = viewH;
        int range = viewH - barH - 8;
        if (range < 1) range = 1;
        int pos = my - 4 - g_sbGrab;
        if (pos < 0) pos = 0;
        if (pos > range) pos = range;
        if (pos == g_sbTv) return;
        g_sbTv = pos;
        int maxs = totalH - viewH;
        int sc = range > 0 ? (int)((long long)pos * maxs / range) : 0;
        if (sc < 0) sc = 0;
        if (sc > maxs) sc = maxs;
        g_scroll = sc;
        ensure_window(h);               /* 只排一次重绘，交给消息队列合并，避免一帧画好几遍造成闪烁 */
    } else if (g_sbDrag == 2) {
        int hm = g_hmax < 1 ? 1 : g_hmax;
        if (hm <= viewW) return;
        int barW = viewW * viewW / hm;
        if (barW < SBAR_MINH) barW = SBAR_MINH;
        if (barW > viewW) barW = viewW;
        int range = viewW - barW - 8;
        if (range < 1) range = 1;
        int pos = mx - 4 - g_sbGrab;
        if (pos < 0) pos = 0;
        if (pos > range) pos = range;
        if (pos == g_sbTh) return;
        g_sbTh = pos;
        int maxs = hm - viewW;
        int sc = range > 0 ? (int)((long long)pos * maxs / range) : 0;
        if (sc < 0) sc = 0;
        if (sc > maxs) sc = maxs;
        g_hscroll = sc;
        InvalidateRect(h, NULL, FALSE);
    }
}

/* 松手收尾：拖动过程中滚动量已实时落地，这里只清标记、对齐一次 */
static void tree_sbar_commit(HWND h) {
    if (g_sbDrag == 1) {
        RECT rc;
        GetClientRect(h, &rc);
        int viewH = rc.bottom - SBAR_H;
        if (viewH < ROWH) viewH = ROWH;
        int totalH = g_vtotal * ROWH + 12;
        if (g_scroll > totalH - viewH) g_scroll = totalH - viewH;
        if (g_scroll < 0) g_scroll = 0;
        g_sbTv = -1;
        ensure_window(h);
        InvalidateRect(h, NULL, FALSE);
    } else if (g_sbDrag == 2 && g_sbTh >= 0) {
        g_sbTh = -1;
        InvalidateRect(h, NULL, FALSE);
    }
}

/* 行标题：菜单和确认框里都带上它，用户一眼就能看出要动的是哪一行 */
static void row_label(const Row *r, char *out, size_t cap) {
    if (!r->key[0]) { snprintf(out, cap, "根"); return; }
    snprintf(out, cap, "%.36s", r->key);
    if (r->hasKids && r->val[0]) {
        size_t l = strlen(out);
        snprintf(out + l, cap - l, " %s %s", r->type, r->val);
    }
}

/* 让第 line 行进视口，返回它在 g_rows 里的下标（-1 = 拿不到） */
static int row_at_line(HWND hTreeWnd, int line) {
    if (line < 0 || line >= g_vtotal) return -1;
    RECT rc;
    GetClientRect(hTreeWnd, &rc);
    int viewH = rc.bottom - rc.top - SBAR_H;
    if (viewH < ROWH) viewH = ROWH;
    int yTop = 6 + line * ROWH - g_scroll;
    if (yTop < 6) g_scroll = line * ROWH;
    else if (yTop + ROWH > viewH) g_scroll = 6 + line * ROWH - viewH + ROWH;
    if (g_scroll < 0) g_scroll = 0;
    ensure_window(hTreeWnd);
    int idx = line - g_rowBase;
    if (idx < 0 || idx >= g_nrows) return -1;
    return idx;
}

/* 行菜单：鼠标右键和键盘（Shift+F10 / 菜单键）共用。
   先把这行选中，再把行名写进菜单——像 NBTExplorer 那样，删哪一行看得见 */
static void open_row_menu(HWND h, int idx, int useCursor) {
    if (idx < 0 || idx >= g_nrows) return;
    g_selRow = g_rowBase + idx;
    InvalidateRect(h, NULL, FALSE);
    UpdateWindow(h);
    Row snap = g_rows[idx];          /* 菜单里会跑消息循环，整行拷一份防悬空 */
    Row *r = &snap;
    static wchar_t wb[10][200];
    const wchar_t *mi[10];
    int cid[10], nn = 0;
    char lab[160];
    row_label(r, lab, sizeof(lab));
    wchar_t *wl = u2w(lab);
    const wchar_t *L = wl ? wl : L"";
    int isComp = (r->tag && r->tag->t == T_COMPOUND);
    int isList = (r->tag && r->tag->t == T_LIST);
    int isField = (r->pt && r->pt->t == T_COMPOUND);      /* 复合里的字段：有名字可改 */
    int inList = (r->pt && r->pt->t == T_LIST);
    int idxIn = r->seg;
    if (g_mode == 0) {
        if (r->isValue) { swprintf(wb[nn], 200, L"改这个值（%ls）", L); mi[nn] = wb[nn]; cid[nn++] = 1; }
        if (isField) { swprintf(wb[nn], 200, L"改这个名字（%ls）", L); mi[nn] = wb[nn]; cid[nn++] = 2; }
        if (r->isValue) {
            wchar_t *wt = u2w(r->type);
            swprintf(wb[nn], 200, L"改类型（现在是 %ls）", wt ? wt : L"");
            if (wt) free(wt);
            mi[nn] = wb[nn]; cid[nn++] = 3;
        }
        if (isComp) { swprintf(wb[nn], 200, L"加一个字段（往 %ls 里）", L); mi[nn] = wb[nn]; cid[nn++] = 4; }
        else if (isList) { swprintf(wb[nn], 200, L"在末尾加一项（往 %ls 里）", L); mi[nn] = wb[nn]; cid[nn++] = 4; }
        if (r->tag && nn < 10) { wcsncpy(wb[nn], L"复制这一项（连子项）", 199); mi[nn] = wb[nn]; cid[nn++] = 5; }
        if (g_clip && (isComp || isList) && nn < 10) { wcsncpy(wb[nn], L"把复制的粘贴进来", 199); mi[nn] = wb[nn]; cid[nn++] = 6; }
        if (inList && idxIn > 0 && nn < 10) { wcsncpy(wb[nn], L"往上挪一格", 199); mi[nn] = wb[nn]; cid[nn++] = 7; }
        if (inList && r->tag && idxIn >= 0 && idxIn < r->pt->nitems - 1 && nn < 10) { wcsncpy(wb[nn], L"往下挪一格", 199); mi[nn] = wb[nn]; cid[nn++] = 8; }
        if ((r->pt || r->kind == 1) && nn < 10) {
            swprintf(wb[nn], 200, r->kind == 1 ? L"删掉这一条（%ls）" : L"删掉这一项（%ls）", L);
            mi[nn] = wb[nn]; cid[nn++] = 9;
        }
        if (isList && r->tag->nitems > 0 && nn < 10) { swprintf(wb[nn], 200, L"清空这个列表（%ls）", L); mi[nn] = wb[nn]; cid[nn++] = 10; }
    }
    free(wl);
    if (!nn) return;
    POINT sp;
    if (useCursor) GetCursorPos(&sp);
    else {
        POINT p;
        p.x = 30;
        p.y = 6 + (g_rowBase + idx) * ROWH - g_scroll + 10;
        ClientToScreen(h, &p);
        sp = p;
    }
    HWND mw = GetParent(h);
    ScreenToClient(mw, &sp);
    int pick = bs_menu(mw, mi, nn, -1, sp.x, sp.y, -1);
    if (pick >= 1 && pick <= nn) {
        switch (cid[pick - 1]) {
        case 1: do_edit_row(r); break;
        case 2: do_rename_row(r); break;
        case 3: do_retype_row(r); break;
        case 4: do_add_row(r); break;
        case 5: do_copy_row(r); break;
        case 6: do_paste_row(r); break;
        case 7: do_move_row(r, -1); break;
        case 8: do_move_row(r, 1); break;
        case 9: do_del_row(r); break;
        case 10: do_clear_list(r); break;
        default: break;
        }
    }
}

static int tree_sbar_press(HWND h, int mx, int my) {
    RECT rc, vb, hb;
    int nv = 0, nh = 0;
    int hit = tree_sbar_hit(h, mx, my);
    if (!hit) return 0;
    GetClientRect(h, &rc);
    tree_sbar_geom(h, &vb, &hb, &nv, &nh);
    if (hit == 1) {
        g_sbDrag = 1;
        g_sbGrab = my - vb.top;
        g_sbTv = vb.top - 4;
        SetCapture(h);
    } else if (hit == 2) {
        g_sbDrag = 2;
        g_sbGrab = mx - hb.left;
        g_sbTh = hb.left - 4;
        SetCapture(h);
    } else if (hit == 3) {
        int viewH = rc.bottom - SBAR_H;
        int totalH = g_vtotal * ROWH + 12;
        if (viewH < ROWH) viewH = ROWH;
        g_scroll += (my < vb.top) ? -viewH : viewH;
        if (g_scroll > totalH - viewH) g_scroll = totalH - viewH;
        if (g_scroll < 0) g_scroll = 0;
        ensure_window(h);
        InvalidateRect(h, NULL, FALSE);
    } else if (hit == 4) {
        int viewW = rc.right - SBAR_W;
        if (viewW < 60) viewW = 60;
        g_hscroll += (mx < hb.left) ? -viewW : viewW;
        if (g_hscroll > g_hmax - viewW) g_hscroll = g_hmax - viewW;
        if (g_hscroll < 0) g_hscroll = 0;
        InvalidateRect(h, NULL, FALSE);
    }
    return 1;
}

static void tree_sbar_hover(HWND h, int mx, int my) {
    int hit = tree_sbar_hit(h, mx, my);
    int hv = (hit == 1) ? 1 : (hit == 2 ? 2 : 0);
    if (hv != g_sbHover) { g_sbHover = hv; InvalidateRect(h, NULL, FALSE); }
}

static LRESULT CALLBACK TreeProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        int w = rc.right - rc.left, hh = rc.bottom - rc.top;
        if (w > 0 && hh > 0) {
            if (!g_tdc) g_tdc = CreateCompatibleDC(dc);
            if (g_tbmp && (g_tw != w || g_th != hh)) {
                SelectObject(g_tdc, g_told);
                DeleteObject(g_tbmp);
                g_tbmp = NULL;
            }
            if (!g_tbmp) {
                g_tbmp = CreateCompatibleBitmap(dc, w, hh);
                g_told = SelectObject(g_tdc, g_tbmp);
                g_tw = w; g_th = hh;
            }
            tree_paint(h, g_tdc);
            BitBlt(dc, 0, 0, w, hh, g_tdc, 0, 0, SRCCOPY);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: ensure_window(h); InvalidateRect(h, NULL, FALSE); return 0;
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(wp);
        if (GetKeyState(VK_SHIFT) < 0) {          /* Shift + 滚轮 = 左右滚 */
            RECT wr;
            GetClientRect(h, &wr);
            g_hscroll -= d / WHEEL_DELTA * 60;
            if (g_hscroll < 0) g_hscroll = 0;
            if (g_hscroll > g_hmax - (wr.right - wr.left)) g_hscroll = g_hmax - (wr.right - wr.left);
            if (g_hscroll < 0) g_hscroll = 0;
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        g_scroll -= d / WHEEL_DELTA * ROWH * 3;
        if (g_scroll < 0) g_scroll = 0;
        ensure_window(h);               /* 只实体化眼前这段，滑到哪铺到哪 */
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_HSCROLL: {
        RECT wr;
        GetClientRect(h, &wr);
        int cw = wr.right - wr.left;
        int pos = g_hscroll;
        int code = LOWORD(wp);
        if (code == SB_THUMBTRACK) g_hdrag = 1;
        else if (code == SB_ENDSCROLL) g_hdrag = 0;
        switch (code) {
            case SB_LINELEFT:  pos -= 48; break;
            case SB_LINERIGHT: pos += 48; break;
            case SB_PAGELEFT:  pos -= cw; break;
            case SB_PAGERIGHT: pos += cw; break;
            case SB_THUMBTRACK: case SB_THUMBPOSITION: {
                SCROLLINFO hi;
                ZeroMemory(&hi, sizeof(hi));
                hi.cbSize = sizeof(hi);
                hi.fMask = SIF_TRACKPOS;
                GetScrollInfo(h, SB_HORZ, &hi);
                pos = hi.nTrackPos;
                break;
            }
            default: break;
        }
        if (pos < 0) pos = 0;
        if (pos > g_hmax - cw) pos = g_hmax - cw;
        if (pos < 0) pos = 0;
        if (pos != g_hscroll) { g_hscroll = pos; InvalidateRect(h, NULL, FALSE); }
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
        ensure_window(h);
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE: {
        int y = GET_Y_LPARAM(lp) + g_scroll - 6;
        int idx = y / ROWH - g_rowBase;
        if (idx < 0 || idx >= g_nrows) idx = -1;
        if (idx != g_hover) { g_hover = idx; InvalidateRect(h, NULL, FALSE); }
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, h, 0};
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        int idx = (GET_Y_LPARAM(lp) + g_scroll - 6) / ROWH - g_rowBase;
        if (idx >= 0 && idx < g_nrows && g_mode == 0) {
            g_selRow = g_rowBase + idx;
            Row snap = g_rows[idx];
            if (snap.isValue) do_edit_row(&snap);
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        int idx = (GET_Y_LPARAM(lp) + g_scroll - 6) / ROWH - g_rowBase;
        if (idx >= 0 && idx < g_nrows) open_row_menu(h, idx, 1);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (g_hover != -1) { g_hover = -1; InvalidateRect(h, NULL, FALSE); }
        return 0;
    case WM_KEYDOWN:
        if (GetKeyState(VK_CONTROL) & 0x8000) {
            if (wp == 'Z') { do_undo(); return 0; }
            if (wp == 'Y') { do_redo(); return 0; }
        }
        if (wp == VK_HOME) { g_scroll = 0; ensure_window(h); InvalidateRect(h, NULL, FALSE); return 0; }
        if (wp == VK_END) {
            int hh = 0; RECT rc0; GetClientRect(h, &rc0); hh = rc0.bottom;
            int vrows = hh / ROWH;
            int maxs = (g_vtotal - vrows) * ROWH;
            if (maxs < 0) maxs = 0;
            g_scroll = maxs; ensure_window(h); InvalidateRect(h, NULL, FALSE); return 0;
        }
        /* ↑↓ 逐行挪选中条：一万项里定位到某一项，比拿眼睛找可靠 */
        if (wp == VK_UP || wp == VK_DOWN) {
            int line = g_selRow;
            if (line < 0 || line >= g_vtotal) line = (g_scroll + 6) / ROWH;
            line += (wp == VK_UP) ? -1 : 1;
            int idx = row_at_line(h, line);
            if (idx >= 0) { g_selRow = line; InvalidateRect(h, NULL, FALSE); }
            return 0;
        }
        /* Delete 直接删选中这一行（跟 NBTExplorer 一样） */
        if (wp == VK_DELETE) {
            int idx = (g_selRow >= 0) ? g_selRow - g_rowBase : -1;
            if (idx >= 0 && idx < g_nrows) do_del_row(&g_rows[idx]);
            return 0;
        }
        /* Shift+F10 或菜单键：给选中行弹同一个菜单 */
        if (wp == VK_APPS || (wp == VK_F10 && (GetKeyState(VK_SHIFT) & 0x8000))) {
            int idx = (g_selRow >= 0) ? g_selRow - g_rowBase : -1;
            if (idx >= 0 && idx < g_nrows) open_row_menu(h, idx, 0);
            return 0;
        }
        break;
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
    if (!ui_value(owner, L"SNBT 写法：1b / 64 / \"名字\" / [1,2] / {a:1b}，类型要和原来一致",
                  cur, out, cap)) return 0;
    return 1;
}

/* 字符串单独走一条：框里只显示引号里面的内容，用户不用管引号 */
static int ask_string(HWND owner, const char *cur, char *out, size_t cap) {
    if (!ui_value(owner, L"只改引号里的文字就行，两边的引号会自动补上，不用自己加",
                  cur, out, cap)) return 0;
    return 1;
}

/* ---------------- 改值逻辑 ---------------- */
static void do_edit_row(Row *r) {
    if (!r || !r->tag || !r->isValue) return;
    if (r->tag->t == T_STRING) {
        /* 文本类型：直接在框里改内容，引号由程序自己补，避免拆掉引号就报「不完整」 */
        const char *curS = r->tag->s ? r->tag->s : "";
        if (strlen(curS) > 8000) {
            wchar_t m[300];
            _snwprintf(m, 299, L"这个值太长（%d 字符），这么大的值在界面里改会卡，建议直接改原始文本文件。",
                       (int)strlen(curS));
            ui_msg(hWnd, m, L"改不了", MB_OK);
            return;
        }
        char outS[9024];
        if (!ask_string(hWnd, curS, outS, sizeof(outS))) return;
        /* 用户若自己带了成对的引号，帮忙脱掉一层 */
        size_t L = strlen(outS);
        if (L >= 2 && outS[0] == '"' && outS[L - 1] == '"') {
            memmove(outS, outS + 1, L - 2);
            outS[L - 2] = 0;
        }
        free(r->tag->s);
        r->tag->s = strdup(outS);
        g_editedModel = 1;
        g_hmax = 0;                 /* 值可能改短了，横向范围重算，别留一截空白 */
        rows_refresh();
        InvalidateRect(hTree, NULL, FALSE);
        { wchar_t *wp = u2w(r->path);
          swprintf(g_stat, 512, L"已改：%ls（点「生成结构文件」用的就是改后的内容）", wp);
          free(wp); }
        InvalidateRect(hWnd, NULL, FALSE);
        return;
    }
    /* 以前拿 400 字节的预览当当前值，改长字符串会把整串覆盖成截断版；这里取完整 SNBT */
    Buf full = {0};
    nbt_to_snbt(r->tag, &full);
    /* nbt_to_snbt 只往 Buf 里按长度写、不补 \0，直接当字符串用会读到后面的野内存，
       输入框里就冒出一串方块/竖线。这里拷成以 \0 结尾的一份再用 */
    char *curOwn = (char *)malloc(full.n + 1);
    if (!curOwn) { free(full.p); return; }
    if (full.n) memcpy(curOwn, full.p, full.n);
    curOwn[full.n] = 0;
    free(full.p);
    if (strlen(curOwn) > 8000) {
        wchar_t m[300];
        _snwprintf(m, 299, L"这个值太长（%d 字符），这么大的值在界面里改会卡，建议直接改原始文本文件。",
                   (int)strlen(curOwn));
        ui_msg(hWnd, m, L"改不了", MB_OK);
        free(curOwn);
        return;
    }
    char out[9024];
    /* 值里混了非 UTF-8 字节（老文本常是 GBK），先按 GBK 转一遍再显示，
       不然输入框里会冒出一串菱形问号；用户没动就点确定时仍原样写回，不破坏数据 */
    int rawBad = !is_utf8((const unsigned char *)curOwn, strlen(curOwn));
    char *showOwn = rawBad ? utf8_text(curOwn, strlen(curOwn)) : curOwn;
    if (!showOwn) showOwn = curOwn;
    int okv = ask_value(hWnd, r->path, showOwn, out, sizeof(out));
    int unchanged = (okv && showOwn != curOwn && strcmp(out, showOwn) == 0);
    if (showOwn != curOwn) free(showOwn);
    if (!okv) { free(curOwn); return; }
    if (unchanged) snprintf(out, sizeof(out), "%s", curOwn);
    free(curOwn);
    char err[200] = {0};
    Tag *nt = parse_snbt(out, err, sizeof(err));
    if (!nt) {
        wchar_t *m = u2w(err[0] ? err : "解析失败");
        ui_msg(hWnd, m, L"格式不对", MB_OK | MB_ICONWARNING);
        free(m);
        return;
    }
    if (nt->t != r->tag->t) {
        wchar_t *wt1 = u2w(tag_type_name(r->tag->t));
        wchar_t *wt2 = u2w(tag_type_name(nt->t));
        wchar_t buf[300];
        swprintf(buf, 300, L"类型要一致：原来是 %ls，你给的是 %ls", wt1, wt2);
        free(wt1); free(wt2);
        ui_msg(hWnd, buf, L"不能改", MB_OK | MB_ICONWARNING);
        return;
    }
    if (nt->t == T_STRING) {
        free(r->tag->s);
        r->tag->s = strdup(nt->s ? nt->s : "");
    } else {
        r->tag->i = nt->i;
        r->tag->d = nt->d;
    }
    g_editedModel = 1;
    rows_refresh();
    InvalidateRect(hTree, NULL, FALSE);
    { wchar_t *wp = u2w(r->path);
      swprintf(g_stat, 512, L"已改：%ls（点「生成结构文件」用的就是改后的内容）", wp);
      free(wp); }
    InvalidateRect(hWnd, NULL, FALSE);
}

/* ---------------- 加项 / 删项（NBT 编辑器） ---------------- */
#define IDD_ADD   104
#define IDC_ADDKEY 1001
#define IDC_ADDVAL 1002

static char g_addKey[200], g_addVal[1024];
static int  g_addIsList = 0;

static INT_PTR CALLBACK AddDlgProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    (void)lp;
    switch (m) {
    case WM_INITDIALOG: {
        if (g_addIsList) {
            SetDlgItemTextW(h, IDC_ADDKEY, L"（列表不用填）");
            EnableWindow(GetDlgItem(h, IDC_ADDKEY), FALSE);
            SetFocus(GetDlgItem(h, IDC_ADDVAL));
        } else {
            wchar_t *w = u2w(g_addKey);
            SetDlgItemTextW(h, IDC_ADDKEY, w);
            free(w);
            SetFocus(GetDlgItem(h, IDC_ADDKEY));
        }
        wchar_t *v = u2w(g_addVal);
        SetDlgItemTextW(h, IDC_ADDVAL, v);
        free(v);
        SendDlgItemMessageW(h, IDC_ADDVAL, EM_SETSEL, 0, -1);
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            wchar_t bk[200] = {0}, bv[1000] = {0};
            GetDlgItemTextW(h, IDC_ADDKEY, bk, 199);
            GetDlgItemTextW(h, IDC_ADDVAL, bv, 999);
            char *k = w2u(bk), *v = w2u(bv);
            snprintf(g_addKey, sizeof(g_addKey), "%s", k ? k : "");
            snprintf(g_addVal, sizeof(g_addVal), "%s", v ? v : "");
            free(k); free(v);
            EndDialog(h, 1);
            return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) { EndDialog(h, 0); return TRUE; }
        return FALSE;
    }
    return FALSE;
}

static void model_changed(const wchar_t *msg) {
    g_editedModel = 1;
    g_hmax = 0;                     /* 加/删项后内容宽度变了，重算 */
    rows_refresh();
    InvalidateRect(hTree, NULL, FALSE);
    wcsncpy(g_stat, msg, 511);
    g_stat[511] = 0;
    if (hStatus) SetWindowTextW(hStatus, g_stat);   /* 状态栏要真的刷新，不然一直显示旧的「已解析 N 个」 */
    InvalidateRect(hWnd, NULL, FALSE);
}

static void do_add_row(Row *r) {
    if (!r || !r->tag) return;
    if (r->tag->t != T_COMPOUND && r->tag->t != T_LIST) return;
    g_addIsList = (r->tag->t == T_LIST);
    g_addKey[0] = 0;
    snprintf(g_addVal, sizeof(g_addVal), "%s", "0");
    if (!ui_add(hWnd, g_addIsList, g_addKey, sizeof(g_addKey), g_addVal, sizeof(g_addVal))) return;
    char err[200] = {0};
    Tag *nt = parse_snbt(g_addVal, err, sizeof(err));
    if (!nt) {
        wchar_t *m2 = u2w(err[0] ? err : "值解析失败");
        ui_msg(hWnd, m2, L"格式不对", MB_OK | MB_ICONWARNING);
        free(m2);
        return;
    }
    if (!g_addIsList) {
        char key[200];
        snprintf(key, sizeof(key), "%s", g_addKey);
        char *kp = key;
        while (*kp == ' ' || *kp == '\t') kp++;
        size_t kl = strlen(kp);
        while (kl && (kp[kl - 1] == ' ' || kp[kl - 1] == '\t')) kp[--kl] = 0;
        if (!kl) { ui_msg(hWnd, L"名字不能是空的", L"加一项", MB_OK | MB_ICONWARNING); tag_free(nt); return; }
        if (comp_get(r->tag, kp)) {
            wchar_t *m2 = u2w(kp);
            wchar_t buf[300];
            swprintf(buf, 300, L"已经有 %s 了，点它的值直接改", m2 ? m2 : L"");
            free(m2);
            ui_msg(hWnd, buf, L"加一项", MB_OK | MB_ICONWARNING);
            tag_free(nt);
            return;
        }
        comp_set(r->tag, kp, nt);
        open_set(r->path, 1);
        closed_set(r->path, 0);
        char msg[300];
        snprintf(msg, sizeof(msg), "已加字段 %s", kp);
        wchar_t *wm = u2w(msg);
        model_changed(wm ? wm : L"已加字段");
        free(wm);
    } else {
        list_add(r->tag, nt);
        open_set(r->path, 1);
        closed_set(r->path, 0);
        model_changed(L"已加一项（列表末尾）");
    }
}

/* ---------------- 删除撤销 / 重做（Ctrl+Z / Ctrl+Y） ---------------- */
typedef struct { Tag *parent; int idx; char *key; Tag *val; int kind; } UndoRec;
static UndoRec g_undo[40]; static int g_undoN = 0;
static UndoRec g_redo[40]; static int g_redoN = 0;

static void undo_rec_free(UndoRec *u) {
    if (u->key) { free(u->key); u->key = NULL; }
    if (u->val) { tag_free(u->val); u->val = NULL; }
    u->parent = NULL; u->idx = 0;
}
static void undo_reset(void) {
    for (int i = 0; i < g_undoN; i++) undo_rec_free(&g_undo[i]);
    for (int i = 0; i < g_redoN; i++) undo_rec_free(&g_redo[i]);
    g_undoN = 0; g_redoN = 0;
}
static void redo_clear(void) {
    for (int i = 0; i < g_redoN; i++) undo_rec_free(&g_redo[i]);
    g_redoN = 0;
}
static void undo_push2(UndoRec *st, int *n, Tag *parent, int idx, const char *key, Tag *val, int kind) {
    if (*n >= 40) { undo_rec_free(&st[0]); memmove(&st[0], &st[1], sizeof(UndoRec) * 39); (*n)--; }
    st[*n].parent = parent;
    st[*n].idx = idx;
    st[*n].key = (key && key[0]) ? strdup(key) : NULL;
    st[*n].val = val;
    st[*n].kind = kind;
    (*n)++;
}
static void undo_push(UndoRec *st, int *n, Tag *parent, int idx, const char *key, Tag *val) {
    undo_push2(st, n, parent, idx, key, val, 0);
}
static Tag *list_take_at(Tag *l, int i) {
    if (!l || l->t != T_LIST || i < 0 || i >= l->nitems) return NULL;
    Tag *v = l->items[i];
    for (int j = i; j < l->nitems - 1; j++) l->items[j] = l->items[j + 1];
    l->nitems--;
    return v;
}
static void list_insert_at(Tag *l, int i, Tag *v) {
    if (!l || l->t != T_LIST || !v) return;
    if (i < 0) i = 0;
    if (i > l->nitems) i = l->nitems;
    Tag **ni = (Tag **)realloc(l->items, sizeof(Tag *) * ((size_t)l->nitems + 1));
    if (!ni) return;
    l->items = ni;
    for (int j = l->nitems; j > i; j--) l->items[j] = l->items[j - 1];
    l->items[i] = v;
    l->nitems++;
}
static Tag *comp_take_at(Tag *c, int i, char **keyOut) {
    if (!c || c->t != T_COMPOUND || i < 0 || i >= c->nkeys) return NULL;
    Tag *v = c->vals[i];
    if (keyOut) *keyOut = c->keys[i]; else free(c->keys[i]);
    for (int j = i; j < c->nkeys - 1; j++) { c->keys[j] = c->keys[j + 1]; c->vals[j] = c->vals[j + 1]; }
    c->nkeys--;
    return v;
}
static void comp_insert_at(Tag *c, int i, const char *key, Tag *v) {
    if (!c || c->t != T_COMPOUND || !v) return;
    if (i < 0) i = 0;
    if (i > c->nkeys) i = c->nkeys;
    char **nk = (char **)realloc(c->keys, sizeof(char *) * ((size_t)c->nkeys + 1));
    if (!nk) return;
    c->keys = nk;
    Tag **nv = (Tag **)realloc(c->vals, sizeof(Tag *) * ((size_t)c->nkeys + 1));
    if (!nv) return;
    c->vals = nv;
    for (int j = c->nkeys; j > i; j--) { c->keys[j] = c->keys[j - 1]; c->vals[j] = c->vals[j - 1]; }
    c->keys[i] = strdup(key ? key : "key");
    c->vals[i] = v;
    c->nkeys++;
}
static void do_undo(void) {
    if (g_mode == 1) { wcsncpy(g_stat, L"结构模式下没有可撤销的删除", 511); SetWindowTextW(hStatus, g_stat); return; }
    if (!g_undoN) { wcsncpy(g_stat, L"没有可以撤销的删除了", 511); SetWindowTextW(hStatus, g_stat); return; }
    UndoRec u = g_undo[--g_undoN];
    if (u.kind == 1) {          /* 整表还原：把清空前搬走的那些项还回去 */
        Tag *l = u.parent;
        for (int i = 0; i < l->nitems; i++) tag_free(l->items[i]);
        free(l->items);
        l->items = u.val->items; l->nitems = u.val->nitems;
        u.val->items = NULL; u.val->nitems = 0;
        tag_free(u.val);
        if (u.key) free(u.key);
        model_changed(L"已撤销清空列表（项全回来了）");
        return;
    }
    if (u.parent->t == T_LIST) list_insert_at(u.parent, u.idx, u.val);
    else comp_insert_at(u.parent, u.idx, u.key ? u.key : "key", u.val);
    undo_push(g_redo, &g_redoN, u.parent, u.idx, u.key, NULL);
    if (u.key) free(u.key);
    model_changed(L"已撤销上一步删除（它下面的子项也回来了）");
}
static void do_redo(void) {
    if (g_mode == 1) return;
    if (!g_redoN) { wcsncpy(g_stat, L"没有可以重做的删除", 511); SetWindowTextW(hStatus, g_stat); return; }
    UndoRec u = g_redo[--g_redoN];
    if (u.kind == 1) { if (u.key) free(u.key); if (u.val) tag_free(u.val); return; }
    Tag *v = NULL; char *k = NULL;
    if (u.parent->t == T_LIST) {
        int i = u.idx;
        if (i < 0) i = 0;
        if (i >= u.parent->nitems) i = u.parent->nitems - 1;
        v = list_take_at(u.parent, i);
    } else {
        int i = u.idx;
        if (i < 0) i = 0;
        if (i >= u.parent->nkeys) i = u.parent->nkeys - 1;
        v = comp_take_at(u.parent, i, &k);
    }
    if (!v) { if (u.key) free(u.key); free(k); return; }
    undo_push(g_undo, &g_undoN, u.parent, u.idx, k ? k : u.key, v);
    free(k);
    if (u.key) free(u.key);
    model_changed(L"已重做删除");
}

static void list_del_at(Tag *l, int i) {
    if (!l || l->t != T_LIST || i < 0 || i >= l->nitems) return;
    tag_free(l->items[i]);
    for (int j = i; j < l->nitems - 1; j++) l->items[j] = l->items[j + 1];
    l->nitems--;
}

static void do_del_row(Row *r) {
    if (!r || g_mode == 1) return;
    /* 先把要删的东西定死：确认框会跑消息循环，期间树可能重建，Row* 会失效 */
    int rkind = r->kind;
    Tag *rpt = r->pt;
    int rseg = r->seg;
    char rkey[160];
    snprintf(rkey, sizeof(rkey), "%s", r->key ? r->key : "");
    int rsub = 0;
    if (r->tag) {
        if (r->tag->t == T_COMPOUND) rsub = r->tag->nkeys;
        else if (r->tag->t == T_LIST) rsub = r->tag->nitems;
    }
    char rpath[300];
    snprintf(rpath, sizeof(rpath), "%s", r->path ? r->path : "");
    int rbefore = rpt ? (rpt->t == T_LIST ? rpt->nitems : rpt->nkeys) : 0;
    if (rkind == 1) {
        int i = rseg;
        if (i < 0 || i >= g_es.n) return;
        wchar_t q[400];
        wchar_t *wid = u2w(g_es.e[i].id ? g_es.e[i].id : "");
        swprintf(q, 400, L"删掉第 %d 条（%ls）？\n删了就从这一份里没了，重新贴一次文本可以恢复",
                 i + 1, wid);
        free(wid);
        if (ui_msg(hWnd, q, L"删除条目", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
        tag_free(g_es.e[i].nbt);
        tag_free(g_es.e[i].states);
        for (int j = i; j < g_es.n - 1; j++) g_es.e[j] = g_es.e[j + 1];
        g_es.n--;
        wchar_t msg[200];
        swprintf(msg, 200, L"已删掉第 %d 条", i + 1);
        model_changed(msg);
        return;
    }
    if (!rpt) return;
    wchar_t q[400];
    wchar_t *wk0 = u2w(rkey);
    if (rpt->t == T_COMPOUND) {
        if (rsub > 0) swprintf(q, 400, L"删掉字段 %ls？\n它下面还有 %d 项，会连着一起删掉", wk0, rsub);
        else swprintf(q, 400, L"删掉字段 %ls？", wk0);
    } else {
        if (rsub > 0) swprintf(q, 400, L"删掉第 %ls 项？\n这一项下面还有 %d 项（整枝），会连着一起删掉", wk0, rsub);
        else swprintf(q, 400, L"删掉第 %ls 项？", wk0);
    }
    free(wk0);
    if (ui_msg(hWnd, q, L"删除", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    int done = 0;
    redo_clear();
    if (rpt->t == T_COMPOUND) {
        for (int i = 0; i < rpt->nkeys; i++) {
            if (strcmp(rpt->keys[i], rkey) == 0) {
                char *kk = NULL;
                Tag *vv = comp_take_at(rpt, i, &kk);
                if (vv) { undo_push(g_undo, &g_undoN, rpt, i, kk, vv); done = 1; }
                free(kk);
                break;
            }
        }
    } else if (rpt->t == T_LIST) {
        if (rseg >= 0 && rseg < rpt->nitems) {
            Tag *vv = list_take_at(rpt, rseg);
            if (vv) { undo_push(g_undo, &g_undoN, rpt, rseg, NULL, vv); done = 1; }
        }
    }
    /* 列表：删完把顶到同一个下标的下一项折起来。
       一万项里每一项长得一模一样，不折的话屏幕上一个像素都不变，看着像没删 */
    if (done && rpt->t == T_LIST && rpath[0]) {
        open_set(rpath, 0);
        closed_set(rpath, 1);
    }
    int rafter = rpt ? (rpt->t == T_LIST ? rpt->nitems : rpt->nkeys) : 0;
    wchar_t msg[400];
    { wchar_t *wk1 = u2w(rkey);
      if (done) {
          if (rpt->t == T_LIST)
              swprintf(msg, 400, L"已删掉第 %ls 项（这个列表 %d → %d 项，它下面 %d 项一起没了，Ctrl+Z 可撤销）", wk1, rbefore, rafter, rsub);
          else
              swprintf(msg, 400, L"已删掉字段 %ls（这个复合现在 %d 个字段，Ctrl+Z 可撤销）", wk1, rafter);
      } else {
          swprintf(msg, 400, L"没删成：%ls 已经不在原位了，刷新后再试", wk1);
      }
      free(wk1); }
    model_changed(msg);

    /* 删完把选中条停在这一位（原 [n+1] 顶上来的那一项），并保证它在视口里。
       这个列表里一万项长得一模一样，序号又重新排、展开状态照样继承，
       不指一下的话屏幕上一个像素都不变，看着就像没删掉 */
    if (done) {
        HWND ht = GetDlgItem(hWnd, ID_TREE);
        if (ht) {
            int found = -1;
            for (int i = 0; i < g_nrows; i++)
                if (strcmp(g_rows[i].path, rpath) == 0) { found = g_rowBase + i; break; }
            if (found >= 0) {
                RECT rc;
                GetClientRect(ht, &rc);
                int viewH = rc.bottom - rc.top;
                if (viewH < ROWH) viewH = ROWH;
                int yTop = 6 + found * ROWH - g_scroll;
                if (yTop < 6) g_scroll = found * ROWH;
                else if (yTop + ROWH > viewH - SBAR_H) g_scroll = 6 + found * ROWH - (viewH - SBAR_H) + ROWH;
                if (g_scroll < 0) g_scroll = 0;
                g_selRow = found;
                ensure_window(ht);
                InvalidateRect(ht, NULL, FALSE);
            }
        }
    }
}

static void do_clear_list(Row *r) {
    if (!r || g_mode == 1) return;
    Tag *l = r->tag;
    if (!l || l->t != T_LIST) return;
    int n = l->nitems;
    if (n <= 0) { wcsncpy(g_stat, L"这个列表本来就是空的", 511); SetWindowTextW(hStatus, g_stat); return; }
    wchar_t q[300];
    swprintf(q, 300, L"把这个列表里的 %d 项全清掉？\n清错了按 Ctrl+Z 能整批还原", n);
    if (ui_msg(hWnd, q, L"清空列表", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    Tag *holder = tag_new(T_LIST);
    if (!holder) return;
    holder->items = l->items;
    holder->nitems = l->nitems;
    l->items = NULL;
    l->nitems = 0;
    redo_clear();
    undo_push2(g_undo, &g_undoN, l, 0, NULL, holder, 1);
    wchar_t msg[200];
    swprintf(msg, 200, L"已清空这个列表（%d 项，Ctrl+Z 可还原）", n);
    model_changed(msg);
}

/* ---------------- 改名 / 改类型 / 复制 / 粘贴 / 挪位 ---------------- */
static void do_rename_row(Row *r) {
    if (!r || g_mode == 1 || !r->tag) return;
    Tag *pt = r->pt;
    if (!pt || pt->t != T_COMPOUND) {
        ui_msg(hWnd, L"列表里的项是按序号排的，没有自己的名字；能改名的是复合里的字段。",
                    L"改名字", MB_OK | MB_ICONINFORMATION);
        return;
    }
    char cur[160];
    snprintf(cur, sizeof(cur), "%s", r->key);
    char out[600] = {0};
    if (!ui_value(hWnd, L"改的是这个字段的名字，下面的值一点不动；同一个复合里不能重名",
                  cur, out, sizeof(out))) return;
    char nm[200];
    snprintf(nm, sizeof(nm), "%s", out);
    char *p = nm;
    while (*p == ' ' || *p == '\t') p++;
    size_t L = strlen(p);
    while (L && (p[L - 1] == ' ' || p[L - 1] == '\t')) p[--L] = 0;
    if (p != nm) memmove(nm, p, L + 1);
    if (!nm[0]) { ui_msg(hWnd, L"名字不能是空的。", L"改名字", MB_OK | MB_ICONWARNING); return; }
    int idx = -1;
    for (int i = 0; i < pt->nkeys; i++) if (!strcmp(pt->keys[i], cur)) { idx = i; break; }
    if (idx < 0) { ui_msg(hWnd, L"这一项已经不在原位了，刷新后再试。", L"改名字", MB_OK | MB_ICONWARNING); return; }
    char err[200] = {0};
    int rc = nbt_rename_key(pt, idx, nm, err, sizeof(err));
    if (rc < 0) {
        wchar_t *m = u2w(err);
        ui_msg(hWnd, m ? m : L"改不了", L"改名字", MB_OK | MB_ICONWARNING);
        free(m);
        return;
    }
    if (rc == 0) return;
    undo_reset();
    wchar_t *wo = u2w(cur), *wn = u2w(nm);
    wchar_t msg[400];
    swprintf(msg, 400, L"字段名 %ls → %ls（值没动，生成用的就是改后的）", wo ? wo : L"", wn ? wn : L"");
    free(wo); free(wn);
    model_changed(msg);
}

static void do_retype_row(Row *r) {
    if (!r || g_mode == 1 || !r->tag) return;
    Tag *t = r->tag;
    if (t->t == T_LIST || t->t == T_COMPOUND || t->t == T_BYTE_ARRAY ||
        t->t == T_INT_ARRAY || t->t == T_LONG_ARRAY) {
        ui_msg(hWnd, L"列表、复合、数组这几类不能直接换类型。\n要换就先删掉这一项，再按新类型加一个。",
                    L"改类型", MB_OK | MB_ICONINFORMATION);
        return;
    }
    static const wchar_t *names[7] = {
        L"字节 byte（-128 ~ 127）", L"短整 short", L"整数 int", L"长整 long",
        L"单精度 float", L"双精度 double", L"字符串 string"};
    static const int types[7] = {T_BYTE, T_SHORT, T_INT, T_LONG, T_FLOAT, T_DOUBLE, T_STRING};
    int cur = 0;
    for (int i = 0; i < 7; i++) if (types[i] == t->t) cur = i;
    POINT sp;
    GetCursorPos(&sp);
    ScreenToClient(hWnd, &sp);
    int pick = bs_menu(hWnd, names, 7, cur, sp.x, sp.y, -1);
    if (pick < 1) return;
    int rc = nbt_retype_tag(t, types[pick - 1]);
    if (rc < 0) { ui_msg(hWnd, L"这个类型换不了。", L"改类型", MB_OK | MB_ICONWARNING); return; }
    if (rc == 0) return;
    undo_reset();
    wchar_t *wt = u2w(tag_type_name(t->t));
    wchar_t msg[300];
    swprintf(msg, 300, L"类型换成 %ls 了（数值按值带过来，超范围按 NBT 规则截断）", wt ? wt : L"");
    free(wt);
    model_changed(msg);
}

static void do_copy_row(Row *r) {
    if (!r || !r->tag) return;
    Tag *cp = tag_clone(r->tag);
    if (!cp) return;
    tag_free(g_clip);
    g_clip = cp;
    wchar_t *wk = u2w(r->key);
    wchar_t msg[300];
    swprintf(msg, 300, L"已复制 %ls（下面所有子项一起进剪贴板了）", wk ? wk : L"");
    free(wk);
    wcsncpy(g_stat, msg, 511);
    g_stat[511] = 0;
    if (hStatus) SetWindowTextW(hStatus, g_stat);
    InvalidateRect(hWnd, NULL, FALSE);
}

static void do_paste_row(Row *r) {
    if (!r || g_mode == 1 || !r->tag || !g_clip) return;
    Tag *dst = r->tag;
    if (dst->t == T_COMPOUND) {
        char name[64];
        int n = 1;
        do { snprintf(name, sizeof(name), "粘贴%d", n++); } while (comp_get(dst, name) && n < 9999);
        Tag *cp = tag_clone(g_clip);
        if (!cp) return;
        comp_set(dst, name, cp);
        undo_reset();
        open_set(r->path, 1);
        closed_set(r->path, 0);
        wchar_t *wn = u2w(name);
        wchar_t msg[300];
        swprintf(msg, 300, L"已粘贴进来，字段名 %ls", wn ? wn : L"");
        free(wn);
        model_changed(msg);
    } else if (dst->t == T_LIST) {
        Tag *cp = tag_clone(g_clip);
        if (!cp) return;
        list_add(dst, cp);
        undo_reset();
        open_set(r->path, 1);
        closed_set(r->path, 0);
        model_changed(L"已粘贴到这个列表末尾");
    } else {
        ui_msg(hWnd, L"粘贴的目标要是复合或列表；标量只有一格，改值就够了。",
                    L"粘贴", MB_OK | MB_ICONINFORMATION);
    }
}

static void do_move_row(Row *r, int delta) {
    if (!r || g_mode == 1) return;
    Tag *pt = r->pt;
    if (!pt || pt->t != T_LIST) return;
    if (nbt_move_item(pt, r->seg, delta) <= 0) return;
    undo_reset();
    model_changed(delta < 0 ? L"已往上挪一格" : L"已往下挪一格");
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
    undo_reset();
    /* 换了一份文本，上一份的展开/折叠记录（按节点路径存的）就没意义了，
       留着会让新文本里同名的节点莫名折起来 */
    set_clear(&g_setOpen); g_nopen = 0;
    set_clear(&g_setClosed); g_nclosed = 0;
    g_hscroll = 0;
    g_selRow = -1;                 /* 内容换了，旧的选中行号作废 */
    g_hmax = 0;            /* 内容换了，横向范围重算 */
    /* 左边框里那种「只显示前 8000 字符」的截断文本，不能拿来当正文重新解析，
       否则真数据会被这段截断内容覆盖掉 */
    if (text && strstr(text, "……（文件较大，这里只显示前")) { free(text); return; }
    free_entries_local();
    free(g_text);
    g_text = text ? text : strdup("");
    g_textChars = utf8_chars(g_text);
    /* 按内容判定，扩展名一律不看（.txt 里也可能是网易文本）：
       网易文本有两种长相——
       1) 一整段 JSON：键名 newItemName / userData，值外面再套 {"__type__":N,"__value__":V}；
       2) SNBT 结构物品文本：带 ModId / ModItemId 这类网易模组字段，方块状态用 facing_direction，
          方块 version 是网易的 1807/1808/1809 系列；
       国际文本用 minecraft:cardinal_direction 这套状态名，方块 version 是 181 系列（如 18153475）。
       按这些特征加权，够 2 分算网易。 */
    if (!g_text[0]) g_textKind = 0;
    else {
        int w = 0;
        if (strstr(g_text, "\"newItemName\"")) w += 3;
        if (strstr(g_text, "\"__type__\"")) w++;
        if (strstr(g_text, "\"__value__\"")) w++;
        if (strstr(g_text, "\"userData\"")) w++;
        if (strstr(g_text, "ModItemId:")) w += 2;
        if (strstr(g_text, "ModId:")) w += 2;
        if (strstr(g_text, "facing_direction:")) w++;
        if (strstr(g_text, "version:180")) w++;
        if (strstr(g_text, "minecraft:cardinal_direction")) w--;
        g_textKind = (w >= 2) ? 2 : 1;
    }
    core_set_netease(g_textKind == 2);   /* 网易文本 → 方块 ID 用网易内核写法 */
    if (!g_text[0]) { rows_refresh(); InvalidateRect(hTree, NULL, FALSE); return; }

    g_dirtyText = 0;
    Tag *sroot = parse_structure_text(g_text);
    if (sroot) {   /* 结构 NBT 文本：1:1 还原 */
        g_struct = sroot;
        g_rowsStruct = 1;
        free(g_txtSaved);
        g_txtSaved = strdup(g_text);   /* 切回文本模式时这份 SNBT 原样还在 */
        g_mode = 1;
        apply_mode_ui();
        rows_refresh();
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
    g_rowBase = 0;
    rows_refresh();
    InvalidateRect(hTree, NULL, FALSE);
    swprintf(g_stat, 512, L"已解析 %d 个条目（点值改值，右键加/删）", g_es.n);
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
    g_entryShown = 500;
    g_editedModel = 0;
    g_rowBase = 0;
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


static void set_mode(int m) {   /* 0 文本→结构，1 结构→NBT 文本，2 NBT 编辑器 */
    int wasRedraw = 0;
    if (IsWindow(hWnd)) { SendMessageW(hWnd, WM_SETREDRAW, FALSE, 0); wasRedraw = 1; }
    int wantStruct = (m == 1);
    int prevMode = g_mode;
    if (!wantStruct && g_mode == 0 && g_modeEdit == 0 && g_dirtyText && !g_textRO && !g_bigTrunc) {
        /* 从编辑器切回纯转换：最后 600ms 内打的字先落地 */
    }
    if (g_dirtyText && !g_textRO && !g_bigTrunc) {
        KillTimer(hWnd, ID_TIMER_PARSE);
        reparse();                 /* 进结构模式前也要先落地，否则备份到的是 600ms 前的旧文本 */
    }
    if (wantStruct) {
        /* 结构模式：左边改成结构文件信息，别把上一种模式的文本和文件名带过来。
           清掉之前，把用户自己的文本和文件名各存一份，切回文本/编辑器模式时一模一样还回来。
           注意 g_textIsStruct：这份 g_text 是上一次结构导出的 SNBT，不是用户的文本，不能当备份。 */
        GetWindowTextW(hName, g_txtNameSaved, 300);
        if (g_text && *g_text && !g_textIsStruct) {
            free(g_txtSaved);
            g_txtSaved = strdup(g_text);
        }
        if (g_struct) {
            char *inf = struct_info_utf8(g_struct_path[0] ? g_struct_path : NULL, g_struct);
            show_text_in_box(inf ? inf : "");
            free(inf);
        } else {
            show_text_in_box("");
        }
        SendMessageW(hText, EM_SETREADONLY, TRUE, 0);
        g_textRO = 1;
        SetWindowTextW(hName, L"");
        if (g_struct && g_struct_path[0]) set_name_from_path(g_struct_path);
    }
    if (prevMode == 1 && !wantStruct) {      /* 从结构模式出来：把用户原来的文本还回来 */
        /* 先把结构导出的那份 SNBT 扔掉，它不该出现在「文本 → 结构文件」的左边 */
        if (g_textIsStruct) {
            free(g_text);
            g_text = strdup("");
            g_textIsStruct = 0;
        }
        g_bigTrunc = 0;
        g_mode = 0;                        /* 先退出结构模式，否则 apply_auto_name 会直接早退 */
        if (g_txtSaved && *g_txtSaved) {
            char *t = strdup(g_txtSaved);
            if (t) { free(g_text); g_text = t; }
            show_text_in_box(g_text ? g_text : "");
            if (g_txtNameSaved[0]) SetWindowTextW(hName, g_txtNameSaved);   /* 文件名原样还回来 */
            else apply_auto_name();
        } else {
            /* 本来就是空手进的结构模式：切回来就是「未载入」，左边空、名字空、树空 */
            free_entries_local();
            show_text_in_box("");
            SetWindowTextW(hName, L"");
            g_selRow = -1;
        }
    }
    g_mode = wantStruct ? 1 : 0;
    g_modeEdit = (m == 2);
    g_modePack = (m == 3);
    apply_mode_ui();
    g_hscroll = 0;
    g_hmax = 0;                            /* 换了内容，横向位置从头来 */
    rows_refresh();                        /* 只按现有数据重建树，不重新解析 */
    if (wantStruct)
        SetWindowTextW(hStatus, g_struct
                       ? L"结构模式：中间是结构树，可点「导出 NBT 文本」"
                       : L"结构模式：点「打开结构文件」，或把 .mcstructure 拖进来");
    else if (g_modeEdit)
        SetWindowTextW(hStatus, L"NBT 编辑器：点值改值，右键加/删，改完点「保存 NBT 文本」或「生成结构文件」");
    else if (g_modePack)
        SetWindowTextW(hStatus, L"模组模式：生成 .mcpack，导入游戏后 /structure load 结构名 ~ ~ ~ 加载");
    else
        SetWindowTextW(hStatus, L"把文本粘到左边，会自动解析成树");
    InvalidateRect(hTree, NULL, FALSE);
    if (wasRedraw) {
        SendMessageW(hWnd, WM_SETREDRAW, TRUE, 0);
        RedrawWindow(hWnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    } else {
        InvalidateRect(hWnd, NULL, FALSE);
    }
}

static void apply_mode_ui(void) {
    /* 直接布局，不用 30ms 定时器：定时器 + RDW_UPDATENOW 在快速点模式时
       会和自绘按钮互相触发，是之前“连点几下就闪退”的根源 */
    layout_mode_buttons();
    SetWindowTextW(hModeText, g_mode == 1 ? L"功能：结构 → NBT 文本 ▾"
                     : (g_modeEdit ? L"功能：NBT 编辑器  ▾"
                        : (g_modePack ? L"功能：文本 → 模组 ▾" : L"功能：文本 → 结构文件 ▾")));
    if (g_mode == 1) {
        SetWindowTextW(hExt, L".txt（NBT 文本）");
        SetWindowTextW(hGen, L"导出 NBT 文本");
        SetWindowTextW(hOpen, L"打开结构文件");
        ShowWindow(hBatch, SW_HIDE);
        if (hPack) ShowWindow(hPack, SW_HIDE);
        if (hPackBatch) ShowWindow(hPackBatch, SW_HIDE);
        ShowWindow(hPaste, SW_HIDE);
        ShowWindow(hSample, SW_HIDE);
        g_textRO = 1;
        SendMessageW(hText, EM_SETREADONLY, TRUE, 0);
    } else if (g_modePack) {
        SetWindowTextW(hExt, L".mcpack");
        SetWindowTextW(hGen, L"导出模组 (.mcpack)");
        SetWindowTextW(hOpen, L"打开文本");
        SetWindowTextW(hBatch, L"多个 TXT 合成一个模组");
        ShowWindow(hBatch, SW_SHOW);
        ShowWindow(hPaste, SW_SHOW);
        ShowWindow(hSample, SW_SHOW);
        g_textRO = g_bigTrunc ? 1 : 0;
        SendMessageW(hText, EM_SETREADONLY, g_textRO ? TRUE : FALSE, 0);
    } else if (g_modeEdit) {
        if (hPack) ShowWindow(hPack, SW_HIDE);
        if (hPackBatch) ShowWindow(hPackBatch, SW_HIDE);
        SetWindowTextW(hExt, L".txt");
        SetWindowTextW(hGen, L"保存 NBT 文本");
        SetWindowTextW(hOpen, L"打开文本");
        SetWindowTextW(hBatch, L"生成结构文件");
        ShowWindow(hBatch, SW_SHOW);
        ShowWindow(hPaste, SW_SHOW);
        ShowWindow(hSample, SW_SHOW);
        g_textRO = g_bigTrunc ? 1 : 0;
        SendMessageW(hText, EM_SETREADONLY, g_textRO ? TRUE : FALSE, 0);
    } else {
        if (hPack) ShowWindow(hPack, SW_SHOW);
        if (hPackBatch) ShowWindow(hPackBatch, SW_SHOW);
        SetWindowTextW(hExt, L".mcstructure");
        SetWindowTextW(hGen, L"生成结构文件");
        SetWindowTextW(hOpen, L"打开文本");
        SetWindowTextW(hBatch, L"批量生成");
        ShowWindow(hBatch, SW_SHOW);
        ShowWindow(hPaste, SW_SHOW);
        ShowWindow(hSample, SW_SHOW);
        g_textRO = g_bigTrunc ? 1 : 0;
        SendMessageW(hText, EM_SETREADONLY, g_textRO ? TRUE : FALSE, 0);
    }
    layout(hWnd);                 /* 模式不同按钮排布不同，必须真的重排一遍 */
    InvalidateRect(hModeText, NULL, TRUE);
    if (hModeStruct) InvalidateRect(hModeStruct, NULL, TRUE);
    InvalidateRect(hGen, NULL, TRUE);
    InvalidateRect(hBatch, NULL, TRUE);
    InvalidateRect(hExt, NULL, TRUE);
    InvalidateRect(hWnd, NULL, FALSE);
    btn_refresh();
}

static RECT g_rcTop, g_rcCol1, g_rcCol2, g_rcCol3;
static RECT g_rcText, g_rcName;

/* 每个模式该出现哪些按钮：每次布局都重设一遍。
   以前只在切换模式时显隐，一旦某次分支漏写，按钮就永远消失再也回不来。 */
static void apply_btn_visibility(void) {
    int structMode = (g_mode == 1);
    if (hOpen) ShowWindow(hOpen, SW_SHOW);
    if (hClear) ShowWindow(hClear, SW_SHOW);
    if (hPaste) ShowWindow(hPaste, structMode ? SW_HIDE : SW_SHOW);
    if (hSample) ShowWindow(hSample, structMode ? SW_HIDE : SW_SHOW);
    if (hGen) ShowWindow(hGen, SW_SHOW);
    if (hBatch) ShowWindow(hBatch, structMode ? SW_HIDE : SW_SHOW);
    if (hPack) ShowWindow(hPack, (structMode || g_modeEdit) ? SW_HIDE : SW_SHOW);
    if (hPackBatch) ShowWindow(hPackBatch, (structMode || g_modeEdit) ? SW_HIDE : SW_SHOW);
    if (hName) ShowWindow(hName, SW_SHOW);
    if (hExt) ShowWindow(hExt, SW_SHOW);
    if (hText) ShowWindow(hText, SW_SHOW);
    if (hTree) ShowWindow(hTree, SW_SHOW);
    if (hStatus) ShowWindow(hStatus, SW_SHOW);
    if (hTbar) ShowWindow(hTbar, SW_SHOW);
    if (hModeText) ShowWindow(hModeText, SW_SHOW);
    if (hAbout) ShowWindow(hAbout, SW_SHOW);
    if (hSet) ShowWindow(hSet, SW_SHOW);
}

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
    int segW = 236, segH = BTN_H;
    int sx = W - pad - segW;
    int segY = (topH - segH) / 2;
    if (hSet) MoveWindow(hSet, sx - 10 - 56 - 8 - 56, segY, 56, BTN_H, TRUE);
    if (hAbout) MoveWindow(hAbout, sx - 10 - 56, segY, 56, BTN_H, TRUE);
    MoveWindow(hModeText, sx, segY, segW, segH, TRUE);
    if (hModeStruct) MoveWindow(hModeStruct, sx, segY, 0, 0, TRUE);

    /* 第一栏 */
    int bx = g_rcCol1.left + 12, bw = g_rcCol1.right - 12 - bx;
    int botY = g_rcCol1.bottom - 12 - BTN_H;
    layout_mode_buttons();          /* 位置和高度只在这里算一次，别再两处各写一套 */
    int ttop = g_rcCol1.top + 49, thgt = botY - 10 - ttop;
    if (thgt < 60) thgt = 60;
    g_rcText = (RECT){bx, ttop, bx + bw, ttop + thgt};
    MoveWindow(hText, bx + 1, ttop + 1, bw - 2 - EBAR_W, thgt - 2, TRUE);
    if (hTbar) MoveWindow(hTbar, bx + bw - EBAR_W - 1, ttop + 1, EBAR_W, thgt - 2, TRUE);
    { RECT fr = {8, 7, bw - 10 - EBAR_W, thgt - 9};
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
    if (hPack) MoveWindow(hPack, cx, g_rcCol3.top + 138, cw, BTN_H, TRUE);
    if (hPackBatch) MoveWindow(hPackBatch, cx, g_rcCol3.top + 176, cw, BTN_H, TRUE);
    if (g_modeEdit) {          /* 编辑器模式没有模组那两个按钮，别留一大块空 */
        MoveWindow(hBatch, cx, g_rcCol3.top + 138, cw, BTN_H, TRUE);
        MoveWindow(hStatus, cx, g_rcCol3.top + 176, cw, 56, TRUE);
    } else {
        MoveWindow(hBatch, cx, g_rcCol3.top + 214, cw, BTN_H, TRUE);
        MoveWindow(hStatus, cx, g_rcCol3.top + 254, cw, 56, TRUE);
    }
    apply_btn_visibility();
    InvalidateRect(hwnd, NULL, FALSE);
}

/* 第三栏底部说明 */
static void paint_hint(HDC dc) {
    RECT r = {g_rcCol3.left + 14, g_rcCol3.top + 316,
              g_rcCol3.right - 14, g_rcCol3.bottom - 14};
    if (g_mode == 1) {
        draw_u8(dc, "支持的输入", r, C_DIM, fSmall, DT_LEFT | DT_TOP | DT_SINGLELINE);
        r.top += 20;
        draw_u8(dc, ".mcstructure 结构文件（只支持 1.21.130 及以下的基岩版）",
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
    draw_u8(dc, "NBT 预设（Mojangson）、结构 NBT 文本、箱子物品文本（不支持游戏指令）",
            r, C_TEXT, fSmall, DT_LEFT | DT_TOP | DT_WORDBREAK);
    r.top += 56;
    draw_u8(dc, "输出", r, C_DIM, fSmall, DT_LEFT | DT_TOP | DT_SINGLELINE);
    r.top += 20;
    draw_u8(dc, ".mcstructure 结构文件：只支持 1.21.130 及以下的基岩版",
            r, C_TEXT, fSmall, DT_LEFT | DT_TOP | DT_WORDBREAK);
    r.top += 34;
    draw_u8(dc, "模组 .mcpack：走模组导入，1.16 及以上（含最新版）都能加载，进游戏用 /structure load 结构名 ~ ~ ~",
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
    t = (RECT){16, 33, rightLimit < 780 ? rightLimit : 780, 52};
    draw_u8(dc, "Minecraft 基岩版 · Mojang NBT 文本 ⇄ .mcstructure · 版本 V2.0 最终版", t, C_DIM, fSmall, DT_LEFT | DT_SINGLELINE);

    /* 三栏面板 */
    RECT pr[3] = {g_rcCol1, g_rcCol2, g_rcCol3};
    char t0[64];
    if (g_mode == 1) snprintf(t0, sizeof(t0), g_struct_path[0] ? "1. 选择结构文件" : "1. 结构 NBT 文本");
    else if (looks_like_only_commands(g_text)) snprintf(t0, sizeof(t0), "1. 文本（不是 NBT）");
    else if (g_textKind == 2) snprintf(t0, sizeof(t0), "1. 文本（网易文本）");
    else if (g_textKind == 1) snprintf(t0, sizeof(t0), "1. 文本（国际文本）");
    else snprintf(t0, sizeof(t0), "1. 选择文本");
    const char *titles[3] = {t0, "NBT 文件树",
                             g_mode == 1 ? "2. 导出文本" : (g_modeEdit ? "2. 保存 / 生成" : (g_modePack ? "2. 导出模组" : "2. 生成结构文件"))};
    for (int i = 0; i < 3; i++) {
        round_rc(dc, pr[i], 24, C_PANEL, C_LINE);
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
                int n = g_textChars;
                if (g_bigTrunc) snprintf(cnt, sizeof(cnt), "%d 字符 · 只显示前 8000", n);
                else snprintf(cnt, sizeof(cnt), "%d 字符", n);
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
    aa_round_rect(dc, g_rcText, 6, C_DEEP, C_LINE, C_BG);
    aa_round_rect(dc, g_rcName, 6, C_DEEP, C_LINE, C_BG);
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

/* 设置只在软件内存里：不写注册表，也不在外面生成任何配置文件。
   单个 exe 拿走就能跑，跑完不留任何东西；下次启动回到默认开关。 */
static void load_settings(void) { }
static void save_settings(void) { }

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
    g_textChars = utf8_chars(s);   /* 角标报全文，不报截断后的显示长度 */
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
    sbar_refresh();
}

void apply_auto_name(void) {
    if (!g_autoName) return;
    if (g_mode == 1) return;               /* 结构模式下名字由结构文件决定，别用旧文本猜 */
    /* 没有文本就别往名字框里塞东西 */
    if (!g_text || !*g_text) { SetWindowTextW(hName, L""); return; }
    char *nm = detect_box_name(g_text);
    if (!nm) { SetWindowTextW(hName, L""); return; }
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
#define GITEE_URL  L"https://gitee.com/cvzsfb/nbt-to-structure"
#define GITHUB_URL L"https://github.com/Qiqi4844/nbt-to-structure/"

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
        lf.lfQuality = CLEARTYPE_QUALITY;
        wcscpy(lf.lfFaceName, L"Microsoft YaHei UI");
        g_linkFont = CreateFontIndirectW(&lf);
    }
    return g_linkFont;
}

static void style_link(HWND dlg, int id) {
    HWND h = GetDlgItem(dlg, id);
    if (h) SendMessageW(h, WM_SETFONT, (WPARAM)link_font(), TRUE);
}

/* 静态文本控件自己会把 WM_SETCURSOR 吃掉（用类光标箭头），不会传给对话框，
   所以只在这两个链接上挂一个"只换光标、不碰绘制"的小过程，别的一律交回原过程 */
static LRESULT CALLBACK LinkCursorProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    WNDPROC old = (WNDPROC)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_SETCURSOR) {
        SetCursor(LoadCursorW(NULL, IDC_HAND));
        return TRUE;
    }
    if (m == WM_MOUSEMOVE) SetCursor(LoadCursorW(NULL, IDC_HAND));
    if (old) return CallWindowProcW(old, h, m, wp, lp);
    return DefWindowProcW(h, m, wp, lp);
}

static void hook_link_cursor(HWND dlg, int id) {
    HWND h = GetDlgItem(dlg, id);
    if (!h) return;
    if (GetWindowLongPtrW(h, GWLP_WNDPROC) == (LONG_PTR)LinkCursorProc) return;
    WNDPROC old = (WNDPROC)SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)LinkCursorProc);
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)old);
}

/* 链接是不是鼠标下的那个控件（只用来换手形光标，不做任何重绘/子类化） */
static int link_under(HWND dlg, int id) {
    HWND h = GetDlgItem(dlg, id);
    if (!h) return 0;
    POINT p;
    if (!GetCursorPos(&p)) return 0;
    ScreenToClient(h, &p);
    RECT rc;
    GetClientRect(h, &rc);
    return PtInRect(&rc, p);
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
static RECT g_swRc2;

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
        RECT r2 = {10, 70, 10, 70};
        MapDialogRect(dlg, &r2);
        SetRect(&g_swRc2, r2.left, r2.top, r2.left + w, r2.top + h);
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
        draw_toggle(dc, g_swRc2, g_expandAll);
        EndPaint(dlg, &ps);
        return TRUE;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(dlg, &p);
            if (PtInRect(&g_swRc, p) || PtInRect(&g_swRc2, p)) { SetCursor(LoadCursorW(NULL, IDC_HAND)); return TRUE; }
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
        } else if (PtInRect(&g_swRc2, p)) {
            g_expandAll = g_expandAll ? 0 : 1;
            g_rowBase = 0;
            save_settings();
            InvalidateRect(dlg, &g_swRc2, FALSE);
            rows_refresh();
            InvalidateRect(hTree, NULL, FALSE);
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
            SetTextColor((HDC)wp, RGB(0x1A, 0x5F, 0xB4));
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
        ui_msg(hWnd, L"先给结构文件起个名字（右上角那个框）。\n也可以在「设置」里打开自动识别，让程序从文本里取名字。",
                    L"还没填文件名", MB_OK | MB_ICONINFORMATION);
        SetFocus(hName);
        return 1;
    }
    if (!name[0]) {                    /* 名字里全是不能做文件名的字符 */
        ui_msg(hWnd, L"这个文件名里没有可用的字符，请换一个（字母、数字、汉字、下划线都可以）。",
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
        ui_msg(hWnd, L"请先点顶栏「结构文件 → NBT 文本」并选一个 .mcstructure。", L"提示", MB_OK | MB_ICONINFORMATION);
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
    ui_msg(hWnd, g_stat, L"导出成功", MB_OK | MB_ICONINFORMATION);
}


/* NBT 编辑器：把改过的模型写成可再读回的 NBT 文本 */
static void do_save_text(void) {
    if (!g_has_es || g_es.n <= 0) {
        ui_msg(hWnd, L"左边还没有解析出条目，先把 NBT 文本粘进来。", L"提示", MB_OK | MB_ICONINFORMATION);
        return;
    }
    char *txt = entries_to_text(&g_es);
    if (!txt) { ui_msg(hWnd, L"内存不足，导出失败。", L"错误", MB_OK | MB_ICONERROR); return; }
    size_t len = strlen(txt);

    char name[256];
    sanitize_name(name, sizeof(name));
    if (!name[0]) snprintf(name, sizeof(name), "%s", "NBT文本");
    wchar_t wname[300], path[MAX_PATH] = {0};
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 300);
    swprintf(path, MAX_PATH, L"%ls.txt", wname);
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
    if (!GetSaveFileNameW(&ofn)) { free(txt); return; }

    {
        unsigned char *withbom = (unsigned char *)malloc(len + 3);
        if (withbom) {
            withbom[0] = 0xEF; withbom[1] = 0xBB; withbom[2] = 0xBF;
            memcpy(withbom + 3, txt, len);
            write_file(path, withbom, len + 3);
            free(withbom);
        } else {
            write_file(path, txt, len);
        }
    }
    wcsncpy(g_snbt_dir, path, MAX_PATH - 1);
    { wchar_t *slash_ = wcsrchr(g_snbt_dir, L'\\'); if (slash_) *slash_ = 0; }
    swprintf(g_stat, 512, L"已保存 NBT 文本：%d 条 · %.1f KB\n%ls", g_es.n, len / 1024.0, path);
    SetWindowTextW(hStatus, g_stat);
    free(txt);
    ui_msg(hWnd, g_stat, L"保存成功", MB_OK | MB_ICONINFORMATION);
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
            ui_msg(hWnd, L"还未选择文本。\n\n点「打开文本」选一个文件，或者把文本粘到左边的框里，再点生成。",
                        L"还未选择文本", MB_OK | MB_ICONINFORMATION);
        } else {
            wchar_t m[700];
            int allskip = 1;
            for (int wi = 0; wi < g_es.nwarn; wi++) if (!strstr(g_es.warn[wi], "已跳过")) { allskip = 0; break; }
            if (!text_looks_itemlike(g_text))
                swprintf(m, 700, L"这段文本里没有 Name / Block / Items 这类物品字段，看着不是物品 NBT。\n\n"
                                 L"常见情况：拿到的是 mod 的设置文件或游戏配置（里面是「自瞄」「enabled」「configs」这些开关），"
                                 L"这种文件本来就刷不出东西——就算硬生成，游戏里也只会是一个空箱子。\n"
                                 L"换成真正的物品文本（带 Name、Block、Items 的那种）再试。");
            else if (g_es.nwarn > 0 && allskip)
                swprintf(m, 700, L"这段文本里没有可以变成结构的内容，所以生成不出结构文件。\n\n"
                                 L"最典型的是 /give：它只是把物品发到背包里，没有「哪个位置摆什么方块」的信息，软件没法替它编一个出来。\n"
                                 L"要生成结构，请粘 NBT 预设（{...}）或结构 NBT 文本。");
            else if (g_es.nwarn > 0)
                swprintf(m, 700, L"这段 NBT 文本可能不完整或已损坏：其中有 %d 处没能看懂，也没能凑出一条完整的条目，所以生成不出结构文件。\n\n"
                                 L"常见原因：文本被截断、括号或引号没闭合、复制时漏了后半段。检查源文本后再贴一次。", g_es.nwarn);
            else
                swprintf(m, 700, L"这段 NBT 文本可能不完整或已损坏：一个可用的条目都没解析出来，所以生成不出结构文件。\n\n"
                                 L"常见原因：文本被截断、括号或引号没闭合、复制时漏了后半段。检查源文本后再贴一次。");
            ui_msg(hWnd, m, L"NBT 文本可能不完整", MB_OK | MB_ICONWARNING);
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
        ui_msg(hWnd, m, L"生成失败", MB_OK | MB_ICONWARNING);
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
        ui_msg(hWnd, L"写入文件失败，换个目录再试。", L"错误", MB_OK | MB_ICONERROR);
        free(r.data);
        return;
    }
    wcsncpy(g_last_dir, path, MAX_PATH - 1);
    wchar_t *slash = wcsrchr(g_last_dir, L'\\');
    if (slash) *slash = 0;

    {
        wchar_t sub[96] = L"";
        if (r.items > 0) swprintf(sub, 96, L"，其中容器方块 %d 个", r.items);
        swprintf(g_stat, 512, L"已生成：%d 方块%ls / %d 实体，尺寸 %d×%d×%d，%.1f KB\n%ls",
                 r.blocks, sub, r.entities, r.sx, r.sy, r.sz, r.len / 1024.0, path);
    }
    SetWindowTextW(hStatus, g_stat);
    InvalidateRect(hWnd, NULL, FALSE);
    ui_msg(hWnd, g_stat, L"生成成功", MB_OK | MB_ICONINFORMATION);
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


/* ---------------- 导出 .mcpack 模组 ---------------- */
static void do_generate_pack(void) {
    if (g_mode == 1) return;
    if (g_dirtyText && !g_textRO && !g_bigTrunc) {
        KillTimer(hWnd, ID_TIMER_PARSE);
        reparse();
    }
    if (!g_has_es || g_es.n == 0) {
        ui_msg(hWnd, L"左边还没有可用的条目，先把 NBT 文本粘进来。", L"还未选择文本", MB_OK | MB_ICONINFORMATION);
        return;
    }
    apply_auto_name();
    GenResult r;
    memset(&r, 0, sizeof(r));
    int rc = gen_current(&r);
    if (rc == 1) return;
    if (rc != 0) {
        wchar_t *m = u2w(r.err[0] ? r.err : "生成失败。");
        ui_msg(hWnd, m, L"生成失败", MB_OK | MB_ICONWARNING);
        free(m);
        return;
    }
    char name[256];
    sanitize_name(name, sizeof(name));
    if (!name[0]) snprintf(name, sizeof(name), "%s", "结构");

    PackItem it;
    memset(&it, 0, sizeof(it));
    snprintf(it.name, sizeof(it.name), "%s", name);
    it.data = r.data;
    it.len = r.len;
    Buf pack = {0};
    mcpack_build(name, &it, 1, &pack);

    wchar_t wname[300], path[MAX_PATH] = {0};
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 300);
    swprintf(path, MAX_PATH, L"%ls.mcpack", wname);
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hWnd;
    ofn.lpstrFilter = L"基岩版模组 (*.mcpack)\0*.mcpack\0所有文件\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrInitialDir = g_last_dir[0] ? g_last_dir : (g_dir[0] ? g_dir : NULL);
    ofn.lpstrDefExt = L"mcpack";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!GetSaveFileNameW(&ofn)) { free(pack.p); free(r.data); return; }

    int wok = write_file(path, pack.p, pack.n);
    wcsncpy(g_last_dir, path, MAX_PATH - 1);
    { wchar_t *sl = wcsrchr(g_last_dir, L'\\'); if (sl) *sl = 0; }
    free(pack.p);
    free(r.data);
    if (!wok) {
        ui_msg(hWnd, L"写入文件失败，换个目录再试。", L"错误", MB_OK | MB_ICONERROR);
        return;
    }
    { wchar_t *wnm = u2w(name);
      swprintf(g_stat, 512, L"已导出模组：%ls\n结构名：%ls\n进游戏后用 /structure load %ls ~ ~ ~ 加载", path, wnm, wnm);
      free(wnm); }
    SetWindowTextW(hStatus, g_stat);
    ui_msg(hWnd, g_stat, L"导出成功", MB_OK | MB_ICONINFORMATION);
}

/* 多个 TXT 一起塞进同一个 .mcpack */
static void do_batch_pack(void) {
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
    ofn.lpstrTitle = L"选要打进同一个模组的文本（按住 Ctrl 或 Shift 可以多选）";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_ALLOWMULTISELECT;
    if (!GetOpenFileNameW(&ofn)) return;

    static wchar_t names[200][MAX_PATH];
    wchar_t first[MAX_PATH];
    wcsncpy(first, buf, MAX_PATH - 1);
    first[MAX_PATH - 1] = 0;
    wchar_t *p = buf + wcslen(buf) + 1;
    int n = 0;
    if (!*p) {
        wcsncpy(names[0], first, MAX_PATH - 1);
        names[0][MAX_PATH - 1] = 0;
        n = 1;
    } else {
        while (*p && n < 200) {
            swprintf(names[n], MAX_PATH, L"%ls\\%ls", first, p);
            p += wcslen(p) + 1;
            n++;
        }
    }
    if (n <= 0) return;
    {
        wcsncpy(g_dir, first, MAX_PATH - 1);
        g_dir[MAX_PATH - 1] = 0;
        wchar_t *sl = wcsrchr(g_dir, L'\\');
        if (sl) *sl = 0;
    }

    static PackItem items[200];
    memset(items, 0, sizeof(items));
    int got = 0, bad = 0;
    for (int i = 0; i < n; i++) {
        char *text = read_file_utf8(names[i]);
        if (!text) { bad++; continue; }
        if (strlen(text) > 8 * 1024 * 1024) { free(text); bad++; continue; }
        Entries es;
        memset(&es, 0, sizeof(es));
        parse_text(text, &es);
        if (es.n == 0) { entries_free_ex(&es, 1); free(text); bad++; continue; }
        merge_items_into_chests(&es);

        wchar_t base[260];
        base[0] = 0;
        if (g_autoName) {
            char *dn = detect_box_name(text);
            if (dn && dn[0]) MultiByteToWideChar(CP_UTF8, 0, dn, -1, base, 259);
            free(dn);
        }
        if (!base[0]) {
            wcsncpy(base, names[i], 259);
            base[259] = 0;
            wchar_t *bs = wcsrchr(base, L'\\');
            if (bs) memmove(base, bs + 1, (wcslen(bs + 1) + 1) * sizeof(wchar_t));
            wchar_t *dot = wcsrchr(base, L'.');
            if (dot && dot != base) *dot = 0;
        }
        free(text);
        w_clean_name(base);

        GenResult r;
        memset(&r, 0, sizeof(r));
        int rc = generate_from_entries(&es, 1, 8, 1, "box", &r);
        entries_free_ex(&es, 1);
        if (rc != 0) { bad++; continue; }
        char nm[128];
        WideCharToMultiByte(CP_UTF8, 0, base, -1, nm, sizeof(nm), NULL, NULL);
        snprintf(items[got].name, sizeof(items[got].name), "%s", nm);
        items[got].data = r.data;
        items[got].len = r.len;
        got++;
        wchar_t line[512];
        swprintf(line, 512, L"正在打包… %d / %d（%d 个进去）", i + 1, n, got);
        SetWindowTextW(hStatus, line);
        UpdateWindow(hStatus);
    }
    if (!got) {
        ui_msg(hWnd, L"这些文本里一个能用的都没有，没生成模组。", L"打包失败", MB_OK | MB_ICONWARNING);
        return;
    }

    wchar_t path[MAX_PATH] = {0};
    if (g_last_dir[0]) wcsncpy(path, g_last_dir, MAX_PATH - 1);
    if (path[0]) wcscat(path, L"\\结构包.mcpack");
    else wcscpy(path, L"结构包.mcpack");
    OPENFILENAMEW of2;
    ZeroMemory(&of2, sizeof(of2));
    of2.lStructSize = sizeof(of2);
    of2.hwndOwner = hWnd;
    of2.lpstrFilter = L"基岩版模组 (*.mcpack)\0*.mcpack\0所有文件\0*.*\0";
    of2.lpstrFile = path;
    of2.nMaxFile = MAX_PATH;
    of2.lpstrInitialDir = g_last_dir[0] ? g_last_dir : NULL;
    of2.lpstrDefExt = L"mcpack";
    of2.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!GetSaveFileNameW(&of2)) {
        for (int i = 0; i < got; i++) free(items[i].data);
        return;
    }
    Buf pack = {0};
    mcpack_build("结构包", items, got, &pack);
    int okw = write_file(path, pack.p, pack.n);
    free(pack.p);
    for (int i = 0; i < got; i++) free(items[i].data);
    wcsncpy(g_last_dir, path, MAX_PATH - 1);
    { wchar_t *sl = wcsrchr(g_last_dir, L'\\'); if (sl) *sl = 0; }
    if (!okw) {
        ui_msg(hWnd, L"写入文件失败，换个目录再试。", L"错误", MB_OK | MB_ICONERROR);
        return;
    }
    swprintf(g_stat, 512, L"模组已生成：%ls\n里面 %d 个结构，进游戏输入 /structure load 结构名 ~ ~ ~ 加载%ls",
             path, got, bad ? L"\n有文本没读出来，已跳过" : L"");
    SetWindowTextW(hStatus, g_stat);
    ui_msg(hWnd, g_stat, L"模组生成完成", MB_OK | MB_ICONINFORMATION);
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
            ui_msg(hWnd, m, L"不支持这个文本", MB_OK | MB_ICONWARNING);
            return;
        }
    }
    g_bigCount = nent;
    g_bigSize = 0;
    g_bigPath[0] = 0;
    char *text = read_file_utf8(path);
    if (!text) {
        ui_msg(hWnd, L"读取文件失败（可能是权限或路径问题）。", L"错误", MB_OK | MB_ICONERROR);
        return;
    }
    /* 纯指令：读都不读进去，直接拒绝（打开文本 / 拖拽都走这里） */
    if (looks_like_only_commands(text)) {
        free(text);
        g_mode = 0;
        apply_mode_ui();
        ui_msg(hWnd,
               L"这不是 NBT 文本：这份内容里全是游戏指令。\n\n"
               L"指令在游戏里敲一下就生效，里面没有「哪个位置摆什么方块」的数据，软件没法把它变成结构文件，所以不载入。\n\n"
               L"要转结构，请打开真正的 NBT 文本：{ 开头的物品/方块 NBT，或结构 NBT 文本（带 format_version / block_indices）。",
               L"这不是 NBT 文本", MB_OK | MB_ICONWARNING);
        return;
    }
    g_mode = 0;
    g_bigTrunc = 0;
    /* 从结构模式拖/打开了一份 TXT：旧结构对象不能留着，否则再切回结构模式会导出上一次的结构 */
    g_struct = NULL;
    g_rowsStruct = 0;
    g_struct_path[0] = 0;
    size_t len = strlen(text);
    show_text_in_box(text);          /* 只在字符边界截断，不会切出乱码 */
    parse_and_build(text);           /* 接管 text 所有权；解析始终用全文 */
    if (g_bigTrunc && g_mode != 1) {   /* 认出是结构文本时别拿「0 个条目」把提示盖掉 */
        swprintf(g_stat, 512, L"已载入 %.1f KB 文本，解析出 %d 个条目 · 树里右键可改名/改值/加项/复制/删项，双击值行直接改", len / 1024.0, g_es.n);
        SetWindowTextW(hStatus, g_stat);
    }
    apply_mode_ui();
    set_name_from_path(path);
    apply_auto_name();          /* 设置里打开了「自动识别名字」才生效 */
    InvalidateRect(hWnd, NULL, FALSE);
}

/* 结构模式下左边那一栏显示什么：结构文件名 + 尺寸 + 方块/实体数。
   以前这里是空的，用户看到「名字不显示」，以为没载入成功。 */
static char *struct_info_utf8(const wchar_t *path, const Tag *t) {
    const wchar_t *base = path ? path : L"";
    for (const wchar_t *q = base; *q; q++) if (*q == L'\\' || *q == L'/') base = q + 1;
    char *ub = w2u(base);
    char *up = w2u(path ? path : L"");
    int sx = 0, sy = 0, sz = 0, nblk = 0, nent = 0, npal = 0;
    if (t && t->t == T_COMPOUND) {
        Tag *sz3 = comp_get((Tag *)t, "size");
        if (sz3 && sz3->t == T_LIST && sz3->nitems >= 3) {
            Tag *a = sz3->items[0], *b = sz3->items[1], *c = sz3->items[2];
            if (a && (a->t == T_INT || a->t == T_SHORT || a->t == T_BYTE)) sx = (int)a->i;
            if (b && (b->t == T_INT || b->t == T_SHORT || b->t == T_BYTE)) sy = (int)b->i;
            if (c && (c->t == T_INT || c->t == T_SHORT || c->t == T_BYTE)) sz = (int)c->i;
        }
        Tag *st = comp_get((Tag *)t, "structure");
        if (st) {
            Tag *bi = comp_get(st, "block_indices");
            if (bi && bi->t == T_LIST && bi->nitems > 0 && bi->items[0] && bi->items[0]->t == T_LIST)
                nblk = bi->items[0]->nitems;
            Tag *en = comp_get(st, "entities");
            if (en && en->t == T_LIST) nent = en->nitems;
            Tag *pa = comp_get(st, "palette");
            Tag *de = pa ? comp_get(pa, "default") : NULL;
            Tag *bp = de ? comp_get(de, "block_palette") : NULL;
            if (bp && bp->t == T_LIST) npal = bp->nitems;
        }
    }
    char buf[1400];
    snprintf(buf, sizeof(buf),
             "结构文件\n%s\n\n路径\n%s\n\n尺寸   %d × %d × %d\n方块   %d 个位置\n实体   %d 个\n方块种类   %d 种\n\n"
             "点右边「导出 NBT 文本」，这份结构就会变成可以看的 NBT 文本；\n改完值再点「生成结构文件」就能存回 .mcstructure。",
             ub ? ub : "(未知)", up ? up : "", sx, sy, sz, nblk, nent, npal);
    free(ub); free(up);
    /* 多行 EDIT 要 \r\n 才真的换行，只给 \n 会挤成一整段 */
    {
        char crlf[1900];
        size_t o = 0;
        for (const char *q = buf; *q && o + 2 < sizeof(crlf); q++) {
            if (*q == '\n') { crlf[o++] = '\r'; crlf[o++] = '\n'; }
            else crlf[o++] = *q;
        }
        crlf[o] = 0;
        return strdup(crlf);
    }
}

static void load_struct(const wchar_t *path) {
    g_bigSize = 0;
    g_bigPath[0] = 0;
    size_t len = 0;
    unsigned char *buf = read_file_bin(path, &len);
    if (!buf) {
        ui_msg(hWnd, L"读取结构文件失败（文件为空或被占用）。", L"错误", MB_OK | MB_ICONERROR);
        return;
    }
    char *root_name = NULL;
    Tag *t = read_structure_file(buf, len, &root_name);
    free(buf);
    free(root_name);
    if (!t) {
        char m[700];
        snprintf(m, sizeof(m), "打不开这个文件：\n%s", g_rd_err[0] ? g_rd_err : "NBT 解析失败。");
        wchar_t *wm = u2w(m);
        ui_msg(hWnd, wm ? wm : L"这个文件不是有效的 .mcstructure。", L"解析失败", MB_OK | MB_ICONWARNING);
        free(wm);
        return;
    }
    /* 读结构前先把「文本模式」那份文本原样存一份：切回文本模式要一字不差地还回来。
       已经存过（进结构模式时存的）就不要覆盖，否则会把用户原来的文本换成结构的 SNBT */
    if (!g_txtSaved && g_text && *g_text) g_txtSaved = strdup(g_text);
    g_struct = t;
    g_rowsStruct = 1;
    g_textIsStruct = 1;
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
    {   /* 结构模式左边放结构文件信息，不再是一片空白 */
        char *inf = struct_info_utf8(path, t);
        show_text_in_box(inf ? inf : "");
        free(inf);
    }

    g_hscroll = 0;
    g_hmax = 0;
    rows_refresh();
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
    ui_msg(hWnd, g_stat, L"批量生成完成", MB_OK | MB_ICONINFORMATION);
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
            char *u8 = w2u(p);
            if (u8 && looks_like_only_commands(u8)) {
                free(u8);
                GlobalUnlock(h);
                CloseClipboard();
                ui_msg(hWnd,
                       L"这不是 NBT 文本：剪贴板里全是游戏指令。\n\n"
                       L"指令在游戏里敲一下就生效，没有「哪个位置摆什么方块」的数据，变成不了结构文件，所以没有粘贴进来。\n\n"
                       L"要转结构，请用 { 开头的物品/方块 NBT，或结构 NBT 文本。",
                       L"这不是 NBT 文本", MB_OK | MB_ICONWARNING);
                return;
            }
            free(u8);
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
    aa_round_rect(dc, r, 6, bg, bd, C_BG);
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
        if (!PtInRect(&rc, p) || !b || !IsWindowEnabled(h)) return 0;
        /* 弹层里的按钮：松开时指针在按钮上就算点中（弹层刚弹出的第一下常被“激活窗口”吃掉，
           只认 DOWN 会表现为点了完全没反应）；主窗口按钮仍要求先按下，防误触 */
        wchar_t cn[32];
        cn[0] = 0;
        GetClassNameW(GetParent(h), cn, 32);
        int inSheet = (wcscmp(cn, L"McSheet") == 0);
        ui_logf("btn id=%d down=%d sheet=%d", b->id, was, inSheet);
        if (was || inSheet) SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(b->id, 0), (LPARAM)h);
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
        style_link(dlg, 2102);
        hook_link_cursor(dlg, 2101);
        hook_link_cursor(dlg, 2102);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC:
        if ((HWND)lp == GetDlgItem(dlg, 2101) || (HWND)lp == GetDlgItem(dlg, 2102)) {
            SetTextColor((HDC)wp, RGB(0x1A, 0x5F, 0xB4));
            SetBkMode((HDC)wp, TRANSPARENT);
            return (INT_PTR)GetSysColorBrush(COLOR_BTNFACE);
        }
        break;
    case WM_SETCURSOR:
        if (link_under(dlg, 2101) || link_under(dlg, 2102)) {
            SetCursor(LoadCursorW(NULL, IDC_HAND));
            return TRUE;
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
        if (LOWORD(wp) == 2102 && HIWORD(wp) == STN_CLICKED) {
            ShellExecuteW(dlg, L"open", GITHUB_URL, NULL, NULL, SW_SHOWNORMAL);
            return TRUE;
        }
        if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) { EndDialog(dlg, 0); return TRUE; }
        return FALSE;
    }
    return FALSE;
}

/* ================= Beta：自绘弹层（不用系统对话框 / MessageBox） ================= */
typedef struct {
    int kind;              /* 0 提示 1 确认 2 单输入 3 加字段 4 设置 5 关于 */
    int w, h;
    wchar_t title[80];
    wchar_t body[1024];
    wchar_t hint1[220], hint2[220];
    wchar_t buf1[9216], buf2[1024];
    int has2, dis1, ro1, okText, sw1, sw2, result, hover, press, bhov;
    wchar_t okTxt[24];
    RECT rcTitle, rcBody, rcHint1, rcHint2, rcIn1, rcIn2, rcBtn, rcBtn2, rcSw1, rcSw2, rcL1, rcL2;
    HWND win;              /* 弹层窗口本身 */
    HWND e1, e2, bOk, bNo;
} BSheet;

static BSheet *g_bs = NULL;

/* 弹层交互日志：点不动这类问题，看日志一眼就知道卡在哪一步 */
static FILE *g_uiLog = NULL;
static void ui_logf(const char *fmt, ...) {
    if (!g_uiLog) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_uiLog, fmt, ap);
    va_end(ap);
    fputc('\n', g_uiLog);
    fflush(g_uiLog);
}

static void bs_text(HDC dc, const wchar_t *s, RECT r, COLORREF c, HFONT f, UINT fmt) {
    if (!s || !*s) return;
    HGDIOBJ of = SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s, -1, &r, fmt | DT_NOPREFIX);
    SelectObject(dc, of);
}

static int bs_measure(HDC dc, const wchar_t *s, int w) {
    if (!s || !*s) return 0;
    RECT r = {0, 0, w, 0};
    HGDIOBJ of = SelectObject(dc, fSmall);
    DrawTextW(dc, s, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, of);
    return r.bottom;
}

static int bs_text_wf(HDC dc, const wchar_t *s, HFONT f) {
    if (!s || !*s) return 0;
    SIZE sz = {0, 0};
    HGDIOBJ of = SelectObject(dc, f);
    GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
    SelectObject(dc, of);
    return sz.cx;
}

static int bs_text_w(HDC dc, const wchar_t *s) { return bs_text_wf(dc, s, fSmall); }

static void bs_switch(HDC dc, RECT r, int on, int hover) {
    int rad = (r.bottom - r.top) / 2;
    COLORREF bg = on ? (hover ? RGB(96, 168, 246) : C_ACCENT)
                     : (hover ? RGB(50, 58, 74) : RGB(38, 45, 59));
    aa_round_rect(dc, r, rad, bg, bg, C_PANEL);
    int kn = (r.bottom - r.top) - 8;
    int x = on ? (r.right - 4 - kn) : (r.left + 4);
    RECT kr = {x, r.top + 4, x + kn, r.bottom - 4};
    aa_round_rect(dc, kr, kn / 2, RGB(250, 251, 253), RGB(250, 251, 253), bg);
}

/* 多行输入框的高度：按内容行数算（长行按宽度折行），最高 240 再往上就滚动 */
static int bs_ml_h(BSheet *s, int cw) {
    int lines = 1, col = 0;
    for (const wchar_t *p = s->buf1; p && *p; p++) {
        if (*p == L'\r') continue;
        if (*p == L'\n') { lines++; col = 0; continue; }
        col += (*p < 0x2E80) ? 8 : 15;
        if (col > cw - 8) { lines++; col = 0; }
    }
    int h = lines * 19 + 12;
    if (h < 38) h = 38;
    if (h > 240) h = 240;
    return h;
}

/* 计算布局；返回值就是卡片应有的高度（doMove 时顺带摆好子控件） */
static int bs_layout(BSheet *s, HDC dc, int doMove) {
    int pad = 22, cw = s->w - pad * 2, y = 18;
    s->rcTitle = (RECT){pad, y, pad + cw, y + 30};
    y += 34;
    if (s->kind <= 1) {
        int bh = bs_measure(dc, s->body, cw);
        s->rcBody = (RECT){pad, y, pad + cw, y + bh};
        y += bh + 18;
    } else if (s->kind == 2) {
        s->rcHint1 = (RECT){pad, y, pad + cw, y + 20};
        y += 26;
        int ih = bs_ml_h(s, cw);         /* 值里有换行也能完整看见，太高就滚动 */
        s->rcIn1 = (RECT){pad, y, pad + cw, y + ih};
        y += ih + 20;
    } else if (s->kind == 3) {
        s->rcHint1 = (RECT){pad, y, pad + cw, y + 20};
        y += 26;
        s->rcIn1 = (RECT){pad, y, pad + cw, y + 38};
        y += 38 + 16;
        s->rcHint2 = (RECT){pad, y, pad + cw, y + 20};
        y += 26;
        s->rcIn2 = (RECT){pad, y, pad + cw, y + 38};
        y += 38 + 22;
    } else if (s->kind == 4) {
        s->rcSw1 = (RECT){pad, y, pad + cw, y + 84};
        s->rcSw2 = (RECT){pad, y + 94, pad + cw, y + 178};
        y += 178 + 16;
    } else {
        s->rcBody = (RECT){pad, y, pad + cw, y + 6 * 23};
        int wln1 = bs_text_w(dc, L"Gitee仓库") + 3, wln2 = bs_text_w(dc, L"GitHub仓库") + 3;
        s->rcL1 = (RECT){pad, y + 6 * 23 + 6, pad + wln1, y + 6 * 23 + 30};
        s->rcL2 = (RECT){pad + wln1 + 26, y + 6 * 23 + 6, pad + wln1 + 26 + wln2, y + 6 * 23 + 30};
        y += 6 * 23 + 40;
    }
    s->rcBtn = (RECT){pad + cw - 128, y, pad + cw, y + 38};
    int two = (s->kind != 4 && s->kind != 5);
    RECT rn = {s->rcBtn.left - 10 - 92, y, s->rcBtn.left - 10, y + 38};
    s->rcBtn2 = rn;
    s->h = y + 38 + 20;
    if (doMove) {
        if (s->e1) MoveWindow(s->e1, s->rcIn1.left + 1, s->rcIn1.top + 6,
                              s->rcIn1.right - s->rcIn1.left - 2,
                              s->rcIn1.bottom - s->rcIn1.top - 12, TRUE);
        if (s->e2) MoveWindow(s->e2, s->rcIn2.left + 1, s->rcIn2.top + 6,
                              s->rcIn2.right - s->rcIn2.left - 2, 26, TRUE);
        if (s->bOk) MoveWindow(s->bOk, s->rcBtn.left, s->rcBtn.top,
                               s->rcBtn.right - s->rcBtn.left, 38, TRUE);
        if (s->bNo && two) MoveWindow(s->bNo, rn.left, rn.top, rn.right - rn.left, 38, TRUE);
    }
    return s->h;
}

/* 设置/关于里点一下就生效的动作 */
static void bs_apply_switch(BSheet *s, int which) {
    if (!s) return;
    if (which == 1) {
        g_autoName = s->sw1;
        save_settings();
        if (g_autoName) apply_auto_name();
        else if (g_fileBase[0]) SetWindowTextW(hName, g_fileBase);
    } else {
        g_expandAll = s->sw2;
        g_rowBase = 0;
        save_settings();
        rows_refresh();
        if (hTree) InvalidateRect(hTree, NULL, FALSE);
    }
}


/* ---------------- 左侧文本框的自绘滚动条（和中间 NBT 树同一套观感，不用系统白条） ---------------- */
static void sbar_metrics(int *total, int *vis, int *first) {
    RECT rc;
    GetClientRect(hTbar, &rc);
    HDC dc = GetDC(hTbar);
    HGDIOBJ o = SelectObject(dc, fBody);
    TEXTMETRICW tm;
    memset(&tm, 0, sizeof(tm));
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, o);
    ReleaseDC(hTbar, dc);
    g_lineH = tm.tmHeight + tm.tmExternalLeading;
    if (g_lineH < 8) g_lineH = 18;
    *total = (int)SendMessageW(hText, EM_GETLINECOUNT, 0, 0);
    *first = (int)SendMessageW(hText, EM_GETFIRSTVISIBLELINE, 0, 0);
    *vis = rc.bottom / g_lineH + 1;
    if (*vis < 3) *vis = 3;
}

/* 算出滑块的矩形；range 返回滑块能走的像素范围 */
static void sbar_geom(RECT *bar, int *nv, int *total, int *vis, int *first, int *range) {
    RECT rc;
    GetClientRect(hTbar, &rc);
    sbar_metrics(total, vis, first);
    *nv = (*total > *vis + 1);
    bar->left = bar->right = bar->top = bar->bottom = 0;
    *range = 1;
    if (!*nv) return;
    int H = rc.bottom;
    if (H < 20) { *nv = 0; return; }
    int bh = H * (*vis) / (*total);
    if (bh < 36) bh = 36;
    if (bh > H) bh = H;
    *range = H - bh;
    if (*range < 1) *range = 1;
    int maxf = *total - *vis;
    if (maxf < 1) maxf = 1;
    int pos = (int)((long long)*range * (*first) / maxf);
    if (pos < 0) pos = 0;
    if (pos > *range) pos = *range;
    bar->left = 3;
    bar->right = rc.right - 3;
    bar->top = pos;
    bar->bottom = pos + bh;
}

static void sbar_drag_to(int my) {
    RECT bar; int nv, total, vis, first, range;
    sbar_geom(&bar, &nv, &total, &vis, &first, &range);
    if (!nv) return;
    int maxf = total - vis;
    if (maxf < 1) maxf = 1;
    int pos = my - 3 - g_tbGrab;
    if (pos < 0) pos = 0;
    if (pos > range) pos = range;
    int f = (int)((long long)pos * maxf / range);
    int cur = (int)SendMessageW(hText, EM_GETFIRSTVISIBLELINE, 0, 0);
    if (f != cur) {
        SendMessageW(hText, EM_LINESCROLL, 0, f - cur);
        InvalidateRect(hTbar, NULL, FALSE);
    }
}

static void sbar_refresh(void) {
    if (hTbar) InvalidateRect(hTbar, NULL, FALSE);
}

static LRESULT CALLBACK SbarProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        fill_rc(dc, rc, C_DEEP);
        RECT bar; int nv = 0, total = 0, vis = 0, first = 0, range = 1;
        sbar_geom(&bar, &nv, &total, &vis, &first, &range);
        if (nv && bar.bottom > bar.top + 2) {
            COLORREF c = (g_tbDrag || g_tbHover) ? RGB(140, 156, 188) : RGB(88, 100, 124);
            aa_round_rect(dc, bar, (bar.right - bar.left) / 2, c, c, C_DEEP);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE: {
        if (g_tbDrag) { sbar_drag_to(GET_Y_LPARAM(lp)); return 0; }
        RECT bar; int nv = 0, total = 0, vis = 0, first = 0, range = 1;
        sbar_geom(&bar, &nv, &total, &vis, &first, &range);
        int y = GET_Y_LPARAM(lp);
        int on = nv && y >= bar.top && y < bar.bottom;
        if (on != g_tbHover) { g_tbHover = on; InvalidateRect(h, NULL, FALSE); }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        RECT bar; int nv = 0, total = 0, vis = 0, first = 0, range = 1;
        sbar_geom(&bar, &nv, &total, &vis, &first, &range);
        if (!nv) return 0;
        int y = GET_Y_LPARAM(lp);
        if (y >= bar.top && y < bar.bottom) {
            g_tbDrag = 1;
            g_tbGrab = y - bar.top;
            SetCapture(h);
            InvalidateRect(h, NULL, FALSE);
        } else {
            int maxf = total - vis;
            int step = (y < bar.top) ? -vis : vis;
            if (maxf < vis) step = (y < bar.top) ? -maxf : maxf;
            SendMessageW(hText, EM_LINESCROLL, 0, step);
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (g_tbDrag) { g_tbDrag = 0; ReleaseCapture(); InvalidateRect(h, NULL, FALSE); }
        return 0;
    case WM_CAPTURECHANGED:
        g_tbDrag = 0;
        return 0;
    case WM_MOUSELEAVE:
        if (g_tbHover) { g_tbHover = 0; InvalidateRect(h, NULL, FALSE); }
        return 0;
    case WM_TIMER:
        if (wp == ID_TIMER_TBAR) {
            static int lastFirst = -1;
            int f = (int)SendMessageW(hText, EM_GETFIRSTVISIBLELINE, 0, 0);
            if (f != lastFirst) { lastFirst = f; InvalidateRect(h, NULL, FALSE); }
        }
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

/* 文本框滚轮：框里没有系统滚动条了（美化掉），滚轮得自己转给 EM_LINESCROLL */
static LRESULT CALLBACK TextProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_MOUSEWHEEL) {
        int d = GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
        if (d) {
            SendMessageW(h, EM_LINESCROLL, 0, -d * 3);
            sbar_refresh();
            return 0;
        }
    }
    return CallWindowProcW(g_textOldProc, h, m, wp, lp);
}

static LRESULT CALLBACK SheetProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    BSheet *s = g_bs;
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        if (!s || rc.right <= 0 || rc.bottom <= 0) { EndPaint(h, &ps); return 0; }
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ ob = SelectObject(mem, bmp);
        RECT rz = {0, 0, rc.right, rc.bottom};
        fill_rc(mem, rz, C_BG);                  /* 角外这圈用主窗底色，跟身后背景一致 */
        RECT rr = {1, 1, rc.right - 2, rc.bottom - 2};
        aa_round_rect(mem, rr, 24, C_PANEL, C_LINE, C_BG);

        bs_text(mem, s->title, s->rcTitle, C_TEXT, fTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (s->kind <= 1) {
            bs_text(mem, s->body, s->rcBody, C_DIM, fSmall, DT_LEFT | DT_TOP | DT_WORDBREAK);
        } else if (s->kind == 2 || s->kind == 3) {
            bs_text(mem, s->hint1, s->rcHint1, C_DIM, fSmall, DT_LEFT | DT_TOP | DT_SINGLELINE);
            if (s->kind == 3)
                bs_text(mem, s->hint2, s->rcHint2, C_DIM, fSmall, DT_LEFT | DT_TOP | DT_SINGLELINE);
            RECT b1 = s->rcIn1;
            RECT b2 = s->rcIn2;
            COLORREF e1c = (GetFocus() == s->e1) ? C_ACCENT : C_LINE;
            COLORREF e2c = (GetFocus() == s->e2) ? C_ACCENT : C_LINE;
            aa_round_rect(mem, b1, 13, C_PANEL2, e1c, C_PANEL);
            if (s->kind == 3) aa_round_rect(mem, b2, 13, C_PANEL2, e2c, C_PANEL);
        } else if (s->kind == 4) {
            RECT blk[2] = {s->rcSw1, s->rcSw2};
            const wchar_t *tt[2] = {L"自动识别盒子名字", L"全部展开（大文本慎用）"};
            const wchar_t *dd[2] = {
                L"打开后，输出文件名直接取文本里的 display.Name / CustomName，不用管 TXT 原名；关掉就还原成 TXT 文件名。",
                L"打开后树里的条目一律铺开；一次只铺当前这一段，往下滑自动接着铺，内存不会一次性吃满。"};
            int vv[2] = {s->sw1, s->sw2};
            for (int i = 0; i < 2; i++) {
                aa_round_rect(mem, blk[i], 12, C_PANEL2, C_PANEL2, C_PANEL);
                RECT tr = {blk[i].left + 14, blk[i].top + 11, blk[i].right - 14 - 64, blk[i].top + 33};
                bs_text(mem, tt[i], tr, C_TEXT, fBody, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                RECT dr = {blk[i].left + 14, blk[i].top + 36, blk[i].right - 14 - 64, blk[i].bottom - 8};
                bs_text(mem, dd[i], dr, C_DIM, fSmall, DT_LEFT | DT_TOP | DT_WORDBREAK);
                RECT sr = {blk[i].right - 14 - 52, blk[i].top + (84 - 28) / 2,
                           blk[i].right - 14, blk[i].top + (84 - 28) / 2 + 28};
                bs_switch(mem, sr, vv[i], (s->hover == 1 + i));
            }
        } else {
            RECT rr2 = s->rcBody;
            const wchar_t *ln[6] = {
                L"NBT文本互转结构文件 · 基岩版 NBT 文本 ⇄ .mcstructure",
                L"主作者以及维护：CV彡钻石风伯（快手）",
                L"副作者：Qiqi淇淇不是QQ（快手）",
                L"版本 V2.0 最终版 · 免费开源（MIT License）",
                L"输出：.mcstructure 结构文件 / .mcpack 模组",
                L".mcstructure 只支持 1.21.130 及以下；.mcpack 模组 1.16 及以上都能导入"};
            for (int i = 0; i < 6; i++) {
                RECT r1 = {rr2.left, rr2.top + i * 23, rr2.right, rr2.top + i * 23 + 21};
                bs_text(mem, ln[i], r1, i == 0 ? C_TEXT : C_DIM, i == 0 ? fBody : fSmall,
                        DT_LEFT | DT_TOP | DT_SINGLELINE);
            }
            bs_text(mem, L"Gitee仓库", s->rcL1, s->hover == 11 ? RGB(140, 186, 255) : C_KEY,
                    fSmall, DT_LEFT | DT_TOP | DT_SINGLELINE);
            bs_text(mem, L"GitHub仓库", s->rcL2, s->hover == 12 ? RGB(140, 186, 255) : C_KEY,
                    fSmall, DT_LEFT | DT_TOP | DT_SINGLELINE);
            RECT u1 = {s->rcL1.left, s->rcL1.bottom - 3, s->rcL1.right, s->rcL1.bottom - 2};
            RECT u2 = {s->rcL2.left, s->rcL2.bottom - 3, s->rcL2.right, s->rcL2.bottom - 2};
            fill_rc(mem, u1, s->hover == 11 ? RGB(140, 186, 255) : C_KEY);
            fill_rc(mem, u2, s->hover == 12 ? RGB(140, 186, 255) : C_KEY);
        }

        /* 底部按钮：父窗口自己画、自己判命中，不建子窗口 —— 弹层刚弹出时第一下点击
           不会被“激活窗口”吞掉，也就不存在点了没反应 */
        {
            const wchar_t *oks = s->okTxt[0] ? s->okTxt : L"确定";
            int hov = (s->bhov == 1), pr = (s->press == 1);
            COLORREF bgc = pr ? C_ACCENT2 : (hov ? RGB(92, 166, 246) : C_ACCENT);
            aa_round_rect(mem, s->rcBtn, 13, bgc, bgc, C_PANEL);
            bs_text(mem, oks, s->rcBtn, RGB(255, 255, 255), fBody,
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            if (s->kind != 4 && s->kind != 5) {
                int h2 = (s->bhov == 2), p2 = (s->press == 2);
                COLORREF b2 = p2 ? C_PANEL : (h2 ? RGB(38, 45, 59) : C_PANEL2);
                COLORREF d2 = h2 ? RGB(66, 76, 96) : C_LINE;
                aa_round_rect(mem, s->rcBtn2, 13, b2, d2, C_PANEL);
                bs_text(mem, L"取消", s->rcBtn2, C_TEXT, fBody,
                        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        }

        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!s) return 0;
        POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        int hv = 0;
        if (s->kind == 4) {
            if (PtInRect(&s->rcSw1, p)) hv = 1;
            else if (PtInRect(&s->rcSw2, p)) hv = 2;
        } else if (s->kind == 5) {
            if (PtInRect(&s->rcL1, p)) hv = 11;
            else if (PtInRect(&s->rcL2, p)) hv = 12;
        }
        int bh = 0;
        if (PtInRect(&s->rcBtn, p)) bh = 1;
        else if (s->kind != 4 && s->kind != 5 && PtInRect(&s->rcBtn2, p)) bh = 2;
        if (bh != s->bhov) { s->bhov = bh; InvalidateRect(h, NULL, FALSE); }
        if (hv != s->hover) { s->hover = hv; InvalidateRect(h, NULL, FALSE); }
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && s) {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(h, &p);
            int hand = (s->kind == 4 && (PtInRect(&s->rcSw1, p) || PtInRect(&s->rcSw2, p))) ||
                       (s->kind == 5 && (PtInRect(&s->rcL1, p) || PtInRect(&s->rcL2, p))) ||
                       PtInRect(&s->rcBtn, p) || (s->kind != 4 && s->kind != 5 && PtInRect(&s->rcBtn2, p));
            if (hand) { SetCursor(LoadCursorW(NULL, IDC_HAND)); return TRUE; }
        }
        break;
    case WM_LBUTTONDOWN: {
        if (!s) return 0;
        POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        int bp = 0;
        if (PtInRect(&s->rcBtn, p)) bp = 1;
        else if (s->kind != 4 && s->kind != 5 && PtInRect(&s->rcBtn2, p)) bp = 2;
        if (bp) {
            s->press = bp;
            SetCapture(h);            /* 捕获在弹层自己身上，松开一定回到这里 */
            ui_logf("sheet down btn=%d", bp);
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (!s) return 0;
        POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ui_logf("sheet up at %ld,%ld kind=%d inOk=%d inNo=%d", (long)p.x, (long)p.y, s->kind,
                (int)PtInRect(&s->rcBtn, p), (int)PtInRect(&s->rcBtn2, p));
        if (s->press) { s->press = 0; if (GetCapture() == h) ReleaseCapture(); InvalidateRect(h, NULL, FALSE); }
        /* 兜底：按钮子窗口没吃到这一下时，父层按矩形照样算数 */
        if (s->kind != 4 && s->kind != 5) {
            if (PtInRect(&s->rcBtn, p)) {
                if (s->e1) GetWindowTextW(s->e1, s->buf1, 9215);
                if (s->e2) GetWindowTextW(s->e2, s->buf2, 1023);
                s->result = 1; ui_logf("sheet ok (parent hit)"); DestroyWindow(h); return 0;
            }
            if (PtInRect(&s->rcBtn2, p)) { s->result = 0; ui_logf("sheet cancel (parent hit)"); DestroyWindow(h); return 0; }
        }
        if (s->kind == 4 || s->kind == 5) {
            if (PtInRect(&s->rcBtn, p)) { s->result = 1; ui_logf("sheet close btn"); DestroyWindow(h); return 0; }
        }
        if (s->kind == 4) {
            if (PtInRect(&s->rcSw1, p)) { s->sw1 = s->sw1 ? 0 : 1; bs_apply_switch(s, 1); InvalidateRect(h, NULL, FALSE); }
            else if (PtInRect(&s->rcSw2, p)) { s->sw2 = s->sw2 ? 0 : 1; bs_apply_switch(s, 2); InvalidateRect(h, NULL, FALSE); }
        } else if (s->kind == 5) {
            if (PtInRect(&s->rcL1, p)) ShellExecuteW(h, L"open", GITEE_URL, NULL, NULL, SW_SHOWNORMAL);
            else if (PtInRect(&s->rcL2, p)) ShellExecuteW(h, L"open", GITHUB_URL, NULL, NULL, SW_SHOWNORMAL);
        }
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        SetTextColor((HDC)wp, C_TEXT);
        SetBkColor((HDC)wp, C_PANEL2);
        return (INT_PTR)brPanel2;
    }
    case WM_CTLCOLORSTATIC: {
        /* 被禁用的输入框走这里，不处理就会被系统刷成刺眼的白色 */
        SetTextColor((HDC)wp, C_DIM);
        SetBkColor((HDC)wp, C_PANEL2);
        return (INT_PTR)brPanel2;
    }
    case WM_COMMAND: {
        if (!s) return 0;
        ui_logf("sheet cmd id=%d", (int)LOWORD(wp));
        if (LOWORD(wp) == IDOK) {
            if (s->e1) GetWindowTextW(s->e1, s->buf1, 9215);
            if (s->e2) GetWindowTextW(s->e2, s->buf2, 1023);
            s->result = 1;
            DestroyWindow(h);
            return 0;
        }
        if (LOWORD(wp) == IDCANCEL) { s->result = 0; DestroyWindow(h); return 0; }
        return 0;
    }
    case WM_CLOSE:
        if (s) s->result = 0;
        DestroyWindow(h);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static int bs_run(HWND owner, BSheet *s) {
    if (!s->w) s->w = 520;
    HDC dc0 = GetDC(owner);
    int hgt = bs_layout(s, dc0, 0);
    ReleaseDC(owner, dc0);
    int scrh = GetSystemMetrics(SM_CYSCREEN);
    if (hgt > scrh - 80) hgt = scrh - 80;
    s->h = hgt;
    RECT orc;
    GetWindowRect(owner, &orc);
    int x = orc.left + ((orc.right - orc.left) - s->w) / 2;
    int y = orc.top + ((orc.bottom - orc.top) - s->h) / 2;
    if (y < orc.top + 40) y = orc.top + 40;
    g_bs = s;
    /* 上一步的右键菜单/拖动可能还捏着鼠标捕获，不清掉弹层就收不到点击 */
    if (g_uiLog) { fclose(g_uiLog); g_uiLog = NULL; }
    {
        char lp[MAX_PATH], tmp[MAX_PATH];
        tmp[0] = 0;
        if (GetTempPathA(MAX_PATH, tmp)) {
            snprintf(lp, sizeof lp, "%snbt_ui.log", tmp);
            g_uiLog = fopen(lp, "w");
        }
    }
    ui_logf("--- sheet open kind=%d owner=%p", s->kind, (void *)owner);
    if (GetCapture()) { ui_logf("release stale capture %p", (void *)GetCapture()); ReleaseCapture(); }
    HWND h = CreateWindowExW(WS_EX_CONTROLPARENT | WS_EX_TOPMOST, L"McSheet", L"", WS_POPUP | WS_CLIPCHILDREN,
                             x, y, s->w, s->h, owner, NULL, NULL, NULL);
    if (!h) { g_bs = NULL; ui_logf("create failed"); return 0; }
    ui_logf("sheet hwnd=%p at %d,%d %dx%d", (void *)h, x, y, s->w, s->h);
    s->win = h;
    HRGN rgn = CreateRoundRectRgn(0, 0, s->w + 1, s->h + 1, 60, 60);
    if (rgn) SetWindowRgn(h, rgn, FALSE);

    if (s->kind == 2 || s->kind == 3) {
        DWORD es = WS_CHILD | WS_VISIBLE | WS_TABSTOP;
        /* 改值：多行框（回车换行、上下滚动、自动增高），值里带 \r\n\t 也不会被吃掉 */
        if (s->kind == 2) es |= ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL;
        else es |= ES_AUTOHSCROLL;
        s->e1 = CreateWindowExW(0, L"EDIT", s->buf1, es,
                                0, 0, 0, 0, h, (HMENU)(INT_PTR)2001, NULL, NULL);
        s->buf1[9215] = 0;
        SendMessageW(s->e1, WM_SETFONT, (WPARAM)fBody, TRUE);
        SendMessageW(s->e1, EM_SETLIMITTEXT, 9200, 0);
        SetWindowTextW(s->e1, s->buf1);
        { DWORD mg = 8; SendMessageW(s->e1, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(mg, mg)); }
        if (s->kind == 3) {
            s->e2 = CreateWindowExW(0, L"EDIT", s->buf2, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                    0, 0, 0, 0, h, (HMENU)(INT_PTR)2002, NULL, NULL);
            s->buf2[1023] = 0;
            SendMessageW(s->e2, WM_SETFONT, (WPARAM)fBody, TRUE);
            SetWindowTextW(s->e2, s->buf2);
            { DWORD mg = 8; SendMessageW(s->e2, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(mg, mg)); }
            if (s->dis1) EnableWindow(s->e1, FALSE);
        }
    }
    /* 按钮不建子窗口：父层自绘 + 父层命中，彻底避开“第一下点击被激活吞掉” */
    wcsncpy(s->okTxt, s->kind == 4 || s->kind == 5 ? L"关闭"
             : (s->kind == 1 && s->okText ? L"删掉" : L"确定"), 23);
    s->bOk = NULL;
    s->bNo = NULL;
    {
        HDC dcm = GetDC(h);
        bs_layout(s, dcm, 1);
        ReleaseDC(h, dcm);
    }

    ShowWindow(h, SW_SHOW);
    BringWindowToTop(h);
    SetForegroundWindow(h);
    SetActiveWindow(h);
    if (s->e1) {
        SetFocus(s->e1);
        SendMessageW(s->e1, EM_SETSEL, -1, -1);   /* 光标落到末尾，不默认全选 */
    } else if (s->e2) {
        SetFocus(s->e2);
        SendMessageW(s->e2, EM_SETSEL, -1, -1);
    } else if (s->bOk) {
        SetFocus(s->bOk);        /* 没有输入框时把焦点给主按钮，回车/Esc 都能用 */
    } else {
        SetFocus(h);
    }
    MSG msg;
    int gr;
    while (IsWindow(h) && (gr = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
            HWND f = GetFocus();
            int inEdit = (f && (f == s->e1 || f == s->e2));
            if (msg.wParam == VK_ESCAPE) {
                if (!inEdit) { ui_logf("esc -> cancel"); s->result = 0; DestroyWindow(h); continue; }
            } else if (msg.wParam == VK_RETURN && !inEdit) {
                if (s->e1) GetWindowTextW(s->e1, s->buf1, 9215);
                if (s->e2) GetWindowTextW(s->e2, s->buf2, 1023);
                ui_logf("enter -> ok");
                s->result = 1;
                DestroyWindow(h);
                continue;
            }
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && s->e1 &&
            (GetWindowLongW(s->e1, GWL_STYLE) & ES_MULTILINE) && GetFocus() == s->e1) {
            TranslateMessage(&msg);              /* 多行框里回车就是换行 */
            DispatchMessageW(&msg);
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB && s->e1 && GetFocus() == s->e1 &&
            (GetWindowLongW(s->e1, GWL_STYLE) & ES_MULTILINE)) {
            SendMessageW(s->e1, EM_REPLACESEL, TRUE, (LPARAM)L"\t");   /* Tab 直接当字符打进去 */
            continue;
        }
        int mine = (msg.hwnd == h || (msg.hwnd && IsChild(h, msg.hwnd)));
        if (mine && IsDialogMessageW(h, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    ui_logf("--- sheet closed result=%d", s->result);
    if (g_uiLog) { fclose(g_uiLog); g_uiLog = NULL; }
    g_bs = NULL;
    if (IsWindow(owner)) InvalidateRect(owner, NULL, FALSE);
    return s->result;
}

/* 弹层开着时主窗被拖动/缩放：弹层跟着走，保证一直居中 */
static void bs_fit(void) {
    if (!g_bs || !g_bs->win || !hWnd) return;
    BSheet *s = g_bs;
    RECT orc;
    if (!GetWindowRect(hWnd, &orc)) return;
    int x = orc.left + ((orc.right - orc.left) - s->w) / 2;
    int y = orc.top + ((orc.bottom - orc.top) - s->h) / 2;
    if (y < orc.top + 40) y = orc.top + 40;
    SetWindowPos(s->win, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

/* ================= 自绘下拉菜单（替掉系统的白色菜单） ================= */
typedef struct {
    int n, cur, hover, result;
    const wchar_t *items[10];
    int w, h;
    RECT rcItem[10];
    HWND win;
    DWORD t0;                       /* 弹出的时刻：刚弹出时的松手事件不算「点外面」 */
} BMenu;
static BMenu *g_bm = NULL;

static void bm_layout(BMenu *m, HDC dc) {
    int pad = 8, ih = 38, wmax = 0;
    for (int i = 0; i < m->n; i++) {
        int w = bs_text_wf(dc, m->items[i], fBody);
        if (w > wmax) wmax = w;
    }
    m->w = wmax + 30 + 46;          /* 左边留勾、右边留够，别让文字顶到圆角外 */
    if (m->w < 268) m->w = 268;
    m->h = pad * 2 + m->n * ih;
    for (int i = 0; i < m->n; i++) {
        m->rcItem[i].left = pad;
        m->rcItem[i].top = pad + i * ih;
        m->rcItem[i].right = m->w - pad;
        m->rcItem[i].bottom = pad + i * ih + ih;
    }
}

static LRESULT CALLBACK MenuProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    BMenu *m = g_bm;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_TIMER:
        if (wp == ID_TIMER_MENU) {
            g_menuA += 45;
            if (g_menuA < 255) {
                SetLayeredWindowAttributes(h, 0, (BYTE)g_menuA, LWA_ALPHA);
            } else {
                KillTimer(h, ID_TIMER_MENU);
                LONG exm = GetWindowLongW(h, GWL_EXSTYLE);
                SetWindowLongW(h, GWL_EXSTYLE, exm & ~WS_EX_LAYERED);
                RedrawWindow(h, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE);
            }
            return 0;
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        if (!m || rc.right <= 0) { EndPaint(h, &ps); return 0; }
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ ob = SelectObject(mem, bmp);
        RECT rz = {0, 0, rc.right, rc.bottom};
        fill_rc(mem, rz, C_BG);
        RECT rr = {1, 1, rc.right - 2, rc.bottom - 2};
        aa_round_rect(mem, rr, 13, C_PANEL, C_LINE, C_BG);
        for (int i = 0; i < m->n; i++) {
            RECT it = m->rcItem[i];
            if (i == m->hover) {
                RECT ih = {it.left + 4, it.top + 3, it.right - 4, it.bottom - 3};
                aa_round_rect(mem, ih, 10, C_PANEL2, C_PANEL2, C_PANEL);
            }
            RECT tx = {it.left + 26, it.top, it.right - 10, it.bottom};
            bs_text(mem, m->items[i], tx, (i == m->cur) ? C_TEXT : RGB(200, 208, 222), fBody,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            if (i == m->cur) {
                RECT ck = {it.left + 6, it.top, it.left + 24, it.bottom};
                bs_text(mem, L"\x2713", ck, C_ACCENT, fBody, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            }
        }
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!m) return 0;
        POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        int hv = -1;
        for (int i = 0; i < m->n; i++) if (PtInRect(&m->rcItem[i], p)) hv = i;
        if (hv != m->hover) { m->hover = hv; InvalidateRect(h, NULL, FALSE); }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (!m) return 0;
        POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        RECT cr;
        GetClientRect(h, &cr);
        for (int i = 0; i < m->n; i++) {
            if (PtInRect(&m->rcItem[i], p)) { m->result = i + 1; DestroyWindow(h); return 0; }
        }
        if (!PtInRect(&cr, p)) {
            if (GetTickCount() - m->t0 < 300) return 0;   /* 刚弹出来的那次松手，别当成点外面 */
            m->result = 0; DestroyWindow(h); return 0;
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (!m) return 0;
        if (wp == VK_ESCAPE) { m->result = 0; DestroyWindow(h); return 0; }
        if (wp == VK_DOWN) { m->hover = (m->hover + 1) % m->n; InvalidateRect(h, NULL, FALSE); return 0; }
        if (wp == VK_UP) { m->hover = (m->hover + m->n - 1) % m->n; InvalidateRect(h, NULL, FALSE); return 0; }
        if (wp == VK_RETURN && m->hover >= 0) { m->result = m->hover + 1; DestroyWindow(h); return 0; }
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* (x,y) 是相对 owner 客户区的坐标 */
static int bs_menu(HWND owner, const wchar_t **items, int n, int cur, int x, int y, int rx) {
    if (n <= 0 || n > 10) return 0;
    BMenu m;
    memset(&m, 0, sizeof(m));
    m.n = n; m.cur = cur; m.hover = -1;
    for (int i = 0; i < n; i++) m.items[i] = items[i];
    HDC dc0 = GetDC(owner);
    bm_layout(&m, dc0);
    ReleaseDC(owner, dc0);
    POINT pt = {x, y};
    ClientToScreen(owner, &pt);
    if (rx >= 0) {                     /* 贴着按钮右边缘展开，别往左飘 */
        POINT rp = {rx, 0};
        ClientToScreen(owner, &rp);
        pt.x = rp.x - m.w;
    }
    int vw = GetSystemMetrics(SM_CXSCREEN), vh = GetSystemMetrics(SM_CYSCREEN);
    if (pt.x + m.w > vw - 8) pt.x = vw - 8 - m.w;
    if (pt.x < 8) pt.x = 8;
    if (pt.y + m.h > vh - 8) pt.y = pt.y - m.h - 34;
    if (pt.y < 8) pt.y = 8;
    g_bm = &m;
    m.t0 = GetTickCount();
    m.win = CreateWindowExW(WS_EX_LAYERED, L"McMenu", L"", WS_POPUP,
                            pt.x, pt.y, m.w, m.h, owner, NULL, NULL, NULL);
    if (!m.win) { g_bm = NULL; return 0; }
    {   /* 跟主窗口一样淡入一次：96 → 255，别硬邦邦地突然出现 */
        LONG exs = GetWindowLongW(m.win, GWL_EXSTYLE);
        if (exs & WS_EX_LAYERED) {
            g_menuA = 96;
            SetLayeredWindowAttributes(m.win, 0, 96, LWA_ALPHA);
            SetTimer(m.win, ID_TIMER_MENU, 16, NULL);
        }
    }
    HRGN mrgn = CreateRoundRectRgn(0, 0, m.w + 1, m.h + 1, 36, 36);
    if (mrgn) SetWindowRgn(m.win, mrgn, FALSE);
    g_menuWin = (void *)m.win;
    ShowWindow(m.win, SW_SHOW);
    SetWindowPos(m.win, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetFocus(m.win);
    SetCapture(m.win);      /* 点菜单以外的地方直接收起，别让它落到主窗按钮上 */
    MSG msg;
    while (IsWindow(m.win) && GetMessageW(&msg, NULL, 0, 0) > 0) {
        int mine = (msg.hwnd == m.win || (msg.hwnd && IsChild(m.win, msg.hwnd)));
        /* 键盘消息不要交给 IsDialogMessageW：它会把 Esc 吞成 IDCANCEL，菜单就关不掉了 */
        if (mine && msg.message != WM_KEYDOWN && IsDialogMessageW(m.win, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_bm = NULL;
    g_menuWin = NULL;
    /* 菜单握着鼠标捕获，菜单没了必须交还，否则紧接着弹出的确认框收不到点击 */
    while (GetCapture()) ReleaseCapture();
    ui_logf("menu pick=%d", m.result);
    if (IsWindow(owner)) {
        SetForegroundWindow(owner);
        InvalidateRect(owner, NULL, FALSE);
    }
    return m.result;
}

/* 提示 / 确认：替掉 MessageBoxW */
static int ui_msg(HWND owner, const wchar_t *text, const wchar_t *title, UINT flags) {
    BSheet s;
    memset(&s, 0, sizeof(s));
    s.kind = (flags & MB_YESNO) ? 1 : 0;
    s.okText = (flags & MB_YESNO) ? 1 : 0;
    s.w = 520;
    wcsncpy(s.title, title ? title : L"提示", 79);
    wcsncpy(s.body, text ? text : L"", 1023);
    bs_run(owner, &s);
    if (s.kind == 1) return s.result ? IDYES : IDNO;
    return IDOK;
}

static int ui_value(HWND owner, const wchar_t *hint, const char *cur, char *out, size_t cap) {
    BSheet s;
    memset(&s, 0, sizeof(s));
    s.kind = 2;
    s.w = 520;
    wcsncpy(s.title, L"改这个值", 79);
    wcsncpy(s.hint1, hint ? hint : L"", 219);
    if (cur && *cur) {
        wchar_t *w = u2w(cur);
        if (w) { wcsncpy(s.buf1, w, 9215); free(w); }
    }
    if (!bs_run(owner, &s)) return 0;
    char *u = w2u(s.buf1);
    snprintf(out, cap, "%s", u ? u : "");
    free(u);
    return 1;
}

static int ui_add(HWND owner, int isList, char *key, size_t kcap, char *val, size_t vcap) {
    BSheet s;
    memset(&s, 0, sizeof(s));
    s.kind = 3;
    s.w = 520;
    s.dis1 = isList;
    wcsncpy(s.title, L"加一项", 79);
    wcsncpy(s.hint1, isList ? L"名字（列表里不用填）" : L"名字", 219);
    wcsncpy(s.hint2, L"值（SNBT：1b / 64 / \"文字\" / [1,2] / {a:1b}）", 219);
    if (key && *key) { wchar_t *w = u2w(key); if (w) { wcsncpy(s.buf1, w, 1023); free(w); } }
    if (val && *val) { wchar_t *w = u2w(val); if (w) { wcsncpy(s.buf2, w, 1023); free(w); } }
    if (isList) wcsncpy(s.buf1, L"", 1023);
    if (!bs_run(owner, &s)) return 0;
    char *u1 = w2u(s.buf1), *u2 = w2u(s.buf2);
    snprintf(key, kcap, "%s", u1 ? u1 : "");
    snprintf(val, vcap, "%s", u2 ? u2 : "");
    free(u1); free(u2);
    return 1;
}

static void ui_settings(HWND owner) {
    BSheet s;
    memset(&s, 0, sizeof(s));
    s.kind = 4;
    s.w = 520;
    wcsncpy(s.title, L"设置", 79);
    s.sw1 = g_autoName ? 1 : 0;
    s.sw2 = g_expandAll ? 1 : 0;
    bs_run(owner, &s);
}

static void ui_about(HWND owner) {
    BSheet s;
    memset(&s, 0, sizeof(s));
    s.kind = 5;
    s.w = 520;
    wcsncpy(s.title, L"关于", 79);
    bs_run(owner, &s);
}

/* ---------------- 窗口过程 ---------------- */
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_bm && g_bm->win) {
        if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
            HWND bh = g_bm->win;
            g_menuWin = NULL;
            DestroyWindow(bh);
            return 0;
        }
        if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_COMMAND) {
            HWND bh = g_bm->win;
            g_menuWin = NULL;
            DestroyWindow(bh);
            return 0;
        }
    }
    if (g_bs && g_bs->win) {
        /* 弹层开着时：主窗照样能拖标题栏，但别让底下的按钮被点到 */
        if (msg == WM_COMMAND) return 0;
        if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK ||
            msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP) return 0;
    }
    switch (msg) {
    case WM_KEYDOWN:
        if (GetKeyState(VK_CONTROL) & 0x8000) {
            if (wp == 'Z') { do_undo(); return 0; }
            if (wp == 'Y') { do_redo(); return 0; }
        }
        break;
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

        hModeText = make_btn(hwnd, L"功能：文本 → 结构文件 ▾", ID_MODE_TEXT, 1, C_BG);
        hModeStruct = NULL;   /* 两个模式按钮合成一个「功能」下拉 */
        hOpen = make_btn(hwnd, L"打开文本", ID_OPEN, 0, C_PANEL);
        hPaste = make_btn(hwnd, L"粘贴", ID_PASTE, 0, C_PANEL);
        hSample = make_btn(hwnd, L"示例", ID_SAMPLE, 0, C_PANEL);
        hClear = make_btn(hwnd, L"清空", ID_CLEAR, 0, C_PANEL);
        hText = CreateWindowExW(0, L"EDIT", L"",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE |
                                ES_AUTOVSCROLL | ES_WANTRETURN | ES_NOHIDESEL,
                                0, 0, 0, 0, hwnd, (HMENU)ID_TEXT, NULL, NULL);
        /* 不要系统那条白条了：滚动条自己画在右边（hTbar），滚轮由 TextProc 转发 */
        g_textOldProc = (WNDPROC)SetWindowLongPtrW(hText, GWLP_WNDPROC, (LONG_PTR)TextProc);
        hTbar = CreateWindowExW(0, L"McSbar", L"", WS_CHILD | WS_VISIBLE,
                                0, 0, 0, 0, hwnd, (HMENU)ID_TBAR, NULL, NULL);
        if (hTbar) SetTimer(hTbar, ID_TIMER_TBAR, 250, NULL);
        hTree = CreateWindowExW(0, L"McTreeView", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                0, 0, 0, 0, hwnd, (HMENU)ID_TREE, NULL, NULL);
        hName = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                0, 0, 0, 0, hwnd, (HMENU)ID_NAME, NULL, NULL);
        hExt = CreateWindowW(L"STATIC", L".mcstructure", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                             0, 0, 0, 0, hwnd, NULL, NULL, NULL);
        hGen = make_btn(hwnd, L"生成结构文件", ID_GEN, 1, C_PANEL);
        hBatch = make_btn(hwnd, L"批量生成（多选文本）", ID_BATCH, 0, C_PANEL);
        hPack = make_btn(hwnd, L"导出为 .mcpack 模组", ID_PACK, 0, C_PANEL);
        hPackBatch = make_btn(hwnd, L"多选合成一个模组（.mcpack）", ID_PACK_BATCH, 0, C_PANEL);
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
    case WM_MOVE:
        if (g_bs && g_bs->win) bs_fit();
        return 0;
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) return 0;    /* 最小化时不排布局，省一次整窗重绘 */
        layout(hwnd);
        if (g_bs && g_bs->win) bs_fit();
        InvalidateRect(hwnd, NULL, FALSE);     /* 背景在 WM_ERASEBKGND 里已经填过，不必再擦一次 */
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
        } else if (wp == ID_TIMER_FADE) {
            /* 按时间算平滑曲线（smoothstep），不是死板地线性加 42：
               前 100ms 只亮一点点，中间带起来，最后再慢慢收住，视觉上就不“啪”一下了 */
            DWORD dt = GetTickCount() - g_fadeT0;
            if (dt > 1150) dt = 1150;
            double u = (double)dt / 1150.0;
            /* smootherstep：起步和收尾都压得更缓，中段才起来，看着是"浮出来"而不是"亮一下" */
            double e = u * u * u * (u * (u * 6.0 - 15.0) + 10.0);
            int a = (int)(2.0 + 253.0 * e + 0.5);
            g_fadeA = a;
            if (a < 255) {
                SetLayeredWindowAttributes(hwnd, 0, (BYTE)a, LWA_ALPHA);
            } else {
                KillTimer(hwnd, ID_TIMER_FADE);
                LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
                SetWindowLongW(hwnd, GWL_EXSTYLE, ex & ~WS_EX_LAYERED);
                RedrawWindow(hwnd, NULL, NULL,
                             RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW | RDW_ERASE);
            }
        }
        return 0;
    case WM_DROPFILES: {
        wchar_t path[MAX_PATH];
        HDROP drop = (HDROP)wp;
        if (DragQueryFileW(drop, 0, path, MAX_PATH)) {
            size_t L = wcslen(path);
            if (L > 12 && _wcsicmp(path + L - 12, L".mcstructure") == 0) {
                set_mode(1);          /* 走正规切换：备份左边文本和文件名，再进结构模式 */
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
                g_txtNameSaved[0] = 0;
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
            SetWindowTextW(hName, L"");     /* 清空时名字一起清掉，别留上一次的 */
            InvalidateRect(hTree, NULL, FALSE);
            SetWindowTextW(hStatus, L"已清空");
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case ID_ABOUT:
            ui_about(hwnd);
            return 0;
        case ID_GEN:
            if (g_modeEdit) do_save_text();
            else if (g_modePack) do_generate_pack();
            else do_generate();
            return 0;
        case ID_SET:
            ui_settings(hwnd);
            return 0;
        case ID_PACK: do_generate_pack(); return 0;
        case ID_PACK_BATCH: do_batch_pack(); return 0;
        case ID_BATCH:
            if (g_modeEdit) do_generate();
            else if (g_modePack) do_batch_pack();
            else do_batch();
            return 0;
        case ID_MODE_TEXT: {
            /* 一个「功能」按钮：点开列出三项，选完按钮上显示当前功能 */
            static const wchar_t *mi[3] = {L"文本 → 结构文件", L"结构文件 → NBT 文本",
                                           L"NBT 编辑器（点值改、加/删）"};
            int cur = g_mode == 1 ? 1 : (g_modeEdit ? 2 : 0);
            RECT br; GetWindowRect(hModeText, &br);
            POINT p2 = {br.left, br.bottom + 4};
            ScreenToClient(hwnd, &p2);
            int cmd = bs_menu(hwnd, mi, 3, cur, p2.x, p2.y, p2.x + (br.right - br.left));
            if (cmd == 1) set_mode(0);
            else if (cmd == 2) set_mode(1);
            else if (cmd == 3) set_mode(2);
            return 0;
        }
        case ID_MODE_STRUCT:
            set_mode(1);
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
        if (g_tdc) {
            if (g_tbmp) SelectObject(g_tdc, g_told);
            if (g_tbmp) DeleteObject(g_tbmp);
            DeleteDC(g_tdc);
            g_tdc = NULL; g_tbmp = NULL; g_tw = g_th = 0;
        }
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
    int idx = y / ROWH - g_rowBase;
    if (idx < 0 || idx >= g_nrows) return;
    Row *r = &g_rows[idx];
    mx += g_hscroll;
    int x0 = 10 + r->depth * 16;
    if (r->hasKids && mx >= x0 - 6 && mx <= x0 + 18) {
        open_set(r->path, !r->open);
        closed_set(r->path, r->open);
        rows_refresh();
        InvalidateRect(hTree, NULL, FALSE);
        return;
    }
    if (r->isValue && mx >= r->vx - 10) { do_edit_row(r); return; }
    /* 点空白/键名也给出反馈：把这一行标成选中，免得用户以为没反应 */
    g_selRow = g_rowBase + idx;
    InvalidateRect(hTree, NULL, FALSE);
}

static LRESULT CALLBACK TreeSub(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (g_menuWin && (m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN)) {
        HWND bh = (HWND)g_menuWin;
        g_menuWin = NULL;
        if (IsWindow(bh)) DestroyWindow(bh);
        return 0;
    }
    if (m == WM_LBUTTONDOWN) {
        int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
        if (tree_sbar_press(h, mx, my)) return 0;   /* 点在滚动条上就别碰行 */
        SetFocus(h);
        tree_click(mx, my);
        return 0;
    }
    if (m == WM_RBUTTONDOWN || m == WM_RBUTTONUP) {
        if (tree_sbar_hit(h, GET_X_LPARAM(lp), GET_Y_LPARAM(lp))) return 0;
    }
    if (m == WM_LBUTTONDBLCLK) {
        int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
        if (tree_sbar_hit(h, mx, my)) return 0;
        tree_click(mx, my);
        return 0;
    }
    if (m == WM_MOUSEMOVE) {
        int mx = GET_X_LPARAM(lp), my = GET_Y_LPARAM(lp);
        if (g_sbDrag) { tree_sbar_drag(h, mx, my); return 0; }
        tree_sbar_hover(h, mx, my);
        if (tree_sbar_hit(h, mx, my)) return 0;   /* 鼠标在滚动条上，别去高亮行 */
    } else if (m == WM_LBUTTONUP) {
        if (g_sbDrag) { tree_sbar_commit(h); g_sbDrag = 0; ReleaseCapture(); return 0; }
    } else if (m == WM_CAPTURECHANGED) {
        if (g_sbDrag) { tree_sbar_commit(h); g_sbDrag = 0; InvalidateRect(h, NULL, FALSE); }
    } else if (m == WM_MOUSELEAVE) {
        if (g_sbHover) { g_sbHover = 0; InvalidateRect(h, NULL, FALSE); }
    }
    if (m == WM_SETCURSOR) {
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(h, &p);
        if (tree_sbar_hit(h, p.x, p.y)) {
            SetCursor(LoadCursor(NULL, IDC_ARROW));
            return TRUE;
        }
        int y = p.y + g_scroll - 6;
        int idx = y / ROWH - g_rowBase;
        int hand = 0;
        if (idx >= 0 && idx < g_nrows) {
            Row *r = &g_rows[idx];
            if (r->isValue && p.x + g_hscroll >= r->vx - 10) hand = 1;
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

    /* Beta：自绘弹层窗口类 */
    WNDCLASSEXW sc;
    ZeroMemory(&sc, sizeof(sc));
    sc.cbSize = sizeof(sc);
    sc.lpfnWndProc = SheetProc;
    sc.hInstance = hInst;
    sc.lpszClassName = L"McSheet";
    sc.hCursor = LoadCursor(NULL, IDC_ARROW);
    sc.style = CS_DBLCLKS;
    RegisterClassExW(&sc);

    /* 文本框右侧的自绘滚动条 */
    WNDCLASSEXW ec;
    ZeroMemory(&ec, sizeof(ec));
    ec.cbSize = sizeof(ec);
    ec.lpfnWndProc = SbarProc;
    ec.hInstance = hInst;
    ec.lpszClassName = L"McSbar";
    ec.hCursor = LoadCursor(NULL, IDC_ARROW);
    ec.style = CS_DBLCLKS;
    RegisterClassExW(&ec);

    WNDCLASSEXW mc;
    ZeroMemory(&mc, sizeof(mc));
    mc.cbSize = sizeof(mc);
    mc.lpfnWndProc = MenuProc;
    mc.hInstance = hInst;
    mc.lpszClassName = L"McMenu";
    mc.hCursor = LoadCursor(NULL, IDC_ARROW);
    mc.style = CS_DBLCLKS;
    RegisterClassExW(&mc);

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
    /* 显示窗口：先显示、再把整块界面一次性画完。
       不能用 AnimateWindow 做淡入——它抓的是“还没画过”的窗口，淡出来会是一整片黑，
       而且之后不再补画。这里直接显示 + 同步全量重绘，稳妥。 */
    ShowWindow(hwnd, show ? show : SW_SHOWNORMAL);
    RedrawWindow(hwnd, NULL, NULL,
                 RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW | RDW_ERASE);
    UpdateWindow(hwnd);
    /* 启动淡入：先确保界面已经完整画出来（上面刚做过），再临时挂分层做 200ms 透明度渐变，
       渐完立刻撤掉分层样式——分层常驻会让后续拖动变卡，所以只在启动这一瞬用。 */
    g_fadeA = 2;           /* 近乎全透明起，1150ms smootherstep 渐显，起收都缓，柔和不生硬 */
    g_fadeT0 = GetTickCount();
    if (SetLayeredWindowAttributes(hwnd, 0, 2, LWA_ALPHA)) {
        LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
        SetWindowLongW(hwnd, GWL_EXSTYLE, ex | WS_EX_LAYERED);
        SetLayeredWindowAttributes(hwnd, 0, 2, LWA_ALPHA);
        SetTimer(hwnd, ID_TIMER_FADE, 16, NULL);   /* 16ms 一帧，曲线才顺 */
    }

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
