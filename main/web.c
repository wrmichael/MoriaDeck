// The board's web server (port 80, on the hotspot and the home network): the web page for browser players
// (web/index.html, built in) and everything under /api, /assets and /log.txt (game/webapi.c).
// Also the download of the asset pack from GitHub Pages to the card.
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "esp_log.h"
#include "esp_http_server.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "plat.h"
#include "webapi.h"
#include "app.h"

static const char *TAG = "web";
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[] asm("_binary_index_html_end");

#define OUT_MAX (192 * 1024)
#define BODY_MAX (512 * 1024)
static char *s_out, *s_body;

static esp_err_t send_file(httpd_req_t *req, const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) { httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "not on the card"); return ESP_OK; }
    static char chunk[8192];
    int n;
    while ((n = read(fd, chunk, sizeof chunk)) > 0)
        if (httpd_resp_send_chunk(req, chunk, n) != ESP_OK) { close(fd); return ESP_FAIL; }
    close(fd);
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t on_index(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, (const char *)index_html_start, index_html_end - index_html_start);
}

static esp_err_t on_any(httpd_req_t *req)
{
    char path[128], query[512] = "";
    const char *uri = req->uri;
    const char *q = strchr(uri, '?');
    int pl = q ? (int)(q - uri) : (int)strlen(uri);
    if (pl >= (int)sizeof path) pl = sizeof path - 1;
    memcpy(path, uri, pl);
    path[pl] = 0;
    if (q) snprintf(query, sizeof query, "%s", q + 1);
    int blen = 0;
    if (req->method == HTTP_POST) {
        if (req->content_len > BODY_MAX) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "too big"); return ESP_OK; }
        while (blen < (int)req->content_len) {
            int k = httpd_req_recv(req, s_body + blen, req->content_len - blen);
            if (k == HTTPD_SOCK_ERR_TIMEOUT) continue;
            if (k <= 0) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "upload cut short"); return ESP_OK; }
            blen += k;
        }
        s_body[blen] = 0;
    }
    WebResp r;
    app_lock();
    webapi_handle(req->method == HTTP_POST ? "POST" : "GET", path, query, blen ? s_body : NULL, blen, s_out, OUT_MAX, &r);
    if (r.reload) ui_reloaded();
    app_unlock();
    char status[16];
    snprintf(status, sizeof status, "%d", r.status);
    httpd_resp_set_status(req, r.status == 200 ? HTTPD_200 : status);
    httpd_resp_set_type(req, r.ctype);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (r.disposition[0]) httpd_resp_set_hdr(req, "Content-Disposition", r.disposition);
    if (r.file) return send_file(req, r.file);
    return httpd_resp_send(req, r.body, r.len);
}

void web_start(void)
{
    s_out = heap_caps_malloc(OUT_MAX, MALLOC_CAP_SPIRAM);
    s_body = heap_caps_malloc(BODY_MAX + 1, MALLOC_CAP_SPIRAM);
    if (!s_out || !s_body) { ESP_LOGE(TAG, "no memory for the web server"); return; }
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 10240;
    cfg.max_uri_handlers = 8;
    cfg.max_open_sockets = 10;
    cfg.lru_purge_enable = true;
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.core_id = 0;
    httpd_handle_t h;
    if (httpd_start(&h, &cfg) != ESP_OK) { ESP_LOGE(TAG, "web server did not start"); return; }
    httpd_uri_t idx = {.uri = "/", .method = HTTP_GET, .handler = on_index};
    httpd_uri_t g = {.uri = "/*", .method = HTTP_GET, .handler = on_any};
    httpd_uri_t p = {.uri = "/*", .method = HTTP_POST, .handler = on_any};
    httpd_register_uri_handler(h, &idx);
    httpd_register_uri_handler(h, &g);
    httpd_register_uri_handler(h, &p);
    ESP_LOGI(TAG, "web page started");
}

// ---- asset pack download ------------------------------------------------------------------------------------
#define BASE_URL "https://wrmichael.github.io/MoriaDeck/assets/"
static volatile int s_dl = 0, s_pct;
static char s_dl_why[80];

