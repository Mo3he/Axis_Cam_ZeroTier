/**
 * ACAP parameter bridge for the ZeroTier userspace VPN: mirrors axparameter into
 * CONFIG_FILE, runs zerotier-userspace as a watchdogged child and, on changes,
 * restarts it (PlanetFile), sends SIGUSR1 (rejoin) or SIGUSR2 (gateway and listeners).
 * Also serves a loopback settings API as a param.cgi fallback.
 *
 * Runs as the unprivileged 'sdk' ACAP user; no root or CAP_NET_ADMIN needed.
 */

#include <axsdk/axparameter.h>
#include <glib-unix.h>
#include <gio/gio.h>
#include <stdbool.h>
#include <syslog.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <stdint.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>

#include "param_lines.h"

#define APP_NAME        "ZeroTier_VPN"
#define CONFIG_FILE     "/usr/local/packages/ZeroTier_VPN/config.txt"
#define ZT_BINARY       "/usr/local/packages/ZeroTier_VPN/lib/zerotier-userspace"
#define PLANET_FILE     "/usr/local/packages/ZeroTier_VPN/localdata/roots"
/* Loopback port for the settings fallback server. Must be unique per VPN ACAP,
 * or one app's reverseProxy hits another's. Tailscale uses 2201. */
#define HTTP_PORT       2202

/* Owner-only from creation; fchmod also tightens a file left by an older build. */
static FILE *fopen_private(const char *path, const char *mode) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return NULL;
    if (fchmod(fd, 0600) < 0) {
        int saved_errno = errno;
        close(fd);
        errno = saved_errno;
        return NULL;
    }
    FILE *f = fdopen(fd, mode);
    if (!f) close(fd);
    return f;
}

static pid_t zt_pid = -1;
static guint reload_timer_id = 0;
static AXParameter *g_ax_handle = NULL;

typedef struct {
    gchar *network_id;
    gchar *planet_file;
    gchar *http_port;
    gchar *socks5_port;
    gchar *forward_ports;
    gchar *managed_gateway;
} parameter_snapshot_t;

static parameter_snapshot_t g_last_params;

static gchar *read_parameter(AXParameter *handle, const char *name) {
    GError *error = NULL;
    gchar *value = NULL;
    if (!ax_parameter_get(handle, name, &value, &error)) {
        if (error) g_error_free(error);
        return g_strdup("");
    }
    return value ? value : g_strdup("");
}

static void clear_parameter_snapshot(void) {
    g_free(g_last_params.network_id);
    g_free(g_last_params.planet_file);
    g_free(g_last_params.http_port);
    g_free(g_last_params.socks5_port);
    g_free(g_last_params.forward_ports);
    g_free(g_last_params.managed_gateway);
    memset(&g_last_params, 0, sizeof(g_last_params));
}

static parameter_snapshot_t read_parameter_snapshot(AXParameter *handle) {
    parameter_snapshot_t snapshot = {
        .network_id = read_parameter(handle, "NetworkID"),
        .planet_file = read_parameter(handle, "PlanetFile"),
        .http_port = read_parameter(handle, "HTTPProxyPort"),
        .socks5_port = read_parameter(handle, "SOCKS5ProxyPort"),
        .forward_ports = read_parameter(handle, "ForwardPorts"),
        .managed_gateway = read_parameter(handle, "ManagedGateway")
    };
    return snapshot;
}

/* ── base64 decoder ─────────────────────────────────────────────── */

static const signed char b64_table[256] = {
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-2,-2,-2,-2,-2,-1,-1, /* whitespace = -2 */
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -2,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63, /* '+' '/' */
    52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-3,-1,-1, /* '0'-'9', '=' = -3 */
    -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
    15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
    -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
    41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
};

/* Decode base64 into a malloc'd buffer the caller must free().
   Returns the decoded byte count, or -1 on error. */
