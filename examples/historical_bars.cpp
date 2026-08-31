// Fetches historical OHLCV bars for a symbol.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./historical_bars AAPL 1Day 2024-01-01T00:00:00Z 2024-01-31T00:00:00Z

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  const std::string symbol = argc > 1 ? argv[1] : "AAPL";
  const std::string timeframe = argc > 2 ? argv[2] : "1Day";

  alpaca::MarketDataParams params;
  params.timeframe = timeframe;
  if (argc > 3) params.start = argv[3];
  if (argc > 4) params.end = argv[4];
  params.limit = 2000;

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    auto page = client->GetBars(symbol, params);
    std::cout << page.bars.size() << " bar(s) for " << page.symbol << ":" << std::endl;
    for (const auto& bar : page.bars) {
      std::cout << "  t=" << bar.timestamp << " o=" << bar.open << " h=" << bar.high << " l=" << bar.low
                << " c=" << bar.close << " v=" << bar.volume << std::endl;
    }
    if (page.next_page_token) std::cout << "next_page_token=" << *page.next_page_token << std::endl;
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
