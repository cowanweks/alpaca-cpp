// Cancels every open order in one call.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./CancelAllOrders

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main() {
  dotenv::init();

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    auto results = client->CancelAllOrders();
    std::cout << results.size() << " order(s) targeted for cancellation:" << std::endl;
    for (const auto& result : results) {
      std::cout << "  id=" << result.id << " status=" << result.status << std::endl;
    }
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
