idf_component_register(SRCS "access_history.c" "access_history_native.c" INCLUDE_DIRS "include"
    REQUIRES skac_config espressif__cjson PRIV_REQUIRES nvs_flash esp_timer esp_hw_support)
