cmake_minimum_required(VERSION 3.22)

# 七层结构落在 components/ 下（IDF 自动发现 <project>/components/*）
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(round_display_switch_ha)