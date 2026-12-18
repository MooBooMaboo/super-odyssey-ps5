// The store version's game code (GAMECODE_CONSOLE): generated from the player's own exefs, compiled and linked on the
// console the first time, then loaded from the cache. Nothing of the game is in the title. A port of the Savage Wind
// PS5 port's runtime/platform/gamecode_ps5.c (bizkut): Odyssey's data root and file writes in place of its storage
// broker, Odyssey's SHA-256 (runtime/nxcrypto.c), and its one library entry (tools/gamelib_entry.c) as the layout.
//   <data root>/cache/gamecode/image.bin, manifest   the linked image and its checksum
//   <data root>/cache/gamecode/obj/                  one object per generated file (a rebuild compiles only changes)
//   <data root>/cache/gamecode/last-build.txt        what the last start did and how long it took
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../gamecode_cache.h"
#include "../gamecode_compile.h"
#include "../gamecode_exports.h"
#include "../gamelib.h"
#include "../nxcrypto.h"
#include "../platform.h"
#include <ps5platform/exec.h>
#include <ps5platform/heap.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CACHE_ROOT "/data/odyssey/"
#define CACHE_DIR "cache/gamecode"
#define CACHE_IMAGE CACHE_DIR "/image.bin"
#define CACHE_MANIFEST CACHE_DIR "/manifest"
#define CACHE_RECEIPT CACHE_DIR "/last-build.txt"
#define INCLUDE_ROOT "/app0/gamecode-include"
#define MAX_CACHE_BYTES ((size_t)2 * 1024 * 1024 * 1024)

static struct ps5_exec_region region;
static GameLinkImage loaded_image;
static const GameLibTables *loaded_tables;

const GameLibTables *ps5_gamecode_tables(void) { return loaded_tables; }

static int decode_sha(const char *text, unsigned char out[32]) {
    if (!text || strlen(text) != 64) return 0;
    for (size_t i = 0; i < 32; i++) {
        unsigned a, b;
        char x = text[i * 2], y = text[i * 2 + 1];
        a = x >= '0' && x <= '9' ? x - '0' : x >= 'a' && x <= 'f' ? x - 'a' + 10 : 16;
        b = y >= '0' && y <= '9' ? y - '0' : y >= 'a' && y <= 'f' ? y - 'a' + 10 : 16;
        if (a > 15 || b > 15) return 0;
        out[i] = (unsigned char)((a << 4) | b);
    }
    return 1;
}

static int hash_bytes(const void *data, size_t size, unsigned char out[32]) {
    nx_sha256(data, size, out);
    return 1;
}

static void *read_file(const char *path, size_t max, size_t *size) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat(fd, &st) || st.st_size < 0 || (uint64_t)st.st_size > max) {
        close(fd);
        return NULL;
    }
    size_t n = (size_t)st.st_size, done = 0;
    void *data = malloc(n ? n : 1);
    if (!data) { close(fd); return NULL; }
    while (done < n) {
        ssize_t got = read(fd, (char *)data + done, n - done);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) { free(data); close(fd); return NULL; }
        done += (size_t)got;
    }
    close(fd);
    *size = n;
    return data;
}

// mkdir -p of a path under the data root
static int mkdirs(const char *relative) {
    char path[512];
    if (snprintf(path, sizeof path, CACHE_ROOT "%s", relative) >= (int)sizeof path) return -1;
    for (char *p = path + strlen(CACHE_ROOT); *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        if (mkdir(path, 0777) && errno != EEXIST) return -1;
        *p = '/';
    }
    return mkdir(path, 0777) && errno != EEXIST ? -1 : 0;
}