static uint32_t crc32_update(uint32_t crc, const uint8_t *p, int n)
{
    crc = ~crc;
    while (n--) { crc ^= *p++; for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1)); }
    return ~crc;
}

// The download is written the way MultiDeck stores uploads on this board: the card (SDMMC slot 0) and the
// Wi-Fi chip (slot 1) share one controller, and data written while Wi-Fi is busy has been seen to land damaged.
// So the file goes to the card in 32 kB pieces; each piece is read back and compared before the next, and
// written again (up to 3 times) when the card gives back something else. The CRC-32 of what arrived over the
// network and of what is on the card are both checked against version.txt, and both go to the log.
#define PIECE (32 * 1024)
static uint8_t *s_piece, *s_back;
static int s_rewrites;

static bool put_piece(int fd, long off, int n)
{
    for (int attempt = 1; attempt <= 3; attempt++) {
        bool w = lseek(fd, off, SEEK_SET) == off && plat_write(fd, s_piece, n) == n && fsync(fd) == 0;
        bool r = w && lseek(fd, off, SEEK_SET) == off && read(fd, s_back, n) == n;
        if (r && memcmp(s_piece, s_back, n) == 0) return true;
        int i = 0;
        if (r) while (i < n && s_piece[i] == s_back[i]) i++;
        ESP_LOGW(TAG, "asset pack: piece at %ld %s (attempt %d), first difference at +0x%x", off,
                 !w ? "could not be written" : !r ? "could not be read back" : "read back from the card differs", attempt, i);
        s_rewrites++;
    }
    return false;
}

// GET url; into mem (small files) or, with fd >= 0, onto the card in checked pieces. Returns bytes, -1 on failure.
static long http_get(const char *url, int fd, char *mem, int memmax, long expect, uint32_t *net_crc)
{
    esp_http_client_config_t c = {.url = url, .crt_bundle_attach = esp_crt_bundle_attach, .timeout_ms = 15000, .buffer_size = 4096};
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return -1;
    if (esp_http_client_open(h, 0) != ESP_OK) { esp_http_client_cleanup(h); snprintf(s_dl_why, sizeof s_dl_why, "Could not reach GitHub."); return -1; }
    esp_http_client_fetch_headers(h);
    int status = esp_http_client_get_status_code(h);
    if (status != 200) { esp_http_client_close(h); esp_http_client_cleanup(h); snprintf(s_dl_why, sizeof s_dl_why, "GitHub answered %d.", status); return -1; }
    long got = 0, fill = 0;
    uint32_t crc = 0;
    for (;;) {
        int room = fd >= 0 ? PIECE - (int)fill : 4096;
        char tmp[4096];
        char *dst = fd >= 0 ? (char *)s_piece + fill : tmp;
        int n = esp_http_client_read(h, dst, room);
        if (n < 0) { got = -1; snprintf(s_dl_why, sizeof s_dl_why, "The download was cut off."); break; }
        if (n == 0) break;
        crc = crc32_update(crc, (const uint8_t *)dst, n);
        if (fd < 0 && mem && got + n < memmax) { memcpy(mem + got, dst, n); mem[got + n] = 0; }
        got += n;
        if (fd >= 0) {
            fill += n;
            if (fill == PIECE) {
                if (!put_piece(fd, got - fill, (int)fill)) { got = -1; snprintf(s_dl_why, sizeof s_dl_why, "The card did not keep the file, three times."); break; }
                fill = 0;
            }
        }
        if (expect > 0) s_pct = (int)(got * 100 / expect);
    }
    if (got >= 0 && fd >= 0 && fill > 0 && !put_piece(fd, got - fill, (int)fill)) { got = -1; snprintf(s_dl_why, sizeof s_dl_why, "The card did not keep the file, three times."); }
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    if (net_crc) *net_crc = crc;
    return got;
}

