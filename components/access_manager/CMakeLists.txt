idf_component_register(SRCS "access_manager.c" "access_settings.c" INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "../skac_access/private_include"
    REQUIRES skac_access espressif__cjson
    PRIV_REQUIRES skac_console skac_executor skac_hardware esp_driver_gpio esp_timer nvs_flash mqtt_manager wifi_manager esp_hw_support)