static ssize_t base64_decode(const char *src, unsigned char **out) {
    size_t src_len = strlen(src);
    size_t out_max = (src_len / 4) * 3 + 3;
    unsigned char *buf = malloc(out_max);
    if (!buf) return -1;

    size_t out_pos = 0;
    uint32_t accum = 0;
    int bits = 0;

    for (size_t i = 0; i < src_len; i++) {
        signed char v = b64_table[(unsigned char)src[i]];
        if (v == -2) continue;          /* skip whitespace */
        if (v == -3) break;             /* padding '=' */
        if (v < 0)  { free(buf); return -1; }  /* invalid char */

        accum = (accum << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            buf[out_pos++] = (unsigned char)((accum >> bits) & 0xFF);
        }
    }

    *out = buf;
    return (ssize_t)out_pos;
}

/* ── child process management ────────────────────────────────────── */

static void stop_proxy(void) {
    if (zt_pid <= 0)
        return;
    /* The child leads its own process group; signal the whole group so
     * helper processes never orphan. */
    kill(-zt_pid, SIGTERM);
    kill(zt_pid, SIGTERM);
    /* Poll for up to 3 s so we never block the glib main loop forever. */
    for (int i = 0; i < 30; i++) {
        int status;
        if (waitpid(zt_pid, &status, WNOHANG) == zt_pid) {
            kill(-zt_pid, SIGKILL);
            zt_pid = -1;
            return;
        }
        usleep(100000);
    }
    syslog(LOG_WARNING, "zerotier-userspace did not exit in 3 s, sending SIGKILL");
    kill(-zt_pid, SIGKILL);
    kill(zt_pid, SIGKILL);
    waitpid(zt_pid, NULL, 0);
    zt_pid = -1;
}

static void start_proxy(void) {
    stop_proxy();

    pid_t pid = fork();
    if (pid < 0) {
        syslog(LOG_ERR, "fork failed: %s", strerror(errno));
        return;
    }
    if (pid == 0) {
        setpgid(0, 0);
        execl(ZT_BINARY, "zerotier-userspace", CONFIG_FILE, NULL);
        syslog(LOG_ERR, "execl %s failed: %s", ZT_BINARY, strerror(errno));
        _exit(1);
    }
    setpgid(pid, pid); /* race-free: also set from the parent */
    zt_pid = pid;
    syslog(LOG_INFO, "zerotier-userspace started (pid %d)", zt_pid);
}

/* Watchdog: check the child every 60 s and restart if it has died. */
static gboolean watchdog_cb(gpointer G_GNUC_UNUSED data) {
    if (zt_pid > 0) {
        int status;
        pid_t ret = waitpid(zt_pid, &status, WNOHANG);
        if (ret == zt_pid) {
            syslog(LOG_WARNING, "zerotier-userspace exited (status %d), restarting",
                   WEXITSTATUS(status));
            zt_pid = -1;
            start_proxy();
        }
    }
    return G_SOURCE_CONTINUE;
}

/* ── config file ─────────────────────────────────────────────────── */

/* Write PLANET_FILE from the base64 PlanetFile parameter, or remove it when
   empty so ZeroTier uses its built-in planet. Returns true if the file changed. */
