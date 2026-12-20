/* core.c —— NBT 文本 <-> .mcstructure 核心（纯 C，无外部依赖）
 * 与 HTML 版的解析/生成逻辑保持一致。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <time.h>
#include <stdarg.h>

/* ---------------- 内存缓冲 ---------------- */
typedef struct { unsigned char *p; size_t n, cap; } Buf;

static void buf_need(Buf *b, size_t k) {
    if (b->n + k <= b->cap) return;
    size_t cap = b->cap ? b->cap : 64;
    while (cap < b->n + k) cap *= 2;
    b->p = (unsigned char *)realloc(b->p, cap);
    b->cap = cap;
}
static void b_u8(Buf *b, int v) { buf_need(b, 1); b->p[b->n++] = (unsigned char)(v & 255); }
static void b_i16(Buf *b, int v) { buf_need(b, 2); b->p[b->n++] = (unsigned char)(v & 255); b->p[b->n++] = (unsigned char)((v >> 8) & 255); }
static void b_i32(Buf *b, int32_t v) { buf_need(b, 4); for (int i = 0; i < 4; i++) b->p[b->n++] = (unsigned char)((v >> (8 * i)) & 255); }
static void b_i64(Buf *b, int64_t v) { buf_need(b, 8); uint64_t u = (uint64_t)v; for (int i = 0; i < 8; i++) { b->p[b->n++] = (unsigned char)(u & 255); u >>= 8; } }
static void b_f32(Buf *b, float v) { uint32_t u; memcpy(&u, &v, 4); buf_need(b, 4); for (int i = 0; i < 4; i++) b->p[b->n++] = (unsigned char)((u >> (8 * i)) & 255); }
static void b_f64(Buf *b, double v) { uint64_t u; memcpy(&u, &v, 8); buf_need(b, 8); for (int i = 0; i < 8; i++) b->p[b->n++] = (unsigned char)((u >> (8 * i)) & 255); }
static void b_str(Buf *b, const char *s) {
    size_t len = strlen(s);
    b_i16(b, (int)(len > 65535 ? 65535 : len));
    buf_need(b, len);
    memcpy(b->p + b->n, s, len);
    b->n += len;
}

/* ---------------- NBT 标签 ---------------- */
enum { T_END = 0, T_BYTE, T_SHORT, T_INT, T_LONG, T_FLOAT, T_DOUBLE, T_BYTE_ARRAY, T_STRING, T_LIST, T_COMPOUND, T_INT_ARRAY, T_LONG_ARRAY };

typedef struct Tag Tag;
struct Tag {
    int t;
    int64_t i;      /* byte/short/int/long */
    double d;       /* float/double */
    char *s;        /* string */
    Tag **items; int nitems;       /* list */
    char **keys; Tag **vals; int nkeys;  /* compound */
    int32_t *ia; int nia;          /* int/byte array */
    int64_t *la; int nla;          /* long array */
};

static Tag *tag_new(int t) { Tag *v = (Tag *)calloc(1, sizeof(Tag)); v->t = t; return v; }
static Tag *tag_int(int32_t v) { Tag *t = tag_new(T_INT); t->i = v; return t; }
static Tag *tag_byte(int v) { Tag *t = tag_new(T_BYTE); t->i = v; return t; }
static Tag *tag_double(double v) { Tag *t = tag_new(T_DOUBLE); t->d = v; return t; }
static Tag *tag_str(const char *s) { Tag *t = tag_new(T_STRING); t->s = strdup(s); return t; }
static Tag *tag_comp(void) { return tag_new(T_COMPOUND); }
static void tag_free(Tag *v) {
    if (!v) return;
    if (v->t == T_STRING) free(v->s);
    if (v->t == T_LIST) { for (int i = 0; i < v->nitems; i++) tag_free(v->items[i]); free(v->items); }
    if (v->t == T_COMPOUND) { for (int i = 0; i < v->nkeys; i++) { free(v->keys[i]); tag_free(v->vals[i]); } free(v->keys); free(v->vals); }
    free(v->ia); free(v->la); free(v);
}


/* 深拷贝：生成时要把条目的 NBT/状态「搬」进结构树，而结构树最后会被整体释放。
   以前是直接搬指针，结果生成一次之后条目的标签就被释放了，第二次生成读到野指针 → 卡死/闪退。
   现在一律先克隆，条目永远保持原样，可以反复生成。 */
static Tag *tag_clone(const Tag *v) {
    if (!v) return NULL;
    Tag *n = tag_new(v->t);
    n->i = v->i; n->d = v->d;
    if (v->t == T_STRING) n->s = v->s ? strdup(v->s) : NULL;
    if (v->t == T_LIST) {
        n->nitems = v->nitems;
        if (v->nitems) {
            n->items = (Tag **)calloc((size_t)v->nitems, sizeof(Tag *));
            for (int i = 0; i < v->nitems; i++) n->items[i] = tag_clone(v->items[i]);
        }
    }
    if (v->t == T_COMPOUND) {
        n->nkeys = v->nkeys;
        if (v->nkeys) {
            n->keys = (char **)calloc((size_t)v->nkeys, sizeof(char *));
            n->vals = (Tag **)calloc((size_t)v->nkeys, sizeof(Tag *));
            for (int i = 0; i < v->nkeys; i++) {
                n->keys[i] = strdup(v->keys[i]);
                n->vals[i] = tag_clone(v->vals[i]);
            }
        }
    }
    if (v->t == T_BYTE_ARRAY && v->ia && v->nia) {
        n->nia = v->nia; n->ia = (int32_t *)malloc(sizeof(int32_t) * (size_t)v->nia);
        memcpy(n->ia, v->ia, sizeof(int32_t) * (size_t)v->nia);
    }
    if (v->t == T_INT_ARRAY && v->ia && v->nia) {
        n->nia = v->nia; n->ia = (int32_t *)malloc(sizeof(int32_t) * (size_t)v->nia);
        memcpy(n->ia, v->ia, sizeof(int32_t) * (size_t)v->nia);
    }
    if (v->t == T_LONG_ARRAY && v->la && v->nla) {
        n->nla = v->nla; n->la = (int64_t *)malloc(sizeof(int64_t) * (size_t)v->nla);
        memcpy(n->la, v->la, sizeof(int64_t) * (size_t)v->nla);
    }
    return n;
}

static void comp_set(Tag *c, const char *k, Tag *v) {
    for (int i = 0; i < c->nkeys; i++)
        if (strcmp(c->keys[i], k) == 0) { c->vals[i] = v; return; }
    c->keys = (char **)realloc(c->keys, sizeof(char *) * (c->nkeys + 1));
    c->vals = (Tag **)realloc(c->vals, sizeof(Tag *) * (c->nkeys + 1));
    c->keys[c->nkeys] = strdup(k);
    c->vals[c->nkeys] = v;
    c->nkeys++;
}
static Tag *comp_get(Tag *c, const char *k) {
    if (!c || c->t != T_COMPOUND) return NULL;
    for (int i = 0; i < c->nkeys; i++) if (strcmp(c->keys[i], k) == 0) return c->vals[i];
    return NULL;
}
static void comp_del(Tag *c, const char *k) {
    for (int i = 0; i < c->nkeys; i++) {
        if (strcmp(c->keys[i], k) == 0) {
            for (int j = i; j < c->nkeys - 1; j++) { c->keys[j] = c->keys[j + 1]; c->vals[j] = c->vals[j + 1]; }
            c->nkeys--;
            return;
        }
    }
}
/* 物品补全：Slot/Count/Damage 必须有；自带的 Block 组件和物品对不上就丢掉
   （作弊文本里常见 Block.name=moving_block，会让物品变成未知物品） */
static void normalize_item(Tag *it, int slot) {
    if (!it || it->t != T_COMPOUND) return;
    Tag *blk = comp_get(it, "Block");
    Tag *nm = comp_get(it, "Name");
    if (blk && blk->t == T_COMPOUND && nm && nm->t == T_STRING) {
        Tag *bn = comp_get(blk, "name");
        if (bn && bn->t == T_STRING && strcmp(bn->s, nm->s) != 0) comp_del(it, "Block");
    }
    if (!comp_get(it, "Slot")) comp_set(it, "Slot", tag_byte(slot));
    if (!comp_get(it, "Count")) comp_set(it, "Count", tag_byte(1));
    if (!comp_get(it, "Damage")) { Tag *d = tag_new(T_SHORT); d->i = 0; comp_set(it, "Damage", d); }
}

static void list_add(Tag *l, Tag *v) {
    l->items = (Tag **)realloc(l->items, sizeof(Tag *) * (l->nitems + 1));
    l->items[l->nitems++] = v;
}
static Tag *tag_list(void) { return tag_new(T_LIST); }

/* ---------------- SNBT 解析（Mojangson） ---------------- */
typedef struct { const char *s; size_t i, n; char err[200]; } P;

static void p_ws(P *p) { while (p->i < p->n && (p->s[p->i] == ' ' || p->s[p->i] == '\t' || p->s[p->i] == '\r' || p->s[p->i] == '\n')) p->i++; }
static char p_peek(P *p) { p_ws(p); return p->i < p->n ? p->s[p->i] : 0; }

static Tag *p_value(P *p);

static char *p_string(P *p) {
    char q = p->s[p->i++];
    Buf b = {0};
    while (p->i < p->n) {
        char c = p->s[p->i];
        if (c == '\\') {
            p->i++;
            if (p->i >= p->n) break;
            char e = p->s[p->i++];
            if ((e == 'u' || e == 'U') && p->i + 4 <= p->n) {
                /* \u00A7 这类转义（外部工具/网易文本常见）必须还原成真字符，否则名字全是乱码 */
                unsigned cp = 0; int bad = 0;
                for (int k = 0; k < 4; k++) {
                    char h = p->s[p->i + k];
                    cp <<= 4;
                    if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                    else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                    else { bad = 1; break; }
                }
                if (bad) { b_u8(&b, e); continue; }
                p->i += 4;
                /* 代理对 */
                if (cp >= 0xD800 && cp <= 0xDBFF && p->i + 6 <= p->n && p->s[p->i] == '\\' &&
                    (p->s[p->i + 1] == 'u' || p->s[p->i + 1] == 'U')) {
                    unsigned lo = 0; int ok2 = 1;
                    for (int k = 0; k < 4; k++) {
                        char h = p->s[p->i + 2 + k];
                        lo <<= 4;
                        if (h >= '0' && h <= '9') lo |= (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') lo |= (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') lo |= (unsigned)(h - 'A' + 10);
                        else { ok2 = 0; break; }
                    }
                    if (ok2 && lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                        p->i += 6;
                    }
                }
                if (cp < 0x80) b_u8(&b, (int)cp);
                else if (cp < 0x800) { b_u8(&b, (int)(0xC0 | (cp >> 6))); b_u8(&b, (int)(0x80 | (cp & 0x3F))); }
                else if (cp < 0x10000) { b_u8(&b, (int)(0xE0 | (cp >> 12))); b_u8(&b, (int)(0x80 | ((cp >> 6) & 0x3F))); b_u8(&b, (int)(0x80 | (cp & 0x3F))); }
                else { b_u8(&b, (int)(0xF0 | (cp >> 18))); b_u8(&b, (int)(0x80 | ((cp >> 12) & 0x3F))); b_u8(&b, (int)(0x80 | ((cp >> 6) & 0x3F))); b_u8(&b, (int)(0x80 | (cp & 0x3F))); }
                continue;
            }
            char o = e;
            if (e == 'n') o = '\n'; else if (e == 't') o = '\t'; else if (e == 'r') o = '\r';
            b_u8(&b, o);
        } else if (c == q) {
            p->i++;
            b_u8(&b, 0);
            return (char *)b.p;
        } else {
            b_u8(&b, c);
            p->i++;
        }
    }
    snprintf(p->err, sizeof(p->err), "字符串没有闭合");
    b_u8(&b, 0);
    return (char *)b.p;
}

static char *p_key(P *p) {
    char c = p_peek(p);
    if (c == '"' || c == '\'') return p_string(p);
    size_t st = p->i;
    while (p->i < p->n && p->s[p->i] != ':' && p->s[p->i] != ' ' && p->s[p->i] != '\t' && p->s[p->i] != '\r' && p->s[p->i] != '\n') p->i++;
    size_t len = p->i - st;
    char *k = (char *)malloc(len + 1);
    memcpy(k, p->s + st, len);
    k[len] = 0;
    return k;
}

static Tag *p_compound(P *p) {
    p->i++; /* { */
    Tag *c = tag_comp();
    for (;;) {
        char ch = p_peek(p);
        if (ch == '}') { p->i++; return c; }
        if (ch == 0) { snprintf(p->err, sizeof(p->err), "复合标签没有闭合（缺 }）"); return c; }
        char *k = p_key(p);
        if (p_peek(p) != ':') { snprintf(p->err, sizeof(p->err), "缺少冒号"); free(k); return c; }
        p->i++;
        Tag *v = p_value(p);
        comp_set(c, k, v);
        free(k);
        char ch2 = p_peek(p);
        if (ch2 == ',') { p->i++; continue; }
        if (ch2 == '}') { p->i++; return c; }
        snprintf(p->err, sizeof(p->err), "复合标签格式错误（缺 , 或 }）");
        return c;
    }
}

static int p_is_int(P *p, Tag *v) { (void)p; return v && (v->t == T_BYTE || v->t == T_SHORT || v->t == T_INT || v->t == T_LONG); }

