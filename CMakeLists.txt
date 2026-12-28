cmake_minimum_required(VERSION 3.25)

project(BareNotes LANGUAGES CXX)

if(WIN32)
  enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  message(FATAL_ERROR "BareNotes requires Clang/LLVM. Current compiler: ${CMAKE_CXX_COMPILER_ID}")
endif()

if(WIN32)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set(BN_CORE_SOURCES
  src/core/app.cpp
  src/core/document.cpp
  src/core/encoding.cpp
  src/core/gap_buffer.cpp
  src/core/image_marker.cpp
)

if(WIN32)
  add_executable(BareNotes WIN32
    ${BN_CORE_SOURCES}
    src/win/win_app.cpp
    src/win/win_tabs.cpp
    src/win/win_image.cpp
    src/win/win_image_resize.cpp
    src/win/win_main.cpp
    src/win/win_update.cpp
    src/win/barenotes.rc
  )
elseif(UNIX AND NOT APPLE)
  add_executable(BareNotes
    ${BN_CORE_SOURCES}
    src/linux/linux_app.cpp
    src/linux/linux_main.cpp
  )
else()
  message(FATAL_ERROR "BareNotes supports Windows and Linux.")
endif()

if(WIN32)
  add_executable(BareNotesImageTest
    src/win/win_image.cpp
    src/win/win_image_resize.cpp
    src/win/win_image_test.cpp
  )
  target_include_directories(BareNotesImageTest PRIVATE src)
  target_compile_definitions(BareNotesImageTest PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
  )
  if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(BareNotesImageTest PRIVATE /W4 /utf-8 /permissive-)
    target_link_options(BareNotesImageTest PRIVATE /SUBSYSTEM:CONSOLE)
  endif()
  target_link_libraries(BareNotesImageTest PRIVATE windowscodecs ole32 gdi32 user32)
  set_target_properties(BareNotesImageTest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
  )

  add_executable(BareNotesUpdateTest
    src/win/win_update.cpp
    src/win/win_update_test.cpp
  )
  target_include_directories(BareNotesUpdateTest PRIVATE src)
  target_compile_definitions(BareNotesUpdateTest PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
  )
  if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(BareNotesUpdateTest PRIVATE /W4 /utf-8 /permissive-)
    target_link_options(BareNotesUpdateTest PRIVATE /SUBSYSTEM:CONSOLE)
  endif()
  target_link_libraries(BareNotesUpdateTest PRIVATE winhttp bcrypt shell32)
  set_target_properties(BareNotesUpdateTest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
  )
endif()

target_include_directories(BareNotes PRIVATE
  src
)

if(WIN32)
  target_compile_definitions(BareNotes PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
  )

  if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(BareNotes PRIVATE
      /W4
      /utf-8
      /permissive-
    )
    target_link_options(BareNotes PRIVATE
      /SUBSYSTEM:WINDOWS
      /MANIFEST:NO
    )
  else()
    target_compile_options(BareNotes PRIVATE
      -Wall
      -Wextra
      -Wpedantic
    )
  endif()

  target_link_libraries(BareNotes PRIVATE
    user32
    gdi32
    comdlg32
    comctl32
    windowscodecs
    ole32
    shell32
    winhttp
    bcrypt
  )
elseif(UNIX AND NOT APPLE)
  target_compile_options(BareNotes PRIVATE
    -Wall
    -Wextra
    -Wpedantic
  )
endif()

set_target_properties(BareNotes PROPERTIES
  OUTPUT_NAME BareNotes
  RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)
