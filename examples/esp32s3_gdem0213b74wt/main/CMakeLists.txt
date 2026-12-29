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
    SRCS "app_main.c"
    INCLUDE_DIRS "." ${video_incs} ${image_incs}
)
