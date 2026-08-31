// Submits a Market order.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./create_market_order AAPL buy 1

#include <dotenv.h>

#include <chrono>  // IWYU pragma: keep
#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  if (argc < 4) {
    std::cerr << "Usage: " << argv[0] << " <symbol> <buy|sell> <qty>" << std::endl;
    return 1;
  }

  const std::string symbol = argv[1];
  const std::string side_arg = argv[2];
  const std::string qty = argv[3];
  const alpaca::OrderSide side = (side_arg == "sell") ? alpaca::OrderSide::Sell : alpaca::OrderSide::Buy;

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    auto order = client->CreateOrder(alpaca::CreateOrderRequest::Market(symbol, side, qty));

    std::cout << "Submitted order " << order.id << ": " << order.side << " " << order.qty.value_or("") << " "
              << order.symbol << " (status=" << order.status << ")" << std::endl;
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
