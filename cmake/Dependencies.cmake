# alpaca_cpp/cmake/Dependencies.cmake — every FetchContent dependency of
# the alpaca_cpp library, one guarded macro per dependency, so the SDK is
# fully self-contained and can be dropped into any external project.
#
# Every macro no-ops when the target it provides already exists, so a host
# project that already ships spdlog/nlohmann_json/cpp-httplib (e.g. the
# hft-engine apps tree) wins and nothing is fetched or built twice. Macros
# (not functions) on purpose: FetchContent sets <name>_SOURCE_DIR & co. in
# the CALLER's scope and the CMakeLists relies on them
# (websocketpp_SOURCE_DIR).

include_guard(GLOBAL)
include(FetchContent)

# ── laserpants/dotenv-cpp — the example programs' .env loading. NOTE: the
# fetched project defines its interface library target as `dotenv` (not
# `dotenv-cpp` — that name is only the FetchContent fetch-id), which is
# what makes `#include <dotenv.h>` resolve.
macro(alpaca_fetch_dotenv_cpp)
  if(NOT TARGET dotenv)
    message("Fetching laserpants/dotenv-cpp...")
    FetchContent_Declare(
      dotenv-cpp
      GIT_REPOSITORY https://github.com/laserpants/dotenv-cpp.git
      GIT_TAG master
      GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(dotenv-cpp)
  endif()
endmacro()

# ── websocketpp — header-only WebSocket transport for the market-data and
# trading streams. Populated only (its own CMakeLists is not used); the
# library adds ${websocketpp_SOURCE_DIR} as a SYSTEM include dir.
# ── standalone asio — pinned so builds don't depend on whatever asio-dev
# the host ships. websocketpp 0.8.2 needs pre-1.30 asio (io_service,
# resolver::query, expires_from_now were removed in later releases).
macro(alpaca_fetch_asio)
  FetchContent_GetProperties(asio)
  if(NOT asio_POPULATED)
    message("Fetching asio...")
    FetchContent_Declare(
      asio
      GIT_REPOSITORY https://github.com/chriskohlhoff/asio.git
      GIT_TAG asio-1-28-2
      GIT_SHALLOW    TRUE
    )
    FetchContent_Populate(asio)
  endif()
endmacro()

macro(alpaca_fetch_websocketpp)
  FetchContent_GetProperties(websocketpp)
  if(NOT websocketpp_POPULATED)
    message("Fetching websocketpp...")
    FetchContent_Declare(
      websocketpp
      GIT_REPOSITORY https://github.com/zaphoyd/websocketpp.git
      GIT_TAG 0.8.2
      GIT_SHALLOW    TRUE
      )
    FetchContent_Populate(websocketpp)
  endif()
endmacro()

# ── nlohmann/json — request/response bodies of the REST API.
macro(alpaca_fetch_nlohmann_json)
  if(NOT TARGET nlohmann_json::nlohmann_json)
    message("Fetching nlohmann/json...")
    set(JSON_BuildTests OFF CACHE INTERNAL "")
    FetchContent_Declare(
      nlohmann_json
      GIT_REPOSITORY https://github.com/nlohmann/json.git
      GIT_TAG v3.11.3
      GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(nlohmann_json)
  endif()
endmacro()

# ── spdlog — debug/error logging throughout the library (see
# include/alpaca/log.hpp).
macro(alpaca_fetch_spdlog)
  if(NOT TARGET spdlog::spdlog)
    message("Fetching spdlog...")
    FetchContent_Declare(
      spdlog
      GIT_REPOSITORY https://github.com/gabime/spdlog.git
      GIT_TAG v1.17.0
      GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(spdlog)
  endif()
endmacro()

# ── cpp-httplib — header-only REST client, used against both Alpaca's
# trading-API host and its market-data host. HTTPS auto-detected via its
# own HTTPLIB_USE_OPENSSL_IF_AVAILABLE.
macro(alpaca_fetch_cpp_httplib)
  if(NOT TARGET httplib::httplib)
    message("Fetching cpp-httplib...")
    FetchContent_Declare(
      cpp-httplib
      GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
      GIT_TAG v0.53.1
      GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(cpp-httplib)
  endif()
endmacro()
