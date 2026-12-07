idf_component_register(SRCS "main.c" "access_http_send.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_eth esp_event esp_http_client http_parser esp_netif lwip mbedtls esp_timer esp_system)