// A whole file under the data root, replaced at once: written beside it, then renamed over it
static int replace_file(const char *relative, const void *data, size_t size) {
    char path[512], part[520];
    snprintf(path, sizeof path, CACHE_ROOT "%s", relative);
    snprintf(part, sizeof part, "%s.part", path);
    int fd = open(part, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return -1;
    size_t done = 0;
    while (done < size) {
        ssize_t n = write(fd, (const char *)data + done, size - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { close(fd); unlink(part); return -1; }
        done += (size_t)n;
    }
    if (fsync(fd) || close(fd)) { unlink(part); return -1; }
    if (rename(part, path)) { unlink(part); return -1; }
    return 0;
}

static int allocate_image(void *context, size_t size, size_t alignment, void **rw, uintptr_t *rx) {
    (void)context;
    if (alignment > 65536 || region.base) return 0;
    // One view, not PS5_EXEC_DUAL_VIEW: the SDK puts the second one out of 32-bit reach, and the code addresses its own
    // writable tables PC-relative
    struct ps5_exec_request request = {size, 0, (uintptr_t)&allocate_image, PS5_EXEC_NEAR};
    int rc = ps5_exec_alloc(&request, &region);
    if (rc) {
        fprintf(stderr, "[gamecode] executable allocation failed: %#x\n", (unsigned)rc);
        return 0;
    }
    *rw = region.write_view;
    *rx = (uintptr_t)region.base;
    return 1;
}

static void release_image(void *context, void *rw, size_t size) {
    (void)context, (void)rw, (void)size;
    ps5_exec_free(&region);
}

struct object_header {
    unsigned char magic[8];
    uint64_t size;
    unsigned char sha256[32];
};
static const unsigned char object_magic[8] = {'O','D','O','B','J','0','0','1'};
struct object_stats { size_t hits, misses; };

static void object_path(const unsigned char key[32], char *path, size_t size) {
    static const char hex[] = "0123456789abcdef";
    char name[65];
    for (size_t i = 0; i < 32; i++) {
        name[i * 2] = hex[key[i] >> 4];
        name[i * 2 + 1] = hex[key[i] & 15];
    }
    name[64] = 0;
    snprintf(path, size, CACHE_DIR "/obj/%s.o", name);
}

static int object_lookup(void *context, const uint8_t key[32], const void **data, size_t *size) {
    struct object_stats *stats = context;
    char relative[128], path[256], checksum_path[272];
    object_path(key, relative, sizeof relative);
    snprintf(path, sizeof path, CACHE_ROOT "%s", relative);
    snprintf(checksum_path, sizeof checksum_path, "%s.sha256", path);
    size_t n, checksum_size;
    unsigned char *buffer = read_file(path, 256u * 1024u * 1024u, &n);
    unsigned char *checksum = read_file(checksum_path, sizeof(struct object_header), &checksum_size);
    struct object_header header;
    unsigned char digest[32];
    if (!buffer || !checksum || checksum_size != sizeof header) {
        free(checksum);
        goto miss;
    }
    memcpy(&header, checksum, sizeof header);
    free(checksum);
    if (memcmp(header.magic, object_magic, sizeof object_magic) || header.size != n ||
        !hash_bytes(buffer, n, digest) || memcmp(digest, header.sha256, 32)) goto miss;
    *data = buffer;
    *size = n;
    stats->hits++;
    return 1;
miss:
    free(buffer);
    stats->misses++;
    return 0;
}

static void object_release(void *context, const void *data, size_t size) {
    (void)context, (void)size;
    free((void *)data);
}

static int object_store(void *context, const uint8_t key[32], const void *data, size_t size) {
    (void)context;
    struct object_header header = {{0}, size, {0}};
    memcpy(header.magic, object_magic, sizeof object_magic);
    if (!hash_bytes(data, size, header.sha256)) return -1;
    char path[128], checksum_path[144];
    object_path(key, path, sizeof path);
    snprintf(checksum_path, sizeof checksum_path, "%s.sha256", path);
    if (replace_file(path, data, size) < 0 || replace_file(checksum_path, &header, sizeof header) < 0) return -1;
    return 0;
}

struct memory_writer { unsigned char *data; size_t size, capacity; };
static int cache_write(void *context, uint64_t offset, const void *data, size_t size) {
    struct memory_writer *writer = context;
    if (offset > MAX_CACHE_BYTES || size > MAX_CACHE_BYTES - (size_t)offset) return 0;
    size_t end = (size_t)offset + size;
    if (end > writer->capacity) {
        size_t capacity = writer->capacity ? writer->capacity : 65536;
        while (capacity < end) capacity = capacity > MAX_CACHE_BYTES / 2 ? MAX_CACHE_BYTES : capacity * 2;
        void *next = realloc(writer->data, capacity);
        if (!next) return 0;
        writer->data = next;
        writer->capacity = capacity;
    }
    if (end > writer->size) {
        memset(writer->data + writer->size, 0, end - writer->size);
        writer->size = end;
    }
    memcpy(writer->data + (size_t)offset, data, size);
    return 1;
}

struct memory_reader { const unsigned char *data; size_t size; };
static int cache_read(void *context, uint64_t offset, void *data, size_t size) {
    struct memory_reader *reader = context;
    if (offset > reader->size || size > reader->size - (size_t)offset) return 0;
    memcpy(data, reader->data + (size_t)offset, size);
    return 1;
}

struct cache_manifest { unsigned char magic[8]; uint64_t size; unsigned char sha256[32]; };
static const unsigned char manifest_magic[8] = {'O','D','G','C','0','0','0','1'};

static void log_heap(const char *stage) {
    struct ps5_heap_stats heap;
    ps5_heap_stats(&heap);
    fprintf(stderr, "[gamecode] heap %s mapped=%llu peak=%llu segments=%u\n", stage,
            (unsigned long long)heap.mapped_bytes, (unsigned long long)heap.peak_bytes, heap.segments);
}

static int load_cache(const GameCodeIdentity *identity, const GameLinkAllocator *allocator,
                      GameLinkImage *image, char *why, size_t why_size) {
    size_t manifest_size, image_size;
    unsigned char *manifest_data = read_file(CACHE_ROOT CACHE_MANIFEST, sizeof(struct cache_manifest), &manifest_size);
    if (!manifest_data) return 0;
    struct cache_manifest manifest;
    if (manifest_size != sizeof manifest) { free(manifest_data); return 0; }
    memcpy(&manifest, manifest_data, sizeof manifest);
    free(manifest_data);
    if (memcmp(manifest.magic, manifest_magic, sizeof manifest_magic) || manifest.size > MAX_CACHE_BYTES) return 0;
    uint64_t start = plat_now_ns();
    unsigned char *bytes = read_file(CACHE_ROOT CACHE_IMAGE, MAX_CACHE_BYTES, &image_size);
    unsigned char digest[32];
    if (!bytes) return 0;
    int valid = image_size == manifest.size && hash_bytes(bytes, image_size, digest) &&
                !memcmp(digest, manifest.sha256, 32);
    if (valid) {
        struct memory_reader input = {bytes, image_size};
        GameCodeCacheReader reader = {&input, image_size, cache_read};
        valid = gamecode_cache_load(identity, &reader, allocator, game_exports, game_export_count, image, why,
                                    why_size);
    }
    fprintf(stderr, "[gamecode] cache load bytes=%zu %.3f s\n", image_size, (plat_now_ns() - start) / 1e9);
    free(bytes);
    return valid;
}

static int save_cache(const GameLinkImage *image, const GameCodeIdentity *identity, char *why, size_t why_size) {
    struct memory_writer output = {0};
    GameCodeCacheWriter writer = {&output, cache_write};
    if (!gamecode_cache_save(image, identity, &writer, why, why_size)) { free(output.data); return 0; }
    struct cache_manifest manifest = {{0}, output.size, {0}};
    memcpy(manifest.magic, manifest_magic, sizeof manifest_magic);
    if (!hash_bytes(output.data, output.size, manifest.sha256) ||
        replace_file(CACHE_IMAGE, output.data, output.size) < 0 ||
        replace_file(CACHE_MANIFEST, &manifest, sizeof manifest) < 0) {
        snprintf(why, why_size, "cannot write the game code cache (%s)", strerror(errno));
        free(output.data);
        return 0;
    }
    free(output.data);
    return 1;
}

static bool in_text(const GameLinkImage *image, const void *p) {
    return (uintptr_t)p >= image->rx && (uintptr_t)p - image->rx < image->text_size;
}

static bool in_image(const GameLinkImage *image, const void *p, size_t size) {
    uintptr_t a = (uintptr_t)p;
    return a >= image->rx && a - image->rx <= image->size && size <= image->size - (a - image->rx);
}

// The image's entry (tools/gamelib_entry.c odyssey_game_tables): called, and its tables checked against the image
static const GameLibTables *image_tables(const GameLinkImage *image) {
    static const char *const names[] = {"main", "subsdk0", "sdk"};
    if (!image->game_modules || !in_text(image, image->game_modules)) return NULL;
    const GameLibTables *t = ((GameLibEntry)image->game_modules)();
    if (!in_image(image, t, sizeof *t) || t->abi != GAMELIB_ABI || t->nmodules != 3) return NULL;
    for (uint32_t i = 0; i < 3; i++) {
        const GameLibModule *m = &t->modules[i];
        if (!in_image(image, m->name, 8) || strcmp(m->name, names[i]) || !in_image(image, m->count, 8)) return NULL;
        uint64_t n = *m->count;
        if (!n || n > image->size / 8 || !in_image(image, m->addrs, n * 8) || !in_image(image, m->fns, n * 8))
            return NULL;
        for (uint64_t j = 0; j < n; j++)
            if (!in_text(image, (const void *)m->fns[j]) || (j && m->addrs[j] <= m->addrs[j - 1])) return NULL;
    }
    return t;
}

struct progress_state {
    GameCodeProgress callback;
    void *context;
    uint64_t generation_start, generation_end;
};

static void report_progress(void *context, const char *stage, size_t done, size_t total) {
    struct progress_state *state = context;
    if (!strcmp(stage, "compile-start") || !strcmp(stage, "compile-finish")) return;
    if (!strcmp(stage, "generate")) {
        if (!state->generation_start) state->generation_start = plat_now_ns();
        if (total && done == total) {
            state->generation_end = plat_now_ns();
            fprintf(stderr, "[gamecode] generating %.3f s\n", (state->generation_end - state->generation_start) / 1e9);
        }
    }
    if ((!strcmp(stage, "compile") || !strcmp(stage, "cache")) && done && done % 50 == 0)
        fprintf(stderr, "[gamecode] compiled %zu of %zu%s\n", done, total, !strcmp(stage, "cache") ? " (cached)" : "");
    if (state->callback) state->callback(state->context, stage, done, total);
}

static void write_receipt(bool ok, const char *why, uint64_t start, const struct object_stats *stats, bool hit) {
    struct ps5_heap_stats heap;
    ps5_heap_stats(&heap);
    char text[1024];
    int n = snprintf(text, sizeof text, "status=%s\nreason=%s\nimage_cache_hit=%d\nobject_cache_hits=%zu\n"
                     "object_cache_misses=%zu\npeak_heap_bytes=%llu\ntotal_seconds=%.3f\n", ok ? "ready" : "failed",
                     why && *why ? why : "-", hit, stats->hits, stats->misses, (unsigned long long)heap.peak_bytes,
                     (plat_now_ns() - start) / 1e9);
    if (n > 0 && (size_t)n < sizeof text) replace_file(CACHE_RECEIPT, text, (size_t)n);
}

bool ps5_gamecode_prepare(const char *exefs, unsigned threads, GameCodeProgress progress, void *context, char *why,
                          size_t why_size) {
    static const char *const names[] = {"main", "subsdk0", "sdk"};
    uint64_t start = plat_now_ns(), stage = start;
    if (threads < 1) threads = 1;
    if (threads > 16) threads = 16;
    GameCodeIdentity identity = {0};
    GameCodeCompileInputs inputs = {0};
    GameCodeObjects objects = {0};
    struct object_stats stats = {0};
    GameCodeObjectCache cache = {&stats, object_lookup, object_release, object_store};
    struct progress_state progress_state = {.callback = progress, .context = context};
    GameLinkAllocator allocator = {NULL, allocate_image, release_image};
    bool ok = false, hit = false;
    if (why && why_size) why[0] = 0;
    if (mkdirs(CACHE_DIR "/obj") < 0) {
        snprintf(why, why_size, "cannot create " CACHE_ROOT CACHE_DIR " (%s)", strerror(errno));
        goto done;
    }
    for (size_t i = 0; i < 3; i++) {
        char path[512];
        size_t size = 0;
        snprintf(path, sizeof path, "%s/%s", exefs, names[i]);
        unsigned char *data = read_file(path, 256u * 1024u * 1024u, &size);
        inputs.modules[i].data = data;
        inputs.modules[i].size = size;
        if (!data || size < 0x60 || memcmp(data, "NSO0", 4) || !hash_bytes(data, size, identity.module_sha256[i])) {
            snprintf(why, why_size, "cannot read the game's %s (%s)", names[i], path);
            goto done;
        }
        memcpy(identity.module_build_ids[i], data + 0x40, 32);
    }
    if (!decode_sha(GAMECODE_GENERATOR_SHA256, identity.generator_version) ||
        !decode_sha(GAMECODE_COMPILE_SHA256, identity.compile_flags_sha256) ||
        !decode_sha(GAMECODE_LLVM_SHA256, identity.llvm_build_sha256) ||
        !decode_sha(game_export_abi_digest, identity.export_abi_sha256)) {
        snprintf(why, why_size, "invalid game code build identity");
        goto done;
    }
    snprintf(identity.llvm_version, sizeof identity.llvm_version, "18.1.8");
    identity.linker_version = GAMECODE_LINKER_VERSION;
    identity.cache_format_version = GAMECODE_CACHE_FORMAT_VERSION;
    memcpy(inputs.llvm_build_identity, identity.llvm_build_sha256, sizeof inputs.llvm_build_identity);
    if (load_cache(&identity, &allocator, &loaded_image, why, why_size)) {
        if ((loaded_tables = image_tables(&loaded_image))) {
            fprintf(stderr, "[gamecode] cache hit image=%zu %.3f s\n", loaded_image.size, (plat_now_ns() - stage) / 1e9);
            hit = true;
            goto publish;
        }
        gamecode_link_free_metadata(&loaded_image);
        ps5_exec_free(&region);
        memset(&loaded_image, 0, sizeof loaded_image);
        snprintf(why, why_size, "invalid game code tables");
    }
    fprintf(stderr, "[gamecode] cache miss: %s\n", why && *why ? why : "not present or for another build");
    if (why && why_size) why[0] = 0;
    size_t hle_size;
    inputs.hle.data = read_file(INCLUDE_ROOT "/hle_symbols.txt", 1024 * 1024, &hle_size);
    inputs.hle.size = inputs.hle.data ? hle_size : 0;
    if (!inputs.hle.data) { snprintf(why, why_size, "the HLE symbol list is missing from the title"); goto done; }
    fprintf(stderr, "[gamecode] generating and compiling (threads=%u)\n", threads);
    stage = plat_now_ns();
    if (gamecode_build_objects(&inputs, INCLUDE_ROOT, threads, &cache, report_progress, &progress_state, &objects, why,
                               why_size) != 0)
        goto done;
    double seconds = (plat_now_ns() - stage) / 1e9;
    fprintf(stderr, "[gamecode] generate and compile %.3f s objects=%zu cache_hits=%zu cache_misses=%zu\n", seconds,
            objects.count, stats.hits, stats.misses);
    log_heap("compiled");
    free((void *)inputs.hle.data);
    inputs.hle.data = NULL;
    for (size_t i = 0; i < 3; i++) {
        free((void *)inputs.modules[i].data);
        inputs.modules[i].data = NULL;
    }
    if (progress) progress(context, "linking", 0, 1);
    stage = plat_now_ns();
    if (!gamecode_link(objects.objects, objects.count, game_exports, game_export_count, &allocator, &loaded_image,
                       why, why_size))
        goto done;
    gamecode_free_objects(&objects);
    fprintf(stderr, "[gamecode] linking %.3f s image=%zu\n", (plat_now_ns() - stage) / 1e9, loaded_image.size);
    if (!(loaded_tables = image_tables(&loaded_image))) {
        snprintf(why, why_size, "the linked game code has invalid tables");
        goto done;
    }
    if (progress) progress(context, "saving", 0, 1);
    if (!save_cache(&loaded_image, &identity, why, why_size)) goto done;
    fprintf(stderr, "[gamecode] cache saved image=%zu\n", loaded_image.size);
publish:
    fprintf(stderr, "[gamecode] rx=%p bytes=%zu main=%llu subsdk0=%llu sdk=%llu functions\n", (void *)loaded_image.rx,
            loaded_image.size, (unsigned long long)*loaded_tables->modules[0].count,
            (unsigned long long)*loaded_tables->modules[1].count, (unsigned long long)*loaded_tables->modules[2].count);
    gamecode_link_free_metadata(&loaded_image);
    ok = true;
done:
    gamecode_free_objects(&objects);
    free((void *)inputs.hle.data);
    for (size_t i = 0; i < 3; i++) free((void *)inputs.modules[i].data);
    if (!ok) {
        loaded_tables = NULL;
        if (region.base) ps5_exec_free(&region);
        gamecode_link_free_metadata(&loaded_image);
    }
    write_receipt(ok, why, start, &stats, hit);
    fprintf(stderr, "[gamecode] %s total=%.3f s%s%s\n", ok ? "ready" : "failed", (plat_now_ns() - start) / 1e9,
            ok ? "" : ": ", ok ? "" : why);
    log_heap("done");
    return ok;
}