static Tag *p_list(P *p) {
    p->i++; /* [ */
    size_t j = p->i;
    while (j < p->n && (p->s[j] == ' ' || p->s[j] == '\t')) j++;
    if (j + 1 < p->n && (p->s[j] == 'B' || p->s[j] == 'I' || p->s[j] == 'L') && p->s[j + 1] == ';') {
        char kind = p->s[j];
        p->i = j + 2;
        int n = 0, cap = 8;
        int32_t *arr = (int32_t *)malloc(sizeof(int32_t) * cap);
        for (;;) {
            char c = p_peek(p);
            if (c == ']') { p->i++; break; }
            if (c == 0) { snprintf(p->err, sizeof(p->err), "数组没有闭合"); break; }
            Tag *v = p_value(p);
            if (!p_is_int(p, v)) { snprintf(p->err, sizeof(p->err), "数组中出现了非整数"); break; }
            if (n >= cap) { cap *= 2; arr = (int32_t *)realloc(arr, sizeof(int32_t) * cap); }
            arr[n++] = (int32_t)v->i;
            if (p_peek(p) == ',') p->i++;
        }
        Tag *t = tag_new(kind == 'B' ? T_BYTE_ARRAY : kind == 'I' ? T_INT_ARRAY : T_LONG_ARRAY);
        t->ia = arr; t->nia = n;
        return t;
    }
    Tag *l = tag_list();
    for (;;) {
        char c = p_peek(p);
        if (c == ']') { p->i++; return l; }
        if (c == 0) { snprintf(p->err, sizeof(p->err), "列表没有闭合（缺 ]）"); return l; }
        list_add(l, p_value(p));
        char c2 = p_peek(p);
        if (c2 == ',') { p->i++; continue; }
        if (c2 == ']') { p->i++; return l; }
        snprintf(p->err, sizeof(p->err), "列表格式错误（缺 , 或 ]）");
        return l;
    }
}

static Tag *p_scalar_token(P *p, const char *tok) {
    if (!tok[0]) { snprintf(p->err, sizeof(p->err), "空值"); return tag_str(""); }
    if (strcmp(tok, "true") == 0 || strcmp(tok, "TRUE") == 0) return tag_int(1);
    if (strcmp(tok, "false") == 0 || strcmp(tok, "FALSE") == 0) return tag_int(0);
    /* 判断是否为数字（可带后缀） */
    const char *q = tok;
    int digits = 0, dots = 0, exps = 0;
    if (*q == '-' || *q == '+') q++;
    while (*q) {
        if (*q >= '0' && *q <= '9') { digits++; q++; }
        else if (*q == '.' && !dots && !exps) { dots++; q++; }
        else if ((*q == 'e' || *q == 'E') && !exps) { exps++; q++; if (*q == '-' || *q == '+') q++; }
        else break;
    }
    if (digits > 0) {
        char suf = *q ? (char)(*q | 0x20) : 0;
        int rest_ok = (*q == 0) || ((q[1] == 0) && (suf == 'b' || suf == 's' || suf == 'l' || suf == 'f' || suf == 'd'));
        if (rest_ok) {
            double dv = atof(tok);
            Tag *t;
            if (suf == 'b') { t = tag_new(T_BYTE); t->i = (int64_t)dv; return t; }
            if (suf == 's') { t = tag_new(T_SHORT); t->i = (int64_t)dv; return t; }
            if (suf == 'l') { t = tag_new(T_LONG); t->i = (int64_t)dv; return t; }
            if (suf == 'f') { t = tag_new(T_FLOAT); t->d = dv; return t; }
            if (suf == 'd') { t = tag_new(T_DOUBLE); t->d = dv; return t; }
            if (dots || exps) { t = tag_new(T_DOUBLE); t->d = dv; return t; }
            long long ll = atoll(tok);
            if (ll >= -2147483648LL && ll <= 2147483647LL) { t = tag_new(T_INT); t->i = ll; return t; }
            t = tag_new(T_LONG); t->i = ll; return t;
        }
    }
    return tag_str(tok);
}

static Tag *p_value(P *p) {
    char c = p_peek(p);
    if (c == 0) { snprintf(p->err, sizeof(p->err), "文本意外结束"); return tag_str(""); }
    if (c == '{') return p_compound(p);
    if (c == '[') return p_list(p);
    if (c == '"' || c == '\'') return tag_str(p_string(p));
    size_t st = p->i;
    while (p->i < p->n) {
        char ch = p->s[p->i];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == ',' || ch == '}' || ch == ']') break;
        p->i++;
    }
    size_t len = p->i - st;
    char *tok = (char *)malloc(len + 1);
    memcpy(tok, p->s + st, len);
    tok[len] = 0;
    Tag *v = p_scalar_token(p, tok);
    free(tok);
    return v;
}

/* 返回解析结果（失败返回 NULL 并写入 err） */
static Tag *parse_snbt(const char *text, char *err, size_t errlen) {
    P p = { text, 0, strlen(text), "" };
    Tag *v = p_value(&p);
    p_ws(&p);
    if (!p.err[0] && p.i != p.n) snprintf(p.err, sizeof(p.err), "内容后还有多余文本");
    if (p.err[0]) {
        if (err) snprintf(err, errlen, "%s", p.err);
        return NULL;
    }
    return v;
}

/* ---------------- 条目 ---------------- */
static int g_item_drop = 0;   /* 1 = 物品当作掉落物实体 */
static void set_item_mode(int drop) { g_item_drop = drop; }
enum { K_BLOCK, K_ENTITY, K_ITEM };

typedef struct {
    int kind;
    char id[160];
    Tag *states;   /* 方块状态（可为 NULL） */
    Tag *nbt;      /* 方块实体 / 实体 / 箱子 NBT */
    double x, y, z;
    int haspos, rel;
    char extra[160];
} Entry;

typedef struct { Entry *e; int n, cap; char **warn; int nwarn; } Entries;

static void ent_add(Entries *es, Entry e) {
    if (es->n >= es->cap) { es->cap = es->cap ? es->cap * 2 : 16; es->e = (Entry *)realloc(es->e, sizeof(Entry) * es->cap); }
    es->e[es->n++] = e;
}
static void ent_warn(Entries *es, const char *msg) {
    es->warn = (char **)realloc(es->warn, sizeof(char *) * (es->nwarn + 1));
    es->warn[es->nwarn++] = strdup(msg);
}

static void entries_free_ex(Entries *es, int free_tags) {
    if (!es) return;
    if (free_tags) for (int i = 0; i < es->n; i++) { tag_free(es->e[i].nbt); tag_free(es->e[i].states); }
    free(es->e); es->e = NULL; es->n = es->cap = 0;
    for (int i = 0; i < es->nwarn; i++) free(es->warn[i]);
    free(es->warn); es->warn = NULL; es->nwarn = 0;
}
static void entries_free(Entries *es) { entries_free_ex(es, 0); }

static void norm_id(const char *in, char *out, size_t n) {
    if (!in[0]) { out[0] = 0; return; }
    if (strchr(in, ':')) snprintf(out, n, "%s", in);
    else snprintf(out, n, "minecraft:%s", in);
    /* 基岩版没有不带颜色的 shulker_box，只有 undyed_shulker_box */
    if (!strcmp(out, "minecraft:shulker_box") || !strcmp(out, "shulker_box"))
        snprintf(out, n, "minecraft:undyed_shulker_box");
}

/* ================= 方块完整状态表 =================
 * 关键：palette 里的方块必须写全 states，缺任何一个状态，游戏就查不到这个
 * 方块排列（Block::tryGetFromRegistry 返回空）→ 加载出来是空气。
 * 状态编码：s:字符串 / i:整数 / y:字节 / d:浮点
 * 版本号：(大<<24)|(次<<16)|(修订<<8)|构建，18153475 = 1.21.0.3
 * 不能比玩家游戏版本新（会被当未知方块→空气），也不能太旧。 */
#define BLOCK_VERSION 18153475

#include "states_data.h"

typedef struct { char *name, *beid; int n; char **k, **v; } StateDef;
static StateDef *g_sd = NULL;
static int g_sdn = 0;

static void states_load(void) {
    if (g_sd) return;
    g_sd = (StateDef *)calloc(STATES_LINE_COUNT, sizeof(StateDef));
    for (int i = 0; i < STATES_LINE_COUNT; i++) {
        char *line = strdup(STATES_LINES[i]);
        char *p1 = strchr(line, '|');
        if (!p1) { free(line); continue; }
        *p1 = 0;
        char *p2 = strchr(p1 + 1, '|');
        if (!p2) { free(line); continue; }
        *p2 = 0;
        StateDef *d = &g_sd[g_sdn++];
        d->name = line;
        d->beid = (p1 + 1)[0] ? strdup(p1 + 1) : NULL;
        d->n = 0;
        char *rest = p2 + 1;
        while (*rest) {
            char *comma = strchr(rest, ',');
            if (comma) *comma = 0;
            char *eq = strchr(rest, '=');
            if (eq) {
                *eq = 0;
                d->k = (char **)realloc(d->k, sizeof(char *) * (d->n + 1));
                d->v = (char **)realloc(d->v, sizeof(char *) * (d->n + 1));
                d->k[d->n] = rest;
                d->v[d->n] = eq + 1;
                d->n++;
            }
            if (!comma) break;
            rest = comma + 1;
        }
    }
}

static StateDef *state_lookup(const char *fullname) {
    states_load();
    for (int i = 0; i < g_sdn; i++) if (strcmp(g_sd[i].name, fullname) == 0) return &g_sd[i];
    return NULL;
}

/* 方块实体 id（Bedrock 用 Chest / ShulkerBox 这种，不是 minecraft:chest） */
static const char *be_id_for(const char *fullname) {
    StateDef *d = state_lookup(fullname);
    if (d && d->beid) return d->beid;
    const char *s = strrchr(fullname, ':');
    s = s ? s + 1 : fullname;
    if (strcmp(s, "chest") == 0 || strcmp(s, "trapped_chest") == 0) return "Chest";
    if (strcmp(s, "ender_chest") == 0) return "EnderChest";
    if (strcmp(s, "barrel") == 0) return "Barrel";
    if (strstr(s, "shulker_box")) return "ShulkerBox";
    if (strstr(s, "furnace") == s || strcmp(s, "lit_furnace") == 0) return "Furnace";
    if (strcmp(s, "hopper") == 0) return "Hopper";
    if (strcmp(s, "dispenser") == 0) return "Dispenser";
    if (strcmp(s, "dropper") == 0) return "Dropper";
    if (strstr(s, "command_block")) return "CommandBlock";
    if (strcmp(s, "moving_block") == 0 || strcmp(s, "moving_piston") == 0) return "MovingBlock";
    if (strcmp(s, "piston") == 0 || strcmp(s, "sticky_piston") == 0) return "PistonArm";
    if (strcmp(s, "beacon") == 0) return "Beacon";
    if (strcmp(s, "jukebox") == 0) return "Jukebox";
    if (strcmp(s, "lectern") == 0) return "Lectern";
    if (strcmp(s, "brewing_stand") == 0) return "BrewingStand";
    if (strcmp(s, "enchanting_table") == 0) return "EnchantTable";
    if (strcmp(s, "conduit") == 0) return "Conduit";
    if (strcmp(s, "bell") == 0) return "Bell";
    return "Chest";
}

static double state_num(const Tag *t) {
    if (!t) return 0;
    if (t->t == T_STRING) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%s", t->s ? t->s : "");
        size_t L = strlen(buf);
        if (L && strchr("bslfd", buf[L - 1])) buf[L - 1] = 0;
        double d = atof(buf);
        return d;
    }
    if (t->t == T_FLOAT || t->t == T_DOUBLE) return t->d;
    return (double)t->i;
}

/* 把“输入里给的状态”补全成这个方块的完整状态集；多余/无效的键丢弃 */
static Tag *full_states(const char *fullname, Tag *given) {
    StateDef *d = state_lookup(fullname);
    Tag *out = tag_comp();
    /* 潜影盒：显式写 facing_direction=1（开口朝上），否则游戏按默认摆成朝下 */
    if (strstr(fullname, "shulker_box")) {
        /* 不管文本里写的是几，潜影盒一律开口朝上 */
        (void)given;
        comp_set(out, "facing_direction", tag_int(1));
        return out;
    }
    if (!d || d->n == 0) {
        if (given && given->t == T_COMPOUND)
            for (int i = 0; i < given->nkeys; i++) comp_set(out, given->keys[i], given->vals[i]);
        return out;
    }
    for (int i = 0; i < d->n; i++) {
        const char *enc = d->v[i];
        char kind = enc[0];
        const char *val = enc + 2;
        Tag *g = given && given->t == T_COMPOUND ? comp_get(given, d->k[i]) : NULL;
        if (kind == 's') {
            if (!g && given && given->t == T_COMPOUND && strcmp(d->k[i], "minecraft:cardinal_direction") == 0) {
                /* 兼容旧写法 facing_direction / direction：2北 3南 4西 5东 */
                Tag *fd = comp_get(given, "facing_direction");
                if (!fd) fd = comp_get(given, "direction");
                if (fd) {
                    int n = (int)floor(state_num(fd) + 0.5);
                    const char *dir = n == 2 ? "north" : n == 3 ? "south" : n == 4 ? "west" : n == 5 ? "east" : NULL;
                    if (dir) comp_set(out, d->k[i], tag_str(dir));
                    else comp_set(out, d->k[i], tag_str(val));
                } else comp_set(out, d->k[i], tag_str(val));
            } else {
                comp_set(out, d->k[i], tag_str(g && g->t == T_STRING ? g->s : val));
            }
        } else if (kind == 'y') {
            int b = g ? (state_num(g) != 0) : (atoi(val) != 0);
            comp_set(out, d->k[i], tag_byte(b ? 1 : 0));
        } else if (kind == 'd') {
            comp_set(out, d->k[i], tag_double(g ? state_num(g) : atof(val)));
        } else {
            comp_set(out, d->k[i], tag_int(g ? (int)floor(state_num(g) + 0.5) : atoi(val)));
        }
    }
    return out;
}

