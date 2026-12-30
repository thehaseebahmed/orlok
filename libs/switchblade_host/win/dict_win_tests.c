// Hermetic parser/TSV tests for dict_win.c, plus an opt-in live WinHTTP check.
//
// Build (from the repo root, with LLVM on PATH):
//   clang -std=c23 -fms-runtime-lib=dll -DUNICODE -D_UNICODE \
//     libs/switchblade_host/win/dict_win_tests.c -o .build/dict_win_tests.exe -lwinhttp
// Run:
//   .build/dict_win_tests.exe           # fixtures + cache, zero network
//   .build/dict_win_tests.exe --live    # one public lookup to test WinHTTP/DNS
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "dict_win.c"

// The engine calls these two host seams. The fixture tests never reach them; the cache test
// writes under a temporary LOCALAPPDATA so it never touches real user state.
uint64_t blood_ui_post_event(uint64_t host, uint64_t kind, uint64_t mods, int64_t a, int64_t b) {
    (void)host; (void)kind; (void)mods; (void)a; (void)b;
    return 0;
}

static void dict_test_mkdirs(wchar_t *path) {
    size_t n = wcslen(path);
    while (n > 1u && (path[n - 1u] == L'\\' || path[n - 1u] == L'/')) path[--n] = 0;
    for (size_t i = 1u; i < n; i++) {
        if (path[i] != L'\\' && path[i] != L'/') continue;
        if (i == 2u && path[1] == L':') continue;
        wchar_t saved = path[i];
        path[i] = 0;
        (void)CreateDirectoryW(path, NULL);
        path[i] = saved;
    }
    (void)CreateDirectoryW(path, NULL);
}

uint64_t switchblade_mac_write_private_file(const uint8_t *path, uint64_t path_len,
                                            const uint8_t *data, uint64_t data_len) {
    if (!path || path_len == 0 || !data) return 0;
    wchar_t wpath[2048];
    int n = MultiByteToWideChar(CP_UTF8, 0, (const char *)path, (int)path_len, wpath, 2047);
    if (n <= 0) return 0;
    wpath[n] = 0;
    wchar_t dir[2048];
    wmemcpy(dir, wpath, (size_t)n + 1u);
    wchar_t *slash = wcsrchr(dir, L'\\');
    if (slash) {
        *slash = 0;
        dict_test_mkdirs(dir);
    }
    HANDLE h = CreateFileW(wpath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    DWORD wrote = 0;
    BOOL ok = WriteFile(h, data, (DWORD)data_len, &wrote, NULL) && wrote == (DWORD)data_len;
    CloseHandle(h);
    return ok ? 1u : 0u;
}

static int g_failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        g_failures++; \
    } \
} while (0)

static void test_words(void) {
    char word[96], slug[96];
    const char *q = "  Ephemeral ";
    CHECK(dict_clean_word((const uint8_t *)q, strlen(q), word, sizeof(word), slug, sizeof(slug)));
    CHECK(strcmp(word, "ephemeral") == 0);
    CHECK(strcmp(slug, "ephemeral") == 0);

    q = "New   York";
    CHECK(dict_clean_word((const uint8_t *)q, strlen(q), word, sizeof(word), slug, sizeof(slug)));
    CHECK(strcmp(word, "new york") == 0);
    CHECK(strcmp(slug, "new_york") == 0);

    q = "don't";
    CHECK(dict_clean_word((const uint8_t *)q, strlen(q), word, sizeof(word), slug, sizeof(slug)));
    CHECK(strcmp(word, "don't") == 0);
    CHECK(strcmp(slug, "don_t") == 0);

    q = "foo/bar";
    CHECK(!dict_clean_word((const uint8_t *)q, strlen(q), word, sizeof(word), slug, sizeof(slug)));
    CHECK(!dict_clean_word((const uint8_t *)"", 0, word, sizeof(word), slug, sizeof(slug)));
    q = "two words";
    CHECK(dict_clean_word((const uint8_t *)q, strlen(q), word, sizeof(word), slug, sizeof(slug)));
    CHECK(strcmp(word, "two words") == 0 && strcmp(slug, "two_words") == 0);
}

static void test_json(void) {
    char out[128];
    CHECK(dict_json_str("{\"x\":\"caf\\u00e9 \\\"quoted\\\"\"}", "x", out, sizeof(out)));
    CHECK(strcmp(out, "caf\xC3\xA9 \"quoted\"") == 0);

    CHECK(dict_json_str("{\"phonetic\":\"/x/\"}", "phonetic", out, sizeof(out)));
    char clean[64];
    dict_clean_phonetic(out, clean, sizeof(clean));
    CHECK(strcmp(clean, "x") == 0);

    CHECK(!dict_json_str("{\"x\":1}", "x", out, sizeof(out)));
}

