// Unit tests for runtime/nxpkg.c: solid .nsz, block-compressed NCZBLOCK .xcz, plain .nsp, and HtmlDocument Action Guide
// extraction (#182, #157). Synthesizes valid encrypted NCA3 headers, PFS0 ExeFS, 6-level IVFC RomFS, NCZSECTN/NCZBLOCK
// streams, and verifies full SHA-256 hash-checked extraction end-to-end.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zstd.h>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "nxcrypto.h"
#include "nxpkg.h"

static void put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void put_le64(uint8_t *p, uint64_t v) {
    put_le32(p, (uint32_t)v); put_le32(p + 4, (uint32_t)(v >> 32));
}
static uint64_t align_up(uint64_t v, uint64_t a) { return (v + a - 1) & ~(a - 1); }

static void xts_encrypt(const uint8_t key[32], uint8_t *buf, size_t n) {
    NxAes k1, k2;
    nx_aes_init(&k1, key);
    nx_aes_init(&k2, key + 16);
    for (size_t sec = 0; sec * 0x200 < n; sec++) {
        uint8_t tw[16] = {0}, t[16];
        for (int i = 0; i < 8; i++) tw[15 - i] = (uint8_t)(sec >> (8 * i));
        nx_aes_encrypt(&k2, tw, t, 16);
        for (size_t b = 0; b < 0x200; b += 16) {
            uint8_t *p = buf + sec * 0x200 + b, x[16];
            for (int i = 0; i < 16; i++) x[i] = p[i] ^ t[i];
            nx_aes_encrypt(&k1, x, x, 16);
            for (int i = 0; i < 16; i++) p[i] = x[i] ^ t[i];
            uint8_t carry = t[15] >> 7;
            for (int i = 15; i > 0; i--) t[i] = (uint8_t)(t[i] << 1 | t[i - 1] >> 7);
            t[0] = (uint8_t)(t[0] << 1) ^ (carry ? 0x87 : 0);
        }
    }
}

static void ctr_crypt(const uint8_t key[16], const uint8_t fs[0x200], uint64_t abs_off, uint8_t *buf, size_t n) {
    assert((abs_off & 15) == 0);
    NxAes aes;
    nx_aes_init(&aes, key);
    size_t blocks = (n + 15) / 16;
    uint8_t *ctr = malloc(blocks * 16);
    assert(ctr != NULL);
    for (size_t b = 0; b < blocks; b++) {
        uint8_t *c = ctr + b * 16;
        for (int j = 0; j < 8; j++) c[j] = fs[0x147 - j];
        uint64_t blk = abs_off / 16 + b;
        for (int j = 0; j < 8; j++) c[15 - j] = (uint8_t)(blk >> (8 * j));
    }
    nx_aes_encrypt(&aes, ctr, ctr, blocks * 16);
    for (size_t i = 0; i < n; i++) buf[i] ^= ctr[i];
    free(ctr);
}

static void write_bin(const char *path, const void *data, size_t n) {
    FILE *f = fopen(path, "wb");
    assert(f != NULL);
    assert(fwrite(data, 1, n, f) == n);
    assert(fclose(f) == 0);
}

static uint8_t *read_bin(const char *path, size_t *out_n) {
    FILE *f = fopen(path, "rb");
    assert(f != NULL);
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    assert(sz >= 0);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)sz + 1);
    assert(b != NULL);
    if (sz) assert(fread(b, 1, (size_t)sz, f) == (size_t)sz);
    b[sz] = 0;
    fclose(f);
    *out_n = (size_t)sz;
    return b;
}

typedef struct { uint8_t *data; size_t size; } Buf;

