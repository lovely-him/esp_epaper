# 帧参数头由 tools/video2epd 生成；缺失时源码靠 __has_include 跳过视频段，
# 这里也不能把不存在的目录塞进 INCLUDE_DIRS（CMake 会直接报错）
set(video_incs "")
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../video/video_info.h")
    list(APPEND video_incs "../video")
endif()

idf_component_register(
    SRCS "app_main.c"
    INCLUDE_DIRS "." ${video_incs}
)
