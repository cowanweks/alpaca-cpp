#include "alpaca/types.hpp"

#include <ostream>
#include <utility>

#include "alpaca/exceptions.hpp"

namespace alpaca {

const char* ToString(OrderSide side) {
  switch (side) {
    case OrderSide::Buy: return "buy";
    case OrderSide::Sell: return "sell";
  }
  throw InvalidArgumentError("unknown OrderSide");
}

std::ostream& operator<<(std::ostream& stream, OrderSide side) { return stream << ToString(side); }

const char* ToString(OrderType type) {
  switch (type) {
    case OrderType::Market: return "market";
    case OrderType::Limit: return "limit";
    case OrderType::Stop: return "stop";
    case OrderType::StopLimit: return "stop_limit";
    case OrderType::TrailingStop: return "trailing_stop";
  }
  throw InvalidArgumentError("unknown OrderType");
}

std::ostream& operator<<(std::ostream& stream, OrderType type) { return stream << ToString(type); }

const char* ToString(TimeInForce tif) {
  switch (tif) {
    case TimeInForce::Day: return "day";
    case TimeInForce::Gtc: return "gtc";
    case TimeInForce::Ioc: return "ioc";
    case TimeInForce::Fok: return "fok";
    case TimeInForce::Opg: return "opg";
    case TimeInForce::Cls: return "cls";
    case TimeInForce::Gtd: return "gtd";
  }
  throw InvalidArgumentError("unknown TimeInForce");
}

std::ostream& operator<<(std::ostream& stream, TimeInForce tif) { return stream << ToString(tif); }

const char* ToString(OrderClass order_class) {
  switch (order_class) {
    case OrderClass::Simple: return "simple";
    case OrderClass::Bracket: return "bracket";
    case OrderClass::Oco: return "oco";
    case OrderClass::Oto: return "oto";
  }
  throw InvalidArgumentError("unknown OrderClass");
}

std::ostream& operator<<(std::ostream& stream, OrderClass order_class) { return stream << ToString(order_class); }

const char* ToString(SortDirection direction) {
  switch (direction) {
    case SortDirection::Asc: return "asc";
    case SortDirection::Desc: return "desc";
  }
  throw InvalidArgumentError("unknown SortDirection");
}

std::ostream& operator<<(std::ostream& stream, SortDirection direction) { return stream << ToString(direction); }

const char* ToString(OrderQueryStatus status) {
  switch (status) {
    case OrderQueryStatus::Open: return "open";
    case OrderQueryStatus::Closed: return "closed";
    case OrderQueryStatus::All: return "all";
  }
  throw InvalidArgumentError("unknown OrderQueryStatus");
}

std::ostream& operator<<(std::ostream& stream, OrderQueryStatus status) { return stream << ToString(status); }

CreateOrderRequest CreateOrderRequest::Market(std::string symbol, OrderSide side, std::string qty) {
  CreateOrderRequest req;
  req.symbol = std::move(symbol);
  req.qty = std::move(qty);
  req.side = side;
  req.order_type = OrderType::Market;
  req.time_in_force = TimeInForce::Day;
  return req;
}

CreateOrderRequest CreateOrderRequest::Limit(std::string symbol,
                                             OrderSide side,
                                             std::string qty,
                                             std::string limit_price) {
  CreateOrderRequest req;
  req.symbol = std::move(symbol);
  req.qty = std::move(qty);
  req.side = side;
  req.order_type = OrderType::Limit;
  req.time_in_force = TimeInForce::Day;
  req.limit_price = std::move(limit_price);
  return req;
}

CreateOrderRequest CreateOrderRequest::Stop(std::string symbol,
                                            OrderSide side,
                                            std::string qty,
                                            std::string stop_price) {
  CreateOrderRequest req;
  req.symbol = std::move(symbol);
  req.qty = std::move(qty);
  req.side = side;
  req.order_type = OrderType::Stop;
  req.time_in_force = TimeInForce::Day;
  req.stop_price = std::move(stop_price);
  return req;
}

CreateOrderRequest CreateOrderRequest::StopLimit(
    std::string symbol, OrderSide side, std::string qty, std::string stop_price, std::string limit_price) {
  CreateOrderRequest req;
  req.symbol = std::move(symbol);
  req.qty = std::move(qty);
  req.side = side;
  req.order_type = OrderType::StopLimit;
  req.time_in_force = TimeInForce::Day;
  req.stop_price = std::move(stop_price);
  req.limit_price = std::move(limit_price);
  return req;
}

CreateOrderRequest CreateOrderRequest::TrailingStopPrice(std::string symbol,
                                                         OrderSide side,
                                                         std::string qty,
                                                         std::string trail_price) {
  CreateOrderRequest req;
  req.symbol = std::move(symbol);
  req.qty = std::move(qty);
  req.side = side;
  req.order_type = OrderType::TrailingStop;
  req.time_in_force = TimeInForce::Day;
  req.trail_price = std::move(trail_price);
  return req;
}

CreateOrderRequest CreateOrderRequest::TrailingStopPercent(std::string symbol,
                                                           OrderSide side,
                                                           std::string qty,
                                                           std::string trail_percent) {
  CreateOrderRequest req;
  req.symbol = std::move(symbol);
  req.qty = std::move(qty);
  req.side = side;
  req.order_type = OrderType::TrailingStop;
  req.time_in_force = TimeInForce::Day;
  req.trail_percent = std::move(trail_percent);
  return req;
}

CreateOrderRequest CreateOrderRequest::Bracket(std::string symbol,
                                               OrderSide side,
                                               std::string qty,
                                               OrderType order_type,
                                               TakeProfit take_profit,
                                               StopLoss stop_loss) {
  CreateOrderRequest req;
  req.symbol = std::move(symbol);
  req.qty = std::move(qty);
  req.side = side;
  req.order_type = order_type;
  req.time_in_force = TimeInForce::Day;
  req.order_class = OrderClass::Bracket;
  req.take_profit = std::move(take_profit);
  req.stop_loss = std::move(stop_loss);
  return req;
}

}  // namespace alpaca
