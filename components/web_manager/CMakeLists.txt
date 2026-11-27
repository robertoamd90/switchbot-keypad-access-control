idf_component_register(SRCS "web_manager.c" INCLUDE_DIRS "include" EMBED_FILES "index.html"
    PRIV_REQUIRES esp_http_server wifi_manager auth_manager mbedtls espressif__cjson)
