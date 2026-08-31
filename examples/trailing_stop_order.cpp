// Submits a trailing-Stop order (trails the Market price by a percentage
// rather than a fixed dollar amount -- see `TrailingStopPrice` for the
// fixed-distance variant).
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./trailing_stop_order AAPL sell 1 2.0

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  if (argc < 5) {
    std::cerr << "Usage: " << argv[0] << " <symbol> <buy|sell> <qty> <trail_percent>" << std::endl;
    return 1;
  }

  const std::string symbol = argv[1];
  const std::string side_arg = argv[2];
  const std::string qty = argv[3];
  const std::string trail_percent = argv[4];
  const alpaca::OrderSide side = (side_arg == "sell") ? alpaca::OrderSide::Sell : alpaca::OrderSide::Buy;

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    auto order = client->CreateOrder(alpaca::CreateOrderRequest::TrailingStopPercent(symbol, side, qty, trail_percent));

    std::cout << "Submitted trailing-Stop order " << order.id << ": " << order.side << " " << order.qty.value_or("")
              << " " << order.symbol << " trail_percent=" << order.trail_percent.value_or("")
              << " status=" << order.status << std::endl;
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
