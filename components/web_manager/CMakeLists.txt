idf_component_register(SRCS "web_manager.c" INCLUDE_DIRS "include" EMBED_FILES "index.html" "wifi-handoff.html"
    PRIV_REQUIRES esp_http_server wifi_manager auth_manager touch_manager mbedtls espressif__cjson)
