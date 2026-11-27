idf_component_register(SRCS "skac_owner_store.c" "skac_owner_admin.c" "skac_owner_nvs.c" INCLUDE_DIRS "include" REQUIRES skac_auth PRIV_REQUIRES nvs_flash esp_partition bootloader_support)
