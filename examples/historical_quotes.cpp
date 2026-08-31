// Fetches historical NBBO quotes for a symbol.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./historical_quotes AAPL 2024-01-01T00:00:00Z 2024-01-01T01:00:00Z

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

    auto page = client->GetQuotes(symbol, params);
    std::cout << page.quotes.size() << " quote(s) for " << page.symbol << ":" << std::endl;
    for (const auto& quote : page.quotes) {
      std::cout << "  t=" << quote.timestamp << " bid=" << quote.bid_price << "x" << quote.bid_size
                << " ask=" << quote.ask_price << "x" << quote.ask_size << std::endl;
    }
    if (page.next_page_token) std::cout << "next_page_token=" << *page.next_page_token << std::endl;
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
