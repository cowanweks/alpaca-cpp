// Lists orders, optionally filtered by status ("open"|"closed"|"all").
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./ListOrders [open|closed|all]

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

namespace {
alpaca::OrderQueryStatus parse_status(const std::string& value) {
  if (value == "closed") return alpaca::OrderQueryStatus::Closed;
  if (value == "all") return alpaca::OrderQueryStatus::All;
  return alpaca::OrderQueryStatus::Open;
}
}  // namespace

int main(int argc, char** argv) {
  dotenv::init();

  const std::string status_arg = argc > 1 ? argv[1] : "open";

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    alpaca::OrderParams params;
    params.SetStatus(parse_status(status_arg)).SetLimit(50).SetDirection(alpaca::SortDirection::Desc);
    auto orders = client->ListOrders(params);

    std::cout << orders.size() << " order(s):" << std::endl;
    for (const auto& order : orders) {
      std::cout << "  id=" << order.id << " symbol=" << order.symbol << " side=" << order.side
                << " type=" << order.order_type << " qty=" << order.qty.value_or(order.notional.value_or(""))
                << " status=" << order.status << " created_at=" << order.created_at << std::endl;
    }
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
