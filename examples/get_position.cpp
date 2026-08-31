// Fetches and prints one open position by symbol (or asset ID).
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./GetPosition AAPL

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  const std::string symbol_or_id = argc > 1 ? argv[1] : "AAPL";

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    auto position = client->GetPosition(symbol_or_id);
    std::cout << "symbol=" << position.symbol << " side=" << position.side << " qty=" << position.qty
              << " avg_entry_price=" << position.avg_entry_price << " current_price=" << position.current_price
              << " market_value=" << position.market_value << " unrealized_pl=" << position.unrealized_pl
              << " unrealized_plpc=" << position.unrealized_plpc << std::endl;
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
