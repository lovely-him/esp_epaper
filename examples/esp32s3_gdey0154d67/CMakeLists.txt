cmake_minimum_required(VERSION 3.16)

# 固定目标芯片：删掉 sdkconfig 后 idf.py 会回落到默认的 esp32，
# 把 target 写在工程里比依赖 set-target 更可靠。
set(IDF_TARGET "esp32s3")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32s3_gdey0154d67)

# 统一 2bpp 画布动画：存在时随 flash 写进对应分区，不存在则只烧固件
foreach(_part video_bw video_gray)
    string(TOUPPER "${_part}" _upper)
    set(_var "EPD_${_upper}_BIN")
    set(${_var} "${CMAKE_CURRENT_LIST_DIR}/video/${_part}.bin" CACHE FILEPATH
        "${_part} 2bpp 画布帧数据（tools/video2epd 生成）")
    if(EXISTS "${${_var}}")
        esptool_py_flash_to_partition(flash "${_part}" "${${_var}}")
    endif()
endforeach()
