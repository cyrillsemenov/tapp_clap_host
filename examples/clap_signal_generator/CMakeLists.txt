cmake_minimum_required(VERSION 3.17)
project(clap_signal_generator LANGUAGES C)

# Define CLAP library (header only) - pointing to the lib directory relative to this project
add_library(clap INTERFACE)
target_include_directories(clap INTERFACE
    ../../lib/clap/include
)

set(CMAKE_C_STANDARD 11)

if(CMAKE_SYSTEM_NAME STREQUAL "WASI")
    set(CLAP_PLUGIN_LIBRARY_TYPE STATIC)
else()
    set(CLAP_PLUGIN_LIBRARY_TYPE MODULE)
endif()

add_library(clap_signal_generator ${CLAP_PLUGIN_LIBRARY_TYPE} plugin.c)
target_link_libraries(clap_signal_generator PRIVATE clap)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(clap_signal_generator PRIVATE -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/linux-my_plug.version)
    target_link_libraries(clap_signal_generator PRIVATE -Wl,-z,defs)
    set_target_properties(clap_signal_generator PROPERTIES SUFFIX ".clap" PREFIX "")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_link_options(clap_signal_generator PRIVATE -exported_symbols_list ${CMAKE_CURRENT_SOURCE_DIR}/macos-symbols.txt)

    set_target_properties(clap_signal_generator PROPERTIES
                BUNDLE True
                BUNDLE_EXTENSION clap
                MACOSX_BUNDLE_GUI_IDENTIFIER com.bedtime.signal_generator
                MACOSX_BUNDLE_BUNDLE_NAME SignalGenerator
                MACOSX_BUNDLE_BUNDLE_VERSION "1.0.0"
                MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0.0"
                MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/plugins.plist.in
                )
elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    set_target_properties(clap_signal_generator PROPERTIES SUFFIX ".clap" PREFIX "")
elseif(CMAKE_SYSTEM_NAME STREQUAL "WASI" OR CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
    target_link_options(clap_signal_generator PRIVATE --no-entry)
endif()

include(GNUInstallDirs)

if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    install(TARGETS clap_signal_generator 
        BUNDLE DESTINATION "$ENV{HOME}/Library/Audio/Plug-Ins/CLAP"
        LIBRARY DESTINATION "$ENV{HOME}/Library/Audio/Plug-Ins/CLAP"
    )
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(TARGETS clap_signal_generator LIBRARY DESTINATION "$ENV{HOME}/.clap")
endif()
