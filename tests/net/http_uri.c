// The SceHttp URI helpers: sceHttpUriEscape, sceHttpUriUnescape, sceHttpUriParse, sceHttpUriBuild,
// sceHttpUriMerge and sceHttpUriSweepPath. None needs sceHttpInit, so it isn't called. Output buffers
// are filled with 0xEE first, and require with 0x7777.
//
// On a PS Vita TV on firmware 3.65:
// - Escape keeps letters, digits, '-', '.', '_' and '~' and writes every other byte as %XX in uppercase.
//   Unescape needs two hex digits after every '%', or fails with 0x80433060 before writing anything,
//   and keeps '+'.
// - Without an output buffer each gives the size it needs. When Escape, Unescape or Parse runs out of
//   room it fails with 0x80431022, keeps what it wrote, unterminated, and doesn't set require. Build
//   and Merge write nothing then, but set require.
// - Parse puts the parts in the pool one after another, and needs their lengths plus 7. A scheme is a
//   letter and then letters, digits, '+', '-' and '.', before a ':'. Without "//" after it the URI is
//   opaque, but its user, host and port are read the same way. The host is the characters a host can
//   have, so anything after it that isn't a port starts the path. The port has up to 5 digits and wraps
//   at 16 bits, and without one it's 80 for http, 443 for https, in any case, and 0 for anything else.
// - Build writes "//" unless the URI is opaque, and leaves out a port of 0 or the scheme's. The ':' of
//   an empty scheme is counted in the size, but not written.
// - Merge puts a relative URL after the base's directory, or after its host when it starts with '/',
//   without removing dot segments. A relative URL with "//" replaces the base. The size it needs is an
//   estimate: twice the length of both URLs, plus the base's parts and 2. Only option 0 is valid.
// - SweepPath reads srcSize - 1 bytes, even past a terminator, and copies a relative path as it is.
//   In an absolute path it drops "./" and drops a segment for "../", both after a '/', looking at each
//   '.' before srcSize - 1 even when the rest is past it, and zeroes the bytes it drops. The first '/'
//   is always written.
// - Escape crashes with a NULL input, so no missing input is passed.
#include <psp2/kernel/clib.h>
#include <psp2/net/http.h>
#include <psp2/sysmodule.h>

#include "test.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static char out[1024];
static char pool[512];
static char shown[4][100];
static int shown_next;

static void fill(void) {
    sceClibMemset(out, 0xEE, sizeof(out));
}

// The text with anything unprintable as \xNN
static const char *vis_n(const char *s, int max) {
    char *v = shown[shown_next++ & 3];
    int o = 0;
    for (int i = 0; i < max && s[i] && o < 88; i++) {
        const unsigned char c = s[i];
        if (c >= 0x20 && c < 0x7F && c != '\\')
            v[o++] = c;
        else
            o += sceClibSnprintf(v + o, 8, "\\x%02x", c);
    }
    v[o] = 0;
    return v;
}

static const char *vis(const char *s) {
    return vis_n(s, 1024);
}

// What was written to out: the text, then "|" when it isn't terminated before the first 0xEE
static const char *written(void) {
    int n = 0;
    while (n < (int)sizeof(out) && out[n] && (unsigned char)out[n] != 0xEE)
        n++;
    const char *v = vis_n(out, n);
    if (out[n] == 0)
        return v;
    char *u = (char *)v;
    const int len = sceClibStrnlen(u, 96);
    u[len] = '|';
    u[len + 1] = 0;
    return u;
}

static void escape_case(const char *in, unsigned int prepare) {
    unsigned int require = 0x7777;
    if (prepare == 0x7777) {
        PRINTF(sceHttpUriEscape(NULL, &require, 0, in), "escape [%s] size %d", vis(in), (int)require);
        prepare = sizeof(out);
    }
    fill();
    require = 0x7777;
    PRINTF(sceHttpUriEscape(out, &require, prepare, in), "escape [%s] %u: [%s] %d", vis(in), prepare, written(), (int)require);
}

static void unescape_case(const char *in, unsigned int prepare) {
    unsigned int require = 0x7777;
    if (prepare == 0x7777) {
        PRINTF(sceHttpUriUnescape(NULL, &require, 0, in), "unescape [%s] size %d", vis(in), (int)require);
        prepare = sizeof(out);
    }
    fill();
    require = 0x7777;
    PRINTF(sceHttpUriUnescape(out, &require, prepare, in), "unescape [%s] %u: [%s] %d", vis(in), prepare, written(), (int)require);
}

