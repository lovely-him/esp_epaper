idf_component_register(
    SRCS "epd_test.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_epaper
    PRIV_REQUIRES esp_timer esp_partition
)
