#include "web_server.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#include "esp_http_server.h"
#include "esp_log.h"

#include "schedule.h"

static const char *TAG = "WEB";

/* ================= HTML PAGE (nhúng) ================= */
static const char index_html[] =
"<!doctype html>"
"<html lang='vi'>"
"<head>"
"<meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>Hẹn Giờ Uống Thuốc</title>"
"<style>"
"body{font-family:Arial;margin:20px}"
".card{border:1px solid #ccc;padding:15px;border-radius:10px}"
"label{display:block;margin-top:10px}"
"input{font-size:16px;padding:5px}"
"button{margin-top:15px;font-size:16px;padding:8px}"
"</style>"
"</head>"
"<body>"
"<h2>Hẹn Giờ Uống Thuốc</h2>"
"<div class='card'>"
"<label>Ngăn A <input id='a' type='time'></label>"
"<label>Ngăn B <input id='b' type='time'></label>"
"<label>Ngăn C <input id='c' type='time'></label>"
"<button onclick='save()'>Lưu</button>"
"<p id='st'></p>"
"</div>"
"<script>"
"async function load(){"
"let r=await fetch('/api/schedule');"
"let j=await r.json();"
"a.value=j.a.hour.toString().padStart(2,'0')+':'+j.a.minute.toString().padStart(2,'0');"
"b.value=j.b.hour.toString().padStart(2,'0')+':'+j.b.minute.toString().padStart(2,'0');"
"c.value=j.c.hour.toString().padStart(2,'0')+':'+j.c.minute.toString().padStart(2,'0');"
"}"
"async function save(){"
"let data={"
"a:{hour:+a.value.split(':')[0],minute:+a.value.split(':')[1]},"
"b:{hour:+b.value.split(':')[0],minute:+b.value.split(':')[1]},"
"c:{hour:+c.value.split(':')[0],minute:+c.value.split(':')[1]}"
"};"
"await fetch('/api/schedule',{"
"method:'POST',"
"headers:{'Content-Type':'application/json'},"
"body:JSON.stringify(data)"
"});"
"st.innerText='Đã lưu';"
"}"
"load();"
"</script>"
"</body>"
"</html>";


/*
 * Mẹo: để đơn giản, bạn tạo file include “index.html.inc”
 * chứa đúng 1 chuỗi C (string literal) hoặc bạn có thể
 * bỏ đoạn include này và dùng bản HTML tối giản như cũ.
 *
 * Nếu bạn không muốn tạo file .inc:
 * -> mình có bản web_server.c nhúng string sẵn, bạn nói mình gửi.
 */

/* ============ helpers ============ */
static void set_cors(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
}

/* GET / */
static esp_err_t index_handler(httpd_req_t *req)
{
    set_cors(req);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, index_html, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

/* GET /api/schedule */
static esp_err_t get_schedule_handler(httpd_req_t *req)
{
    set_cors(req);

    schedule_time_t a, b, c;
    schedule_get_all(&a, &b, &c);

    char resp[160];
    snprintf(resp, sizeof(resp),
        "{\"a\":{\"hour\":%d,\"minute\":%d},"
        "\"b\":{\"hour\":%d,\"minute\":%d},"
        "\"c\":{\"hour\":%d,\"minute\":%d}}",
        a.hour, a.minute,
        b.hour, b.minute,
        c.hour, c.minute
    );

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

/* POST /api/schedule */
static esp_err_t post_schedule_handler(httpd_req_t *req)
{
    set_cors(req);

    /* đọc body đầy đủ (simple) */
    int total = req->content_len;
    if (total <= 0 || total > 256) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad body size");
        return ESP_FAIL;
    }

    char buf[257];
    int received = 0;

    while (received < total) {
        int r = httpd_req_recv(req, buf + received, total - received);
        if (r <= 0) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Recv failed");
            return ESP_FAIL;
        }
        received += r;
    }
    buf[received] = 0;

    int ah, am, bh, bm, ch, cm;
    int n = sscanf(buf,
        "{\"a\":{\"hour\":%d,\"minute\":%d},"
        "\"b\":{\"hour\":%d,\"minute\":%d},"
        "\"c\":{\"hour\":%d,\"minute\":%d}}",
        &ah, &am, &bh, &bm, &ch, &cm
    );

    if (n != 6) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad JSON format");
        return ESP_FAIL;
    }

    /* validate */
    if (ah < 0 || ah > 23 || bh < 0 || bh > 23 || ch < 0 || ch > 23 ||
        am < 0 || am > 59 || bm < 0 || bm > 59 || cm < 0 || cm > 59) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid time");
        return ESP_FAIL;
    }

    schedule_set_time(SERVO_A, ah, am);
    schedule_set_time(SERVO_B, bh, bm);
    schedule_set_time(SERVO_C, ch, cm);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true,\"message\":\"Saved\"}");
    return ESP_OK;
}

/* OPTIONS /api/schedule */
static esp_err_t options_schedule_handler(httpd_req_t *req)
{
    set_cors(req);
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

void web_server_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;

    httpd_handle_t server = NULL;

    if (httpd_start(&server, &cfg) == ESP_OK) {

        httpd_uri_t uri_index = {
            .uri = "/",
            .method = HTTP_GET,
            .handler = index_handler
        };
        httpd_register_uri_handler(server, &uri_index);

        httpd_uri_t uri_get = {
            .uri = "/api/schedule",
            .method = HTTP_GET,
            .handler = get_schedule_handler
        };
        httpd_register_uri_handler(server, &uri_get);

        httpd_uri_t uri_post = {
            .uri = "/api/schedule",
            .method = HTTP_POST,
            .handler = post_schedule_handler
        };
        httpd_register_uri_handler(server, &uri_post);

        httpd_uri_t uri_options = {
            .uri = "/api/schedule",
            .method = HTTP_OPTIONS,
            .handler = options_schedule_handler
        };
        httpd_register_uri_handler(server, &uri_options);

        ESP_LOGI(TAG, "Web server started");
    }
}
