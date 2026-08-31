// Fetches the latest bar/quote/trade snapshot for a symbol -- the
// cheapest way to get a current price without opening a WebSocket stream
// (see `market_data_stream` for real-time streaming instead).
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./latest_market_data AAPL [SetFeed]
//
//   SetFeed defaults to "iex" (free tier); pass "sip" if your account has it.

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  const std::string symbol = argc > 1 ? argv[1] : "AAPL";
  const std::string SetFeed = argc > 2 ? argv[2] : "iex";

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    auto bar = client->GetLatestBar(symbol, SetFeed);
    std::cout << "latest bar:   t=" << bar.timestamp << " o=" << bar.open << " h=" << bar.high << " l=" << bar.low
              << " c=" << bar.close << " v=" << bar.volume << std::endl;

    auto quote = client->GetLatestQuote(symbol, SetFeed);
    std::cout << "latest quote: t=" << quote.timestamp << " bid=" << quote.bid_price << "x" << quote.bid_size
              << " ask=" << quote.ask_price << "x" << quote.ask_size << std::endl;

    auto trade = client->GetLatestTrade(symbol, SetFeed);
    std::cout << "latest trade: t=" << trade.timestamp << " price=" << trade.price << " size=" << trade.size
              << " exchange=" << trade.exchange << std::endl;
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
