// The core's tables of error names cost 24 KB of the app slot and only ever reach the
// serial log. platformio.ini redirects both lookups here; logs show numbers instead.
#include <esp_err.h>
#include <stddef.h>
#include <stdio.h>

extern "C" const char* __wrap_esp_err_to_name(esp_err_t) { return "ESP_ERR"; }
extern "C" void __wrap_mbedtls_strerror(int code, char* out, size_t size) {
  if (size) snprintf(out, size, "TLS error %d", code);
}
