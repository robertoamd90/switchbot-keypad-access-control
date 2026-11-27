idf_component_register(SRCS "skac_store.c" "skac_store_nvs.c" INCLUDE_DIRS "include"
                       REQUIRES skac_config PRIV_REQUIRES nvs_flash)
