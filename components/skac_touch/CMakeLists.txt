idf_component_register(SRCS "skac_touch.c" "touch_gcm.c" INCLUDE_DIRS "include"
                       REQUIRES skac_crypto PRIV_REQUIRES mbedtls)