static const char *field(const char *p) {
    if (!p)
        return "(null)";
    if (p < pool || p >= pool + sizeof(pool))
        return "(outside)";
    return vis(p);
}

static void parse_case(const char *url) {
    unsigned int require = 0x7777;
    PRINTF(sceHttpUriParse(NULL, url, NULL, &require, 0), "parse [%s] size %d", vis(url), (int)require);
    SceHttpUriElement e;
    sceClibMemset(&e, 0xEE, sizeof(e));
    sceClibMemset(pool, 0xEE, sizeof(pool));
    require = 0x7777;
    const int r = sceHttpUriParse(&e, url, pool, &require, sizeof(pool));
    PRINTF(r, "parse [%s]: %d", vis(url), (int)require);
    if (r < 0)
        return;
    PRINTF(e.opaque, "  [%s] [%s] [%s] [%s] port %d", field(e.scheme), field(e.username), field(e.password), field(e.hostname), e.port);
    PRINTF(0, "  [%s] [%s] [%s]", field(e.path), field(e.query), field(e.fragment));
    PRINTF(0, "  at %d %d %d %d %d %d %d", e.scheme - pool, e.username - pool, e.password - pool, e.hostname - pool, e.path - pool, e.query - pool, e.fragment - pool);
    int reserved = 0;
    for (int i = 0; i < 10; i++)
        reserved |= e.reserved[i];
    PRINTF(reserved, "  reserved");
}

static void parse_prepare(const char *url, int less) {
    unsigned int require = 0x7777;
    sceHttpUriParse(NULL, url, NULL, &require, 0);
    SceHttpUriElement e;
    const unsigned int prepare = require - less;
    require = 0x7777;
    PRINTF(sceHttpUriParse(&e, url, pool, &require, prepare), "parse [%s] prepare %u: %d", vis(url), prepare, (int)require);
}

static void sweep_case(const char *src, unsigned int size) {
    fill();
    PRINTF(sceHttpUriSweepPath(out, src, size), "sweep [%s] %u: [%s]", vis(src), size, written());
    const unsigned char *b = (const unsigned char *)out;
    PRINTF(0, "  %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x", b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11]);
}

static void sweep_full(const char *src) {
    sweep_case(src, sceClibStrnlen(src, 64) + 1);
}

static void merge_case(const char *base, const char *rel, unsigned int option, unsigned int prepare) {
    unsigned int require = 0x7777;
    if (prepare == 0x7777) {
        PRINTF(sceHttpUriMerge(NULL, base, rel, &require, 0, option), "merge [%s] [%s] %x size %d", vis(base), vis(rel), option, (int)require);
        prepare = 256;
    }
    fill();
    require = 0x7777;
    PRINTF(sceHttpUriMerge(out, base, rel, &require, prepare, option), "merge [%s] [%s] %x %u: [%s] %d", vis(base), vis(rel), option, prepare, written(), (int)require);
}

static SceHttpUriElement element(int opaque, char *scheme, char *user, char *pass, char *host, char *path, char *query, char *frag, unsigned short port) {
    SceHttpUriElement e;
    sceClibMemset(&e, 0, sizeof(e));
    e.opaque = opaque, e.scheme = scheme, e.username = user, e.password = pass, e.hostname = host;
    e.path = path, e.query = query, e.fragment = frag, e.port = port;
    return e;
}

static void build_case(const char *what, const SceHttpUriElement *e, unsigned int option, unsigned int prepare) {
    unsigned int require = 0x7777;
    if (prepare == 0x7777) {
        PRINTF(sceHttpUriBuild(NULL, &require, 0, e, option), "build %s %x size %d", what, option, (int)require);
        prepare = 256;
    }
    fill();
    require = 0x7777;
    PRINTF(sceHttpUriBuild(out, &require, prepare, e, option), "build %s %x %u: [%s] %d", what, option, prepare, written(), (int)require);
}