static uint32_t card_crc(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    uint32_t c = 0;
    int n;
    while ((n = read(fd, s_back, PIECE)) > 0) c = crc32_update(c, s_back, n);
    close(fd);
    return c;
}

static void dl_task(void *arg)
{
    char ver[128] = "";
    s_pct = 0;
    s_rewrites = 0;
    if (!s_piece) s_piece = heap_caps_malloc(PIECE, MALLOC_CAP_SPIRAM);
    if (!s_back) s_back = heap_caps_malloc(PIECE, MALLOC_CAP_SPIRAM);
    if (!s_piece || !s_back) { snprintf(s_dl_why, sizeof s_dl_why, "Out of memory."); s_dl = 3; vTaskDelete(NULL); }
    if (http_get(BASE_URL "version.txt", -1, ver, sizeof ver, 0, NULL) <= 0) { ESP_LOGE(TAG, "asset version: %s", s_dl_why); s_dl = 3; vTaskDelete(NULL); }
    char v[32] = "";
    long size = 0;
    unsigned long crc = 0;
    sscanf(ver, "%31s %ld %lx", v, &size, &crc);
    char part[96];
    snprintf(part, sizeof part, "%s.part", plat_path("moria.pak"));
    for (int tries = 1; tries <= 2; tries++) {
        ESP_LOGI(TAG, "downloading asset pack %s (%ld bytes, CRC %08lx), try %d", v, size, crc, tries);
        s_pct = 0;
        int fd = open(part, O_RDWR | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) { snprintf(s_dl_why, sizeof s_dl_why, "Could not write to the card."); break; }
        uint32_t net = 0;
        long got = http_get(BASE_URL "moria.pak", fd, NULL, 0, size, &net);
        close(fd);
        if (got != size) {
            if (got >= 0) snprintf(s_dl_why, sizeof s_dl_why, "Got %ld of %ld bytes.", got, size);
            ESP_LOGE(TAG, "asset pack download: %s", s_dl_why);
            continue;
        }
        if (crc && net != crc) {
            snprintf(s_dl_why, sizeof s_dl_why, "The download arrived damaged (CRC).");
            ESP_LOGE(TAG, "asset pack: CRC of what arrived %08lx, expected %08lx", (unsigned long)net, crc);
            continue;
        }
        // the whole file as the card gives it back; a read can go wrong too, so read again before giving up
        uint32_t onc = 0;
        for (int r = 0; r < 3; r++) { onc = card_crc(part); if (!crc || onc == crc) break; ESP_LOGW(TAG, "asset pack: CRC read from the card %08lx (read %d)", (unsigned long)onc, r + 1); }
        if (crc && onc != crc) {
            snprintf(s_dl_why, sizeof s_dl_why, "The file on the card is damaged (CRC).");
            ESP_LOGE(TAG, "asset pack: arrived right (%08lx) but the card gives back %08lx; pieces written again: %d", (unsigned long)net, (unsigned long)onc, s_rewrites);
            continue;
        }
        unlink(plat_path("moria.pak"));
        rename(part, plat_path("moria.pak"));
        // the expected CRC, so loading can check the pack too (gfx.c)
        int cf = open(plat_path("moria.crc"), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (cf >= 0) { char b[16]; int k = snprintf(b, sizeof b, "%08lx\n", crc); plat_write(cf, b, k); fsync(cf); close(cf); }
        ESP_LOGI(TAG, "asset pack %s saved to the card (pieces written again: %d)", v, s_rewrites);
        s_pct = 100;
        s_dl = 2;
        vTaskDelete(NULL);
    }
    unlink(part);
    s_dl = 3;
    vTaskDelete(NULL);
}

void plat_download_start(void)
{
    if (s_dl == 1) return;
    s_dl = 1;
    s_dl_why[0] = 0;
    xTaskCreatePinnedToCore(dl_task, "download", 8192, NULL, 5, NULL, 0);
}

int plat_download_state(int *pct, char *why, int n)
{
    *pct = s_pct;
    snprintf(why, n, "%s", s_dl_why);
    return s_dl;
}
