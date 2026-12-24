#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "cJSON.h"
#include "esp_http_server.h"

typedef esp_err_t (*eos_web_handler_t)(httpd_req_t *req);

/** Sends @a json and deletes it. */
esp_err_t eos_web_send_json(httpd_req_t *req, cJSON *json);
/** Sends {"error": message}. */
esp_err_t eos_web_send_error(httpd_req_t *req, const char *status, const char *message);
/**
 * Reads a small JSON body.
 * @return NULL when the request was refused: the handler must then return @a err
 */
cJSON *eos_web_read_json(httpd_req_t *req, esp_err_t *err);

/* eos_web_files.c */
esp_err_t eos_web_get_files(httpd_req_t *req);
esp_err_t eos_web_get_file(httpd_req_t *req);
esp_err_t eos_web_put_file(httpd_req_t *req);
esp_err_t eos_web_post_mkdir(httpd_req_t *req);
esp_err_t eos_web_post_rename(httpd_req_t *req);
esp_err_t eos_web_post_delete(httpd_req_t *req);

/* eos_web_apps.c */
esp_err_t eos_web_apps_init(void);
esp_err_t eos_web_get_apps(httpd_req_t *req);
esp_err_t eos_web_get_run(httpd_req_t *req);
esp_err_t eos_web_post_run(httpd_req_t *req);

/* eos_web_system.c */
esp_err_t eos_web_get_gpio(httpd_req_t *req);
esp_err_t eos_web_post_gpio(httpd_req_t *req);
esp_err_t eos_web_get_settings(httpd_req_t *req);
esp_err_t eos_web_post_settings(httpd_req_t *req);