static bool update_planet_file(AXParameter *handle) {
    GError *error = NULL;
    gchar *b64 = NULL;

    if (!ax_parameter_get(handle, "PlanetFile", &b64, &error)) {
        if (error) { g_error_free(error); error = NULL; }
        b64 = g_strdup("");
    }

    gchar *trimmed = g_strstrip(b64);

    if (trimmed[0] == '\0') {
        bool changed = (access(PLANET_FILE, F_OK) == 0);
        if (changed) {
            if (remove(PLANET_FILE) != 0)
                syslog(LOG_WARNING, "could not remove planet file: %s", strerror(errno));
            else
                syslog(LOG_INFO, "custom planet file removed — using built-in planet");
        }
        g_free(b64);
        return changed;
    }

    unsigned char *decoded = NULL;
    ssize_t decoded_len = base64_decode(trimmed, &decoded);
    g_free(b64);

    if (decoded_len < 0) {
        syslog(LOG_ERR, "PlanetFile: base64 decode failed");
        return false;
    }
    if (decoded_len < 4) {
        syslog(LOG_ERR, "PlanetFile: decoded data too short (%zd bytes)", decoded_len);
        free(decoded);
        return false;
    }

    /* Compare with existing file to avoid needless restarts */
    bool changed = true;
    FILE *existing = fopen(PLANET_FILE, "rb");
    if (existing) {
        fseek(existing, 0, SEEK_END);
        long existing_len = ftell(existing);
        if (existing_len == decoded_len) {
            rewind(existing);
            unsigned char *existing_buf = malloc((size_t)existing_len);
            if (existing_buf &&
                fread(existing_buf, 1, (size_t)existing_len, existing) == (size_t)existing_len &&
                memcmp(existing_buf, decoded, (size_t)decoded_len) == 0) {
                changed = false;
            }
            free(existing_buf);
        }
        fclose(existing);
    }

    if (changed) {
        char dir[256];
        snprintf(dir, sizeof(dir), "%s", PLANET_FILE);
        char *slash = strrchr(dir, '/');
        if (slash) {
            *slash = '\0';
            mkdir(dir, 0755);
        }

        FILE *f = fopen_private(PLANET_FILE, "wb");
        if (f) {
            fwrite(decoded, 1, (size_t)decoded_len, f);
            fclose(f);
            syslog(LOG_INFO, "custom planet file written (%zd bytes)", decoded_len);
        } else {
            syslog(LOG_ERR, "cannot write planet file: %s", strerror(errno));
            changed = false;
        }
    }

    free(decoded);
    return changed;
}

static void update_config_file(AXParameter *handle) {
    GError *error = NULL;
    gchar *network_id = NULL;
    gchar *http_port = NULL;
    gchar *socks5_port = NULL;
    gchar *forward_ports = NULL;
    gchar *managed_gateway = NULL;

    if (!ax_parameter_get(handle, "NetworkID", &network_id, &error)) {
        if (error) { g_error_free(error); error = NULL; }
        network_id = g_strdup("");
    }
    if (!ax_parameter_get(handle, "HTTPProxyPort", &http_port, &error)) {
        if (error) { g_error_free(error); error = NULL; }
        http_port = g_strdup("8080");
    }
    if (!ax_parameter_get(handle, "SOCKS5ProxyPort", &socks5_port, &error)) {
        if (error) { g_error_free(error); error = NULL; }
        socks5_port = g_strdup("1080");
    }
    if (!ax_parameter_get(handle, "ForwardPorts", &forward_ports, &error)) {
        if (error) { g_error_free(error); error = NULL; }
        forward_ports = g_strdup("80,443,554");
    }
    if (!ax_parameter_get(handle, "ManagedGateway", &managed_gateway, &error)) {
        if (error) { g_error_free(error); error = NULL; }
        managed_gateway = g_strdup("");
    }
    if (managed_gateway) g_strstrip(managed_gateway);

    int hp = http_port  ? atoi(http_port)  : 0;
    int sp = socks5_port ? atoi(socks5_port) : 0;
    if (hp <= 0 || hp > 65535) { g_free(http_port);   http_port   = g_strdup("8080"); }
    if (sp <= 0 || sp > 65535) { g_free(socks5_port); socks5_port = g_strdup("1080"); }

    FILE *f = fopen_private(CONFIG_FILE, "w");
    if (f) {
        fprintf(f, "network_id=%s\n", network_id   ? network_id   : "");
        fprintf(f, "http_proxy_port=%s\n", http_port   ? http_port   : "8080");
        fprintf(f, "socks5_proxy_port=%s\n", socks5_port ? socks5_port : "1080");
        fprintf(f, "forward_ports=%s\n", forward_ports ? forward_ports : "80,443,554");
        fprintf(f, "managed_gateway=%s\n", managed_gateway ? managed_gateway : "");
        fclose(f);
        syslog(LOG_INFO, "config updated (network_id=%s http_port=%s socks5_port=%s)",
               (network_id && *network_id) ? network_id : "(empty)",
               http_port, socks5_port);
    } else {
        syslog(LOG_ERR, "cannot open config file: %s", strerror(errno));
    }

    g_free(network_id);
    g_free(http_port);
    g_free(socks5_port);
    g_free(forward_ports);
    g_free(managed_gateway);
}

