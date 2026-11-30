idf_component_register(SRCS "touch_manager.c" "touch_cloud.c" "touch_pair.c" "touch_store.c" INCLUDE_DIRS "include"
    REQUIRES espressif__cjson PRIV_REQUIRES skac_console access_manager bt skac_touch skac_keypad_maintenance nvs_flash esp_timer esp_hw_support
    wifi_manager esp_http_client mbedtls esp_netif)
