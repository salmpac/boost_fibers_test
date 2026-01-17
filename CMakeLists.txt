cmake_minimum_required(VERSION 3.21)
project(fiber_pool LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT DEFINED CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 20)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
include(ExternalProject)
include(ProcessorCount)

set(BOOST_SRC_DIR "${CMAKE_SOURCE_DIR}/external/boost")

if(NOT EXISTS "${BOOST_SRC_DIR}/bootstrap.sh")
  message(FATAL_ERROR
    "Boost submodule не найден/не инициализирован: ${BOOST_SRC_DIR}\n"
    "Сделай: git submodule update --init --recursive")
endif()

# b2 variant
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
string(TOLOWER "${CMAKE_BUILD_TYPE}" _bt)
if(_bt STREQUAL "debug")
  set(BOOST_VARIANT "debug")
else()
  set(BOOST_VARIANT "release")
endif()

# b2 parallelism
ProcessorCount(B2_JOBS)
if(NOT B2_JOBS OR B2_JOBS LESS 1)
  set(B2_JOBS 4)
endif()

set(BOOST_BOOTSTRAP "${BOOST_SRC_DIR}/bootstrap.sh")
set(BOOST_B2        "${BOOST_SRC_DIR}/b2")
set(BOOST_STAGE_LIBDIR "${BOOST_SRC_DIR}/stage/lib")

set(BOOST_FIBER_LIB   "${BOOST_STAGE_LIBDIR}/libboost_fiber.a")
set(BOOST_CONTEXT_LIB "${BOOST_STAGE_LIBDIR}/libboost_context.a")

ExternalProject_Add(boost_ep
  SOURCE_DIR "${BOOST_SRC_DIR}"
  CONFIGURE_COMMAND "${BOOST_BOOTSTRAP}"

  BUILD_BYPRODUCTS
    "${BOOST_FIBER_LIB}"
    "${BOOST_CONTEXT_LIB}"

  BUILD_COMMAND
    "${BOOST_B2}" -j ${B2_JOBS} headers
    COMMAND
    "${BOOST_B2}"
      -j ${B2_JOBS}
      variant=${BOOST_VARIANT}
      link=static
      threading=multi
      --with-context
      --with-fiber
      stage

  BUILD_IN_SOURCE 1
  INSTALL_COMMAND ""
)

add_library(Boost::context STATIC IMPORTED GLOBAL)
set_target_properties(Boost::context PROPERTIES
  IMPORTED_LOCATION "${BOOST_CONTEXT_LIB}"
  INTERFACE_INCLUDE_DIRECTORIES "${BOOST_SRC_DIR}"
)
add_dependencies(Boost::context boost_ep)

add_library(Boost::fiber STATIC IMPORTED GLOBAL)
set_target_properties(Boost::fiber PROPERTIES
  IMPORTED_LOCATION "${BOOST_FIBER_LIB}"
  INTERFACE_INCLUDE_DIRECTORIES "${BOOST_SRC_DIR}"
)
add_dependencies(Boost::fiber boost_ep)

add_executable(app src/main.cpp)
target_include_directories(app PRIVATE "${CMAKE_SOURCE_DIR}/include")
target_compile_features(app PRIVATE cxx_std_${CMAKE_CXX_STANDARD})

target_link_libraries(app PRIVATE Boost::fiber Boost::context Threads::Threads)
add_dependencies(app boost_ep)

if(UNIX AND NOT APPLE)
  target_link_libraries(app PRIVATE dl)
endif()

# Копировать compile_commands.json в корень репозитория (для clangd и т.п.)
if(CMAKE_EXPORT_COMPILE_COMMANDS)
  add_custom_target(copy_compile_commands ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_BINARY_DIR}/compile_commands.json"
            "${CMAKE_SOURCE_DIR}/compile_commands.json"
    DEPENDS "${CMAKE_BINARY_DIR}/compile_commands.json"
    COMMENT "Copy compile_commands.json to project root"
    VERBATIM
  )
endif()