/* ── ACAP parameter callback ─────────────────────────────────────── */

static gboolean debounced_restart(gpointer G_GNUC_UNUSED data) {
    parameter_snapshot_t current;
    gboolean node_restart;
    gboolean rejoin;
    gboolean listener_reload;

    reload_timer_id = 0;
    current = read_parameter_snapshot(g_ax_handle);
    /* The planet file is only read when the node initialises, so it is the one
     * setting that needs the process back. Restarting the node costs minutes of
     * connectivity because peers keep sending to its previous UDP endpoint. */
    node_restart = strcmp(current.planet_file, g_last_params.planet_file) != 0;
    rejoin = strcmp(current.network_id, g_last_params.network_id) != 0;
    listener_reload = strcmp(current.managed_gateway, g_last_params.managed_gateway) != 0 ||
                      strcmp(current.forward_ports, g_last_params.forward_ports) != 0 ||
                      strcmp(current.http_port, g_last_params.http_port) != 0 ||
                      strcmp(current.socks5_port, g_last_params.socks5_port) != 0;
    clear_parameter_snapshot();
    g_last_params = current;

    /* Re-read from the store; 300 ms after the last change the write is complete. */
    if (g_ax_handle) {
        update_planet_file(g_ax_handle);
        update_config_file(g_ax_handle);
    }
    if (node_restart) {
        syslog(LOG_INFO, "restarting zerotier-userspace with new planet file");
        stop_proxy();
        start_proxy();
    } else if (zt_pid <= 0 || kill(zt_pid, 0) != 0) {
        start_proxy();
    } else if (rejoin) {
        syslog(LOG_INFO, "rejoining network without restarting the node");
        kill(zt_pid, SIGUSR1);
    } else if (listener_reload) {
        syslog(LOG_INFO, "reloading listeners without leaving ZeroTier");
        kill(zt_pid, SIGUSR2);
    }
    return G_SOURCE_REMOVE;
}

static void parameter_changed(const gchar *name, const gchar G_GNUC_UNUSED *value,
                               gpointer G_GNUC_UNUSED handle_void_ptr) {
    const char *short_name = name;
    const char *prefix = "root." APP_NAME ".";
    if (strncmp(name, prefix, strlen(prefix)) == 0)
        short_name = name + strlen(prefix);

    syslog(LOG_INFO, "parameter changed: %s", short_name);

    /* Coalesce multi-param saves into one reload 300 ms after the last change,
     * so every param is committed to the store before acting on it. */
    if (reload_timer_id)
        g_source_remove(reload_timer_id);
    reload_timer_id = g_timeout_add(300, debounced_restart, NULL);
}

/* ── embedded settings HTTP server (reverse-proxy fallback) ─────────
 * Some device classes (e.g. recorders, A16xx/A17xx/A18xx access controllers)
 * lack /axis-cgi/param.cgi, so the UI reads and writes settings here instead,
 * via the manifest reverseProxy at /local/ZeroTier_VPN/api/settings. */

static const char *http_param_names[] = {
    "NetworkID", "PlanetFile", "HTTPProxyPort", "SOCKS5ProxyPort", "ForwardPorts", "ManagedGateway"
};

static int http_is_known_param(const char *name) {
    for (size_t i = 0; i < sizeof(http_param_names) / sizeof(http_param_names[0]); i++)
        if (strcmp(name, http_param_names[i]) == 0) return 1;
    return 0;
}

