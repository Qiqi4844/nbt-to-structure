#include "core.c"
#include <sys/stat.h>

static char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = (char *)malloc(n + 1);
    size_t got = fread(buf, 1, n, f);
    buf[got] = 0;
    fclose(f);
    if (got >= 3 && (unsigned char)buf[0] == 0xEF && (unsigned char)buf[1] == 0xBB && (unsigned char)buf[2] == 0xBF) {
        memmove(buf, buf + 3, got - 2);
    }
    *len = strlen(buf);
    return buf;
}

int main(int argc, char **argv) {
    if (argc < 3) { printf("usage: %s in.txt out.mcstructure [pack.mcpack]\n", argv[0]); return 1; }
    size_t len;
    char *text = read_file(argv[1], &len);
    if (!text) { printf("cannot read %s\n", argv[1]); return 2; }
    if (getenv("ITEM_DROP")) set_item_mode(1);
    GenResult r; Buf pack = {0};
    int rc = generate_from_text(text, 1, 8, 1, argc > 3, "box", &r, &pack);
    if (rc != 0) { printf("ERROR: %s\n", r.err); return 3; }
    FILE *o = fopen(argv[2], "wb");
    fwrite(r.data, 1, r.len, o); fclose(o);
    printf("blocks=%d entities=%d items=%d size=%dx%dx%d bytes=%zu\n", r.blocks, r.entities, r.items, r.sx, r.sy, r.sz, r.len);
    if (argc > 3) { FILE *p = fopen(argv[3], "wb"); fwrite(pack.p, 1, pack.n, p); fclose(p); printf("pack=%zu bytes\n", pack.n); }
    return 0;
}
