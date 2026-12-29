# esp_epaper 组件构建脚本
#
# 显式列出 SRCS，不用 glob：
# 新增源文件必须手动加进来，避免「文件写好了但没被编译」这种静默失败。

idf_component_register(
    SRCS
        "src/epaper.c"
        "src/epaper_mode.c"
        "src/epaper_probe.c"
        "src/epaper_spi.c"
        "src/epaper_registry.c"
        "src/controllers/ssd16xx.c"
        "src/panels/gdey0154d67.c"
        "src/panels/gdem0213b74wt.c"
    INCLUDE_DIRS
        "include"
    PRIV_INCLUDE_DIRS
        "src"
        "src/controllers"
        "src/panels"
    REQUIRES
        esp_driver_gpio
        esp_driver_spi
        esp_timer
)
