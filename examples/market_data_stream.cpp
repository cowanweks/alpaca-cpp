// Streams real-time trades/quotes/bars for one or more stock symbols over
// Alpaca's Market-data WebSocket.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... \
//     ./market_data_stream AAPL MSFT

#include <dotenv.h>

#include <alpaca/exceptions.hpp>
#include <alpaca/websocket_client.hpp>
#include <atomic>
#include <chrono>
#include <csignal>
#include <iostream>
#include <thread>
#include <vector>

namespace {
std::atomic<bool> g_shutdown{false};
void handle_signal(int) { g_shutdown.store(true); }
}  // namespace

int main(int argc, char** argv) {
  dotenv::init();

  std::vector<std::string> symbols;
  for (int i = 1; i < argc; ++i) symbols.emplace_back(argv[i]);
  if (symbols.empty()) symbols = {"BTCUSD", "ETHUSD", "AAPL"};

  std::signal(SIGINT, handle_signal);
  std::signal(SIGTERM, handle_signal);

  try {
    auto stream = alpaca::MarketDataStream::Builder()
                      .SetKeyFromEnv()
                      .SetFeed(alpaca::DataFeed::Iex)
                      .SetAbortFlag(&g_shutdown)
                      .Build();

    stream->OnTrade([](const alpaca::Trade& t) {
      std::cout << "trade symbol=" << t.symbol << " price=" << t.price << " size=" << t.size
                << " exchange=" << t.exchange << std::endl;
    });

    stream->OnQuote([](const alpaca::Quote& q) {
      std::cout << "quote symbol=" << q.symbol << " bid=" << q.bid_price << "x" << q.bid_size << " ask=" << q.ask_price
                << "x" << q.ask_size << std::endl;
    });

    stream->OnBar([](const alpaca::Bar& b) {
      std::cout << "bar symbol=" << b.symbol << " t=" << b.timestamp << " o=" << b.open << " h=" << b.high
                << " l=" << b.low << " c=" << b.close << " v=" << b.volume << std::endl;
    });

    // Fires when no trade/quote/bar has arrived for a while (default
    // 30s) despite being subscribed -- e.g. because the Market is
    // closed. See `MarketDataStream::Builder::SetIdleTimeout()`.
    stream->OnMarketStatus([](const alpaca::Clock& clock) {
      if (clock.is_open) {
        std::cout << "[status] Market is open but no data has arrived recently" << std::endl;
      } else {
        std::cout << "[status] Market is closed; next open at " << clock.next_open << std::endl;
      }
    });

    stream->Subscribe(symbols, symbols, symbols);
    std::cout << "Subscribed to trades/quotes/bars for " << symbols.size() << " symbol(s). Ctrl-C to Stop."
              << std::endl;

    // Poll in small increments (rather than one long sleep) so Ctrl-C
    // triggers a prompt `Disconnect()` below -- leaving the socket
    // open for many seconds after a signal risks Alpaca's server
    // still treating it as "active" for a while, which can cause the
    // *next* run's Connect attempt to be bounced (Alpaca's free IEX
    // SetFeed allows only one live Market-data connection per account).
    while (!g_shutdown.load()) { std::this_thread::sleep_for(std::chrono::milliseconds(200)); }

    stream->Disconnect();
  } catch (const alpaca::Exception& e) {
    if (g_shutdown.load()) {
      // Ctrl-C arrived while `Connect()` was still retrying (see
      // `Builder::SetAbortFlag()`) -- not a real failure.
      std::cout << "Interrupted before connecting; exiting." << std::endl;
      return 0;
    }
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
