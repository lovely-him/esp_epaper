cmake_minimum_required(VERSION 3.16)

# 固定目标芯片：删掉 sdkconfig 后 idf.py 会回落到默认的 esp32，
# 把 target 写在工程里比依赖 set-target 更可靠。
set(IDF_TARGET "esp32s3")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32s3_gdey0154d67)

# 存在时随 flash 目标一起写进 video 分区；不存在则只烧固件
set(EPD_VIDEO_BIN "${CMAKE_CURRENT_LIST_DIR}/video/video.bin" CACHE FILEPATH
    "1bpp 帧数据（tools/video2epd 生成），默认取 video/video.bin")
if(EXISTS "${EPD_VIDEO_BIN}")
    esptool_py_flash_to_partition(flash "video" "${EPD_VIDEO_BIN}")
endif()
