# LiveShell: PS5 animated wallpaper. Builds inside the OnionHEN beta2 tree as source/liveshell
# (add_subdirectory(liveshell)), using OnionHEN's libraries. GPL-3.0.
#   liveshell_shellui.elf - runs inside SceShellUI (embedded in liveshell.elf)
#   liveshell.elf         - the payload the user loads
cmake_minimum_required (VERSION 3.20)
project(liveshell C CXX ASM)

onion_module_prologue(C_STANDARD 11 CXX_STANDARD 20)
set(D_CWD "${CMAKE_CURRENT_SOURCE_DIR}")
onion_output_dirs()

set(CMAKE_C_FLAGS "${ONION_PS5_TARGET_FLAGS} -fPIC -fPIE -march=znver2 -Wall -fstack-protector-all -ffunction-sections -fdata-sections")
set(CMAKE_CXX_FLAGS "${CMAKE_C_FLAGS}")
set(CMAKE_C_FLAGS_RELEASE "-Os -DNDEBUG")
set(CMAKE_CXX_FLAGS_RELEASE "-Os -DNDEBUG")

add_library(liveshell_qjs STATIC ${D_CWD}/quickjs.c ${D_CWD}/dtoa.c ${D_CWD}/libregexp.c ${D_CWD}/libunicode.c ${D_CWD}/cutils.c)
target_compile_definitions(liveshell_qjs PRIVATE _GNU_SOURCE CONFIG_VERSION="2026-06-04")
target_compile_options(liveshell_qjs PRIVATE -Wno-sign-compare -Wno-unused-parameter)
add_executable(liveshell_shellui ${D_CWD}/liveshell_shellui.cpp ${D_CWD}/liveshell_content.cpp)
target_compile_definitions(liveshell_shellui PRIVATE LIVESHELL_CONTENT_RUNTIME=1)
option(LIVESHELL_NATIVE_WEB_PROBE "Embed the console-local native renderer test page" OFF)
option(LIVESHELL_NATIVE_WEB_CONSTRUCTOR_DIAGNOSTIC "Inspect and dispose one owned default WebView" OFF)
option(LIVESHELL_GL_DIAGNOSTIC "Log existing UI graphics context capabilities" OFF)
option(LIVESHELL_GPU_CLEAR_PROBE "Render a small owned offscreen graphics test" OFF)
option(LIVESHELL_GPU_FRAME_BRIDGE "Enable experimental native GPU frame mode 5" OFF)
option(LIVESHELL_GPU_PACING_TRACE "Record bounded UI GPU timing and export only while paused" OFF)
if(LIVESHELL_GPU_PACING_TRACE)
  if(NOT LIVESHELL_GPU_FRAME_BRIDGE)
    message(FATAL_ERROR "LIVESHELL_GPU_PACING_TRACE requires LIVESHELL_GPU_FRAME_BRIDGE")
  endif()
  target_compile_definitions(liveshell_shellui PRIVATE LIVESHELL_GPU_PACING_TRACE=1)
endif()
if(LIVESHELL_GPU_FRAME_BRIDGE)
  target_compile_definitions(liveshell_shellui PRIVATE LIVESHELL_GPU_FRAME_BRIDGE=1 LIVESHELL_PS5_FRAME_IO=1)
endif()
if(LIVESHELL_GL_DIAGNOSTIC OR LIVESHELL_GPU_CLEAR_PROBE OR LIVESHELL_NATIVE_WEB_CONSTRUCTOR_DIAGNOSTIC)
  target_compile_definitions(liveshell_shellui PRIVATE LIVESHELL_GL_DIAGNOSTIC=1)
  target_link_libraries(liveshell_shellui PRIVATE SceGLSlimVSH)
endif()
if(LIVESHELL_GPU_CLEAR_PROBE)
  target_compile_definitions(liveshell_shellui PRIVATE LIVESHELL_GPU_CLEAR_PROBE=1)
endif()
if(LIVESHELL_NATIVE_WEB_CONSTRUCTOR_DIAGNOSTIC)
  target_compile_definitions(liveshell_shellui PRIVATE LIVESHELL_NATIVE_WEB_CONSTRUCTOR_DIAGNOSTIC=1)