// Build a valid Switch RomFS image containing:
//   /html-document/ActionGuide.htdocs/index.html  (payload1)
//   /random.bin                                   (payload2 - incompressible pseudo-random bytes to exercise raw NCZBLOCK)
static const char *g_root_dir = "html-document";  // (the legal notices have other folders)
static Buf build_romfs(const uint8_t *p1, size_t n1, const uint8_t *p2, size_t n2) {
    // Directory table:
    //   0: root "" (parent=0, sibling=NONE, child=d1, file=f2)
    //   d1: "html-document" (parent=0, sibling=NONE, child=d2, file=NONE)
    //   d2: "ActionGuide.htdocs" (parent=d1, sibling=NONE, child=NONE, file=f1)
    uint32_t d0 = 0;
    uint32_t d1 = 24;
    const char *dn1 = g_root_dir;
    uint32_t d2 = (uint32_t)align_up(d1 + 24 + strlen(dn1), 4);
    const char *dn2 = "ActionGuide.htdocs";
    uint32_t dsz = (uint32_t)align_up(d2 + 24 + strlen(dn2), 4);

    // File table:
    //   f1: "index.html" (parent=d2, sibling=NONE, off=0, size=n1)
    //   f2: "random.bin" (parent=d0, sibling=NONE, off=align(n1,16), size=n2)
    const char *fn1 = "index.html";
    const char *fn2 = "random.bin";
    uint32_t f1 = 0;
    uint32_t f2 = (uint32_t)align_up(32 + strlen(fn1), 4);
    uint32_t fsz = (uint32_t)align_up(f2 + 32 + strlen(fn2), 4);

    uint64_t f1_off = 0, f2_off = align_up(n1, 16);
    uint64_t data_off = align_up(80 + dsz + fsz, 16);
    uint64_t total = data_off + f2_off + n2;
    uint8_t *img = calloc(1, (size_t)total);
    assert(img != NULL);

    put_le64(img + 0, 80);          // header size
    put_le64(img + 24, 80);         // dir meta off
    put_le64(img + 32, dsz);        // dir meta size
    put_le64(img + 56, 80 + dsz);   // file meta off
    put_le64(img + 64, fsz);        // file meta size
    put_le64(img + 72, data_off);   // file data off

    uint8_t *dirs = img + 80;
    // root
    put_le32(dirs + d0 + 0, 0);
    put_le32(dirs + d0 + 4, 0xFFFFFFFFu);
    put_le32(dirs + d0 + 8, d1);
    put_le32(dirs + d0 + 12, f2);
    put_le32(dirs + d0 + 16, 0xFFFFFFFFu);
    put_le32(dirs + d0 + 20, 0);
    // html-document
    put_le32(dirs + d1 + 0, d0);
    put_le32(dirs + d1 + 4, 0xFFFFFFFFu);
    put_le32(dirs + d1 + 8, d2);
    put_le32(dirs + d1 + 12, 0xFFFFFFFFu);
    put_le32(dirs + d1 + 16, 0xFFFFFFFFu);
    put_le32(dirs + d1 + 20, (uint32_t)strlen(dn1));
    memcpy(dirs + d1 + 24, dn1, strlen(dn1));
    // ActionGuide.htdocs
    put_le32(dirs + d2 + 0, d1);
    put_le32(dirs + d2 + 4, 0xFFFFFFFFu);
    put_le32(dirs + d2 + 8, 0xFFFFFFFFu);
    put_le32(dirs + d2 + 12, f1);
    put_le32(dirs + d2 + 16, 0xFFFFFFFFu);
    put_le32(dirs + d2 + 20, (uint32_t)strlen(dn2));
    memcpy(dirs + d2 + 24, dn2, strlen(dn2));

    uint8_t *files = img + 80 + dsz;
    // index.html
    put_le32(files + f1 + 0, d2);
    put_le32(files + f1 + 4, 0xFFFFFFFFu);
    put_le64(files + f1 + 8, f1_off);
    put_le64(files + f1 + 16, n1);
    put_le32(files + f1 + 24, 0xFFFFFFFFu);
    put_le32(files + f1 + 28, (uint32_t)strlen(fn1));
    memcpy(files + f1 + 32, fn1, strlen(fn1));
    // random.bin
    put_le32(files + f2 + 0, d0);
    put_le32(files + f2 + 4, 0xFFFFFFFFu);
    put_le64(files + f2 + 8, f2_off);
    put_le64(files + f2 + 16, n2);
    put_le32(files + f2 + 24, 0xFFFFFFFFu);
    put_le32(files + f2 + 28, (uint32_t)strlen(fn2));
    memcpy(files + f2 + 32, fn2, strlen(fn2));

    memcpy(img + data_off + f1_off, p1, n1);
    memcpy(img + data_off + f2_off, p2, n2);
    return (Buf){img, (size_t)total};
}

