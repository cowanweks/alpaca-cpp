// Lists all open positions.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./ListPositions

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main() {
  dotenv::init();

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();
    auto positions = client->ListPositions();

    if (positions.empty()) {
      std::cout << "No open positions." << std::endl;
      return 0;
    }

    for (const auto& p : positions) {
      std::cout << p.symbol << ": qty=" << p.qty << " side=" << p.side << " avg_entry_price=" << p.avg_entry_price
                << " market_value=" << p.market_value << " exchange=" << p.exchange << " cost_basis=" << p.cost_basis
                << " unrealized_pl=" << p.unrealized_pl << std::endl;
    }

  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
