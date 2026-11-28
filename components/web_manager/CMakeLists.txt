idf_component_register(SRCS "web_manager.c" INCLUDE_DIRS "include" EMBED_FILES "index.html" "wifi-handoff.html"
    PRIV_REQUIRES esp_hw_support device_backup access_history skac_console ota_manager app_update esp_timer access_manager mqtt_manager esp_http_server wifi_manager auth_manager touch_manager mbedtls espressif__cjson)
