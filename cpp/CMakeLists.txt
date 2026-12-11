cmake_minimum_required(VERSION 3.20)
project(NeonLegacy CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Jolt Physics (MIT licence, github.com/jrouwe/JoltPhysics): rigid bodies, constraints, ragdolls, wheeled vehicles.
# Included through its own CMake project; as a sub-project it builds only the Jolt library.
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "" FORCE)
set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(JPH_USE_DX12 OFF CACHE BOOL "" FORCE)
set(JPH_USE_VK OFF CACHE BOOL "" FORCE)
set(JPH_USE_MTL OFF CACHE BOOL "" FORCE)
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
add_subdirectory(third_party/JoltPhysics/Build ${CMAKE_BINARY_DIR}/jolt EXCLUDE_FROM_ALL)

file(GLOB ENGINE_SRC src/core/*.cpp src/render/*.cpp src/game/*.cpp src/physics/*.cpp src/anim/*.cpp src/world/*.cpp src/ai/*.cpp)
# the engine is a library so the game executable and the unit tests link the same code
add_library(neon_engine STATIC ${ENGINE_SRC})
target_compile_options(neon_engine PRIVATE -Wall -Wextra -Wno-unused-parameter)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  target_link_libraries(neon_engine PUBLIC Jolt)
elseif(ANDROID)
  target_link_libraries(neon_engine PUBLIC Jolt GLESv3 EGL android log)
elseif(WIN32)
  target_link_libraries(neon_engine PUBLIC Jolt)
else()
  target_link_libraries(neon_engine PUBLIC Jolt dl pthread)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  # iPhone app: cmake -G Xcode -DCMAKE_SYSTEM_NAME=iOS ..; the asset folders are copied into the bundle after the build
  enable_language(OBJCXX)
  set(NL_ICONS ${CMAKE_CURRENT_SOURCE_DIR}/ios/Assets.xcassets)
  add_executable(NeonLegacy MACOSX_BUNDLE src/platform/ios_main.mm ${NL_ICONS})
  set_source_files_properties(${NL_ICONS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  # graphics: GL ES 3 on Metal through MetalANGLE.framework when NL_METALANGLE_DIR holds it (CI builds it from source,
  # see .github/workflows); otherwise Apple's deprecated OpenGL ES
  set(NL_METALANGLE_DIR "" CACHE PATH "folder that contains MetalANGLE.framework (iOS device build)")
  if(NL_METALANGLE_DIR AND EXISTS "${NL_METALANGLE_DIR}/MetalANGLE.framework")
    set(NL_GPU_CAP "metal")
    target_compile_definitions(neon_engine PUBLIC NL_METAL=1)
    target_compile_options(neon_engine PUBLIC "-F${NL_METALANGLE_DIR}")
    target_include_directories(neon_engine PUBLIC "${NL_METALANGLE_DIR}/MetalANGLE.framework/Headers")
    target_link_libraries(NeonLegacy neon_engine "-F${NL_METALANGLE_DIR}" "-framework MetalANGLE" "-framework Metal" "-weak_framework MetalFX"
                          "-framework UIKit" "-framework QuartzCore" "-framework Foundation")
    set_target_properties(NeonLegacy PROPERTIES
      XCODE_ATTRIBUTE_FRAMEWORK_SEARCH_PATHS "${NL_METALANGLE_DIR}"
      XCODE_EMBED_FRAMEWORKS "${NL_METALANGLE_DIR}/MetalANGLE.framework"
      XCODE_EMBED_FRAMEWORKS_CODE_SIGN_ON_COPY YES
      XCODE_EMBED_FRAMEWORKS_REMOVE_HEADERS_ON_COPY YES
      XCODE_ATTRIBUTE_LD_RUNPATH_SEARCH_PATHS "@executable_path/Frameworks")
    message(STATUS "NeonLegacy: Metal (MetalANGLE) at ${NL_METALANGLE_DIR}")
  else()
    set(NL_GPU_CAP "opengles-3")
    target_link_libraries(NeonLegacy neon_engine "-framework UIKit" "-framework GLKit" "-framework OpenGLES" "-framework QuartzCore" "-framework Foundation")
    message(STATUS "NeonLegacy: system OpenGL ES (no MetalANGLE)")
  endif()
  set_target_properties(NeonLegacy PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist.in
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "com.neonlegacy.game"
    XCODE_ATTRIBUTE_CURRENT_PROJECT_VERSION "1"
    XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "15.0"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
    XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES
    XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon"
    XCODE_ATTRIBUTE_GCC_PREPROCESSOR_DEFINITIONS "GLES_SILENCE_DEPRECATION=1"
    XCODE_ATTRIBUTE_SKIP_INSTALL NO
    XCODE_ATTRIBUTE_INSTALL_PATH "$(LOCAL_APPS_DIR)")
  target_compile_definitions(neon_engine PUBLIC GLES_SILENCE_DEPRECATION=1)
  add_custom_command(TARGET NeonLegacy POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/assets $<TARGET_BUNDLE_DIR:NeonLegacy>/assets
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/../godot/assets $<TARGET_BUNDLE_DIR:NeonLegacy>/godot_assets
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/../web/assets $<TARGET_BUNDLE_DIR:NeonLegacy>/web_assets)
  return()
endif()

if(ANDROID)
  # Android: libneonlegacy.so loaded by NativeActivity; tools/build_apk.sh packs it with the assets into the APK
  enable_language(C)
  add_library(native_app_glue STATIC ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)
  target_include_directories(native_app_glue PUBLIC ${ANDROID_NDK}/sources/android/native_app_glue)
  add_library(neonlegacy SHARED src/platform/android_main.cpp)
  target_link_libraries(neonlegacy native_app_glue neon_engine)
  # keep ANativeActivity_onCreate (the glue's entry point) from being dropped
  target_link_options(neonlegacy PRIVATE "-u" "ANativeActivity_onCreate")
  return()
endif()

if(WIN32)
  # Windows: NeonLegacy.exe (WGL, XInput loaded at run time); static runtime so the exe runs on a clean PC
  add_executable(NeonLegacy WIN32 src/platform/win_main.cpp)
  target_link_libraries(NeonLegacy neon_engine opengl32 gdi32 user32 -static -static-libgcc -static-libstdc++)
  target_link_options(NeonLegacy PRIVATE -mwindows)
  return()
endif()
add_executable(neon src/platform/linux_main.cpp)
target_compile_options(neon PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(neon neon_engine X11)

# unit tests: ctest (or ./neon_tests)
enable_testing()
add_executable(neon_tests tests/test_main.cpp)
target_compile_options(neon_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(neon_tests neon_engine)
add_test(NAME engine COMMAND neon_tests)
