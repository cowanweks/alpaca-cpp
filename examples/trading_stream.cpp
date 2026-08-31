// Streams order-lifecycle updates (new/fill/partial_fill/canceled/...) over
// Alpaca's trading-updates WebSocket.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./trading_stream

#include <dotenv.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <iostream>
#include <thread>

#include "alpaca/exceptions.hpp"
#include "alpaca/websocket_client.hpp"

namespace {
std::atomic<bool> g_shutdown{false};
void handle_signal(int) { g_shutdown.store(true); }
}  // namespace

int main() {
  dotenv::init();

  std::signal(SIGINT, handle_signal);
  std::signal(SIGTERM, handle_signal);

  try {
    auto stream = alpaca::TradingStream::Builder().SetKeyFromEnv().SetAbortFlag(&g_shutdown).Build();

    stream->OnTradeUpdate([](const alpaca::TradeUpdate& update) {
      std::cout << "event=" << update.event << " order=" << update.order.id << " symbol=" << update.order.symbol
                << " status=" << update.order.status;
      if (update.qty) std::cout << " qty=" << *update.qty;
      if (update.price) std::cout << " price=" << *update.price;
      std::cout << std::endl;
    });

    std::cout << "Listening for trade updates. Ctrl-C to Stop." << std::endl;

    // See `market_data_stream.cpp`'s equivalent loop for why this
    // polls in short increments and ignores `IsConnected()`.
    while (!g_shutdown.load()) { std::this_thread::sleep_for(std::chrono::milliseconds(200)); }

    stream->Disconnect();
  } catch (const alpaca::Exception& e) {
    if (g_shutdown.load()) {
      std::cout << "Interrupted before connecting; exiting." << std::endl;
      return 0;
    }
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