static int is_block_entity_id(const char *id) {
    static const char *ids[] = {
        "chest","trapped_chest","barrel","furnace","blast_furnace","smoker","hopper","dispenser","dropper",
        "brewing_stand","enchanting_table","jukebox","lectern","campfire","soul_campfire","beehive","bee_nest",
        "ender_chest","command_block","chain_command_block","repeating_command_block","structure_block","jigsaw",
        "mob_spawner","beacon","conduit","daylight_detector","comparator","note_block","flower_pot","crafter",
        "vault","trial_spawner","chiseled_bookshelf","sculk_sensor","calibrated_sculk_sensor","bell","piston",
        "sticky_piston","moving_piston","decorated_pot", NULL
    };
    static const char *suf[] = { "shulker_box","sign","bed","banner","skull","head","hanging_sign","candle", NULL };
    const char *shortid = strrchr(id, ':');
    shortid = shortid ? shortid + 1 : id;
    for (int i = 0; ids[i]; i++) if (strcmp(shortid, ids[i]) == 0) return 1;
    size_t L = strlen(shortid);
    for (int i = 0; suf[i]; i++) {
        size_t SL = strlen(suf[i]);
        if (L >= SL && strcmp(shortid + (L - SL), suf[i]) == 0) return 1;
    }
    return 0;
}

static char *strdup_range(const char *a, size_t len) {
    char *s = (char *)malloc(len + 1);
    memcpy(s, a, len);
    s[len] = 0;
    return s;
}

/* 复合标签 -> 条目 */
/* 物品是不是「能当成方块摆下去」的（潜影盒、箱子、桶、漏斗…以及任何方块物品） */
static const char *mc_base(const char *n) {
    if (!n) return "";
    if (!strncmp(n, "minecraft:", 10)) return n + 10;
    return n;
}
/* 放下去会变成别的方块的「物品」（移动的方块 → 蜜蜂箱 等），永远不摆成方块 */
static int is_never_place(const char *n) {
    const char *b = mc_base(n);
    return !strcmp(b, "moving_block") || !strcmp(b, "movingblock") || !strcmp(b, "moving_piston");
}
static int is_container_block(const char *n) {
    const char *b = mc_base(n);
    if (strstr(b, "shulker_box")) return 1;
    static const char *ex[] = {"chest", "trapped_chest", "barrel", "hopper", "dispenser", "dropper",
                               "furnace", "lit_furnace", "blast_furnace", "lit_blast_furnace",
                               "smoker", "lit_smoker", "brewing_stand", "crafter", "decorated_pot", NULL};
    for (int i = 0; ex[i]; i++) if (!strcmp(b, ex[i])) return 1;
    return 0;
}
static void snbt_to_entry(Tag *v, Entries *es) {
    if (!v || v->t != T_COMPOUND) { ent_warn(es, "跳过非复合标签"); return; }
    Tag *idT = comp_get(v, "id");
    if (!idT) idT = comp_get(v, "identifier");
    if (!idT) idT = comp_get(v, "Identifier");
    const char *id = (idT && idT->t == T_STRING) ? idT->s : NULL;
    Tag *nameT = comp_get(v, "Name");
    Tag *countT = comp_get(v, "Count");
    int is_item = (nameT && nameT->t == T_STRING && countT);

    Entry e;
    memset(&e, 0, sizeof(e));

    /* 物品是否「装了东西」；空壳物品一律装进箱子 */
    int item_filled = 0;
    if (is_item) {
        Tag *i1 = comp_get(v, "Items");
        Tag *tg0 = comp_get(v, "tag");
        Tag *i2 = tg0 ? comp_get(tg0, "Items") : NULL;
        int c1 = (i1 && i1->t == T_LIST) ? i1->nitems : 0;
        int c2 = (i2 && i2->t == T_LIST) ? i2->nitems : 0;
        if (c1 > 0 || c2 > 0) item_filled = 1;
    }
    int box_it = (is_item && !item_filled) ? 1 : 0;
    /* 物品一律交给下面的物品分支处理（物品自带 id 时先剥掉），不要当方块预设 */
    if (id && is_block_entity_id(id) && !is_item) {
        e.kind = K_BLOCK;
        norm_id(id, e.id, sizeof(e.id));
        comp_del(v, "id");
        comp_del(v, "x"); comp_del(v, "y"); comp_del(v, "z");
        e.nbt = v;
        ent_add(es, e);
        return;
    }
    if (id && is_item) {
        /* 物品（不管有没有内容）：剥掉 id，交给下面的物品分支 */
        comp_del(v, "id");
    } else if (id) {
        e.kind = K_ENTITY;
        norm_id(id, e.id, sizeof(e.id));
        comp_del(v, "identifier");
        comp_del(v, "Identifier");
        comp_del(v, "id");
        e.nbt = v;
        ent_add(es, e);
        return;
    }
    if (!id) {
        Tag *items = comp_get(v, "Items");
        if (items && items->t == T_LIST) {
            Entry e2; memset(&e2, 0, sizeof(e2));
            e2.kind = K_BLOCK;
            norm_id("minecraft:chest", e2.id, sizeof(e2.id));
            /* 补齐 Slot/Count */
            for (int i = 0; i < items->nitems; i++) {
                Tag *it = items->items[i];
                if (it->t != T_COMPOUND) continue;
                normalize_item(it, i);
            }
            e2.nbt = v;
            ent_add(es, e2);
            return;
        }
        if (comp_get(v, "Item")) {
            Entry e2; memset(&e2, 0, sizeof(e2));
            e2.kind = K_ENTITY;
            norm_id("minecraft:item", e2.id, sizeof(e2.id));
            e2.nbt = v;
            ent_add(es, e2);
            return;
        }
    }
    /* 物品是方块（潜影盒/箱子/桶…）：直接摆成那个方块，内容原样进方块实体 */
    if (is_item) {
        char full[160];
        norm_id(nameT->s, full, sizeof(full));

        /* ① 外面已经是容器方块（潜影盒 / 箱子 / 桶 / 漏斗…）就别再套一层箱子：
              空的也直接摆成这个方块，只在方块实体里放内容 */
        if (is_container_block(full)) {
            e.kind = K_BLOCK;
            snprintf(e.id, sizeof(e.id), "%s", full);
            Tag *be = tag_comp();
            Tag *tag = comp_get(v, "tag");
            Tag *blk = comp_get(v, "Block");
            if (blk && blk->t == T_COMPOUND) {
                Tag *bs = comp_get(blk, "states");
                if (bs && bs->t == T_COMPOUND) e.states = bs;
            }
            if (tag && tag->t == T_COMPOUND) {
                Tag *items = comp_get(tag, "Items");
                if (!items) items = comp_get(v, "Items");
                if (items && items->t == T_LIST) {
                    for (int i = 0; i < items->nitems; i++)
                        if (items->items[i] && items->items[i]->t == T_COMPOUND) normalize_item(items->items[i], i);
                    comp_set(be, "Items", items);
                }
                Tag *disp = comp_get(tag, "display");
                Tag *dn = disp && disp->t == T_COMPOUND ? comp_get(disp, "Name") : NULL;
                if (!dn) dn = comp_get(v, "CustomName");
                if (dn && dn->t == T_STRING)
                    comp_set(be, "CustomName", tag_str(dn->s));
                for (int i = 0; i < tag->nkeys; i++) {
                    const char *k = tag->keys[i];
                    if (!strcmp(k, "Items") || !strcmp(k, "display") || !strcmp(k, "Block")) continue;
                    if (!strcmp(k, "id") || !strcmp(k, "x") || !strcmp(k, "y") || !strcmp(k, "z")) continue;
                    comp_set(be, k, tag->vals[i]);
                }
            }
            e.nbt = be->nkeys ? be : NULL;
            ent_add(es, e);
            return;
        }

        /* ② moving_block 里如果裹着一个容器，也是一样的道理：直接摆那个容器 */
        if (is_never_place(full)) {
            Tag *tag = comp_get(v, "tag");
            Tag *me = tag && tag->t == T_COMPOUND ? comp_get(tag, "movingEntity") : NULL;
            Tag *mid = me && me->t == T_COMPOUND ? comp_get(me, "id") : NULL;
            if (mid && mid->t == T_STRING && is_container_block(mid->s)) {
                e.kind = K_BLOCK;
                norm_id(mid->s, e.id, sizeof(e.id));
                Tag *be = tag_comp();
                Tag *its = comp_get(me, "Items");
                if (its && its->t == T_LIST) {
                    for (int i = 0; i < its->nitems; i++)
                        if (its->items[i] && its->items[i]->t == T_COMPOUND) normalize_item(its->items[i], i);
                    comp_set(be, "Items", its);
                }
                Tag *dn = comp_get(me, "CustomName");
                if (!dn && tag) {
                    Tag *disp = comp_get(tag, "display");
                    dn = disp && disp->t == T_COMPOUND ? comp_get(disp, "Name") : NULL;
                }
                if (dn && dn->t == T_STRING) comp_set(be, "CustomName", tag_str(dn->s));
                e.nbt = be->nkeys ? be : NULL;
                ent_add(es, e);
                return;
            }
        }

        if (item_filled && !is_never_place(full) && (is_container_block(full) || state_lookup(full))) {
            e.kind = K_BLOCK;
            snprintf(e.id, sizeof(e.id), "%s", full);
            Tag *be = tag_comp();
            Tag *tag = comp_get(v, "tag");
            Tag *blk = comp_get(v, "Block");
            if (blk && blk->t == T_COMPOUND) {
                Tag *bs = comp_get(blk, "states");
                if (bs && bs->t == T_COMPOUND) e.states = bs;
            }
            if (tag && tag->t == T_COMPOUND) {
                Tag *items = comp_get(tag, "Items");
                if (items && items->t == T_LIST) {
                    for (int i = 0; i < items->nitems; i++)
                        if (items->items[i] && items->items[i]->t == T_COMPOUND) normalize_item(items->items[i], i);
                    comp_set(be, "Items", items);
                }
                Tag *disp = comp_get(tag, "display");
                if (disp && disp->t == T_COMPOUND) {
                    Tag *dn = comp_get(disp, "Name");
                    if (dn && dn->t == T_STRING) comp_set(be, "CustomName", tag_str(dn->s));
                }
                /* 其余顶层标签（Lock / LootTable / 自定义…）一并搬进方块实体 */
                for (int i = 0; i < tag->nkeys; i++) {
                    const char *k = tag->keys[i];
                    if (!strcmp(k, "Items") || !strcmp(k, "display") || !strcmp(k, "Block")) continue;
                    if (!strcmp(k, "id") || !strcmp(k, "x") || !strcmp(k, "y") || !strcmp(k, "z")) continue;
                    comp_set(be, k, tag->vals[i]);
                }
            }
            if (be->nkeys == 0) { e.nbt = NULL; }
            else e.nbt = be;
            ent_add(es, e);
            return;
        }
    }

    /* 其它物品：按 27 件一箱合并装进箱子 */
    {
        Tag *item;
        if (is_item) {
            item = v;
            normalize_item(item, 0);
        } else {
            item = v;
            if (!comp_get(item, "Name") && comp_get(item, "id")) comp_set(item, "Name", comp_get(item, "id"));
            comp_del(item, "id");
            if (!comp_get(item, "Count")) { Tag *c = tag_new(T_BYTE); c->i = 1; comp_set(item, "Count", c); }
            if (!comp_get(item, "Slot")) { Tag *s = tag_new(T_BYTE); s->i = 0; comp_set(item, "Slot", s); }
        }
        if (g_item_drop) {
            e.kind = K_ENTITY;
            norm_id("minecraft:item", e.id, sizeof(e.id));
            Tag *wrap = tag_comp();
            comp_set(wrap, "Item", item);
            e.nbt = wrap;
        } else {
            e.kind = K_ITEM;
            norm_id("minecraft:chest", e.id, sizeof(e.id));
            Tag *items = tag_list();
            list_add(items, item);
            Tag *box = tag_comp();
            comp_set(box, "Items", items);
            e.nbt = box;
        }
        Tag *nm = comp_get(item, "Name");
        if (nm && nm->t == T_STRING) snprintf(e.extra, sizeof(e.extra), "%s", nm->s);
        ent_add(es, e);
    }
}

/* 文本切块：'/' 指令行、'{' 复合体、'@' 指令 */
static int tok_split(const char *line, char **toks, int max) {
    int n = 0;
    size_t i = 0, len = strlen(line);
    while (i < len && n < max) {
        while (i < len && (line[i] == ' ' || line[i] == '\t')) i++;
        if (i >= len) break;
        size_t st = i;
        int depth = 0; char q = 0;
        while (i < len) {
            char c = line[i];
            if (q) { if (c == '\\') { i += 2; continue; } if (c == q) q = 0; i++; continue; }
            if (c == '"' || c == '\'') { q = c; i++; continue; }
            if (c == '{' || c == '[') { depth++; i++; continue; }
            if (c == '}' || c == ']') { depth--; i++; continue; }
            if (!depth && (c == ' ' || c == '\t')) break;
            i++;
        }
        toks[n++] = strdup_range(line + st, i - st);
    }
    /* 形如 "minecraft:chest [\"facing_direction\"=2]" 的写法，方括号会被空格切开，
       这里把以 '[' 开头的 token 并回上一个 token，否则状态会丢 */
    int w = 1;
    for (int r = 1; r < n; r++) {
        if (toks[r][0] == '[' && w > 0) {
            size_t a = strlen(toks[w - 1]), b = strlen(toks[r]);
            char *m = (char *)malloc(a + b + 1);
            memcpy(m, toks[w - 1], a); memcpy(m + a, toks[r], b); m[a + b] = 0;
            free(toks[w - 1]); free(toks[r]);
            toks[w - 1] = m;
        } else {
            toks[w++] = toks[r];
        }
    }
    return w;
}

static int coord_num(const char *s, double *out, int *rel) {
    *rel = 0;
    if (s[0] == '~') { *rel = 1; s++; if (!*s) { *out = 0; return 1; } }
    char *end = NULL;
    double v = strtod(s, &end);
    if (end == s) return 0;
    *out = v;
    return 1;
}

