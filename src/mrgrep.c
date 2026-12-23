#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    const char *pattern;
    size_t pat_len;
    unsigned char *hex_pat;
    size_t hex_len;
    bool hex_mode;
    bool ignore_case;
    bool files_only;
    bool count_only;
    bool invert_match;
    bool show_line_num;
    bool use_color;
    bool include_hidden;
    const char *ext_filter;
    char **ignore_rules;
    size_t ignore_count;
} Config;

typedef struct {
    char **paths;
    size_t count;
    size_t cap;
    size_t next;
    pthread_mutex_t mu;
} Queue;

static pthread_mutex_t g_out_mu = PTHREAD_MUTEX_INITIALIZER;
static Config g_cfg;
static Queue g_queue;

static void queue_push(const char *path) {
    if (g_queue.count == g_queue.cap) {
        g_queue.cap = g_queue.cap ? g_queue.cap * 2 : 128;
        g_queue.paths = realloc(g_queue.paths, g_queue.cap * sizeof(char *));
    }
    g_queue.paths[g_queue.count++] = strdup(path);
}

static bool ends_with(const char *s, const char *suffix) {
    size_t sl = strlen(s), xl = strlen(suffix);
    return sl >= xl && strcmp(s + sl - xl, suffix) == 0;
}

static bool is_binary_ext(const char *name) {
    const char *exts[] = {".o", ".dylib", ".so", ".png", ".jpg", ".jpeg", ".gif", ".webp",
                          ".pdf", ".zip", ".tar", ".gz", ".wasm", ".bin", NULL};
    for (int i = 0; exts[i]; i++) {
        if (ends_with(name, exts[i])) return true;
    }
    return false;
}

static void load_gitignore(const char *root) {
    char p[4096];
    snprintf(p, sizeof(p), "%s/.gitignore", root);
    FILE *f = fopen(p, "r");
    if (!f) return;
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r' || line[len - 1] == ' '))
            line[--len] = '\0';
        char *s = line;
        while (*s == ' ') s++;
        if (*s == '\0' || *s == '#' || *s == '!') continue;
        g_cfg.ignore_rules = realloc(g_cfg.ignore_rules, (g_cfg.ignore_count + 1) * sizeof(char *));
        g_cfg.ignore_rules[g_cfg.ignore_count++] = strdup(s);
    }
    fclose(f);
}

static bool matches_gitignore(const char *name) {
    for (size_t i = 0; i < g_cfg.ignore_count; i++) {
        const char *rule = g_cfg.ignore_rules[i];
        size_t rl = strlen(rule);
        if (strcmp(rule, name) == 0) return true;
        if (rl > 1 && rule[rl - 1] == '/') {
            if (strlen(name) == rl - 1 && strncmp(name, rule, rl - 1) == 0) return true;
        }
        if (rl > 2 && rule[0] == '*' && rule[1] == '.') {
            if (ends_with(name, rule + 1)) return true;
        }
    }
    return false;
}

static bool should_skip(const char *name, bool is_dir) {
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) return true;
    if (strcmp(name, ".git") == 0 || strcmp(name, "node_modules") == 0 ||
        strcmp(name, "target") == 0 || strcmp(name, ".DS_Store") == 0 ||
        strcmp(name, "mora-grep") == 0 || strcmp(name, "mrgrep") == 0 || strcmp(name, "mg") == 0)
        return true;
    if (!g_cfg.include_hidden && name[0] == '.') return true;
    if (!is_dir && !g_cfg.hex_mode && is_binary_ext(name)) return true;
    if (matches_gitignore(name)) return true;
    return false;
}

static bool matches_ext(const char *name) {
    if (!g_cfg.ext_filter || !g_cfg.ext_filter[0]) return true;
    if (g_cfg.ext_filter[0] == '.') return ends_with(name, g_cfg.ext_filter);
    size_t nl = strlen(name), el = strlen(g_cfg.ext_filter);
    return nl > el && name[nl - el - 1] == '.' && strcmp(name + nl - el, g_cfg.ext_filter) == 0;
}

static void walk_dir(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *ent;
    char path[4096];
    while ((ent = readdir(d))) {
        const char *name = ent->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
        snprintf(path, sizeof(path), "%s/%s", dir, name);
        bool is_dir = (ent->d_type == DT_DIR);
        if (ent->d_type == DT_UNKNOWN) {
            struct stat st;
            if (lstat(path, &st) == 0) is_dir = S_ISDIR(st.st_mode);
        }
        if (should_skip(name, is_dir)) continue;
        if (is_dir) {
            walk_dir(path);
        } else if (matches_ext(name)) {
            queue_push(path);
        }
    }
    closedir(d);
}