// Build a PFS0 container in memory from (name, data, size) entries.
static Buf build_pfs0(const char *const *names, const Buf *items, int count) {
    size_t strsz = 0;
    for (int i = 0; i < count; i++) strsz += strlen(names[i]) + 1;
    strsz = (size_t)align_up(strsz, 16);
    size_t hdr_sz = 16 + (size_t)count * 24 + strsz;
    size_t total = hdr_sz;
    for (int i = 0; i < count; i++) total += items[i].size;
    uint8_t *out = calloc(1, total);
    assert(out != NULL);
    memcpy(out, "PFS0", 4);
    put_le32(out + 4, (uint32_t)count);
    put_le32(out + 8, (uint32_t)strsz);
    size_t so = 0, doff = 0;
    for (int i = 0; i < count; i++) {
        uint8_t *r = out + 16 + (size_t)i * 24;
        put_le64(r + 0, doff);
        put_le64(r + 8, items[i].size);
        put_le32(r + 16, (uint32_t)so);
        memcpy(out + 16 + (size_t)count * 24 + so, names[i], strlen(names[i]) + 1);
        memcpy(out + hdr_sz + doff, items[i].data, items[i].size);
        so += strlen(names[i]) + 1;
        doff += items[i].size;
    }
    return (Buf){out, total};
}

// Build an HFS0 partition in memory from (name, data, size) entries.
static Buf build_hfs0(const char *const *names, const Buf *items, int count) {
    size_t strsz = 0;
    for (int i = 0; i < count; i++) strsz += strlen(names[i]) + 1;
    strsz = (size_t)align_up(strsz, 16);
    size_t hdr_sz = 16 + (size_t)count * 64 + strsz;
    size_t total = hdr_sz;
    for (int i = 0; i < count; i++) total += items[i].size;
    uint8_t *out = calloc(1, total);
    assert(out != NULL);
    memcpy(out, "HFS0", 4);
    put_le32(out + 4, (uint32_t)count);
    put_le32(out + 8, (uint32_t)strsz);
    size_t so = 0, doff = 0;
    for (int i = 0; i < count; i++) {
        uint8_t *r = out + 16 + (size_t)i * 64;
        put_le64(r + 0, doff);
        put_le64(r + 8, items[i].size);
        put_le32(r + 16, (uint32_t)so);
        memcpy(out + 16 + (size_t)count * 64 + so, names[i], strlen(names[i]) + 1);
        memcpy(out + hdr_sz + doff, items[i].data, items[i].size);
        so += strlen(names[i]) + 1;
        doff += items[i].size;
    }
    return (Buf){out, total};
}

// Build a 6-level IVFC section payload and populate its 0x200-byte NCA FS header.
static Buf build_ivfc_section(const Buf *romfs, uint8_t fs[0x200]) {
    memset(fs, 0, 0x200);
    const uint32_t pw = 14, bs = 1u << pw;  // 16 KB blocks
    Buf lv[6];
    lv[5] = (Buf){malloc(romfs->size), romfs->size};
    memcpy(lv[5].data, romfs->data, romfs->size);
    for (int l = 4; l >= 0; l--) {
        size_t nblk = (lv[l + 1].size + bs - 1) / bs;
        if (!nblk) nblk = 1;
        lv[l].size = nblk * 32;
        lv[l].data = calloc(1, lv[l].size);
        uint8_t *pad = calloc(1, bs);
        for (size_t b = 0; b < nblk; b++) {
            size_t off = b * bs;
            size_t rem = lv[l + 1].size > off ? lv[l + 1].size - off : 0;
            size_t take = rem < bs ? rem : bs;
            memset(pad, 0, bs);
            if (take) memcpy(pad, lv[l + 1].data + off, take);
            nx_sha256(pad, bs, lv[l].data + b * 32);
        }
        free(pad);
    }
    // Master hash = sha256(zero-padded level 0)
    uint8_t *pad0 = calloc(1, bs);
    assert(lv[0].size <= bs);
    memcpy(pad0, lv[0].data, lv[0].size);
    uint8_t master[32];
    nx_sha256(pad0, bs, master);
    free(pad0);

    uint64_t offs[6], cur = 0;
    for (int l = 0; l < 6; l++) {
        offs[l] = cur;
        cur = align_up(cur + lv[l].size, bs);
    }
    uint8_t *sec = calloc(1, (size_t)cur);
    for (int l = 0; l < 6; l++) {
        memcpy(sec + offs[l], lv[l].data, lv[l].size);
        free(lv[l].data);
    }

    fs[0] = 2; fs[1] = 0; fs[2] = 0; fs[3] = 3; fs[4] = 3;  // RomFS, IVFC, AES-CTR
    memcpy(fs + 8, "IVFC", 4);
    put_le32(fs + 12, 0x20000);
    put_le32(fs + 16, 32);
    put_le32(fs + 20, 7);
    for (int l = 0; l < 6; l++) {
        uint8_t *e = fs + 0x18 + l * 24;
        put_le64(e + 0, offs[l]);
        put_le64(e + 8, lv[l].size);
        put_le32(e + 16, pw);
    }
    memcpy(fs + 0xC8, master, 32);
    // Section CTR upper 8 bytes
    put_le64(fs + 0x140, 0x0102030405060708ull);
    return (Buf){sec, (size_t)cur};
}

