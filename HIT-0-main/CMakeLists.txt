cmake_minimum_required(VERSION 3.20)
project(HospitalCoreSystem LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
    add_compile_options(/utf-8)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-finput-charset=UTF-8 -fexec-charset=UTF-8)
endif()

file(GLOB_RECURSE HOSPITAL_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)
list(FILTER HOSPITAL_SOURCES EXCLUDE REGEX "/src/app/main\\.cpp$")

add_library(hospital_core ${HOSPITAL_SOURCES})
target_include_directories(hospital_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(hospital_core PUBLIC cxx_std_17)
set_target_properties(hospital_core PROPERTIES
    CXX_EXTENSIONS OFF
)

add_executable(hospital_console src/app/main.cpp)
target_link_libraries(hospital_console PRIVATE hospital_core)
add_custom_command(TARGET hospital_console POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/data"
            "$<TARGET_FILE_DIR:hospital_console>/data"
)