static bool line_contains_ci(const char *hay, size_t hlen, const char *needle, size_t nlen) {
    if (nlen == 0) return true;
    if (hlen < nlen) return false;
    unsigned char first = (unsigned char)tolower((unsigned char)needle[0]);
    for (size_t i = 0; i <= hlen - nlen; i++) {
        if (tolower((unsigned char)hay[i]) == first) {
            bool ok = true;
            for (size_t j = 1; j < nlen; j++) {
                if (tolower((unsigned char)hay[i + j]) != tolower((unsigned char)needle[j])) {
                    ok = false;
                    break;
                }
            }
            if (ok) return true;
        }
    }
    return false;
}

static void search_file_mmap(const char *path) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size <= 0) {
        close(fd);
        return;
    }
    size_t fsize = (size_t)st.st_size;
    unsigned char *data = mmap(NULL, fsize, PROT_READ, MAP_PRIVATE, fd, 0);
    if (data == MAP_FAILED) {
        close(fd);
        return;
    }

    if (g_cfg.hex_mode) {
        size_t count = 0;
        const unsigned char *cur = data;
        size_t rem = fsize;
        while (rem >= g_cfg.hex_len) {
            const unsigned char *hit = memmem(cur, rem, g_cfg.hex_pat, g_cfg.hex_len);
            if (!hit) break;
            count++;
            if (g_cfg.files_only) {
                pthread_mutex_lock(&g_out_mu);
                printf("%s\n", path);
                pthread_mutex_unlock(&g_out_mu);
                munmap(data, fsize);
                close(fd);
                return;
            }
            if (!g_cfg.count_only) {
                size_t offset = (size_t)(hit - data);
                pthread_mutex_lock(&g_out_mu);
                printf("%s: 0x%zx\n", path, offset);
                pthread_mutex_unlock(&g_out_mu);
            }
            size_t step = (size_t)(hit - cur) + 1;
            cur += step;
            rem -= step;
        }
        if (g_cfg.count_only && count > 0) {
            pthread_mutex_lock(&g_out_mu);
            printf("%s:%zu\n", path, count);
            pthread_mutex_unlock(&g_out_mu);
        }
        munmap(data, fsize);
        close(fd);
        return;
    }

    // Fast whole-file pre-check using SIMD memmem (when not invert/ci)
    if (!g_cfg.invert_match && !g_cfg.ignore_case) {
        if (!memmem(data, fsize, g_cfg.pattern, g_cfg.pat_len)) {
            munmap(data, fsize);
            close(fd);
            return;
        }
        if (g_cfg.files_only) {
            pthread_mutex_lock(&g_out_mu);
            printf("%s\n", path);
            pthread_mutex_unlock(&g_out_mu);
            munmap(data, fsize);
            close(fd);
            return;
        }
    }

    size_t line_num = 1;
    size_t count = 0;
    const unsigned char *p = data;
    const unsigned char *end = data + fsize;
    while (p < end) {
        const unsigned char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t llen = nl ? (size_t)(nl - p) : (size_t)(end - p);
        bool hit = g_cfg.ignore_case
                       ? line_contains_ci((const char *)p, llen, g_cfg.pattern, g_cfg.pat_len)
                       : (memmem(p, llen, g_cfg.pattern, g_cfg.pat_len) != NULL);
        bool match = g_cfg.invert_match ? !hit : hit;
        if (match) {
            count++;
            if (g_cfg.files_only) {
                pthread_mutex_lock(&g_out_mu);
                printf("%s\n", path);
                pthread_mutex_unlock(&g_out_mu);
                break;
            }
            if (!g_cfg.count_only) {
                pthread_mutex_lock(&g_out_mu);
                if (g_cfg.use_color) {
                    if (g_cfg.show_line_num)
                        printf("\x1b[35m%s\x1b[0m:\x1b[32m%zu\x1b[0m: %.*s\n", path, line_num, (int)llen, (const char *)p);
                    else
                        printf("\x1b[35m%s\x1b[0m: %.*s\n", path, (int)llen, (const char *)p);
                } else {
                    if (g_cfg.show_line_num)
                        printf("%s:%zu: %.*s\n", path, line_num, (int)llen, (const char *)p);
                    else
                        printf("%s: %.*s\n", path, (int)llen, (const char *)p);
                }
                pthread_mutex_unlock(&g_out_mu);
            }
        }
        p = nl ? nl + 1 : end;
        line_num++;
    }
    if (g_cfg.count_only && count > 0) {
        pthread_mutex_lock(&g_out_mu);
        printf("%s:%zu\n", path, count);
        pthread_mutex_unlock(&g_out_mu);
    }

    munmap(data, fsize);
    close(fd);
}