// Build an ExeFS PFS0 hash section payload and populate its 0x200-byte NCA FS header.
static Buf build_exefs_section(const Buf *pfs, uint8_t fs[0x200]) {
    memset(fs, 0, 0x200);
    const uint32_t bs = 0x10000;
    size_t nblk = (pfs->size + bs - 1) / bs;
    size_t hsz = nblk * 32;
    uint8_t *hashes = calloc(1, hsz);
    for (size_t b = 0; b < nblk; b++) {
        size_t off = b * bs;
        size_t take = pfs->size - off < bs ? pfs->size - off : bs;
        nx_sha256(pfs->data + off, take, hashes + b * 32);
    }
    uint8_t master[32];
    nx_sha256(hashes, hsz, master);

    uint64_t hoff = 0, poff = align_up(hsz, 0x200);
    uint64_t total = align_up(poff + pfs->size, 0x200);
    uint8_t *sec = calloc(1, (size_t)total);
    memcpy(sec + hoff, hashes, hsz);
    memcpy(sec + poff, pfs->data, pfs->size);
    free(hashes);

    fs[0] = 2; fs[1] = 0; fs[2] = 1; fs[3] = 2; fs[4] = 3;  // PFS0, SHA256, AES-CTR
    memcpy(fs + 8, master, 32);
    put_le32(fs + 0x28, bs);
    put_le32(fs + 0x2C, 2);
    put_le64(fs + 0x30, hoff);
    put_le64(fs + 0x38, hsz);
    put_le64(fs + 0x40, poff);
    put_le64(fs + 0x48, pfs->size);
    put_le64(fs + 0x140, 0x1122334455667788ull);
    return (Buf){sec, (size_t)total};
}

typedef struct {
    Buf plain_nca;     // Header is XTS-encrypted; sections [0x4000..] are plaintext
    Buf enc_nca;       // Full AES-CTR encrypted .nca
    uint64_t sec_off[2], sec_sz[2];
    int nsec;
} BuiltNca;

