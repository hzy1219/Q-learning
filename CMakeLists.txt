# 本工程只面向本机的 MinGW-w64 g++（C++11），不要求跨编译器 / 跨平台兼容。
cmake_minimum_required(VERSION 3.20)

project(robot LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Ninja 是单配置生成器：不指定构建类型就没有优化，这里固定为 Release。
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# 编译警告：与项目验收要求一致。
add_compile_options(-Wall -Wextra -Wpedantic)

# 可选严格模式：cmake 配置时 -DROBOT_WERROR=ON，或 set ROBOT_WERROR=1 后跑 build.bat。
# 默认关闭，避免换用更新的 GCC 后新警告直接中断构建。
option(ROBOT_WERROR "Treat compiler warnings as errors" OFF)
if(ROBOT_WERROR)
  add_compile_options(-Werror)
endif()

# 静态链接 MinGW 运行库（libgcc / libstdc++ / winpthread），
# 产物不依赖 MinGW 的 DLL；Windows 系统 DLL 仍动态链接。这是双击运行的必需项。
add_link_options(-static -static-libgcc -static-libstdc++)

# 三个目标共用 src 作为头文件根目录（ext/*.h 以 "ext/xxx.h" 形式引用）。
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src)

# 主程序和扩展入口共用的核心源文件，只在这里维护一份。
set(ROBOT_CORE
  src/config.cpp
  src/grid.cpp
  src/qtable.cpp
  src/trainer.cpp
  src/evaluator.cpp
  src/storage.cpp
)

add_executable(robot
  src/main.cpp
  ${ROBOT_CORE}
)

add_executable(mapgen
  src/mapgen_main.cpp
  src/mapgen.cpp
  src/grid.cpp
)

add_executable(robot_ext
  src/ext/ext_main.cpp
  src/ext/perturb.cpp
  src/ext/metrics.cpp
  src/ext/qmap.cpp
  src/ext/pathutil.cpp
  src/ext/extengine.cpp
  src/ext/gridext.cpp
  src/ext/repr.cpp
  src/ext/extarchive.cpp
  ${ROBOT_CORE}
)
