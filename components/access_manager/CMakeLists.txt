idf_component_register(SRCS "access_expand.c" "access_http_send.c" "access_view.c" "access_json.c" "access_manager.c" "access_settings.c" "access_persist.c" "access_snapshot.c" INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "../skac_access/private_include"
    REQUIRES skac_access espressif__cjson
    PRIV_REQUIRES esp_http_client http_parser mbedtls peripheral_manager esp_event access_history app_update skac_console skac_executor skac_hardware esp_driver_gpio esp_timer nvs_flash mqtt_manager wifi_manager esp_hw_support)

# These helpers run on bounded native service stacks. A profile-sized local
# must fail compilation rather than corrupt the HTTP stack during ordinary edits.
set_source_files_properties(access_settings.c access_persist.c access_snapshot.c
    PROPERTIES COMPILE_OPTIONS "-Werror=frame-larger-than=2048")
