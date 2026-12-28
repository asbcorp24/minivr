cmake_minimum_required(VERSION 3.16)
project(minivr_server LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(POLICY CMP0167)
  cmake_policy(SET CMP0167 NEW)
endif()
if(POLICY CMP0169)
  cmake_policy(SET CMP0169 OLD)
endif()

find_package(SQLite3 REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)
if(WIN32)
  find_package(Boost REQUIRED COMPONENTS system)
  set(MINIVR_BOOST_TARGET Boost::system)
else()
  # Boost.System is header-only in current Boost releases; distributions no
  # longer consistently ship a separate boost_system CMake component.
  find_package(Boost REQUIRED)
  if(TARGET Boost::headers)
    set(MINIVR_BOOST_TARGET Boost::headers)
  else()
    set(MINIVR_BOOST_TARGET Boost::boost)
  endif()
endif()
find_package(nlohmann_json REQUIRED)

if(WIN32)
  include(FetchContent)

  # cpp-httplib is not packaged in the MSYS2 UCRT64 repository.
  set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE ON CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_ZSTD_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.20.1
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(httplib)

  # Download bcrypt sources only. Do not add its legacy upstream CMake project:
  # it declares a minimum CMake version older than CMake 4 supports.
  FetchContent_Declare(minivr_bcrypt_src
    GIT_REPOSITORY https://github.com/trusch/libbcrypt.git
    GIT_TAG d6523c370de6e724ce4ec703e2449b5b028ea3b1
  )
  FetchContent_GetProperties(minivr_bcrypt_src)
  if(NOT minivr_bcrypt_src_POPULATED)
    FetchContent_Populate(minivr_bcrypt_src)
  endif()

  # bcrypt.c uses crypt_rn/crypt_gensalt_rn from the bundled Openwall API.
  # The upstream Windows branch includes bcrypt.h but omits ow-crypt.h,
  # leaving these functions undeclared with modern GCC. Also remove its
  # obsolete 60-byte macro; bcrypt.h correctly reserves 64 bytes.
  set(_bcrypt_c "${minivr_bcrypt_src_SOURCE_DIR}/src/bcrypt.c")
  file(READ "${_bcrypt_c}" _bcrypt_c_text)
  string(REPLACE
    "#define BCRYPT_HASHSIZE 60\n\n#include \"../include/bcrypt/bcrypt.h\""
    "#include \"../include/bcrypt/ow-crypt.h\"\n#include \"../include/bcrypt/bcrypt.h\""
    _bcrypt_c_text "${_bcrypt_c_text}")
  file(WRITE "${_bcrypt_c}" "${_bcrypt_c_text}")

  add_library(minivr_bcrypt STATIC
    ${minivr_bcrypt_src_SOURCE_DIR}/src/bcrypt.c
    ${minivr_bcrypt_src_SOURCE_DIR}/src/crypt_blowfish.c
    ${minivr_bcrypt_src_SOURCE_DIR}/src/crypt_gensalt.c
    ${minivr_bcrypt_src_SOURCE_DIR}/src/wrapper.c
  )
  target_include_directories(minivr_bcrypt PUBLIC
    ${minivr_bcrypt_src_SOURCE_DIR}/include
    PRIVATE ${minivr_bcrypt_src_SOURCE_DIR}/src
  )
  target_link_libraries(minivr_bcrypt PUBLIC advapi32)

  set(MINIVR_HTTP_TARGET httplib::httplib)
  set(MINIVR_PASSWORD_TARGET minivr_bcrypt)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(HTTPLIB REQUIRED IMPORTED_TARGET cpp-httplib)
  find_library(CRYPT_LIBRARY crypt REQUIRED)
  set(MINIVR_HTTP_TARGET PkgConfig::HTTPLIB)
  set(MINIVR_PASSWORD_TARGET ${CRYPT_LIBRARY})
endif()

add_executable(minivr-server src/main.cpp)
target_link_libraries(minivr-server PRIVATE
  SQLite::SQLite3
  OpenSSL::Crypto
  Threads::Threads
  ${MINIVR_BOOST_TARGET}
  nlohmann_json::nlohmann_json
  ${MINIVR_HTTP_TARGET}
  ${MINIVR_PASSWORD_TARGET}
)
if(WIN32)
  # Avoid loading an incompatible libstdc++-6.dll/libgcc_s_seh-1.dll
  # from PATH or another application directory at runtime.
  target_link_options(minivr-server PRIVATE -static-libgcc -static-libstdc++)
  target_link_libraries(minivr-server PRIVATE ws2_32 mswsock crypt32)
endif()
target_compile_options(minivr-server PRIVATE -Wall -Wextra)
install(TARGETS minivr-server DESTINATION bin)

include(CTest)
if(BUILD_TESTING)
  add_executable(media-cache-test tests/media_cache_test.cpp)
  target_link_libraries(media-cache-test PRIVATE OpenSSL::Crypto Threads::Threads)
  if(MSVC)
    target_compile_options(media-cache-test PRIVATE /UNDEBUG)
  else()
    target_compile_options(media-cache-test PRIVATE -UNDEBUG)
  endif()
  add_test(NAME media-cache COMMAND media-cache-test)
endif()