static void test_tsv(void) {
    const char *def =
        "{\"word\":\"ephemeral\",\"phonetic\":\"/ɪˈfem(ə)rəl/\","
        "\"origin\":\"from Greek\",\"meanings\":[{\"partOfSpeech\":\"adjective\","
        "\"definitions\":[{\"definition\":\"lasting for a very short time\","
        "\"example\":\"fashions are ephemeral\"},{\"definition\":\"short-lived\"}],"
        "\"synonyms\":[]}]}";
    const char *syn =
        "[{\"word\":\"transitory\",\"tags\":[\"syn\"]},"
        "{\"word\":\"fleeting\"},{\"word\":\"ephemeral\"}]";
    const char *wik =
        "{\"query\":{\"pages\":{\"1\":{\"extract\":"
        "\"=== Etymology ===\\nFrom Greek eph\\u0113meros.\\n\\n=== Pronunciation ===\\n...\"}}}}";
    char tsv[DICT_TSV_CAP];
    size_t len = 0;
    CHECK(dict_build_ok("ephemeral", def, syn, wik, tsv, sizeof(tsv), &len));
    CHECK(len > 0 && len < sizeof(tsv));
    CHECK(strstr(tsv, "DICT_V1\tOK\t" DICT_SOURCE "\n") != NULL);
    CHECK(strstr(tsv, "HEAD\tephemeral\t\tɪˈfem(ə)rəl\t\n") != NULL);
    CHECK(strstr(tsv, "POS\tadjective\t\n") != NULL);
    CHECK(strstr(tsv, "DEF\t1\t0\t\tlasting for a very short time\tfashions are ephemeral\t\n") != NULL);
    CHECK(strstr(tsv, "DEF\t2\t0\t\tshort-lived\t\t\n") != NULL);
    CHECK(strstr(tsv, "THES_POS\tsynonyms\nTHES_SENSE\t1\t\n") != NULL);
    CHECK(strstr(tsv, "SYN\t0\t1\t\ttransitory\n") != NULL);
    CHECK(strstr(tsv, "SYN\t0\t1\t\tfleeting\n") != NULL);
    CHECK(strstr(tsv, "ETYM\t\tFrom Greek ephēmeros.\n") != NULL);
    CHECK(strstr(tsv, "\nephemeral\n") == NULL); // the lookup word never becomes a synonym

    char miss[DICT_TSV_CAP];
    const char *sug = "[{\"word\":\"ephemeral\"},{\"word\":\"serendipity\"}]";
    size_t ml = dict_build_miss("ephemral", sug, miss, sizeof(miss));
    CHECK(ml > 0);
    CHECK(strstr(miss, "DICT_V1\tMISS\t" DICT_SOURCE "\n") != NULL);
    CHECK(strstr(miss, "SUGGEST\tephemeral\tserendipity\n") != NULL);

    const char *etym = "=== Etymology 1 ===\nFrom Latin.\n\n=== Noun ===\n...";
    char body[128];
    CHECK(dict_find_etymology(etym, body, sizeof(body)));
    CHECK(strcmp(body, "From Latin.") == 0);
}

static void dict_test_clear_mem(void) {
    AcquireSRWLockExclusive(&g_dict_mu);
    for (int i = 0; i < DICT_MEM_RING; i++) {
        free(g_dict_mem[i].tsv);
        g_dict_mem[i].tsv = NULL;
        g_dict_mem[i].len = 0;
        g_dict_mem[i].key[0] = 0;
    }
    g_dict_mem_next = 0;
    ReleaseSRWLockExclusive(&g_dict_mu);
}