static void http_json_append_escaped(GString *out, const char *s) {
    for (const char *p = s; *p; p++) {
        switch (*p) {
            case '"':  g_string_append(out, "\\\""); break;
            case '\\': g_string_append(out, "\\\\"); break;
            case '\n': g_string_append(out, "\\n");  break;
            case '\r': g_string_append(out, "\\r");  break;
            case '\t': g_string_append(out, "\\t");  break;
            default:
                if ((unsigned char)*p < 0x20)
                    g_string_append_printf(out, "\\u%04x", (unsigned char)*p);
                else
                    g_string_append_c(out, *p);
        }
    }
}

static gchar *http_build_settings_json(AXParameter *handle) {
    GString *out = g_string_new("{");
    for (size_t i = 0; i < sizeof(http_param_names) / sizeof(http_param_names[0]); i++) {
        gchar *val = NULL;
        GError *err = NULL;
        if (!ax_parameter_get(handle, http_param_names[i], &val, &err)) {
            if (err) g_error_free(err);
            val = g_strdup("");
        }
        if (i) g_string_append_c(out, ',');
        g_string_append_printf(out, "\"%s\":\"", http_param_names[i]);
        http_json_append_escaped(out, val ? val : "");
        g_string_append_c(out, '"');
        g_free(val);
    }
    g_string_append_c(out, '}');
    /* Copy out and fully free to stay portable across glib versions (older
     * runtimes lack g_string_free_and_steal that newer headers inline). */
    gchar *json_result = g_strdup(out->str);
    g_string_free(out, TRUE);
    return json_result;
}

static gchar *http_url_decode(const char *s, size_t len) {
    GString *out = g_string_new(NULL);
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        if (c == '+') {
            g_string_append_c(out, ' ');
        } else if (c == '%' && i + 2 < len &&
                   g_ascii_isxdigit(s[i + 1]) && g_ascii_isxdigit(s[i + 2])) {
            int hi = g_ascii_xdigit_value(s[i + 1]);
            int lo = g_ascii_xdigit_value(s[i + 2]);
            g_string_append_c(out, (char)((hi << 4) | lo));
            i += 2;
        } else {
            g_string_append_c(out, c);
        }
    }
    gchar *decoded_result = g_strdup(out->str);
    g_string_free(out, TRUE);
    return decoded_result;
}

/* Apply an application/x-www-form-urlencoded body of name=value pairs to the
 * parameter store. Returns the number of parameters successfully set. */
static int http_apply_settings(AXParameter *handle, const char *body, size_t len) {
    int applied = 0;
    size_t start = 0;
    for (size_t i = 0; i <= len; i++) {
        if (i == len || body[i] == '&') {
            size_t seg_len = i - start;
            if (seg_len > 0) {
                const char *seg = body + start;
                const char *eq = memchr(seg, '=', seg_len);
                if (eq) {
                    size_t nlen = (size_t)(eq - seg);
                    gchar *name = g_strndup(seg, nlen);
                    gchar *value = http_url_decode(eq + 1, seg_len - nlen - 1);
                    gchar *clean = param_lines_clean(value);
                    if (clean) {
                        g_free(value);
                        value = clean;
                    }
                    if (http_is_known_param(name)) {
                        GError *err = NULL;
                        if (ax_parameter_set(handle, name, value, TRUE, &err)) {
                            applied++;
                        } else {
                            syslog(LOG_WARNING, "http set %s failed: %s",
                                   name, err ? err->message : "unknown");
                            if (err) g_error_free(err);
                        }
                    }
                    g_free(name);
                    g_free(value);
                }
            }
            start = i + 1;
        }
    }
    return applied;
}

