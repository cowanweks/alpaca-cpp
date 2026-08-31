// Submits a Bracket order: a primary entry order plus take-profit/
// Stop-loss legs that activate once it fills.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./bracket_order AAPL 1 200.00 220.00 190.00
//
//   (qty=1, entry Limit=$200, take-profit=$220, Stop-loss=$190)

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  if (argc < 6) {
    std::cerr << "Usage: " << argv[0]
              << " <symbol> <qty> <entry_limit_price> <take_profit_price> "
                 "<stop_loss_price>"
              << std::endl;
    return 1;
  }

  const std::string symbol = argv[1];
  const std::string qty = argv[2];
  const std::string entry_price = argv[3];
  const std::string take_profit_price = argv[4];
  const std::string stop_loss_price = argv[5];

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    auto request = alpaca::CreateOrderRequest::Bracket(symbol,
                                                       alpaca::OrderSide::Buy,
                                                       qty,
                                                       alpaca::OrderType::Limit,
                                                       alpaca::TakeProfit{take_profit_price},
                                                       alpaca::StopLoss{stop_loss_price, std::nullopt});
    request.limit_price = entry_price;

    auto order = client->CreateOrder(request);
    std::cout << "Submitted Bracket order " << order.id << ": " << order.side << " " << order.qty.value_or("") << " "
              << order.symbol << " order_class=" << order.order_class << " status=" << order.status << std::endl;
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
