cmake_minimum_required(VERSION 3.16)

project(alpaca_cpp
  VERSION 0.1.0
  DESCRIPTION "A C++ Alpaca Markets API client (REST + WebSocket), \
mirroring the layout/conventions of ctrader_cpp"
  LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(BUILD_ALPACA_CPP_EXAMPLES "Build the alpaca_cpp example programs" OFF)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dependencies.cmake)
alpaca_fetch_dotenv_cpp()   # examples
alpaca_fetch_websocketpp()  # header-only WebSocket transport
alpaca_fetch_asio()         # pinned standalone asio (websocketpp needs pre-1.30)
alpaca_fetch_nlohmann_json()
alpaca_fetch_spdlog()       # default log receiver (see alpaca/log.hpp)
alpaca_fetch_cpp_httplib()  # REST client against Alpaca's trading + data hosts

# ── Required system/package dependencies
find_package(OpenSSL REQUIRED)
find_package(Boost REQUIRED)
find_package(Threads REQUIRED)

# ── Library
add_library(alpaca
  src/log.cpp
  src/config.cpp
  src/types.cpp
  src/transport.cpp
  src/rest_client.cpp
  src/websocket_client.cpp
)

target_include_directories(alpaca
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_include_directories(alpaca SYSTEM PUBLIC
  ${websocketpp_SOURCE_DIR}
  ${asio_SOURCE_DIR}/asio/include
)

target_include_directories(alpaca SYSTEM PUBLIC
  ${Boost_INCLUDE_DIRS}
)

target_compile_definitions(alpaca PUBLIC
  ASIO_STANDALONE
)

target_link_libraries(alpaca
  PUBLIC
    OpenSSL::SSL
    OpenSSL::Crypto
    Threads::Threads
    httplib::httplib
    spdlog::spdlog
  PRIVATE
    nlohmann_json::nlohmann_json
)

# ── Examples
if(BUILD_ALPACA_CPP_EXAMPLES)
  function(alpaca_cpp_add_example name)
    add_executable(${name} examples/${name}.cpp)
    set_target_properties(${name} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/examples"
    )
    # The fetched laserpants/dotenv-cpp project's CMakeLists.txt defines its
    # interface library target as `dotenv` (not `dotenv-cpp` - that name is
    # only the FetchContent fetch-id used above), which is what makes
    # `#include <dotenv.h>` resolve.
    target_link_libraries(${name} PRIVATE alpaca dotenv)
  endfunction()

  alpaca_cpp_add_example(get_account)
  alpaca_cpp_add_example(list_assets)
  alpaca_cpp_add_example(get_asset)
  alpaca_cpp_add_example(list_positions)
  alpaca_cpp_add_example(get_position)
  alpaca_cpp_add_example(close_position)
  alpaca_cpp_add_example(close_all_positions)
  alpaca_cpp_add_example(create_market_order)
  alpaca_cpp_add_example(bracket_order)
  alpaca_cpp_add_example(trailing_stop_order)
  alpaca_cpp_add_example(list_orders)
  alpaca_cpp_add_example(order_lifecycle)
  alpaca_cpp_add_example(cancel_all_orders)
  alpaca_cpp_add_example(historical_bars)
  alpaca_cpp_add_example(historical_quotes)
  alpaca_cpp_add_example(historical_trades)
  alpaca_cpp_add_example(latest_market_data)
  alpaca_cpp_add_example(market_clock)
  alpaca_cpp_add_example(news)
  alpaca_cpp_add_example(market_data_stream)
  alpaca_cpp_add_example(trading_stream)
endif()