static size_t http_parse_content_length(const char *hdr, size_t hlen) {
    const char *key = "content-length:";
    size_t klen = strlen(key);
    for (size_t i = 0; i + klen <= hlen; i++) {
        if (g_ascii_strncasecmp(hdr + i, key, klen) == 0) {
            i += klen;
            while (i < hlen && (hdr[i] == ' ' || hdr[i] == '\t')) i++;
            return (size_t)strtoul(hdr + i, NULL, 10);
        }
    }
    return 0;
}

/* Required on every POST. HTML forms cannot set custom headers, and a
 * cross-origin fetch that does needs a CORS preflight, which the camera's web
 * server rejects, so other sites cannot change settings with an admin's
 * session. */
#define ACTION_HEADER "X-ZeroTier-Action"

static gboolean has_action_header(const char *headers, gsize length) {
    gchar *lower = g_ascii_strdown(headers, (gssize)length);
    gchar *wanted = g_ascii_strdown("\r\n" ACTION_HEADER ":", -1);
    gboolean found = strstr(lower, wanted) != NULL;
    g_free(wanted);
    g_free(lower);
    return found;
}

static void http_send(GOutputStream *out, const char *status,
                      const char *ctype, const char *body) {
    gchar *resp = g_strdup_printf(
        "HTTP/1.1 %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n"
        "\r\n"
        "%s",
        status, ctype, strlen(body), body);
    g_output_stream_write_all(out, resp, strlen(resp), NULL, NULL, NULL);
    g_free(resp);
}

static gboolean http_on_incoming(GSocketService    *service G_GNUC_UNUSED,
                                 GSocketConnection *connection,
                                 GObject           *source  G_GNUC_UNUSED,
                                 gpointer           user_data) {
    AXParameter   *handle = (AXParameter *)user_data;
    GInputStream  *in  = g_io_stream_get_input_stream(G_IO_STREAM(connection));
    GOutputStream *out = g_io_stream_get_output_stream(G_IO_STREAM(connection));

    GString *req = g_string_new(NULL);
    char buf[2048];
    int have_headers = 0;
    size_t header_end = 0;
    size_t content_length = 0;

    while (1) {
        gssize n = g_input_stream_read(in, buf, sizeof(buf), NULL, NULL);
        if (n <= 0) break;
        g_string_append_len(req, buf, n);
        if (!have_headers) {
            char *p = g_strstr_len(req->str, req->len, "\r\n\r\n");
            if (p) {
                have_headers = 1;
                header_end = (size_t)(p - req->str) + 4;
                content_length = http_parse_content_length(req->str, header_end);
            }
        }
        if (have_headers && req->len - header_end >= content_length) break;
        if (req->len > 262144) break; /* safety cap */
    }

    int is_get = 0, is_post = 0, is_settings = 0;
    if (have_headers) {
        if (g_str_has_prefix(req->str, "GET "))  is_get = 1;
        if (g_str_has_prefix(req->str, "POST ")) is_post = 1;
        const char *sp1 = strchr(req->str, ' ');
        if (sp1) {
            const char *path = sp1 + 1;
            const char *sp2 = strchr(path, ' ');
            size_t plen = sp2 ? (size_t)(sp2 - path) : strlen(path);
            const char *q = memchr(path, '?', plen);
            size_t match_len = q ? (size_t)(q - path) : plen;
            if (match_len >= 8 &&
                g_ascii_strncasecmp(path + match_len - 8, "settings", 8) == 0)
                is_settings = 1;
        }
    }

    if (is_post && !has_action_header(req->str, (gsize)header_end)) {
        syslog(LOG_WARNING, "rejected POST without %s header", ACTION_HEADER);
        http_send(out, "403 Forbidden", "application/json",
                  "{\"error\":\"missing " ACTION_HEADER " header\"}");
    } else if (is_settings && is_get) {
        gchar *json = http_build_settings_json(handle);
        http_send(out, "200 OK", "application/json", json);
        g_free(json);
    } else if (is_settings && is_post) {
        const char *body = req->str + header_end;
        size_t body_len = req->len - header_end;
        if (body_len > content_length) body_len = content_length;
        int applied = http_apply_settings(handle, body, body_len);
        syslog(LOG_INFO, "settings http: applied %d parameter(s)", applied);
        /* Coalesce rapid saves; the reload type is derived from the values. */
        if (reload_timer_id) g_source_remove(reload_timer_id);
        reload_timer_id = g_timeout_add(300, debounced_restart, NULL);
        http_send(out, "200 OK", "text/plain", "OK");
    } else {
        http_send(out, "404 Not Found", "text/plain", "Not found");
    }

    g_string_free(req, TRUE);
    g_io_stream_close(G_IO_STREAM(connection), NULL, NULL);
    return TRUE;
}