static BuiltNca build_nca(uint8_t content_type, const uint8_t hdr_key[32], const uint8_t kak[16], const uint8_t ctr_key[16],
                          const Buf *s0, const uint8_t fs0[0x200], const Buf *s1, const uint8_t fs1[0x200]) {
    BuiltNca r = {0};
    uint64_t cur = 0x4000;
    r.sec_off[0] = cur; r.sec_sz[0] = align_up(s0->size, 0x200); cur += r.sec_sz[0]; r.nsec = 1;
    if (s1) { r.sec_off[1] = cur; r.sec_sz[1] = align_up(s1->size, 0x200); cur += r.sec_sz[1]; r.nsec = 2; }
    uint8_t *plain = calloc(1, (size_t)cur);
    uint8_t *enc = calloc(1, (size_t)cur);

    // Populate plaintext NCA header (0xC00)
    memcpy(plain + 0x200, "NCA3", 4);
    plain[0x205] = content_type;
    plain[0x206] = 0;  // key gen 0
    plain[0x207] = 0;  // key area index 0
    put_le64(plain + 0x208, cur);
    put_le64(plain + 0x210, 0x0100000000010000ull);  // SMO base title id
    // Key area (64 bytes at 0x300): ctr_key is at +32, encrypted with kak
    uint8_t area[64] = {0};
    memcpy(area + 32, ctr_key, 16);
    NxAes aes;
    nx_aes_init(&aes, kak);
    nx_aes_encrypt(&aes, area, plain + 0x300, 64);

    // Section table + FS headers + hashes
    put_le32(plain + 0x240, (uint32_t)(r.sec_off[0] / 0x200));
    put_le32(plain + 0x244, (uint32_t)((r.sec_off[0] + r.sec_sz[0]) / 0x200));
    memcpy(plain + 0x400, fs0, 0x200);
    nx_sha256(fs0, 0x200, plain + 0x280);
    memcpy(plain + r.sec_off[0], s0->data, s0->size);

    if (s1) {
        put_le32(plain + 0x250, (uint32_t)(r.sec_off[1] / 0x200));
        put_le32(plain + 0x254, (uint32_t)((r.sec_off[1] + r.sec_sz[1]) / 0x200));
        memcpy(plain + 0x600, fs1, 0x200);
        nx_sha256(fs1, 0x200, plain + 0x2A0);
        memcpy(plain + r.sec_off[1], s1->data, s1->size);
    }

    xts_encrypt(hdr_key, plain, 0xC00);
    memcpy(enc, plain, (size_t)cur);
    ctr_crypt(ctr_key, fs0, r.sec_off[0], enc + r.sec_off[0], (size_t)r.sec_sz[0]);
    if (s1) ctr_crypt(ctr_key, fs1, r.sec_off[1], enc + r.sec_off[1], (size_t)r.sec_sz[1]);

    r.plain_nca = (Buf){plain, (size_t)cur};
    r.enc_nca = (Buf){enc, (size_t)cur};
    return r;
}

// Wrap a BuiltNca as either a solid Zstd .ncz (block_mode == false) or an NCZBLOCK .ncz (block_mode == true).
static Buf build_ncz(const BuiltNca *nca, bool block_mode) {
    size_t sect_hdr = 16 + (size_t)nca->nsec * 64;
    const uint8_t *payload = nca->plain_nca.data + 0x4000;
    size_t payload_sz = nca->plain_nca.size - 0x4000;

    uint8_t *body = NULL;
    size_t body_sz = 0;
    if (!block_mode) {
        size_t bound = ZSTD_compressBound(payload_sz);
        body = malloc(bound);
        body_sz = ZSTD_compress(body, bound, payload, payload_sz, 3);
        assert(!ZSTD_isError(body_sz));
    } else {
        const uint8_t exp = 14;
        const uint32_t bs = 1u << exp;  // 16 KB blocks -> exercises multi-block + raw incompressible block!
        uint32_t nb = (uint32_t)((payload_sz + bs - 1) / bs);
        uint32_t *csz = calloc(nb, sizeof *csz);
        uint8_t **cblk = calloc(nb, sizeof *cblk);
        size_t total_c = 0;
        bool saw_raw = false, saw_comp = false;
        for (uint32_t b = 0; b < nb; b++) {
            size_t off = (size_t)b * bs;
            size_t ulen = payload_sz - off < bs ? payload_sz - off : bs;
            size_t bound = ZSTD_compressBound(ulen);
            uint8_t *tmp = malloc(bound);
            size_t r = ZSTD_compress(tmp, bound, payload + off, ulen, 3);
            assert(!ZSTD_isError(r));
            if (r < ulen) {
                csz[b] = (uint32_t)r;
                cblk[b] = tmp;
                saw_comp = true;
            } else {
                free(tmp);
                csz[b] = (uint32_t)ulen;
                cblk[b] = malloc(ulen);
                memcpy(cblk[b], payload + off, ulen);
                saw_raw = true;
            }
            total_c += csz[b];
        }
        assert(saw_comp && saw_raw);  // verify both compressed & uncompressed block paths are covered
        body_sz = 24 + (size_t)nb * 4 + total_c;
        body = calloc(1, body_sz);
        memcpy(body, "NCZBLOCK", 8);
        body[8] = 2; body[9] = 1; body[10] = 0; body[11] = exp;
        put_le32(body + 12, nb);
        put_le64(body + 16, payload_sz);
        size_t cur = 24 + (size_t)nb * 4;
        for (uint32_t b = 0; b < nb; b++) {
            put_le32(body + 24 + b * 4, csz[b]);
            memcpy(body + cur, cblk[b], csz[b]);
            cur += csz[b];
            free(cblk[b]);
        }
        free(csz); free(cblk);
    }

    size_t total = 0x4000 + sect_hdr + body_sz;
    uint8_t *out = calloc(1, total);
    memcpy(out, nca->plain_nca.data, 0x4000);
    memcpy(out + 0x4000, "NCZSECTN", 8);
    put_le64(out + 0x4008, (uint64_t)nca->nsec);
    for (int i = 0; i < nca->nsec; i++) {
        uint8_t *e = out + 0x4010 + (size_t)i * 64;
        put_le64(e + 0, nca->sec_off[i]);
        put_le64(e + 8, nca->sec_sz[i]);
        put_le64(e + 16, 3);  // AES-CTR decrypted in stream
    }
    memcpy(out + 0x4000 + sect_hdr, body, body_sz);
    free(body);
    return (Buf){out, total};
}

