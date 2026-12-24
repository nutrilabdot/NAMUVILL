cmake_minimum_required(VERSION 3.18)
project(Namuville LANGUAGES CXX RC)

set(APP_VERSION "0.2.1" CACHE STRING "x.y.z")
set(UPDATE_BASE_URL "" CACHE STRING "latest.txt 와 Namuville.exe 가 있는 https 주소")
option(UPDATE_ALLOW_HTTP "로컬 테스트용 http 허용 (배포 금지)" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_executable(Namuville WIN32 src/main.cpp src/scene.cpp src/updater.cpp res/app.rc)
target_compile_definitions(Namuville PRIVATE
  UNICODE _UNICODE NOMINMAX _CRT_SECURE_NO_WARNINGS _WIN32_WINNT=0x0A00
  APP_VERSION="${APP_VERSION}" UPDATE_BASE_URL="${UPDATE_BASE_URL}")
if(UPDATE_ALLOW_HTTP)
  target_compile_definitions(Namuville PRIVATE UPDATE_ALLOW_HTTP)
endif()
target_link_libraries(Namuville PRIVATE winhttp bcrypt shell32 gdi32 user32 advapi32)

if(MSVC)
  set_property(TARGET Namuville PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_compile_options(Namuville PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8 /W3 /guard:cf>)
  target_link_options(Namuville PRIVATE /MANIFEST:NO /guard:cf /CETCOMPAT /RELEASE)  # /RELEASE: exe 체크섬 기록
else()
  target_compile_options(Namuville PRIVATE -Wall -Wextra)
  target_link_options(Namuville PRIVATE -static -municode -s)
endif()

# exe 파일 정보에 넣을 버전. 리소스 컴파일러마다 따옴표 처리가 달라 파일로 만들어 넘긴다.
string(REPLACE "." "," APP_VERSION_RC "${APP_VERSION}.0")
file(CONFIGURE OUTPUT version_rc.h CONTENT "#define VER_NUM @APP_VERSION_RC@\n#define VER_STR \"@APP_VERSION@\"\n" @ONLY)
target_include_directories(Namuville PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