static void test_cache(void) {
    // Isolate the cache test: a unique temp root for this process, and restore the real
    // LOCALAPPDATA when done so no later test or host lane sees the fake one.
    wchar_t saved[1024];
    DWORD saved_n = GetEnvironmentVariableW(L"LOCALAPPDATA", saved,
                                            (DWORD)(sizeof(saved) / sizeof(saved[0])));
    bool had_saved = saved_n > 0 && saved_n < sizeof(saved) / sizeof(saved[0]);

    wchar_t tmp[1024];
    DWORD tn = GetTempPathW((DWORD)(sizeof(tmp) / sizeof(tmp[0])), tmp);
    CHECK(tn > 0 && tn < sizeof(tmp) / sizeof(tmp[0]));
    if (tn == 0 || tn >= sizeof(tmp) / sizeof(tmp[0])) {
        CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", had_saved ? saved : NULL) != 0);
        return;
    }
    wchar_t root[1200];
    int rn = swprintf(root, sizeof(root) / sizeof(root[0]), L"%lsdict-test-%lu-%llu", tmp,
                      (unsigned long)GetCurrentProcessId(), (unsigned long long)GetTickCount64());
    CHECK(rn > 0 && (size_t)rn < sizeof(root) / sizeof(root[0]));
    if (rn <= 0 || (size_t)rn >= sizeof(root) / sizeof(root[0])) {
        CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", had_saved ? saved : NULL) != 0);
        return;
    }
    (void)CreateDirectoryW(root, NULL);
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", root) != 0);

    const char *tsv = "DICT_V1\tOK\tTest\nHEAD\tcacheword\t\t\t\n";
    size_t tl = strlen(tsv);
    CHECK(dict_write_cache("cacheword", tsv, tl));

    char buf[256];
    size_t n = dict_read_cache("cacheword", buf, sizeof(buf));
    CHECK(n == tl && memcmp(buf, tsv, tl) == 0);

    uint8_t out[256];
    uint64_t got = switchblade_mac_dict_lookup((const uint8_t *)"cacheword", 9, out, sizeof(out));
    CHECK(got == tl && memcmp(out, tsv, tl) == 0 && out[tl] == 0);

    dict_test_clear_mem();
    got = switchblade_mac_dict_lookup((const uint8_t *)"cacheword", 9, out, sizeof(out));
    CHECK(got == tl && memcmp(out, tsv, tl) == 0);

    char path[2048];
    CHECK(dict_cache_path("cacheword", path, sizeof(path)));
    wchar_t wpath[2048];
    int wn = MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 2048);
    CHECK(wn > 0);
    if (wn > 0) {
        HANDLE h = CreateFileW(wpath, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        CHECK(h != INVALID_HANDLE_VALUE);
        if (h != INVALID_HANDLE_VALUE) {
            FILETIME now;
            GetSystemTimeAsFileTime(&now);
            ULARGE_INTEGER u;
            u.LowPart = now.dwLowDateTime;
            u.HighPart = now.dwHighDateTime;
            u.QuadPart -= 31ull * 86400ull * 10000000ull;
            FILETIME old;
            old.dwLowDateTime = u.LowPart;
            old.dwHighDateTime = u.HighPart;
            CHECK(SetFileTime(h, NULL, NULL, &old) != 0);
            CloseHandle(h);
        }
        dict_test_clear_mem();
        got = switchblade_mac_dict_lookup((const uint8_t *)"cacheword", 9, out, sizeof(out));
        CHECK(got == 0);
        (void)DeleteFileW(wpath);
    }

    dict_test_clear_mem();
    wchar_t child[2048];
    int cw = swprintf(child, sizeof(child) / sizeof(child[0]), L"%ls\\Orlok\\dict", root);
    if (cw > 0) (void)RemoveDirectoryW(child);
    int sw = swprintf(child, sizeof(child) / sizeof(child[0]), L"%ls\\Orlok", root);
    if (sw > 0) (void)RemoveDirectoryW(child);
    (void)RemoveDirectoryW(root);
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", had_saved ? saved : NULL) != 0);
    wchar_t after[1024];
    DWORD an = GetEnvironmentVariableW(L"LOCALAPPDATA", after,
                                       (DWORD)(sizeof(after) / sizeof(after[0])));
    if (had_saved) {
        CHECK(an == saved_n && wcscmp(after, saved) == 0);
    } else {
        CHECK(an == 0);
    }
}

static void test_live(void) {
    size_t len = 0;
    char *json = dict_http_get("https://api.dictionaryapi.dev/api/v2/entries/en/ephemeral",
                               DICT_HTTP_MAX_DEF, &len);
    if (!json || len == 0) {
        fprintf(stderr, "FAIL live: no HTTPS body (offline, proxy or TLS failure)\n");
        g_failures++;
        free(json);
        return;
    }
    CHECK(strstr(json, "\"definition\"") != NULL);
    free(json);
}

int main(int argc, char **argv) {
    test_words();
    test_json();
    test_tsv();
    test_cache();
    if (argc > 1 && strcmp(argv[1], "--live") == 0) test_live();
    if (g_failures) {
        fprintf(stderr, "dict_win_tests: %d FAILED\n", g_failures);
        return 1;
    }
    printf("dict_win_tests: all checks passed%s\n", argc > 1 ? " (live)" : "");
    return 0;
}