// Wrap a secure HFS0 partition inside an XCI/XCZ container (HEAD at 0x100 -> root HFS0 -> secure HFS0).
static Buf build_xci(const Buf *secure_hfs) {
    const char *rname[1] = {"secure"};
    Buf root = build_hfs0(rname, secure_hfs, 1);
    const uint64_t root_off = 0x200;
    size_t total = (size_t)(root_off + root.size);
    uint8_t *xci = calloc(1, total);
    memcpy(xci + 0x100, "HEAD", 4);
    put_le64(xci + 0x130, root_off);
    memcpy(xci + root_off, root.data, root.size);
    free(root.data);
    return (Buf){xci, total};
}

static void verify_pkg(const char *label, const char *pkg_path, const char *keys_path, const char *out_dir,
                       const uint8_t *exp_npdm, size_t exp_npdm_n, const uint8_t *exp_main, size_t exp_main_n,
                       const Buf *exp_romfs, const uint8_t *exp_html, size_t exp_html_n) {
    char why[256] = "";
    NxPkg *p = nxpkg_open(pkg_path, keys_path, why, sizeof why);
    if (!p) { fprintf(stderr, "FAIL %s: nxpkg_open: %s\n", label, why); exit(1); }
    assert(nxpkg_romfs_size(p) == exp_romfs->size);
    assert(nxpkg_has_manual(p));
    {   // (no page left from an earlier run)
        char old[512];
        snprintf(old, sizeof old, "%s/manual/html-document/ActionGuide.htdocs/index.html", out_dir);
        remove(old);
    }

    char exefs_dir[512], romfs_out[512], manual_dir[512], fpath[512];
    snprintf(exefs_dir, sizeof exefs_dir, "%s/exefs", out_dir);
    snprintf(romfs_out, sizeof romfs_out, "%s/romfs.bin", out_dir);
    snprintf(manual_dir, sizeof manual_dir, "%s/manual", out_dir);

    if (!nxpkg_extract_exefs(p, exefs_dir, why, sizeof why)) { fprintf(stderr, "FAIL %s: exefs: %s\n", label, why); exit(1); }
    if (!nxpkg_extract_romfs(p, romfs_out, NULL, why, sizeof why)) { fprintf(stderr, "FAIL %s: romfs: %s\n", label, why); exit(1); }
    if (!nxpkg_extract_manual(p, manual_dir, why, sizeof why)) { fprintf(stderr, "FAIL %s: manual: %s\n", label, why); exit(1); }
    nxpkg_close(p);

    size_t n = 0;
    snprintf(fpath, sizeof fpath, "%s/main.npdm", exefs_dir);
    uint8_t *got = read_bin(fpath, &n);
    assert(n == exp_npdm_n && memcmp(got, exp_npdm, n) == 0);
    free(got);

    snprintf(fpath, sizeof fpath, "%s/main", exefs_dir);
    got = read_bin(fpath, &n);
    assert(n == exp_main_n && memcmp(got, exp_main, n) == 0);
    free(got);

    got = read_bin(romfs_out, &n);
    assert(n == exp_romfs->size && memcmp(got, exp_romfs->data, n) == 0);
    free(got);

    snprintf(fpath, sizeof fpath, "%s/html-document/ActionGuide.htdocs/index.html", manual_dir);
    got = read_bin(fpath, &n);
    assert(n == exp_html_n && memcmp(got, exp_html, n) == 0);
    free(got);

    printf("  [PASS] %s\n", label);
}