static void parse_block_token(const char *tok, char *id, size_t idlen, Tag **states) {
    const char *br = strchr(tok, '[');
    if (!br) { norm_id(tok, id, idlen); *states = NULL; return; }
    char *raw = strdup_range(tok, (size_t)(br - tok));
    norm_id(raw, id, idlen);
    free(raw);
    Tag *c = tag_comp();
    const char *p = br + 1;
    while (*p && *p != ']') {
        const char *comma = p;
        int depth = 0;
        while (*comma && *comma != ']' && !(*comma == ',' && depth == 0)) comma++;
        char *part = strdup_range(p, (size_t)(comma - p));
        char *eq = strchr(part, '=');
        if (eq) {
            *eq = 0;
            char *k = part, *val = eq + 1;
            while (*k == '"') k++;
            size_t kl = strlen(k); while (kl && k[kl - 1] == '"') k[--kl] = 0;
            while (*val == '"') val++;
            size_t vl = strlen(val); while (vl && val[vl - 1] == '"') val[--vl] = 0;
            if (strcmp(val, "true") == 0) { Tag *b = tag_new(T_BYTE); b->i = 1; comp_set(c, k, b); }
            else if (strcmp(val, "false") == 0) { Tag *b = tag_new(T_BYTE); b->i = 0; comp_set(c, k, b); }
            else {
                char *end = NULL;
                long long iv = strtoll(val, &end, 10);
                if (end && *end == 0 && val[0]) comp_set(c, k, tag_int((int32_t)iv));
                else comp_set(c, k, tag_str(val));
            }
        }
        free(part);
        p = comma;
        if (*p == ',') p++;
        while (*p == ' ') p++;
    }
    *states = c;
}

static void collect_nbt_text(char **toks, int n, int from, char *out, size_t outlen) {
    out[0] = 0;
    for (int i = from; i < n; i++) {
        if (toks[i][0] != '{') continue;
        size_t used = strlen(out);
        snprintf(out + used, outlen - used, "%s%s", used ? " " : "", toks[i]);
    }
}

