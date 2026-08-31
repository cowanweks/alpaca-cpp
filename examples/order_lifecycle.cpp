// Demonstrates the full order-lifecycle REST surface beyond just
// `CreateOrder`: submits a Limit order far from the Market (so it sits
// open rather than filling immediately), looks it up both by Alpaca's own
// order ID and by the client-supplied order ID, replaces its Limit price
// and quantity, then cancels it.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./order_lifecycle AAPL 1 100.00

#include <dotenv.h>

#include <chrono>
#include <iostream>
#include <sstream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  const std::string symbol = argc > 1 ? argv[1] : "AAPL";
  const std::string qty = argc > 2 ? argv[2] : "1";
  // Deliberately far below Market so the order stays open long enough
  // to be looked up/replaced/canceled rather than filling immediately.
  const std::string limit_price = argc > 3 ? argv[3] : "1.00";

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    std::ostringstream client_id;
    client_id << "order-lifecycle-example-"
              << std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
                     .count();

    auto request = alpaca::CreateOrderRequest::Limit(symbol, alpaca::OrderSide::Buy, qty, limit_price);
    request.SetClientOrderId(client_id.str());
    auto order = client->CreateOrder(request);
    std::cout << "Created order id=" << order.id << " client_order_id=" << order.client_order_id
              << " status=" << order.status << std::endl;

    auto by_id = client->GetOrder(order.id);
    std::cout << "GetOrder:            status=" << by_id.status << " limit_price=" << by_id.limit_price.value_or("")
              << std::endl;

    auto by_client_id = client->GetOrderByClientId(order.client_order_id);
    std::cout << "GetOrderByClientId: id=" << by_client_id.id << std::endl;

    alpaca::ReplaceOrderRequest replace_request;
    replace_request.limit_price = "1.50";
    replace_request.qty = qty;
    auto replaced = client->ReplaceOrder(order.id, replace_request);
    std::cout << "ReplaceOrder:        new id=" << replaced.id << " replaces=" << replaced.replaces.value_or("")
              << " limit_price=" << replaced.limit_price.value_or("") << std::endl;

    client->CancelOrder(replaced.id);
    std::cout << "CancelOrder:         canceled " << replaced.id << std::endl;
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