endif()
set_source_files_properties(${D_CWD}/liveshell_content.cpp PROPERTIES COMPILE_OPTIONS "-O3")
set_target_properties(liveshell_shellui PROPERTIES OUTPUT_NAME "liveshell_shellui.elf")
target_link_options(liveshell_shellui PRIVATE "-Wl,--gc-sections")
add_dependencies(liveshell_shellui onion_proc onion_platform onion_detour)
target_include_directories(liveshell_shellui PRIVATE
	"${PROJECT_ROOT}/libonion_proc/include"
	"${PROJECT_ROOT}/libonion_platform/include"
	"${PROJECT_ROOT}/libonion_detour/include"
	"${PROJECT_ROOT}/include")
target_link_directories(liveshell_shellui PUBLIC "${ONIONHEN_PS5_STUB_DIR}")
target_link_libraries(liveshell_shellui PUBLIC liveshell_qjs onion_payload onion_proc onion_platform onion_detour SceNotification kernel_sys)
onion_strip_debug(liveshell_shellui)

add_executable(liveshell ${D_CWD}/liveshell_daemon.cpp ${D_CWD}/liveshell_web.cpp ${D_CWD}/liveshell_tile.cpp ${D_CWD}/zstd_decompress.c ${D_CWD}/liveshell_apng.cpp ${D_CWD}/miniz.c)
if(LIVESHELL_GPU_FRAME_BRIDGE)
  target_compile_definitions(liveshell PRIVATE LIVESHELL_GPU_FRAME_BRIDGE=1)
endif()
set_target_properties(liveshell PROPERTIES OUTPUT_NAME "liveshell.elf")
target_link_options(liveshell PRIVATE "-Wl,--gc-sections")
add_dependencies(liveshell liveshell_shellui NineS onion_proc onion_platform onion_elfldr)
set_source_files_properties(${D_CWD}/liveshell_daemon.cpp PROPERTIES OBJECT_DEPENDS "${ONIONHEN_OUT_BIN}/liveshell_shellui.elf")
set_source_files_properties(${D_CWD}/liveshell_web.cpp PROPERTIES OBJECT_DEPENDS "${D_CWD}/liveshell_page.html;${D_CWD}/liveshell_remote.html")
if(LIVESHELL_NATIVE_WEB_PROBE)
  target_compile_definitions(liveshell PRIVATE LIVESHELL_NATIVE_WEB_PROBE=1
    LIVESHELL_NATIVE_PROBE_HTML="${D_CWD}/liveshell_native_probe.html")
  target_compile_definitions(liveshell_shellui PRIVATE LIVESHELL_NATIVE_WEB_PROBE=1)
  set_property(SOURCE ${D_CWD}/liveshell_web.cpp APPEND PROPERTY OBJECT_DEPENDS "${D_CWD}/liveshell_native_probe.html")
endif()
set_source_files_properties(${D_CWD}/liveshell_tile.cpp PROPERTIES OBJECT_DEPENDS "${D_CWD}/icon0.png")
target_compile_definitions(liveshell PRIVATE
	AUDIO_SAMPLE_RATE=48000 MINIGB_APU_AUDIO_FORMAT_S16SYS
	LIVESHELL_SHELLUI_ELF="${ONIONHEN_OUT_BIN}/liveshell_shellui.elf"
	LIVESHELL_PAGE_HTML="${D_CWD}/liveshell_page.html"
	LIVESHELL_REMOTE_HTML="${D_CWD}/liveshell_remote.html"
	LIVESHELL_ICON_PNG="${D_CWD}/icon0.png")
target_include_directories(liveshell PRIVATE
	"${ONIONHEN_THIRD_PARTY_DIR}/cjson"
	"${PROJECT_ROOT}/libonion_proc/include"
	"${PROJECT_ROOT}/libonion_platform/include"
	"${PROJECT_ROOT}/include")
target_link_directories(liveshell PUBLIC "${ONIONHEN_PS5_STUB_DIR}")
target_link_libraries(liveshell PUBLIC NineS onion_proc onion_platform onion_elfldr SceNotification SceSystemService SceUserService SceHttp SceSsl SceNet kernel_sys)
onion_strip_debug(liveshell)
