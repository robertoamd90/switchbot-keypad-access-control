idf_component_register(SRCS "peripheral_manager.c"
                       INCLUDE_DIRS "include"
                       REQUIRES skac_config
                       PRIV_REQUIRES esp_driver_gpio)