static void mkd(const char *p) {
#ifdef _WIN32
    _mkdir(p);
#else
    mkdir(p, 0755);
#endif
}

int main(void) {
    printf("nsz_test: synthesizing encrypted NSP, solid NSZ, block-compressed NCZBLOCK XCZ, and HtmlDocument manual...\n");
    const uint8_t hdr_key[32] = {
        0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef,0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10,
        0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff,0x00
    };
    const uint8_t kak[16] = {0xa0,0xa1,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,0xa8,0xa9,0xaa,0xab,0xac,0xad,0xae,0xaf};
    const uint8_t ctr_prog[16] = {0x10,0x20,0x30,0x40,0x50,0x60,0x70,0x80,0x90,0xa0,0xb0,0xc0,0xd0,0xe0,0xf0,0x01};
    const uint8_t ctr_man[16]  = {0x21,0x31,0x41,0x51,0x61,0x71,0x81,0x91,0xa1,0xb1,0xc1,0xd1,0xe1,0xf1,0x02,0x12};

    mkd("build/nsz-test");
    mkd("build/nsz-test/out-nsp");
    mkd("build/nsz-test/out-nsz");
    mkd("build/nsz-test/out-xcz");

    const char *keys_path = "build/nsz-test/prod.keys";
    {
        FILE *kf = fopen(keys_path, "wb");
        assert(kf != NULL);
        fprintf(kf, "header_key = ");
        for (int i = 0; i < 32; i++) fprintf(kf, "%02x", hdr_key[i]);
        fprintf(kf, "\nkey_area_key_application_00 = ");
        for (int i = 0; i < 16; i++) fprintf(kf, "%02x", kak[i]);
        fprintf(kf, "\n");
        fclose(kf);
    }

    // Payloads: compressible HTML + 48 KB of pseudo-random incompressible bytes (so NCZBLOCK emits both compressed & raw blocks)
    const char *html = "<!doctype html><html><body><h1>Super Mario Odyssey Action Guide</h1><p>Cappy Throw!</p></body></html>";
    size_t html_n = strlen(html);
    size_t rand_n = 48 * 1024;
    uint8_t *rand_buf = malloc(rand_n);
    uint32_t rng = 0x12345678u;
    for (size_t i = 0; i < rand_n; i++) {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        rand_buf[i] = (uint8_t)rng;
    }

    const uint8_t npdm[16] = {'M','E','T','A', 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    uint8_t main_bin[4096];
    for (size_t i = 0; i < sizeof main_bin; i++) main_bin[i] = (uint8_t)((i * 7) ^ 0x5A);

    const char *ex_names[2] = {"main.npdm", "main"};
    Buf ex_items[2] = {{(uint8_t *)npdm, sizeof npdm}, {main_bin, sizeof main_bin}};
    Buf exefs_pfs = build_pfs0(ex_names, ex_items, 2);
    Buf romfs_img = build_romfs((const uint8_t *)html, html_n, rand_buf, rand_n);

    uint8_t fs_exe[0x200], fs_rom[0x200], fs_man[0x200];
    Buf sec_exe = build_exefs_section(&exefs_pfs, fs_exe);
    Buf sec_rom = build_ivfc_section(&romfs_img, fs_rom);
    Buf sec_man = build_ivfc_section(&romfs_img, fs_man);

    BuiltNca prog_nca = build_nca(0, hdr_key, kak, ctr_prog, &sec_exe, fs_exe, &sec_rom, fs_rom);
    BuiltNca man_nca  = build_nca(3, hdr_key, kak, ctr_man,  &sec_man, fs_man, NULL, NULL);

    // A real game has two manual NCAs, the legal notices first: the guide must be picked by what's in it (#157)
    const uint8_t ctr_legal[16] = {0x31,0x41,0x51,0x61,0x71,0x81,0x91,0xa1,0xb1,0xc1,0xd1,0xe1,0xf1,0x02,0x12,0x22};
    static const char legal[] = "<html><body>Legal notices</body></html>";
    g_root_dir = "important.htdocs";
    Buf legal_img = build_romfs((const uint8_t *)legal, sizeof legal - 1, rand_buf, rand_n);
    g_root_dir = "html-document";
    uint8_t fs_legal[0x200];
    Buf sec_legal = build_ivfc_section(&legal_img, fs_legal);
    BuiltNca legal_nca = build_nca(3, hdr_key, kak, ctr_legal, &sec_legal, fs_legal, NULL, NULL);

    // 1) Plain NSP (.nca + .nca)
    {
        const char *names[3] = {"program.nca", "legal.nca", "manual.nca"};
        Buf items[3] = {prog_nca.enc_nca, legal_nca.enc_nca, man_nca.enc_nca};
        Buf nsp = build_pfs0(names, items, 3);
        write_bin("build/nsz-test/game.nsp", nsp.data, nsp.size);
        free(nsp.data);
        verify_pkg("Plain NSP (.nca + manual .nca)", "build/nsz-test/game.nsp", keys_path, "build/nsz-test/out-nsp",
                   npdm, sizeof npdm, main_bin, sizeof main_bin, &romfs_img, (const uint8_t *)html, html_n);
    }

    // 2) Solid Zstd NSZ (program .ncz + manual .nca)
    {
        Buf prog_ncz = build_ncz(&prog_nca, false);
        const char *names[3] = {"legal.nca", "program.ncz", "manual.nca"};
        Buf items[3] = {legal_nca.enc_nca, prog_ncz, man_nca.enc_nca};
        Buf nsz = build_pfs0(names, items, 3);
        write_bin("build/nsz-test/game.nsz", nsz.data, nsz.size);
        free(nsz.data);
        free(prog_ncz.data);
        verify_pkg("Solid Zstd NSZ (.ncz + manual .nca)", "build/nsz-test/game.nsz", keys_path, "build/nsz-test/out-nsz",
                   npdm, sizeof npdm, main_bin, sizeof main_bin, &romfs_img, (const uint8_t *)html, html_n);
    }

    // 3) Block-compressed NCZBLOCK XCZ (program .ncz + manual .ncz inside XCI secure HFS0)
    {
        Buf prog_ncz = build_ncz(&prog_nca, true);
        Buf man_ncz  = build_ncz(&man_nca, true);
        Buf legal_ncz = build_ncz(&legal_nca, true);
        const char *names[3] = {"program.ncz", "legal.ncz", "manual.ncz"};
        Buf items[3] = {prog_ncz, legal_ncz, man_ncz};
        Buf sec_hfs = build_hfs0(names, items, 3);
        free(legal_ncz.data);
        Buf xcz = build_xci(&sec_hfs);
        write_bin("build/nsz-test/game.xcz", xcz.data, xcz.size);
        free(xcz.data); free(sec_hfs.data); free(prog_ncz.data); free(man_ncz.data);
        verify_pkg("Block-compressed NCZBLOCK XCZ (.ncz + manual .ncz)", "build/nsz-test/game.xcz", keys_path, "build/nsz-test/out-xcz",
                   npdm, sizeof npdm, main_bin, sizeof main_bin, &romfs_img, (const uint8_t *)html, html_n);
    }

    free(prog_nca.plain_nca.data); free(prog_nca.enc_nca.data);
    free(man_nca.plain_nca.data);  free(man_nca.enc_nca.data);
    free(legal_nca.plain_nca.data), free(legal_nca.enc_nca.data), free(legal_img.data), free(sec_legal.data);
    free(sec_exe.data); free(sec_rom.data); free(sec_man.data);
    free(exefs_pfs.data); free(romfs_img.data); free(rand_buf);
    printf("nsz_test: all 3 package formats (NSP, solid NSZ, NCZBLOCK XCZ) + Action Guide manual OK!\n");
    return 0;
}
