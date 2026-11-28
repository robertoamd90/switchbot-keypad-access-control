idf_component_register(SRCS "device_backup.c" INCLUDE_DIRS "include"
    REQUIRES espressif__cjson access_manager wifi_manager mqtt_manager auth_manager touch_manager)
