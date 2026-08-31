// Fetches historical trade prints for a symbol.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./historical_trades AAPL 2024-01-01T00:00:00Z 2024-01-01T01:00:00Z

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  const std::string symbol = argc > 1 ? argv[1] : "AAPL";

  alpaca::MarketDataParams params;
  if (argc > 2) params.start = argv[2];
  if (argc > 3) params.end = argv[3];
  params.limit = 20;

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    auto page = client->GetTrades(symbol, params);
    std::cout << page.trades.size() << " trade(s) for " << page.symbol << ":" << std::endl;
    for (const auto& trade : page.trades) {
      std::cout << "  t=" << trade.timestamp << " price=" << trade.price << " size=" << trade.size
                << " exchange=" << trade.exchange << std::endl;
    }
    if (page.next_page_token) std::cout << "next_page_token=" << *page.next_page_token << std::endl;
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