static void http_server_start(AXParameter *handle) {
    GError *err = NULL;
    GSocketService *service = g_socket_service_new();
    GInetAddress   *addr    = g_inet_address_new_from_string("127.0.0.1");
    GSocketAddress *saddr   = g_inet_socket_address_new(addr, HTTP_PORT);

    if (!g_socket_listener_add_address(G_SOCKET_LISTENER(service), saddr,
                                       G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_TCP,
                                       NULL, NULL, &err)) {
        syslog(LOG_WARNING, "settings http: bind 127.0.0.1:%d failed: %s",
               HTTP_PORT, err ? err->message : "unknown");
        if (err) g_error_free(err);
        g_object_unref(service);
    } else {
        g_signal_connect(service, "incoming", G_CALLBACK(http_on_incoming), handle);
        g_socket_service_start(service);
        syslog(LOG_INFO, "settings http server listening on 127.0.0.1:%d", HTTP_PORT);
    }
    g_object_unref(addr);
    g_object_unref(saddr);
}

/* ── signal handler ──────────────────────────────────────────────── */

static gboolean signal_handler(gpointer loop) {
    syslog(LOG_INFO, "stopping");
    stop_proxy();
    g_main_loop_quit((GMainLoop *)loop);
    return G_SOURCE_REMOVE;
}

/* ── main ────────────────────────────────────────────────────────── */

int main(void) {
    GError *error = NULL;

    openlog(APP_NAME, LOG_PID, LOG_USER);
    syslog(LOG_INFO, "starting");

    /* First, before a library installs GLib's signal handler: a stop that arrives
     * while the app starts (AXIS OS restarts it right after an install) waits for
     * the main loop. Added later, it was lost, and AXIS OS killed the app after 90 s. */
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    g_unix_signal_add(SIGTERM, signal_handler, loop);
    g_unix_signal_add(SIGINT,  signal_handler, loop);

    AXParameter *handle = ax_parameter_new(APP_NAME, &error);
    if (!handle) {
        syslog(LOG_ERR, "ax_parameter_new: %s",
               error ? error->message : "unknown");
        if (error) g_error_free(error);
        return 1;
    }
    param_lines_watch(handle);
    g_ax_handle = handle;
    g_last_params = read_parameter_snapshot(handle);

    update_planet_file(handle);
    update_config_file(handle);
    start_proxy();

    const char *params[] = { "NetworkID", "PlanetFile", "HTTPProxyPort", "SOCKS5ProxyPort", "ForwardPorts", "ManagedGateway" };
    for (size_t i = 0; i < sizeof(params) / sizeof(params[0]); i++) {
        if (!param_lines_register(handle, params[i],
                                            parameter_changed, handle, &error)) {
            syslog(LOG_WARNING, "register callback %s: %s",
                   params[i], error ? error->message : "unknown");
            if (error) { g_error_free(error); error = NULL; }
        }
    }

    http_server_start(handle);

    g_timeout_add_seconds(60, watchdog_cb, NULL);

    syslog(LOG_INFO, "running — waiting for parameter changes");
    g_main_loop_run(loop);

    g_main_loop_unref(loop);
    ax_parameter_free(handle);
    return 0;
}