static void *worker(void *arg) {
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&g_queue.mu);
        if (g_queue.next >= g_queue.count) {
            pthread_mutex_unlock(&g_queue.mu);
            break;
        }
        const char *path = g_queue.paths[g_queue.next++];
        pthread_mutex_unlock(&g_queue.mu);
        search_file_mmap(path);
    }
    return NULL;
}

static bool parse_hex(const char *s, unsigned char **out, size_t *out_len) {
    size_t sl = strlen(s);
    if (sl == 0 || sl % 2 != 0) return false;
    size_t bl = sl / 2;
    unsigned char *buf = malloc(bl);
    for (size_t i = 0; i < bl; i++) {
        unsigned int v;
        if (sscanf(s + i * 2, "%2x", &v) != 1) {
            free(buf);
            return false;
        }
        buf[i] = (unsigned char)v;
    }
    *out = buf;
    *out_len = bl;
    return true;
}

static void print_help(void) {
    printf("mrgrep (mg) - Ultra-fast mmap + multi-threaded text & binary search\n\n");
    printf("Usage: mrgrep [OPTIONS] <pattern> [path]\n\n");
    printf("Options:\n");
    printf("  -x, --hex                  Binary/hex pattern search (like bgrep)\n");
    printf("  -i, --ignore-case          Case-insensitive search\n");
    printf("  -l, --files-with-matches   Print only paths with matches\n");
    printf("  -c, --count                Print match count per file\n");
    printf("  -v, --invert-match         Select non-matching lines\n");
    printf("  -e, --ext <EXT>            Filter by file extension (e.g. mr, c, rs)\n");
    printf("  --hidden                   Include hidden dotfiles and directories\n");
    printf("  --no-color                 Disable ANSI colored output\n");
    printf("  --no-line-number           Hide line numbers\n");
    printf("  -h, --help                 Show this help message\n");
}

int main(int argc, char **argv) {
    memset(&g_cfg, 0, sizeof(g_cfg));
    g_cfg.show_line_num = true;
    g_cfg.use_color = isatty(STDOUT_FILENO);
    pthread_mutex_init(&g_queue.mu, NULL);

    const char *pattern = NULL;
    const char *target = ".";

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            print_help();
            return 0;
        } else if (strcmp(a, "-x") == 0 || strcmp(a, "--hex") == 0) {
            g_cfg.hex_mode = true;
        } else if (strcmp(a, "-i") == 0 || strcmp(a, "--ignore-case") == 0) {
            g_cfg.ignore_case = true;
        } else if (strcmp(a, "-l") == 0 || strcmp(a, "--files-with-matches") == 0) {
            g_cfg.files_only = true;
        } else if (strcmp(a, "-c") == 0 || strcmp(a, "--count") == 0) {
            g_cfg.count_only = true;
        } else if (strcmp(a, "-v") == 0 || strcmp(a, "--invert-match") == 0) {
            g_cfg.invert_match = true;
        } else if (strcmp(a, "--hidden") == 0) {
            g_cfg.include_hidden = true;
        } else if (strcmp(a, "--no-color") == 0) {
            g_cfg.use_color = false;
        } else if (strcmp(a, "--no-line-number") == 0) {
            g_cfg.show_line_num = false;
        } else if ((strcmp(a, "-e") == 0 || strcmp(a, "--ext") == 0) && i + 1 < argc) {
            g_cfg.ext_filter = argv[++i];
        } else if (!pattern) {
            pattern = a;
        } else {
            target = a;
        }
    }

    if (!pattern) {
        print_help();
        return 1;
    }

    g_cfg.pattern = pattern;
    g_cfg.pat_len = strlen(pattern);

    if (g_cfg.hex_mode) {
        if (!parse_hex(pattern, &g_cfg.hex_pat, &g_cfg.hex_len)) {
            fprintf(stderr, "Invalid hex pattern: %s\n", pattern);
            return 1;
        }
    }

    struct stat st;
    if (stat(target, &st) != 0) {
        fprintf(stderr, "Path not found: %s\n", target);
        return 1;
    }

    if (S_ISDIR(st.st_mode)) {
        load_gitignore(target);
        walk_dir(target);
        size_t nthreads = (g_queue.count > 16) ? 8 : 1;
        if (nthreads == 1) {
            for (size_t i = 0; i < g_queue.count; i++) search_file_mmap(g_queue.paths[i]);
        } else {
            pthread_t th[8];
            for (size_t t = 0; t < nthreads; t++) pthread_create(&th[t], NULL, worker, NULL);
            for (size_t t = 0; t < nthreads; t++) pthread_join(th[t], NULL);
        }
    } else {
        search_file_mmap(target);
    }

    return 0;
}
