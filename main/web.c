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

static int http_get(const char *url, int fd, char *mem, int memmax, long expect)
{
    esp_http_client_config_t c = {.url = url, .crt_bundle_attach = esp_crt_bundle_attach, .timeout_ms = 15000, .buffer_size = 4096};
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return -1;
    if (esp_http_client_open(h, 0) != ESP_OK) { esp_http_client_cleanup(h); snprintf(s_dl_why, sizeof s_dl_why, "Could not reach GitHub."); return -1; }
    esp_http_client_fetch_headers(h);
    int status = esp_http_client_get_status_code(h);
    if (status != 200) { esp_http_client_cleanup(h); snprintf(s_dl_why, sizeof s_dl_why, "GitHub answered %d.", status); return -1; }
    static char buf[8192];
    long got = 0;
    for (;;) {
        int n = esp_http_client_read(h, buf, sizeof buf);
        if (n < 0) { got = -1; snprintf(s_dl_why, sizeof s_dl_why, "The download was cut off."); break; }
        if (n == 0) break;
        if (fd >= 0 && write(fd, buf, n) != n) { got = -1; snprintf(s_dl_why, sizeof s_dl_why, "Could not write to the card."); break; }
        if (mem && got + n < memmax) { memcpy(mem + got, buf, n); mem[got + n] = 0; }
        got += n;
        if (expect > 0) s_pct = (int)(got * 100 / expect);
    }
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    return (int)got;
}

static void dl_task(void *arg)
{
    char ver[128] = "";
    s_pct = 0;
    if (http_get(BASE_URL "version.txt", -1, ver, sizeof ver, 0) <= 0) { ESP_LOGE(TAG, "asset version: %s", s_dl_why); s_dl = 3; vTaskDelete(NULL); }
    char v[32] = "";
    long size = 0;
    unsigned long crc = 0;
    sscanf(ver, "%31s %ld %lx", v, &size, &crc);
    ESP_LOGI(TAG, "downloading asset pack %s (%ld bytes)", v, size);
    char part[96];
    snprintf(part, sizeof part, "%s.part", plat_path("moria.pak"));
    int fd = open(part, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { snprintf(s_dl_why, sizeof s_dl_why, "Could not write to the card."); ESP_LOGE(TAG, "%s", s_dl_why); s_dl = 3; vTaskDelete(NULL); }
    int got = http_get(BASE_URL "moria.pak", fd, NULL, 0, size);
    fsync(fd);
    close(fd);
    if (got != size) {
        if (got >= 0) snprintf(s_dl_why, sizeof s_dl_why, "Got %d of %ld bytes.", got, size);
        ESP_LOGE(TAG, "asset pack download: %s", s_dl_why);
        unlink(part);
        s_dl = 3;
        vTaskDelete(NULL);
    }
    // check it as written on the card
    fd = open(part, O_RDONLY);
    uint32_t c = 0;
    static uint8_t b[8192];
    int n;
    while (fd >= 0 && (n = read(fd, b, sizeof b)) > 0) c = crc32_update(c, b, n);
    if (fd >= 0) close(fd);
    if (crc && c != crc) {
        snprintf(s_dl_why, sizeof s_dl_why, "The file on the card is damaged (CRC).");
        ESP_LOGE(TAG, "asset pack: CRC %08lx, expected %08lx", (unsigned long)c, crc);
        unlink(part);
        s_dl = 3;
        vTaskDelete(NULL);
    }
    unlink(plat_path("moria.pak"));
    rename(part, plat_path("moria.pak"));
    ESP_LOGI(TAG, "asset pack %s saved to the card", v);
    s_pct = 100;
    s_dl = 2;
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