static void parse_line_cmd(const char *line, Entries *es) {
    char *toks[256];
    int n = tok_split(line, toks, 256);
    if (n == 0) return;
    char *cmd = toks[0];
    if (cmd[0] == '/') cmd++;
    char low[32];
    size_t cl = strlen(cmd); if (cl > 31) cl = 31;
    for (size_t i = 0; i < cl; i++) { char c = cmd[i]; low[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
    low[cl] = 0;

    if (strcmp(low, "setblock") == 0 && n >= 5) {
        double x, y, z; int rx, ry, rz;
        if (!coord_num(toks[1], &x, &rx) || !coord_num(toks[2], &y, &ry) || !coord_num(toks[3], &z, &rz)) { ent_warn(es, "setblock 坐标无效"); return; }
        Entry e; memset(&e, 0, sizeof(e));
        e.kind = K_BLOCK;
        parse_block_token(toks[4], e.id, sizeof(e.id), &e.states);
        e.x = x; e.y = y; e.z = z; e.haspos = 1; e.rel = (rx || ry || rz);
        char nb[8192]; collect_nbt_text(toks, n, 5, nb, sizeof(nb));
        if (nb[0]) { char err[200] = {0}; e.nbt = parse_snbt(nb, err, sizeof(err)); }
        ent_add(es, e);
    } else if (strcmp(low, "summon") == 0 && n >= 2) {
        Entry e; memset(&e, 0, sizeof(e));
        e.kind = K_ENTITY;
        norm_id(toks[1], e.id, sizeof(e.id));
        int rest = 2;
        if (n >= 5) {
            double x, y, z; int rx, ry, rz;
            if (coord_num(toks[2], &x, &rx) && coord_num(toks[3], &y, &ry) && coord_num(toks[4], &z, &rz)) {
                e.x = x; e.y = y; e.z = z; e.haspos = 1; e.rel = (rx || ry || rz); rest = 5;
            }
        }
        char nb[8192]; collect_nbt_text(toks, n, rest, nb, sizeof(nb));
        e.nbt = nb[0] ? parse_snbt(nb, NULL, 0) : tag_comp();
        if (!e.nbt || e.nbt->t != T_COMPOUND) e.nbt = tag_comp();
        comp_del(e.nbt, "identifier");
        ent_add(es, e);
    } else if (strcmp(low, "give") == 0 && n >= 2) {
        Entry e; memset(&e, 0, sizeof(e));
        e.kind = K_ITEM;
        norm_id("minecraft:chest", e.id, sizeof(e.id));
        Tag *item = tag_comp();
        char iid[160]; norm_id(toks[1], iid, sizeof(iid));
        comp_set(item, "Name", tag_str(iid));
        int count = 1;
        for (int i = 2; i < n; i++) {
            if (toks[i][0] >= '0' && toks[i][0] <= '9') { count = atoi(toks[i]); continue; }
            if (toks[i][0] == '{') {
                Tag *t = parse_snbt(toks[i], NULL, 0);
                if (t && t->t == T_COMPOUND) {
                    for (int k = 0; k < t->nkeys; k++) comp_set(item, t->keys[k], t->vals[k]);
                }
                break;
            }
        }
        Tag *ct = tag_new(T_BYTE); ct->i = count > 127 ? 127 : (count < 1 ? 1 : count);
        comp_set(item, "Count", ct);
        normalize_item(item, 0);
        if (g_item_drop) {
            e.kind = K_ENTITY;
            norm_id("minecraft:item", e.id, sizeof(e.id));
            Tag *wrap = tag_comp(); comp_set(wrap, "Item", item);
            e.nbt = wrap;
        } else {
            Tag *items = tag_list(); list_add(items, item);
            Tag *box = tag_comp(); comp_set(box, "Items", items);
            e.nbt = box;
        }
        snprintf(e.extra, sizeof(e.extra), "%s", iid);
        ent_add(es, e);
    } else if (strcmp(low, "fill") == 0 && n >= 8) {
        double a[3], b[3]; int rel = 0;
        for (int i = 0; i < 3; i++) {
            int r; if (!coord_num(toks[1 + i], &a[i], &r)) { ent_warn(es, "fill 坐标无效"); return; } rel |= r;
            if (!coord_num(toks[4 + i], &b[i], &r)) { ent_warn(es, "fill 坐标无效"); return; } rel |= r;
        }
        char id[160]; Tag *states = NULL;
        parse_block_token(toks[7], id, sizeof(id), &states);
        long x0 = (long)fmin(a[0], b[0]), x1 = (long)fmax(a[0], b[0]);
        long y0 = (long)fmin(a[1], b[1]), y1 = (long)fmax(a[1], b[1]);
        long z0 = (long)fmin(a[2], b[2]), z1 = (long)fmax(a[2], b[2]);
        if ((x1 - x0 + 1) * (y1 - y0 + 1) * (z1 - z0 + 1) > 4096) { ent_warn(es, "fill 区域过大，已跳过"); return; }
        for (long x = x0; x <= x1; x++) for (long y = y0; y <= y1; y++) for (long z = z0; z <= z1; z++) {
            Entry e; memset(&e, 0, sizeof(e));
            e.kind = K_BLOCK; snprintf(e.id, sizeof(e.id), "%s", id);
            e.states = states; e.x = (double)x; e.y = (double)y; e.z = (double)z;
            e.haspos = 1; e.rel = rel;
            ent_add(es, e);
        }
    } else {
        int has_brace = strchr(line, '{') != NULL;
        int has_colon = strchr(line, ':') != NULL || strstr(line, "：") != NULL;
        size_t ll2 = strlen(line);
        int bracket_label = (ll2 > 1 && line[0] == '[' && line[ll2 - 1] == ']');
        if (!has_brace && (has_colon || bracket_label)) { /* 标签行，忽略 */ }
        else {
            char msg[128];
            snprintf(msg, sizeof(msg), "未识别的行：%.60s", line);
            ent_warn(es, msg);
        }
    }
    for (int i = 0; i < n; i++) free(toks[i]);
}

/* 主解析入口 */
static void parse_text(const char *text, Entries *es) {
    size_t i = 0, n = strlen(text);
    while (i < n) {
        char c = text[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ';' || c == ',' || c == '|') { i++; continue; }
        if (c == '#') { while (i < n && text[i] != '\n') i++; continue; }
        if (c == '/' && (text[i + 1] == '/' || text[i + 1] == '*')) { while (i < n && text[i] != '\n') i++; continue; }
        if (c == '[') {
            size_t j = i; int dep = 0; char qq = 0;
            while (j < n) {
                char ch = text[j];
                if (qq) { if (ch == '\\') j++; else if (ch == qq) qq = 0; }
                else if (ch == '"' || ch == '\'') qq = ch;
                else if (ch == '[') dep++;
                else if (ch == ']') { dep--; if (dep == 0) { j++; break; } }
                j++;
            }
            char *inner = strdup_range(text + i + 1, (j > i + 1 ? j - i - 2 : 0));
            int looks_list = 0;
            if (strchr(inner, '{') || strchr(inner, '[')) looks_list = 1;
            {
                const char *p2 = inner;
                while (*p2 == ' ' || *p2 == '\t') p2++;
                if ((p2[0] == 'B' || p2[0] == 'I' || p2[0] == 'L') && p2[1] == ';') looks_list = 1;
            }
            free(inner);
            if (!looks_list) { i = j; continue; }   /* 分节标题，跳过 */
        }
        if (c == '{' || c == '[') {
            size_t st = i; int depth = 0; char q = 0;
            while (i < n) {
                char ch = text[i];
                if (q) { if (ch == '\\') i++; else if (ch == q) q = 0; }
                else if (ch == '"' || ch == '\'') q = ch;
                else if (ch == '{' || ch == '[') depth++;
                else if (ch == '}' || ch == ']') { depth--; if (depth == 0) { i++; break; } }
                i++;
            }
            char *blk = strdup_range(text + st, i - st);
            char err[200] = {0};
            Tag *v = parse_snbt(blk, err, sizeof(err));
            if (!v) { char msg[300]; snprintf(msg, sizeof(msg), "无法解析的 NBT：%.120s", err); ent_warn(es, msg); }
            else if (v->t == T_LIST) { for (int k = 0; k < v->nitems; k++) snbt_to_entry(v->items[k], es); }
            else snbt_to_entry(v, es);
            free(blk);
            continue;
        }
        /* 一行 */
        size_t st = i;
        while (i < n && text[i] != '\n') i++;
        char *line = strdup_range(text + st, i - st);
        /* 去首尾空白 */
        char *L = line;
        while (*L == ' ' || *L == '\t' || *L == '\r') L++;
        size_t ll = strlen(L);
        while (ll && (L[ll - 1] == ' ' || L[ll - 1] == '\t' || L[ll - 1] == '\r')) L[--ll] = 0;
        if (ll) {
            if (L[0] == '@') {
                /* @block id x y z {nbt} / @entity id x y z {nbt} */
                char *toks[256];
                int tn = tok_split(L + 1, toks, 256);
                if (tn >= 2) {
                    Entry e; memset(&e, 0, sizeof(e));
                    int isent = (strcmp(toks[0], "entity") == 0);
                    e.kind = isent ? K_ENTITY : K_BLOCK;
                    norm_id(toks[1], e.id, sizeof(e.id));
                    int k = 2;
                    double v[3]; int rel = 0, got = 0;
                    while (k < tn && got < 3) {
                        double d; int r;
                        if (!coord_num(toks[k], &d, &r)) break;
                        v[got++] = d; rel |= r; k++;
                    }
                    if (got == 3) { e.x = v[0]; e.y = v[1]; e.z = v[2]; e.haspos = 1; e.rel = rel; }
                    char nb[8192]; collect_nbt_text(toks, tn, k, nb, sizeof(nb));
                    if (nb[0]) e.nbt = parse_snbt(nb, NULL, 0);
                    if (isent) { if (!e.nbt) e.nbt = tag_comp(); comp_del(e.nbt, "identifier"); }
                    ent_add(es, e);
                }
                for (int t = 0; t < tn; t++) free(toks[t]);
            } else {
                parse_line_cmd(L, es);
            }
        }
        free(line);
    }
}

/* ---------------- 结构构建 ---------------- */
typedef struct {
    int x, y, z;
    char name[160];
    Tag *states;
    Tag *nbt;
} Block;

typedef struct {
    char id[160];
    double x, y, z;
    Tag *nbt;
} Ent;

typedef struct { Block *b; int nb, cb; Ent *e; int ne, ce; int fsx, fsy, fsz; int pad_up; } Struct;

static void st_block(Struct *s, int x, int y, int z, const char *name, Tag *states, Tag *nbt) {
    if (s->nb >= s->cb) { s->cb = s->cb ? s->cb * 2 : 32; s->b = (Block *)realloc(s->b, sizeof(Block) * s->cb); }
    Block *b = &s->b[s->nb++];
    b->x = x; b->y = y; b->z = z;
    snprintf(b->name, sizeof(b->name), "%s", name);
    b->states = states; b->nbt = nbt;
}
static void st_ent(Struct *s, const char *id, double x, double y, double z, Tag *nbt) {
    if (s->ne >= s->ce) { s->ce = s->ce ? s->ce * 2 : 16; s->e = (Ent *)realloc(s->e, sizeof(Ent) * s->ce); }
    Ent *e = &s->e[s->ne++];
    snprintf(e->id, sizeof(e->id), "%s", id);
    e->x = x; e->y = y; e->z = z; e->nbt = nbt;
}

typedef struct { int x, y, z; } I3;

static int i3_in(I3 *a, int n, int x, int y, int z) {
    for (int i = 0; i < n; i++) if (a[i].x == x && a[i].y == y && a[i].z == z) return 1;
    return 0;
}

static void build_struct(Entries *es, Struct *st, int spacing, int cols) {
    int n = es->n;
    I3 *used = (I3 *)calloc((size_t)n * 2 + 8, sizeof(I3));
    int nu = 0;
    for (int i = 0; i < n; i++) {
        Entry *e = &es->e[i];
        if (!e->haspos || e->rel) continue;
        used[nu].x = (int)floor(e->x); used[nu].y = (int)floor(e->y); used[nu].z = (int)floor(e->z); nu++;
    }
    int autoIdx = 0;
    for (int i = 0; i < n; i++) {
        Entry *e = &es->e[i];
        int abs = e->haspos && !e->rel;
        int x, y, z;
        double fx, fy, fz;
        if (abs) {
            x = (int)floor(e->x); y = (int)floor(e->y); z = (int)floor(e->z);
            fx = e->x; fy = e->y; fz = e->z;
        } else {
            for (;;) {
                int cx = (autoIdx % cols) * (1 + spacing);
                int cz = (autoIdx / cols) * (1 + spacing);
                autoIdx++;
                if (!i3_in(used, nu, cx, 0, cz)) { x = cx; y = 0; z = cz; break; }
            }
            fx = x + 0.5; fy = 0; fz = z + 0.5;
        }
        if (nu < n * 2 + 8) { used[nu].x = x; used[nu].y = 0; used[nu].z = z; nu++; }
        if (e->kind == K_ENTITY) st_ent(st, e->id, fx, fy, fz, e->nbt);
        else st_block(st, x, y, z, e->id, e->states, e->nbt);
    }
    free(used);
}

/* ---------------- 结构 NBT 文本（SNBT）直接 1:1 还原 ---------------- */
static int looks_like_structure(Tag *v) {
    if (!v || v->t != T_COMPOUND) return 0;
    Tag *sz = comp_get(v, "size");
    Tag *stc = comp_get(v, "structure");
    if (!sz || sz->t != T_LIST || sz->nitems != 3) return 0;
    if (!stc || stc->t != T_COMPOUND) return 0;
    Tag *bi = comp_get(stc, "block_indices");
    return bi && (bi->t == T_LIST || bi->t == T_INT_ARRAY);
}

/* 如果是结构 NBT 文本就返回根标签，否则 NULL */
static Tag *parse_structure_text(const char *text) {
    if (!text) return NULL;
    const char *t = text;
    while (*t == ' ' || *t == '\t' || *t == '\r' || *t == '\n' || *t == '\xEF' || *t == '\xBB' || *t == '\xBF') t++;
    /* 兼容 "structure: {...}" 这种带根标签名的写法：从第一个 { 开始，取到配对的 } */
    if (*t != '{') {
        const char *b = strchr(t, '{');
        if (!b || b - t > 256) return NULL;
        t = b;
    }
    size_t i = 0, n = strlen(t);
    int depth = 0;
    char q = 0;
    size_t end = 0;
    for (; i < n; i++) {
        char c = t[i];
        if (q) { if (c == '\\') { i++; continue; } if (c == q) q = 0; }
        else if (c == '"' || c == '\'') q = c;
        else if (c == '{') depth++;
        else if (c == '}') { depth--; if (depth == 0) { end = i + 1; break; } }
    }
    if (!end) return NULL;
    char *blk = strdup_range(t, end);
    char err[200] = {0};
    Tag *v = parse_snbt(blk, err, sizeof(err));
    free(blk);
    if (!v) return NULL;
    if (!looks_like_structure(v)) { tag_free(v); return NULL; }
    return v;
}

static int layer_len(Tag *t) {
    if (!t) return 0;
    if (t->t == T_LIST) return t->nitems;
    if (t->t == T_INT_ARRAY || t->t == T_BYTE_ARRAY) return t->nia;
    return 0;
}
static int layer_at(Tag *t, int i) {
    if (!t) return -1;
    if (t->t == T_LIST) { if (i < 0 || i >= t->nitems) return -1; Tag *v = t->items[i]; if (!v) return -1; return (int)v->i; }
    if (i >= 0 && i < t->nia) return t->ia[i];
    return -1;
}

/* 把结构 NBT 文本原样搬回方块/实体，不做任何「装进箱子」的加工 */
static int build_struct_from_nbt(Tag *root, Struct *st) {
    Tag *sz = comp_get(root, "size");
    Tag *stc = comp_get(root, "structure");
    if (!sz || sz->t != T_LIST || sz->nitems != 3 || !stc) return 0;
    int sx = (int)sz->items[0]->i, sy = (int)sz->items[1]->i, szz = (int)sz->items[2]->i;
    if (sx <= 0 || sy <= 0 || szz <= 0) return 0;
    if ((double)sx * sy * szz > 8.0e7) return 0;

    Tag *bi = comp_get(stc, "block_indices");
    Tag *layer0 = NULL;
    if (bi) {
        if (bi->t == T_LIST) { if (bi->nitems >= 1) layer0 = bi->items[0]; }
        else layer0 = bi;
    }
    if (!layer0) return 0;

    Tag *palC = comp_get(stc, "palette");
    Tag *palDef = palC ? (palC->t == T_COMPOUND && comp_get(palC, "default") ? comp_get(palC, "default") : palC) : NULL;
    Tag *bpal = palDef ? comp_get(palDef, "block_palette") : NULL;
    if (!bpal || bpal->t != T_LIST) return 0;
    int npal = bpal->nitems;

    long total = (long)sx * sy * szz;
    int *bidx = (int *)malloc(sizeof(int) * (size_t)total);
    for (long i = 0; i < total; i++) bidx[i] = -1;

    for (long p = 0; p < total; p++) {
        int vi = layer_at(layer0, (int)p);
        if (vi < 0 || vi >= npal) continue;
        Tag *pe = bpal->items[vi];
        if (!pe || pe->t != T_COMPOUND) continue;
        Tag *nm = comp_get(pe, "name");
        if (!nm || nm->t != T_STRING || !nm->s[0]) continue;
        if (!strcmp(nm->s, "minecraft:air") || !strcmp(nm->s, "minecraft:structure_void")) continue;
        int x = (int)(p / ((long)sy * szz));
        long rem = p % ((long)sy * szz);
        int y = (int)(rem / szz), z = (int)(rem % szz);
        Tag *states = comp_get(pe, "states");
        st_block(st, x, y, z, nm->s, states ? tag_clone(states) : tag_comp(), NULL);
        bidx[p] = st->nb - 1;
    }

    /* 方块实体（箱子里的东西、牌子文字、命令方块指令…都在这儿，原样保留） */
    Tag *bpd = palDef ? comp_get(palDef, "block_position_data") : NULL;
    if (bpd && bpd->t == T_COMPOUND) {
        for (int i = 0; i < bpd->nkeys; i++) {
            long p = strtol(bpd->keys[i], NULL, 10);
            Tag *wrap = bpd->vals[i];
            if (!wrap || wrap->t != T_COMPOUND) continue;
            Tag *be = comp_get(wrap, "block_entity_data");
            if (!be || be->t != T_COMPOUND) continue;
            if (p >= 0 && p < total && bidx[p] >= 0) st->b[bidx[p]].nbt = tag_clone(be);
        }
    }

    /* 实体 */
    Tag *ents = comp_get(stc, "entities");
    if (ents && ents->t == T_LIST) {
        for (int i = 0; i < ents->nitems; i++) {
            Tag *en = ents->items[i];
            if (!en || en->t != T_COMPOUND) continue;
            Tag *nb = comp_get(en, "nbt");
            Tag *idT = comp_get(en, "identifier");
            if ((!idT || idT->t != T_STRING) && nb) idT = comp_get(nb, "identifier");
            const char *id = (idT && idT->t == T_STRING) ? idT->s : "minecraft:pig";
            Tag *pos = comp_get(en, "pos");
            double x = 0, y = 0, z = 0;
            if (pos && pos->t == T_LIST && pos->nitems >= 3) {
                x = (pos->items[0]->t == T_FLOAT || pos->items[0]->t == T_DOUBLE) ? pos->items[0]->d : (double)pos->items[0]->i;
                y = (pos->items[1]->t == T_FLOAT || pos->items[1]->t == T_DOUBLE) ? pos->items[1]->d : (double)pos->items[1]->i;
                z = (pos->items[2]->t == T_FLOAT || pos->items[2]->t == T_DOUBLE) ? pos->items[2]->d : (double)pos->items[2]->i;
            }
            st_ent(st, id, x, y, z, (nb && nb->t == T_COMPOUND) ? tag_clone(nb) : tag_comp());
        }
    }
    free(bidx);
    st->fsx = sx; st->fsy = sy; st->fsz = szz;
    return (st->nb > 0 || st->ne > 0) ? 1 : 0;
}

/* 单个物品不再一台箱子：每 27 件装进同一台箱子（箱子容量就是 27 格） */
static void merge_items_into_chests(Entries *es) {
    Entries out;
    memset(&out, 0, sizeof(out));
    int lastBox = -1;
    for (int i = 0; i < es->n; i++) {
        Entry *e = &es->e[i];
        if (e->kind != K_ITEM) { ent_add(&out, *e); lastBox = -1; continue; }
        Tag *src = e->nbt ? comp_get(e->nbt, "Items") : NULL;
        if (!src || src->t != T_LIST || src->nitems == 0) { ent_add(&out, *e); lastBox = -1; continue; }
        int used = (lastBox >= 0) ? layer_len(comp_get(out.e[lastBox].nbt, "Items")) : 999;
        if (lastBox < 0 || used >= 27) {
            Entry b;
            memset(&b, 0, sizeof(b));
            b.kind = K_ITEM;
            snprintf(b.id, sizeof(b.id), "%s", e->id);
            snprintf(b.extra, sizeof(b.extra), "%s", e->extra);
            b.nbt = tag_comp();
            comp_set(b.nbt, "Items", tag_list());
            /* 原物品有自定义名字：写到方块实体的 CustomName，拆下来还是那个名字 */
            {
                Tag *disp = e->nbt ? comp_get(e->nbt, "display") : NULL;
                Tag *nm = disp && disp->t == T_COMPOUND ? comp_get(disp, "Name") : NULL;
                if (!nm && e->nbt) nm = comp_get(e->nbt, "CustomName");
                if (nm && nm->t == T_STRING && nm->s && nm->s[0])
                    comp_set(b.nbt, "CustomName", tag_str(nm->s));
            }
            ent_add(&out, b);
            lastBox = out.n - 1;
            used = 0;
        }
        Tag *dst = comp_get(out.e[lastBox].nbt, "Items");
        for (int k = 0; k < src->nitems && used < 27; k++) {
            Tag *it = src->items[k];
            if (!it || it->t != T_COMPOUND) continue;
            comp_del(it, "Slot");
            Tag *sl = tag_new(T_BYTE);
            sl->i = used;
            comp_set(it, "Slot", sl);
            list_add(dst, it);
            used++;
        }
        if (used >= 27) lastBox = -1;
    }
    free(es->e);
    es->e = out.e; es->n = out.n; es->cap = out.cap;
}

/* ---------------- NBT 序列化 ---------------- */
static int tag_id(Tag *v) {
    switch (v->t) {
        case T_BYTE: return 1; case T_SHORT: return 2; case T_INT: return 3; case T_LONG: return 4;
        case T_FLOAT: return 5; case T_DOUBLE: return 6; case T_BYTE_ARRAY: return 7; case T_STRING: return 8;
        case T_LIST: return 9; case T_COMPOUND: return 10; case T_INT_ARRAY: return 11; case T_LONG_ARRAY: return 12;
        default: return 0;
    }
}

static void write_payload(Buf *b, Tag *v) {
    switch (v->t) {
        case T_BYTE: b_u8(b, (int)(v->i & 255)); break;
        case T_SHORT: b_i16(b, (int)v->i); break;
        case T_INT: b_i32(b, (int32_t)v->i); break;
        case T_LONG: b_i64(b, v->i); break;
        case T_FLOAT: b_f32(b, (float)v->d); break;
        case T_DOUBLE: b_f64(b, v->d); break;
        case T_STRING: b_str(b, v->s ? v->s : ""); break;
        case T_BYTE_ARRAY: b_i32(b, v->nia); for (int i = 0; i < v->nia; i++) b_u8(b, v->ia[i] & 255); break;
        case T_INT_ARRAY: b_i32(b, v->nia); for (int i = 0; i < v->nia; i++) b_i32(b, v->ia[i]); break;
        case T_LONG_ARRAY: b_i32(b, v->nla); for (int i = 0; i < v->nla; i++) b_i64(b, v->la[i]); break;
        case T_LIST:
            if (v->nitems == 0) { b_u8(b, 0); b_i32(b, 0); break; }
            b_u8(b, tag_id(v->items[0])); b_i32(b, v->nitems);
            for (int i = 0; i < v->nitems; i++) write_payload(b, v->items[i]);
            break;
        case T_COMPOUND:
            for (int i = 0; i < v->nkeys; i++) {
                b_u8(b, tag_id(v->vals[i]));
                b_str(b, v->keys[i]);
                write_payload(b, v->vals[i]);
            }
            b_u8(b, 0);
            break;
        default: break;
    }
}

/* ---------------- 结构 -> NBT ---------------- */
static int cmp_block_sig(Block *a, Block *b) {
    if (strcmp(a->name, b->name) != 0) return 0;
    Tag *sa = a->states, *sb = b->states;
    int na = sa ? sa->nkeys : 0, nb = sb ? sb->nkeys : 0;
    if (na != nb) return 0;
    for (int i = 0; i < na; i++) {
        Tag *v = comp_get(sb, sa->keys[i]);
        if (!v) return 0;
        if (v->t != sa->vals[i]->t) return 0;
        if (v->t == T_STRING) { if (strcmp(v->s, sa->vals[i]->s) != 0) return 0; }
        else if (v->t == T_FLOAT || v->t == T_DOUBLE) { if (v->d != sa->vals[i]->d) return 0; }
        else { if (v->i != sa->vals[i]->i) return 0; }
    }
    return 1;
}

static Tag *build_structure_nbt(Struct *st, int fill_air) {
    int x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0, first = 1;
    for (int i = 0; i < st->nb; i++) {
        Block *b = &st->b[i];
        if (first) { x0 = x1 = b->x; y0 = y1 = b->y; z0 = z1 = b->z; first = 0; }
        if (b->x < x0) x0 = b->x; if (b->x > x1) x1 = b->x;
        if (b->y < y0) y0 = b->y; if (b->y > y1) y1 = b->y;
        if (b->z < z0) z0 = b->z; if (b->z > z1) z1 = b->z;
    }
    for (int i = 0; i < st->ne; i++) {
        Ent *e = &st->e[i];
        int x = (int)floor(e->x), y = (int)floor(e->y), z = (int)floor(e->z);
        if (first) { x0 = x1 = x; y0 = y1 = y; z0 = z1 = z; first = 0; }
        if (x < x0) x0 = x; if (x > x1) x1 = x;
        if (y < y0) y0 = y; if (y > y1) y1 = y;
        if (z < z0) z0 = z; if (z > z1) z1 = z;
    }
    int sx = x1 - x0 + 1, sy = y1 - y0 + 1, sz = z1 - z0 + 1;
    /* 从结构文件 1:1 还原时保留原始尺寸（否则四周的空气层会被裁掉，内容整体位移） */
    if (st->fsx > 0 && st->fsy > 0 && st->fsz > 0) {
        int ok = 1;
        for (int i = 0; i < st->nb; i++) {
            Block *b = &st->b[i];
            if (b->x < 0 || b->y < 0 || b->z < 0 || b->x >= st->fsx || b->y >= st->fsy || b->z >= st->fsz) { ok = 0; break; }
        }
        if (ok) { x0 = 0; y0 = 0; z0 = 0; sx = st->fsx; sy = st->fsy; sz = st->fsz; }
    }
    if (sx < 1) sx = 1; if (sy < 1) sy = 1; if (sz < 1) sz = 1;
    /* 在游戏里用结构方块加载时，内容会比结构方块低一格；这里先在底下垫一层空气，
       让内容正好长在结构方块所在那一层（结构方块被覆盖没关系） */
    if (st->pad_up && sy < 256) { y0 -= 1; sy += 1; }
    size_t total = (size_t)sx * sy * sz;

    /* 关键修复：导出前把每个方块的状态补全（缺状态 = 游戏里变空气） */
    for (int i = 0; i < st->nb; i++)
        st->b[i].states = full_states(st->b[i].name, st->b[i].states);

    /* 调色板 */
    Block **pal = (Block **)calloc(st->nb + 2, sizeof(Block *));
    int npal = 0;
    int *idx = (int *)malloc(sizeof(int) * (st->nb + 1));
    for (int i = 0; i < st->nb; i++) {
        int found = -1;
        for (int j = 0; j < npal; j++) if (cmp_block_sig(&st->b[i], pal[j])) { found = j; break; }
        if (found < 0) { pal[npal] = &st->b[i]; found = npal++; }
        idx[i] = found + 1; /* 0 = air */
    }
    int *layer0 = (int *)malloc(sizeof(int) * total);
    for (size_t i = 0; i < total; i++) layer0[i] = fill_air ? 0 : -1;

    Tag *posData = tag_comp();
    for (int i = 0; i < st->nb; i++) {
        Block *b = &st->b[i];
        size_t p = (size_t)(b->x - x0) * (size_t)sy * sz + (size_t)(b->y - y0) * sz + (size_t)(b->z - z0);
        layer0[p] = idx[i];
        if (b->nbt) {
            Tag *nbt = tag_clone(b->nbt);   /* 克隆，别把条目里的标签搬进 root 被一起释放 */
            /* 原本就有正确 id 的方块实体（从结构文件还原的）不要覆盖 */
            Tag *idExisting = comp_get(nbt, "id");
            if (!idExisting || idExisting->t != T_STRING || !idExisting->s[0])
                comp_set(nbt, "id", tag_str(be_id_for(b->name)));
            /* 方块实体坐标是「相对结构原点」的，不能写世界坐标 */
            comp_set(nbt, "x", tag_int(b->x - x0));
            comp_set(nbt, "y", tag_int(b->y - y0));
            comp_set(nbt, "z", tag_int(b->z - z0));
            if (!comp_get(nbt, "isMovable")) comp_set(nbt, "isMovable", tag_byte(1));
            if (!comp_get(nbt, "Findable")) comp_set(nbt, "Findable", tag_byte(0));
            Tag *wrap = tag_comp();
            comp_set(wrap, "block_entity_data", nbt);
            char key[32]; snprintf(key, sizeof(key), "%zu", p);
            comp_set(posData, key, wrap);
        }
    }

    Tag *paletteList = tag_list();
    Tag *airStates = tag_comp();
    Tag *airEntry = tag_comp();
    comp_set(airEntry, "name", tag_str("minecraft:air"));
    comp_set(airEntry, "states", airStates);
    comp_set(airEntry, "version", tag_int(BLOCK_VERSION));
    list_add(paletteList, airEntry);
    for (int i = 0; i < npal; i++) {
        Tag *pe = tag_comp();
        comp_set(pe, "name", tag_str(pal[i]->name));
        comp_set(pe, "states", pal[i]->states ? tag_clone(pal[i]->states) : tag_comp());
        comp_set(pe, "version", tag_int(BLOCK_VERSION));
        list_add(paletteList, pe);
    }

    Tag *layer0List = tag_list(), *layer1List = tag_list();
    for (size_t i = 0; i < total; i++) { list_add(layer0List, tag_int(layer0[i])); list_add(layer1List, tag_int(-1)); }
    Tag *indices = tag_list();
    list_add(indices, layer0List);
    list_add(indices, layer1List);

    Tag *ents = tag_list();
    for (int i = 0; i < st->ne; i++) {
        Ent *e = &st->e[i];
        Tag *nbt = e->nbt ? tag_clone(e->nbt) : tag_comp();
        if (!comp_get(nbt, "identifier")) comp_set(nbt, "identifier", tag_str(e->id));
        Tag *posList = tag_list();
        list_add(posList, tag_new(T_FLOAT)); posList->items[0]->d = e->x - x0;
        list_add(posList, tag_new(T_FLOAT)); posList->items[1]->d = e->y - y0;
        list_add(posList, tag_new(T_FLOAT)); posList->items[2]->d = e->z - z0;
        comp_set(nbt, "Pos", posList);
        Tag *ec = tag_comp();
        comp_set(ec, "identifier", tag_str(e->id));
        Tag *pl = tag_list();
        for (int k = 0; k < 3; k++) { Tag *f = tag_new(T_FLOAT); f->d = k == 0 ? e->x - x0 : k == 1 ? e->y - y0 : e->z - z0; list_add(pl, f); }
        comp_set(ec, "pos", pl);
        comp_set(ec, "nbt", nbt);
        list_add(ents, ec);
    }

    Tag *def = tag_comp();
    comp_set(def, "block_palette", paletteList);
    comp_set(def, "block_position_data", posData);
    Tag *palComp = tag_comp();
    comp_set(palComp, "default", def);

    Tag *structure = tag_comp();
    comp_set(structure, "block_indices", indices);
    comp_set(structure, "entities", ents);
    comp_set(structure, "palette", palComp);

    Tag *root = tag_comp();
    comp_set(root, "format_version", tag_int(1));
    Tag *sizeList = tag_list();
    list_add(sizeList, tag_int(sx)); list_add(sizeList, tag_int(sy)); list_add(sizeList, tag_int(sz));
    comp_set(root, "size", sizeList);
    comp_set(root, "structure", structure);
    Tag *origin = tag_list();
    list_add(origin, tag_int(0)); list_add(origin, tag_int(0)); list_add(origin, tag_int(0));
    comp_set(root, "structure_world_origin", origin);

    free(layer0); free(pal); free(idx);
    return root;
}

/* ---------------- ZIP（store） ---------------- */
static uint32_t crc_table[256];
static void crc_init(void) {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[i] = c;
    }
}
static uint32_t crc32_buf(const unsigned char *p, size_t n, uint32_t crc) {
    crc = crc ^ 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) crc = crc_table[(crc ^ p[i]) & 255] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

typedef struct { char name[256]; unsigned char *data; size_t len; } ZFile;

static void zip_build(ZFile *f, int n, Buf *out) {
    crc_init();
    size_t offset = 0;
    Buf central = {0};
    for (int i = 0; i < n; i++) {
        uint32_t crc = crc32_buf(f[i].data, f[i].len, 0);
        size_t nameLen = strlen(f[i].name);
        Buf lh = {0};
        /* local header */
        buf_need(&lh, 30 + nameLen);
        b_i32(&lh, 0x04034b50);
        b_i16(&lh, 20); b_i16(&lh, 0x0800); b_i16(&lh, 0); b_i16(&lh, 0); b_i16(&lh, 0);
        b_i32(&lh, (int32_t)crc); b_i32(&lh, (int32_t)f[i].len); b_i32(&lh, (int32_t)f[i].len);
        b_i16(&lh, (int)nameLen); b_i16(&lh, 0);
        buf_need(&lh, nameLen); memcpy(lh.p + lh.n, f[i].name, nameLen); lh.n += nameLen;

        /* central */
        buf_need(&central, 46 + nameLen);
        b_i32(&central, 0x02014b50);
        b_i16(&central, 20); b_i16(&central, 20); b_i16(&central, 0x0800); b_i16(&central, 0);
        b_i16(&central, 0); b_i16(&central, 0);
        b_i32(&central, (int32_t)crc); b_i32(&central, (int32_t)f[i].len); b_i32(&central, (int32_t)f[i].len);
        b_i16(&central, (int)nameLen); b_i16(&central, 0); b_i16(&central, 0);
        b_i16(&central, 0); b_i16(&central, 0); b_i32(&central, 0);
        b_i32(&central, (int32_t)offset);
        buf_need(&central, nameLen); memcpy(central.p + central.n, f[i].name, nameLen); central.n += nameLen;

        buf_need(out, lh.n + f[i].len);
        memcpy(out->p + out->n, lh.p, lh.n); out->n += lh.n;
        memcpy(out->p + out->n, f[i].data, f[i].len); out->n += f[i].len;
        offset += lh.n + f[i].len;
        free(lh.p);
    }
    buf_need(out, central.n + 22);
    memcpy(out->p + out->n, central.p, central.n); out->n += central.n;
    b_i32(out, 0x06054b50);
    b_i16(out, 0); b_i16(out, 0);
    b_i16(out, n); b_i16(out, n);
    b_i32(out, (int32_t)central.n);
    b_i32(out, (int32_t)offset);
    b_i16(out, 0);
    free(central.p);
}

/* ---------------- NBT 读取（小端，Bedrock 结构文件） ---------------- */
typedef struct { const unsigned char *p; size_t n, i; int err; } Rd;

static int rd_need(Rd *r, size_t k) { if (r->i + k > r->n) { r->err = 1; return 0; } return 1; }
static int rd_u8(Rd *r) { if (!rd_need(r, 1)) return 0; return r->p[r->i++]; }
static int64_t rd_be(Rd *r, int bytes) {
    if (!rd_need(r, (size_t)bytes)) return 0;
    uint64_t v = 0;
    for (int i = 0; i < bytes; i++) v |= ((uint64_t)r->p[r->i + i]) << (8 * i);
    r->i += bytes;
    if (bytes < 8) {
        uint64_t sign = 1ULL << (bytes * 8 - 1);
        if (v & sign) v |= ~((1ULL << (bytes * 8)) - 1);
    }
    return (int64_t)v;
}
static char *rd_str(Rd *r) {
    int len = (int)(rd_be(r, 2) & 0xFFFF);
    if (len < 0) len = 0;
    if (!rd_need(r, (size_t)len)) return strdup("");
    char *s = (char *)malloc((size_t)len + 1);
    memcpy(s, r->p + r->i, (size_t)len);
    s[len] = 0;
    r->i += (size_t)len;
    return s;
}
static Tag *rd_payload(Rd *r, int type, int depth);

static Tag *rd_payload(Rd *r, int type, int depth) {
    if (r->err || depth > 64) { r->err = 1; return NULL; }
    Tag *t = tag_new(type);
    switch (type) {
        case T_BYTE: t->i = (int8_t)rd_be(r, 1); break;
        case T_SHORT: t->i = (int16_t)rd_be(r, 2); break;
        case T_INT: t->i = (int32_t)rd_be(r, 4); break;
        case T_LONG: t->i = rd_be(r, 8); break;
        case T_FLOAT: { int32_t u = (int32_t)rd_be(r, 4); float f; memcpy(&f, &u, 4); t->d = f; break; }
        case T_DOUBLE: { int64_t u = rd_be(r, 8); double d; memcpy(&d, &u, 8); t->d = d; break; }
        case T_STRING: t->s = rd_str(r); break;
        case T_LIST: {
            int it = rd_u8(r);
            int n = (int32_t)rd_be(r, 4);
            if (n < 0 || n > 20000000) { r->err = 1; break; }
            for (int k = 0; k < n; k++) {
                Tag *c = rd_payload(r, it, depth + 1);
                if (!c) break;
                list_add(t, c);
            }
            break;
        }
        case T_COMPOUND: {
            for (;;) {
                int ct = rd_u8(r);
                if (r->err) break;
                if (ct == 0) break;
                char *k = rd_str(r);
                Tag *c = rd_payload(r, ct, depth + 1);
                if (!c) { free(k); break; }
                comp_set(t, k, c);
                free(k);
            }
            break;
        }
        case T_BYTE_ARRAY: {
            int n = (int32_t)rd_be(r, 4);
            if (n < 0 || !rd_need(r, (size_t)n)) { r->err = 1; break; }
            t->ia = (int32_t *)malloc(sizeof(int32_t) * (size_t)(n ? n : 1));
            for (int k = 0; k < n; k++) t->ia[k] = (int8_t)r->p[r->i + (size_t)k];
            t->nia = n;
            r->i += (size_t)n;
            break;
        }
        case T_INT_ARRAY: {
            int n = (int32_t)rd_be(r, 4);
            if (n < 0 || !rd_need(r, (size_t)n * 4)) { r->err = 1; break; }
            t->ia = (int32_t *)malloc(sizeof(int32_t) * (size_t)(n ? n : 1));
            for (int k = 0; k < n; k++) t->ia[k] = (int32_t)rd_be(r, 4);
            t->nia = n;
            break;
        }
        case T_LONG_ARRAY: {
            int n = (int32_t)rd_be(r, 4);
            if (n < 0 || !rd_need(r, (size_t)n * 8)) { r->err = 1; break; }
            t->la = (int64_t *)malloc(sizeof(int64_t) * (size_t)(n ? n : 1));
            t->nla = n;
            for (int k = 0; k < n; k++) t->la[k] = rd_be(r, 8);
            break;
        }
        default: r->err = 1; return NULL;
    }
    return t;
}

/* 读取整个 .mcstructure（根为命名复合标签）；成功返回 Tag，失败返回 NULL */
static Tag *read_structure_file(const unsigned char *buf, size_t len, char **root_name) {
    Rd r;
    r.p = buf; r.n = len; r.i = 0; r.err = 0;
    int type = rd_u8(&r);
    if (type != T_COMPOUND) return NULL;
    char *nm = rd_str(&r);
    Tag *t = rd_payload(&r, T_COMPOUND, 0);
    if (r.err) return NULL;
    if (root_name) *root_name = nm; else free(nm);
    return t;
}

/* ---------------- NBT -> SNBT 文本 ---------------- */
static void buf_puts(Buf *b, const char *s) {
    size_t L = strlen(s);
    buf_need(b, L);
    memcpy(b->p + b->n, s, L);
    b->n += L;
}
static void buf_printf(Buf *b, const char *fmt, ...) {
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    buf_puts(b, tmp);
}
static void snbt_quoted(Buf *b, const char *s) {
    b_u8(b, '"');
    for (const char *p = s; *p; p++) {
        unsigned char c = (unsigned char)*p;
        switch (c) {
            case '"': buf_puts(b, "\\\""); break;
            case '\\': buf_puts(b, "\\\\"); break;
            case '\n': b_u8(b, '\n'); break;   /* 换行原样输出：与原始 NBT 字符串字节一致，任何解析器回读都不失真 */
            case '\r': b_u8(b, '\r'); break;
            case '\t': b_u8(b, '\t'); break;
            default: b_u8(b, c); break;
        }
    }
    b_u8(b, '"');
}
static void snbt_indent(Buf *b, int n) { for (int i = 0; i < n; i++) buf_puts(b, "  "); }

static void snbt_value(Buf *b, const Tag *v, int indent) {
    char num[64];
    switch (v->t) {
        case T_BYTE: buf_printf(b, "%db", (int)(int8_t)v->i); break;
        case T_SHORT: buf_printf(b, "%ds", (int)(int16_t)v->i); break;
        case T_INT: buf_printf(b, "%d", (int)(int32_t)v->i); break;
        case T_LONG: buf_printf(b, "%lldL", (long long)v->i); break;
        case T_FLOAT: {
            snprintf(num, sizeof(num), "%.9g", (double)(float)v->d);
            if (!strchr(num, '.') && !strchr(num, 'e') && !strchr(num, 'E')) strncat(num, ".0", sizeof(num) - strlen(num) - 1);
            buf_printf(b, "%sf", num);
            break;
        }
        case T_DOUBLE: {
            snprintf(num, sizeof(num), "%.17g", v->d);
            if (!strchr(num, '.') && !strchr(num, 'e') && !strchr(num, 'E')) strncat(num, ".0", sizeof(num) - strlen(num) - 1);
            buf_printf(b, "%sd", num);
            break;
        }
        case T_STRING: snbt_quoted(b, v->s ? v->s : ""); break;
        case T_LIST: {
            if (v->nitems == 0) { buf_puts(b, "[]"); break; }
            buf_puts(b, "[\n");
            for (int i = 0; i < v->nitems; i++) {
                snbt_indent(b, indent + 1);
                snbt_value(b, v->items[i], indent + 1);
                if (i + 1 < v->nitems) buf_puts(b, ",");
                buf_puts(b, "\n");
            }
            snbt_indent(b, indent);
            buf_puts(b, "]");
            break;
        }
        case T_COMPOUND: {
            if (v->nkeys == 0) { buf_puts(b, "{}"); break; }
            buf_puts(b, "{\n");
            for (int i = 0; i < v->nkeys; i++) {
                snbt_indent(b, indent + 1);
                snbt_quoted(b, v->keys[i]);
                buf_puts(b, ": ");
                snbt_value(b, v->vals[i], indent + 1);
                if (i + 1 < v->nkeys) buf_puts(b, ",");
                buf_puts(b, "\n");
            }
            snbt_indent(b, indent);
            buf_puts(b, "}");
            break;
        }
        case T_BYTE_ARRAY: {
            buf_puts(b, "[B;");
            for (int i = 0; i < v->nia; i++) buf_printf(b, "%s%db", i ? "," : "", (int)(int8_t)v->ia[i]);
            buf_puts(b, "]");
            break;
        }
        case T_INT_ARRAY: {
            buf_puts(b, "[I;");
            for (int i = 0; i < v->nia; i++) buf_printf(b, "%s%d", i ? "," : "", v->ia[i]);
            buf_puts(b, "]");
            break;
        }
        case T_LONG_ARRAY: {
            buf_puts(b, "[L;");
            for (int i = 0; i < v->nla; i++) buf_printf(b, "%s%lldL", i ? "," : "", (long long)v->la[i]);
            buf_puts(b, "]");
            break;
        }
        default: buf_puts(b, "0b"); break;
    }
}

/* 结构 NBT -> SNBT 文本 */
static void nbt_to_snbt(const Tag *root, Buf *out) {
    snbt_value(out, root, 0);
    buf_puts(out, "\n");
}

/* ---------------- 对外接口 ---------------- */
typedef struct {
    unsigned char *data; size_t len;
    int blocks, entities, items;
    int sx, sy, sz;
    int ok;
    char err[400];
} GenResult;

/* 读取文本并在内存中生成 .mcstructure；成功返回 0 */
/* 把已构建好的 Struct 序列化成 .mcstructure */
static int gen_serialize(Struct *st, int fill_air, GenResult *res) {
    Tag *root = build_structure_nbt(st, fill_air);
    Buf b = {0};
    b_u8(&b, 10);
    b_str(&b, "");
    write_payload(&b, root);

    res->data = b.p; res->len = b.n;
    Tag *size = comp_get(root, "size");
    if (size && size->nitems == 3) { res->sx = (int)size->items[0]->i; res->sy = (int)size->items[1]->i; res->sz = (int)size->items[2]->i; }
    res->ok = 1;
    /* 结构树里的方块实体 / 实体 NBT 是从条目或结构树里「搬」进来的，root 一释放就全清了 */
    tag_free(root);
    return 0;
}

/* 直接从一个已解析的条目表生成（GUI 里改过值也走这条） */
static int generate_from_entries(Entries *es, int spacing, int cols, int fill_air,
                                 const char *name, GenResult *res) {
    (void)name;
    memset(res, 0, sizeof(*res));
    if (!es || es->n == 0) {
        snprintf(res->err, sizeof(res->err), "没有可用条目。");
        return -1;
    }
    Struct st; memset(&st, 0, sizeof(st));
    st.pad_up = 1;
    build_struct(es, &st, spacing < 0 ? 0 : spacing, cols < 1 ? 1 : cols);
    for (int i = 0; i < es->n; i++) {
        if (es->e[i].kind == K_ENTITY) res->entities++;
        else if (es->e[i].kind == K_ITEM) { res->blocks++; res->items++; }
        else res->blocks++;
    }
    return gen_serialize(&st, fill_air, res);
}

/* 从结构 NBT 标签 1:1 还原 */
static int generate_from_struct_tag(Tag *sroot, GenResult *res) {
    memset(res, 0, sizeof(*res));
    Struct st; memset(&st, 0, sizeof(st));
    if (!build_struct_from_nbt(sroot, &st)) {
        snprintf(res->err, sizeof(res->err), "结构 NBT 文本里没有可还原的方块（检查 size / block_indices / block_palette）。");
        return -1;
    }
    res->blocks = st.nb;
    res->entities = st.ne;
    return gen_serialize(&st, 1, res);   /* 结构文本还原时空气写成 palette 里的 air */
}

/* 读取文本并在内存中生成 .mcstructure；成功返回 0 */
static int generate_from_text(const char *text, int spacing, int cols, int fill_air, int want_pack,
                              const char *name, GenResult *res, Buf *pack_out) {
    memset(res, 0, sizeof(*res));
    Tag *sroot = parse_structure_text(text);
    if (sroot) {
        int rc = generate_from_struct_tag(sroot, res);
        if (rc != 0) return -1;
    } else {
        Entries es; memset(&es, 0, sizeof(es));
        parse_text(text, &es);
        if (es.n == 0) {
            entries_free(&es);
            snprintf(res->err, sizeof(res->err), "没有识别到可用内容。请确认文本是 NBT 预设（{...}）、结构 NBT 文本或 /setblock、/summon 指令。");
            return -1;
        }
        merge_items_into_chests(&es);
        int rc = generate_from_entries(&es, spacing, cols, fill_air, name, res);
        entries_free(&es);
        if (rc != 0) return -1;
    }

    if (want_pack && pack_out) {
        char manifest[1024];
        char uuid1[64], uuid2[64];
        /* 简易 uuid（非加密随机，够用） */
        srand((unsigned)(size_t)res->data ^ (unsigned)res->len ^ (unsigned)time(NULL));
        snprintf(uuid1, sizeof(uuid1), "%08x-%04x-4%03x-%04x-%08x%04x",
                 (unsigned)rand(), (unsigned)(rand() & 0xffff), (unsigned)(rand() & 0xfff),
                 (unsigned)((rand() & 0x3fff) | 0x8000), (unsigned)rand(), (unsigned)(rand() & 0xffff));
        snprintf(uuid2, sizeof(uuid2), "%08x-%04x-4%03x-%04x-%08x%04x",
                 (unsigned)rand(), (unsigned)(rand() & 0xffff), (unsigned)(rand() & 0xfff),
                 (unsigned)((rand() & 0x3fff) | 0x8000), (unsigned)rand(), (unsigned)(rand() & 0xffff));
        snprintf(manifest, sizeof(manifest),
                 "{\n  \"format_version\": 2,\n  \"header\": {\n    \"name\": \"zhcai structure - %s\",\n"
                 "    \"description\": \"Generated from text. Use /structure load %s ~ ~ ~\",\n"
                 "    \"uuid\": \"%s\",\n    \"version\": [1, 0, 0],\n    \"min_engine_version\": [1, 16, 0]\n  },\n"
                 "  \"modules\": [\n    { \"type\": \"data\", \"uuid\": \"%s\", \"version\": [1, 0, 0] }\n  ]\n}\n",
                 name, name, uuid1, uuid2);
        ZFile zf[2];
        snprintf(zf[0].name, sizeof(zf[0].name), "manifest.json");
        zf[0].data = (unsigned char *)strdup(manifest);
        zf[0].len = strlen(manifest);
        snprintf(zf[1].name, sizeof(zf[1].name), "structures/%s.mcstructure", name);
        zf[1].data = res->data; zf[1].len = res->len;
        zip_build(zf, 2, pack_out);
        free(zf[0].data);
    }
    return 0;
}

/* ========================================================================
 * 超大文本（几百 MB ~ 1 GB）分卷支持
 * 思路：整份文本本质是「一个物品 {Block:{...},tag:{... movingEntity:{id:Beehive,Occupants:[ 第 1..N 条 ]} ...}}」
 *       Occupants / Items 这类巨型列表一条一条有几十到几百条，N 可达几百万。
 *       做法：流式扫一遍拿到列表里每条的分界偏移，再把 [前缀 + 某一批条目原文 + 后缀] 拼成小文本，
 *       交给原来的 generate_from_text 生成一卷。内存占用只跟「每卷条数」有关，跟文件总大小无关。
 * ====================================================================== */

typedef struct {
    FILE *f;
    long long size;
    char *prefix; size_t plen;      /* 开头 → 第一条条目之前（含 "[" ） */
    char *suffix; size_t slen;      /* 列表闭合 "]" → 文件结尾 */
    long long *cuts;                /* 2*nvol 个：每卷条目在文件里的起止偏移 */
    int nvol;
    long long count;                /* 列表里一共多少条 */
    long long list_open;            /* '[' 之后第一个元素的位置 */
    long long list_close;           /* ']' 的位置 */
} VolCtx;

static void vol_free(VolCtx *c) {
    if (!c) return;
    free(c->prefix); free(c->suffix); free(c->cuts);
    memset(c, 0, sizeof(*c));
}

/* 从文件读一段到新分配的缓冲 */
#ifdef _WIN32
#define vol_seek(fp, off) _fseeki64((fp), (long long)(off), SEEK_SET)
#else
#define vol_seek(fp, off) fseek((fp), (long)(off), SEEK_SET)
#endif

static void vol_trim(void) {
#if defined(_WIN32)
    extern int _heapmin(void);
    _heapmin();
#elif defined(__GLIBC__)
    extern int malloc_trim(size_t);
    malloc_trim(0);
#endif
}

static char *vol_read(FILE *f, long long off, long long len) {
    if (len < 0) return NULL;
    char *p = (char *)malloc((size_t)len + 1);
    if (!p) return NULL;
    if (vol_seek(f, off) != 0) { free(p); return NULL; }
    size_t got = fread(p, 1, (size_t)len, f);
    p[got] = 0;
    return p;
}

/* 在开头 16 KB 里找 "Occupants:[" 或 "Items:["，返回 '[' 的下标 */
static long long vol_find_list(FILE *f, long long size) {
    long long lim = size < 16384 ? size : 16384;
    char *h = vol_read(f, 0, lim);
    if (!h) return -1;
    const char *keys[3] = { "Occupants:[", "Items:[", "BlockEntityData:{" };
    long long ret = -1;
    for (int k = 0; k < 2; k++) {
        char *p = strstr(h, keys[k]);
        if (p) {
            ret = (long long)(p - h) + (long long)strlen(keys[k]);
            while (ret < lim && (h[ret] == ' ' || h[ret] == '\t')) ret++;
            if (ret >= lim) ret = -1;
            break;
        }
    }
    free(h);
    return ret;
}

/* 流式扫描列表，记录每 chunk 条的边界；返回 0 成功 */
static int vol_scan(VolCtx *c, long chunk, char *err, size_t errlen) {
    long long open = vol_find_list(c->f, c->size);
    if (open < 0) { if (err) snprintf(err, errlen, "没有找到可拆分的列表（Occupants / Items）。"); return -1; }
    c->list_open = open;

    const size_t BLK = 1 << 20;
    char *buf = (char *)malloc(BLK);
    if (!buf) { if (err) snprintf(err, errlen, "内存不足。"); return -1; }

    int cap = 64, nv = 0;
    long long *cuts = (long long *)malloc(sizeof(long long) * 2 * cap);
    long long pos = open, count = 0, firstStart = -1;
    int depth = 0, quote = 0, esc = 0, started = 0;
    long long lastStart = -1, volStart = -1, listClose = -1;
    size_t got = 0;
    int eof = 0;

    if (vol_seek(c->f, pos) != 0) { free(buf); free(cuts); return -1; }
    while (!eof) {
        got = fread(buf, 1, BLK, c->f);
        if (got == 0) break;
        if (got < BLK) eof = 1;
        for (size_t i = 0; i < got; i++) {
            char ch = buf[i];
            long long at = pos + (long long)i;
            if (quote) {
                if (esc) { esc = 0; continue; }
                if (ch == '\\') { esc = 1; continue; }
                if (ch == quote) quote = 0;
                continue;
            }
            if (ch == '"' || ch == '\'') { quote = ch; started = 1; if (depth == 0 && firstStart < 0) firstStart = at; continue; }
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') continue;
            if (depth == 0) {
                if (ch == ']') {            /* 列表结束 */
                    listClose = at;
                    if (count > 0 && volStart >= 0) {
                        /* 收尾一卷 */
                        if (nv >= cap) {
                            cap *= 2;
                            long long *nc = (long long *)realloc(cuts, sizeof(long long) * 2 * cap);
                            if (!nc) { free(buf); free(cuts); return -1; }
                            cuts = nc;
                        }
                        cuts[nv * 2] = volStart; cuts[nv * 2 + 1] = at; nv++;
                        volStart = -1;
                    }
                    goto done;
                }
                if (ch == ',') {            /* 一条结束 */
                    if (count > 0 && (count % chunk) == 0 && volStart >= 0) {
                        if (nv >= cap) {
                            cap *= 2;
                            long long *nc = (long long *)realloc(cuts, sizeof(long long) * 2 * cap);
                            if (!nc) { free(buf); free(cuts); return -1; }
                            cuts = nc;
                        }
                        cuts[nv * 2] = volStart; cuts[nv * 2 + 1] = at; nv++;
                        volStart = -1;
                    }
                    started = 0;
                    continue;
                }
                if (ch == '{' || ch == '[') {
                    if (!started) { started = 1; count++; lastStart = at; if (volStart < 0) volStart = at; }
                    if (firstStart < 0) firstStart = at;
                    depth++;
                    continue;
                }
                continue;
            }
            /* depth > 0 */
            if (ch == '{' || ch == '[') depth++;
            else if (ch == '}' || ch == ']') depth--;
        }
        pos += (long long)got;
    }
    /* 没找到闭合括号（文件被截断）时，把已有的收掉 */
    if (listClose < 0) {
        if (count > 0 && lastStart >= 0 && nv < cap) { cuts[nv * 2] = lastStart; cuts[nv * 2 + 1] = pos; nv++; }
        if (err) snprintf(err, errlen, "列表没有闭合（文本可能被截断）。");
        free(buf); free(cuts);
        return -1;
    }
done:
    free(buf);
    c->cuts = cuts;
    c->nvol = nv;
    c->count = count;
    c->list_close = listClose;
    if (firstStart < 0) { if (err) snprintf(err, errlen, "列表是空的。"); return -1; }
    c->plen = (size_t)firstStart;
    c->prefix = vol_read(c->f, 0, firstStart);
    c->slen = (size_t)(c->size - listClose);
    c->suffix = vol_read(c->f, listClose, c->size - listClose);
    if (!c->prefix || !c->suffix) { if (err) snprintf(err, errlen, "读取文件失败。"); return -1; }
    return 0;
}

/* 打开并扫描；chunk=每卷条数 */
static int vol_open(VolCtx *c, FILE *f, long long size, long chunk, char *err, size_t errlen) {
    memset(c, 0, sizeof(*c));
    c->f = f; c->size = size;
    if (chunk < 1) chunk = 1;
    return vol_scan(c, chunk, err, errlen);
}

/* 生成第 i 卷（0 起）。成功 0，结构在 out 里 */
extern char *(*g_enc_fix)(const char *s, size_t n, size_t *outn);

static int vol_gen(VolCtx *c, int i, GenResult *res, Buf *out) {
    if (i < 0 || i >= c->nvol) return -1;
    long long a = c->cuts[i * 2], b = c->cuts[i * 2 + 1];
    char *mid = vol_read(c->f, a, b - a);
    if (!mid) return -1;
    size_t total = c->plen + (size_t)(b - a) + c->slen;
    char *text = (char *)malloc(total + 1);
    if (!text) { free(mid); return -1; }
    memcpy(text, c->prefix, c->plen);
    memcpy(text + c->plen, mid, (size_t)(b - a));
    memcpy(text + c->plen + (size_t)(b - a), c->suffix, c->slen);
    text[total] = 0;
    free(mid);
    if (g_enc_fix) {
        size_t nn = 0;
        char *fx = g_enc_fix(text, total, &nn);
        if (fx) { free(text); text = fx; total = nn; }
    }
    Buf pack = {0};
    int rc = generate_from_text(text, 1, 8, 1, 0, "box", res, &pack);
    free(text);
    free(pack.p);
    if (rc != 0) return -1;
    out->p = res->data; out->n = res->len; out->cap = res->len;
    return 0;
}

/* ======================================================================
 *  合并成单个结构文件：各卷生成的结构只有那头列表内容不同，
 *  所以把每卷的「列表原始字节」首尾相接，再把列表 count 改成总条数即可。
 *  内存只跟一卷有关，输出 1 GB 也不用整份进内存。
 * ====================================================================== */

static long long le16(const unsigned char *p) { return (long long)p[0] + ((long long)p[1] << 8); }
static long long le32(const unsigned char *p) {
    return (long long)(unsigned)p[0] + ((long long)p[1] << 8) + ((long long)p[2] << 16) + ((long long)p[3] << 24);
}

/* 基岩版 NBT 是小端：长度、计数都是小端 */
static const unsigned char *nbtskip_payload(const unsigned char *p, const unsigned char *end,
                                            int type, int *ok) {
    if (!ok || !p || !end) return p;
    switch (type) {
    case 1: case 2: case 3: case 4: case 5: case 6: case 8: {
        long long n;
        if (type == 1) n = 1;
        else if (type == 2) n = 2;
        else if (type == 3) n = 4;
        else if (type == 4) n = 8;
        else if (type == 5) n = 4;
        else if (type == 6) n = 8;
        else {
            if (p + 2 > end) { *ok = 0; return p; }
            n = le16(p) + 2;
        }
        if (p + n > end) { *ok = 0; return p; }
        return p + n;
    }
    case 7: case 11: case 12: {
        if (p + 4 > end) { *ok = 0; return p; }
        long long n = le32(p);
        if (n < 0) { *ok = 0; return p; }
        if (type == 11) n *= 4;
        else if (type == 12) n *= 8;
        if (p + 4 + n > end) { *ok = 0; return p; }
        return p + 4 + n;
    }
    case 9: {
        if (p + 5 > end) { *ok = 0; return p; }
        int et = p[0];
        long long n = le32(p + 1);
        if (n < 0) { *ok = 0; return p; }
        const unsigned char *q = p + 5;
        for (long long i = 0; i < n; i++) {
            const unsigned char *r = nbtskip_payload(q, end, et, ok);
            if (!*ok || r == q) return q;
            q = r;
        }
        return q;
    }
    case 10: {
        const unsigned char *q = p;
        for (;;) {
            if (q + 1 > end) { *ok = 0; return q; }
            int t = q[0];
            q++;
            if (t == 0) return q;
            if (q + 2 > end) { *ok = 0; return q; }
            long long nl = le16(q);
            q += 2;
            if (q + nl > end) { *ok = 0; return q; }
            q += nl;
            const unsigned char *r = nbtskip_payload(q, end, t, ok);
            if (!*ok) return q;
            q = r;
        }
    }
    default:
        *ok = 0;
        return p;
    }
}

/* 在结构文件的 NBT 里找名为 name 的 TAG_List（可能埋得很深，也可能有同名假匹配）：
   把所有候选都算一遍，取「跨度最大」的那个 —— 真列表跨几十 MB，假匹配只有几百字节。 */
static int nbt_find_list(const unsigned char *b, size_t n, const char *name,
                         size_t *payStart, size_t *payEnd, long long *count) {
    size_t want = strlen(name);
    if (!b || n < 9 + want || want > 255) return 0;
    size_t bestSpan = 0;
    int found = 0;
    for (size_t i = 0; i + 9 + want <= n; i++) {
        if (b[i] != 9) continue;
        if (le16(b + i + 1) != (long long)want) continue;
        if (memcmp(b + i + 3, name, want) != 0) continue;
        size_t cpos = i + 3 + want;
        if (b[cpos] != 10) continue;
        long long cnt = le32(b + cpos + 1);
        if (cnt <= 0) continue;
        int ok = 1;
        const unsigned char *e = nbtskip_payload(b + cpos, b + n, 9, &ok);
        if (!ok) continue;
        size_t span = (size_t)(e - (b + cpos + 5));
        if (span > bestSpan) {
            bestSpan = span;
            *payStart = cpos + 5;
            *payEnd = (size_t)(e - b);
            *count = cnt;
            found = 1;
        }
    }
    return found;
}

/* 把一条超大文本的所有条目合并进一个 .mcstructure */
typedef void (*VolProg)(int i, int n, long long bytes, void *ud);

/* 输入文本不是 UTF-8（比如 GBK）时的修正钩子：由 GUI/CLI 提供，返回新分配的内存或 NULL */
char *(*g_enc_fix)(const char *s, size_t n, size_t *outn) = NULL;

static int vol_merge(VolCtx *c, FILE *out, char *err, size_t errlen, VolProg cb, void *ud) {
    if (!out) { snprintf(err, errlen, "写不了输出文件"); return -1; }
    size_t headLen = 0, tailLen = 0;
    unsigned char *tail = NULL;
    long long total = 0;
    unsigned char *head = NULL;
    int rc = 0;
    for (int i = 0; i < c->nvol; i++) {
        GenResult res; memset(&res, 0, sizeof(res));
        Buf one = {0};
        if (vol_gen(c, i, &res, &one) != 0) { snprintf(err, errlen, "第 %d 卷生成失败", i + 1); rc = -1; break; }
        unsigned char *b = one.p;
        size_t n = one.n, ps = 0, pe = 0;
        long long cnt = 0;
        if (!nbt_find_list(b, n, "Occupants", &ps, &pe, &cnt) &&
            !nbt_find_list(b, n, "Items", &ps, &pe, &cnt)) {
            snprintf(err, errlen, "结构里没找到 Occupants/Items 列表");
            free(b); rc = -1; break;
        }
        if (i == 0) {
            headLen = ps;
            head = (unsigned char *)malloc(ps);
            if (!head) { free(b); snprintf(err, errlen, "内存不够"); rc = -1; break; }
            memcpy(head, b, ps);
            tailLen = n - pe;
            tail = (unsigned char *)malloc(tailLen ? tailLen : 1);
            if (!tail) { free(head); free(b); snprintf(err, errlen, "内存不够"); rc = -1; break; }
            memcpy(tail, b + pe, tailLen);
            if (fwrite(b, 1, ps, out) != ps) { snprintf(err, errlen, "写盘失败"); free(b); rc = -1; break; }
        } else {
            if (ps != headLen || n - pe != tailLen ||
                memcmp(b, head, ps - 4) != 0 ||
                memcmp(b + pe, tail, tailLen) != 0) {
                snprintf(err, errlen, "第 %d 卷结构和第一卷不一致（内容太杂），没法合并", i + 1);
                free(b); rc = -1; break;
            }
        }
        if (fwrite(b + ps, 1, pe - ps, out) != pe - ps) { snprintf(err, errlen, "写盘失败"); free(b); rc = -1; break; }
        total += cnt;
        free(b);
        if ((i & 7) == 7) vol_trim();
        if (cb) cb(i + 1, c->nvol, total, ud);
    }
    if (rc == 0) {
        if (fwrite(tail, 1, tailLen, out) != tailLen) { snprintf(err, errlen, "写盘失败"); rc = -1; }
    }
    if (rc == 0) {
        /* 回填列表条数（count 就在 payload 前面 4 字节） */
        unsigned char cb[4] = { (unsigned char)(total & 255), (unsigned char)((total >> 8) & 255),
                                (unsigned char)((total >> 16) & 255), (unsigned char)((total >> 24) & 255) };
        if (vol_seek(out, (long long)headLen - 4) != 0 || fwrite(cb, 1, 4, out) != 4) {
            snprintf(err, errlen, "回填条数失败"); rc = -1;
        }
    }
    free(head); free(tail);
    vol_trim();
    return rc;
}
