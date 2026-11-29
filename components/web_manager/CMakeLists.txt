idf_component_register(SRCS "web_manager.c" "web_setup_gate.c" INCLUDE_DIRS "include" EMBED_FILES "wifi-handoff.html"
    PRIV_REQUIRES esp_hw_support device_backup access_history skac_console ota_manager app_update esp_timer access_manager mqtt_manager esp_http_server wifi_manager auth_manager touch_manager mbedtls espressif__cjson)

# The main page is compressed at build time and served as stored gzip bytes.
set(index_gz "${CMAKE_CURRENT_BINARY_DIR}/index.html.gz")
add_custom_command(OUTPUT "${index_gz}"
    COMMAND "${PYTHON}" "${CMAKE_CURRENT_LIST_DIR}/gzip_file.py" "${CMAKE_CURRENT_LIST_DIR}/index.html" "${index_gz}"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/index.html" "${CMAKE_CURRENT_LIST_DIR}/gzip_file.py"
    VERBATIM)
add_custom_target(web_manager_index_gz DEPENDS "${index_gz}")
add_dependencies(${COMPONENT_LIB} web_manager_index_gz)
target_add_binary_data(${COMPONENT_LIB} "${index_gz}" BINARY)
