idf_component_register(SRCS "skac_hardware.c" "skac_hardware_native.c"
                       INCLUDE_DIRS "include" REQUIRES skac_config PRIV_REQUIRES soc esp_hw_support)
