// Liquidates every open position in one call.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./CloseAllPositions [--cancel-orders]

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  bool cancel_orders = false;
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--cancel-orders") cancel_orders = true;
  }

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    auto results = client->CloseAllPositions(cancel_orders);
    std::cout << results.size() << " position(s) targeted for liquidation:" << std::endl;
    for (const auto& result : results) {
      std::cout << "  symbol=" << result.symbol << " status=" << result.status << std::endl;
    }
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
