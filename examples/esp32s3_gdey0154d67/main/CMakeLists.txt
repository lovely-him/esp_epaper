# 帧参数头由 tools/video2epd 生成；缺失时源码靠 __has_include 跳过对应视频段，
# 这里也不能把不存在的目录塞进 INCLUDE_DIRS（CMake 会直接报错）
set(video_incs "")
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../video/video_bw_info.h" OR
   EXISTS "${CMAKE_CURRENT_LIST_DIR}/../video/video_gray_info.h")
    list(APPEND video_incs "../video")
endif()
set(image_incs "")
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../image")
    list(APPEND image_incs "../image")
endif()

idf_component_register(
    SRCS
        "app_main.c"
        "test_common.c"
        "test_full.c"
        "test_partial.c"
        "test_gray.c"
        "test_calib.c"
    INCLUDE_DIRS "." ${video_incs} ${image_incs}
)