int main(void) {
    sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
    sceSysmoduleLoadModule(SCE_SYSMODULE_HTTP);

    static const char *const esc[] = { "abcXYZ019", "-_.!~*'()", "a b", "\"#$%&+,/:;", "<=>?@[]^`{|}", "\\", "\x7f\x80\xff", "%41", "" };
    for (unsigned int i = 0; i < COUNT(esc); i++)
        escape_case(esc[i], 0x7777);
    static char all[256];
    for (int i = 1; i < 256; i++)
        all[i - 1] = i;
    unsigned int require = 0x7777;
    fill();
    PRINTF(sceHttpUriEscape(out, &require, sizeof(out), all), "escape every byte: %d", (int)require);
    for (int i = 0; i < (int)sceClibStrnlen(out, sizeof(out)); i += 80)
        PRINTF(i, "  [%s]", vis_n(out + i, 80));
    escape_case("a b", 6);
    escape_case("a b", 5);
    escape_case("a b", 3);
    escape_case("a b", 1);
    escape_case("ab", 0);
    require = 0x7777;
    PRINTF(sceHttpUriEscape(out, NULL, sizeof(out), "a"), "escape without require");
    PRINTF(sceHttpUriEscape(NULL, NULL, 0, "a"), "escape without output or require");

    static const char *const unesc[] = {
        "a%20b", "%41%4a%4A", "%2", "%zz", "%", "a+b", "%00x", "%e3%81%82", "abc", "", "%%41", "%G1", "%1G",
        "a%2", "%-1", "% 1", "%%", "%ff%FF", "%41%",
    };
    for (unsigned int i = 0; i < COUNT(unesc); i++)
        unescape_case(unesc[i], 0x7777);
    unescape_case("a%20bc", 5);
    unescape_case("a%20bc", 4);
    unescape_case("a%20bc", 3);
    unescape_case("a%20bc", 0);

    static const char *const urls[] = {
        "http://user:pass@host:8080/path/a?q=1#frag", "https://host", "http://host", "HTTP://Host/", "HTTPS://h", "hTtPs://h",
        "ftp://h/", "file:///a/b", "mailto:a@b", "mailto:a@b/c?d#e", "urn:a:b", "http://[::1]:80/", "http://host:/",
        "http://h:", "http://h:0/", "http://h:0080/", "http://host:65535/", "http://host:65536/", "http://h:123456/",
        "http://host:abc/", "http://h:+1/", "http://h:-1/", "http://h:1:2/", "http://a@b@c/", "http://a:b:c@h/",
        "x://u:@h", "http://:p@h", "http://u:p@", "http://u@h", "http://h/p@q", "http://h/p:q", "http://h\\p",
        "http://h/p q", "http://h/\x80", "host/path", "/path", "", "a:b", ":x", "1http://h", "ht-tp://h", "h+t.t://h",
        "a/b:c", "a?b:c", "//h/p", "http://", "http:host", "http:/p", "http:///p", "http:?q", "http:#f", "https:",
        "http://h/p?#", "http://h#f?x", "http://h?q", "http://h?a/b", "http://h/p?a?b#c#d",
    };
    for (unsigned int i = 0; i < COUNT(urls); i++)
        parse_case(urls[i]);
    parse_prepare("http://user:pass@host:8080/path/a?q=1#frag", 0);
    parse_prepare("http://user:pass@host:8080/path/a?q=1#frag", 1);
    parse_prepare("http://host", 1);

    static const char *const bases[] = {
        "http://h/a/b/c?q#f", "http://h/", "http://h", "http://host/a", "https://user:pw@host:99/x/y?z#w", "", "h/a",
        "/a/b", "http://h/a/b/", "mailto:x@y",
    };
    for (unsigned int i = 0; i < COUNT(bases); i++) {
        merge_case(bases[i], "d", 0, 0x7777);
        merge_case(bases[i], "", 0, 0x7777);
    }
    static const char *const rels[] = {
        "../d", "/d", "?x", "#y", "//other/x", "https://x/y", "./", "../../../d", "d?x#y", ".", "D:x", "mailto:x",
        "/", "//", "///x", "http:d", "http:/d", "/../d",
    };
    for (unsigned int i = 0; i < COUNT(rels); i++)
        merge_case("http://h/a/b/c?q#f", rels[i], 0, 0x7777);
    merge_case("http://h/a/b/c", "../d", 1, 0x7777);
    merge_case("http://h/a/b/c", "../d", 2, 0x7777);
    merge_case("http://h/a/b/c", "../d", 0x80000000, 0x7777);
    merge_case("http://h/a/b/c", "d", 0, 50);
    merge_case("http://h/a/b/c", "d", 0, 49);
    merge_case("http://h/a/b/c", "d", 0, 15);
    merge_case("http://h/a/b/c", "http://x/y", 0, 68);
    merge_case("http://h/a/b/c", "http://x/y", 0, 67);

    SceHttpUriElement e = element(0, "http", "user", "pass", "host", "/path/a", "?q=1", "#frag", 8080);
    static const unsigned int options[] = { 0xFFFF, 0xFF, 0, 1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80, 0x0F, 0x03, 0x12, 0x22, 0x30 };
    for (unsigned int i = 0; i < COUNT(options); i++)
        build_case("full", &e, options[i], 0x7777);
    build_case("full", &e, 0xFFFF, 43);
    build_case("full", &e, 0xFFFF, 42);
    build_case("full", &e, 0xFFFF, 0);
    e = element(0, "http", "", "", "h", "/p", "", "", 80);
    build_case("http:80", &e, 0xFFFF, 0x7777);
    build_case("http:80", &e, 0x4, 0x7777);
    e = element(0, "https", "", "", "h", "/p", "", "", 80);
    build_case("https:80", &e, 0xFFFF, 0x7777);
    e = element(0, "https", "", "", "h", "/p", "", "", 443);
    build_case("https:443", &e, 0xFFFF, 0x7777);
    e = element(0, "HTTP", "", "", "h", "/p", "", "", 80);
    build_case("HTTP:80", &e, 0xFFFF, 0x7777);
    e = element(0, "ftp", "", "", "h", "/p", "", "", 21);
    build_case("ftp:21", &e, 0xFFFF, 0x7777);
    e = element(0, "ftp", "", "", "h", "/p", "", "", 0);
    build_case("ftp:0", &e, 0xFFFF, 0x7777);
    e = element(0, "", "", "", "h", "/p", "", "", 0);
    build_case("empty scheme", &e, 0xFFFF, 0x7777);
    build_case("empty scheme", &e, 0xFFFE, 0x7777);
    build_case("empty scheme", &e, 0xFFFF, 6);
    e = element(0, NULL, NULL, NULL, "h", NULL, NULL, NULL, 0);
    build_case("null parts", &e, 0xFFFF, 0x7777);
    e = element(1, "mailto", "a", "", "b", "", "", "", 0);
    build_case("opaque mailto", &e, 0xFFFF, 0x7777);
    e = element(1, "http", "", "", "h", "/p", "", "", 80);
    build_case("opaque http", &e, 0xFFFF, 0x7777);
    e = element(0, "http", "u", "", "h", "p", "q", "f", 8080);
    build_case("bare parts", &e, 0xFFFF, 0x7777);
    e = element(0, "http", "", "pw", "h", "/p", "?q", "#f", 1);
    build_case("password only", &e, 0xFFFF, 0x7777);

    static const char *const paths[] = {
        "/a/b/../c", "/a/./b", "/../a", "a/../b", "/a//b", "/a/b/", "/a/b/..", "/", "", "//", "/a/b/c/../../d", "/a/b/.",
        "/./", "/a/..", "../a", "./a", "/a/../", "/a/b/../", "/a/./b/../c/./", "/..", "/.", "/a/.../b", "/a/..b/c",
        "/a/b/../../..", "/a/b/../../../c", "/a/./../b", "/a/b/./../c", "/./a", "/a/.b", "/x/y/../",
    };
    for (unsigned int i = 0; i < COUNT(paths); i++)
        sweep_full(paths[i]);
    static const unsigned int sizes[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
    for (unsigned int i = 0; i < COUNT(sizes); i++)
        sweep_case("/a/b/../c", sizes[i]);
    sweep_case("/ab", 1);
    sweep_case("/ab", 2);
    sweep_case("ab", 1);
    sweep_case("ab", 2);
    sweep_case("abcdef", 3);
    sweep_case("/", 1);
    // The size goes on past the terminator
    static const char absolute[] = "/a/b/../c\0/x/../y/z";
    sweep_case(absolute, 13);
    sweep_case(absolute, 18);
    static const char relative[] = "ab\0cd/../e";
    sweep_case(relative, 8);

    test_exit();
    return 0;
}
