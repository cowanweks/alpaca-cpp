#pragma once

// Core data types for the Alpaca API -- a pared-down C++ port of
// `alpaca-rs`'s `alpaca-base::types` covering the subset this client
// actually implements (account/assets/orders/positions/Market
// data/clock). Every "numeric" field Alpaca itself returns as a JSON
// string (prices, quantities, buying power, ...) is kept as `std::string`
// here too, matching the upstream Rust types -- convert with `std::stod`
// at the call site if you need a `double`.
//
// Deliberately out of scope (not ported): the options/crypto/broker-API/
// corporate-actions/watchlists/portfolio-history surface `types.rs` also
// covers -- this client focuses on core equities trading + real-time
// data, the same subset `market_feed`/`oms` need. (News *is*
// covered -- see `NewsArticle`/`NewsParams`/`NewsPage` below and
// `RestClient::GetNews`.)

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace alpaca {

// ── Enums used by request builders (type-safe) ─────────────────────────

enum class OrderSide { Buy, Sell };
const char* ToString(OrderSide side);
std::ostream& operator<<(std::ostream& stream, OrderSide side);

enum class OrderType { Market, Limit, Stop, StopLimit, TrailingStop };
const char* ToString(OrderType type);
std::ostream& operator<<(std::ostream& stream, OrderType type);

enum class TimeInForce { Day, Gtc, Ioc, Fok, Opg, Cls, Gtd };
const char* ToString(TimeInForce tif);
std::ostream& operator<<(std::ostream& stream, TimeInForce tif);

enum class OrderClass { Simple, Bracket, Oco, Oto };
const char* ToString(OrderClass order_class);
std::ostream& operator<<(std::ostream& stream, OrderClass order_class);

//! Sort direction for list endpoints (`OrderParams::direction`).
enum class SortDirection { Asc, Desc };
const char* ToString(SortDirection direction);
std::ostream& operator<<(std::ostream& stream, SortDirection direction);

//! `OrderParams::status` -- "open"/"closed"/"all", not to be confused
//! with `Order::status` (the many-valued per-order lifecycle state,
//! returned as a raw string -- see `Order` below).
enum class OrderQueryStatus { Open, Closed, All };
const char* ToString(OrderQueryStatus status);
std::ostream& operator<<(std::ostream& stream, OrderQueryStatus status);

// ── Response models (fields kept tolerant: parsed with defaults for
//    anything missing, since Alpaca's schema evolves over time) ────────

struct Account {
  std::string id;
  std::string account_number;
  std::string status;  // AccountStatus, e.g. "ACTIVE" -- kept raw, see file header.
  std::string currency;
  std::string buying_power;
  std::string regt_buying_power;
  std::string cash;
  std::string portfolio_value;
  std::string equity;
  std::string last_equity;
  std::string long_market_value;
  std::string short_market_value;
  std::string initial_margin;
  std::string maintenance_margin;
  std::string multiplier;
  bool trading_blocked = false;
  bool transfers_blocked = false;
  bool account_blocked = false;
  bool shorting_enabled = false;
  std::optional<bool> pattern_day_trader;
  std::optional<int> daytrade_count;
  std::string created_at;
};

struct Asset {
  std::string id;
  std::string asset_class;  // "us_equity" | "crypto"
  std::string exchange;
  std::string symbol;
  std::string name;
  std::string status;  // "active" | "inactive"
  bool tradable = false;
  bool marginable = false;
  bool shortable = false;
  bool easy_to_borrow = false;
  bool fractionable = false;
};

struct TakeProfit {
  std::string limit_price;
};

struct StopLoss {
  std::string stop_price;
  std::optional<std::string> limit_price;
};

struct Order {
  std::string id;
  std::string client_order_id;
  std::string created_at;
  std::string updated_at;
  std::optional<std::string> submitted_at;
  std::optional<std::string> filled_at;
  std::optional<std::string> expired_at;
  std::optional<std::string> canceled_at;
  std::optional<std::string> failed_at;
  std::optional<std::string> replaced_at;
  std::optional<std::string> replaced_by;
  std::optional<std::string> replaces;
  std::string asset_id;
  std::string symbol;
  std::string asset_class;
  std::optional<std::string> notional;
  std::optional<std::string> qty;
  std::string filled_qty;
  std::optional<std::string> filled_avg_price;
  std::string order_class;  // OrderClass, kept raw (see file header).
  std::string order_type;   // OrderType, kept raw.
  std::string side;         // OrderSide, kept raw.
  std::string time_in_force;
  std::optional<std::string> limit_price;
  std::optional<std::string> stop_price;
  std::string status;  // OrderStatus (many values), kept raw.
  bool extended_hours = false;
  std::optional<std::string> trail_percent;
  std::optional<std::string> trail_price;
  std::optional<std::string> hwm;
};

struct Position {
  std::string asset_id;
  std::string symbol;
  std::string exchange;
  std::string asset_class;
  std::string avg_entry_price;
  std::string qty;
  std::string side;  // "long" | "short"
  std::string market_value;
  std::string cost_basis;
  std::string unrealized_pl;
  std::string unrealized_plpc;
  std::string unrealized_intraday_pl;
  std::string unrealized_intraday_plpc;
  std::string current_price;
  std::string lastday_price;
  std::string change_today;
};

struct Bar {
  std::string symbol;
  std::string timestamp;
  double open = 0.0;
  double high = 0.0;
  double low = 0.0;
  double close = 0.0;
  std::uint64_t volume = 0;
  std::optional<std::uint64_t> trade_count;
  std::optional<double> vwap;
};

struct Quote {
  std::string symbol;
  std::string timestamp;
  double bid_price = 0.0;
  std::uint32_t bid_size = 0;
  double ask_price = 0.0;
  std::uint32_t ask_size = 0;
  std::string bid_exchange;
  std::string ask_exchange;
};

struct Trade {
  std::string symbol;
  std::string timestamp;
  double price = 0.0;
  std::uint32_t size = 0;
  std::string exchange;
  std::vector<std::string> conditions;
  std::uint64_t id = 0;
};

struct Clock {
  std::string timestamp;
  bool is_open = false;
  std::string next_open;
  std::string next_close;
};

struct Calendar {
  std::string date;
  std::string open;
  std::string close;
};

//! One order-status update delivered over the trading-updates WebSocket
//! stream -- see `WebSocketClient::OnTradeUpdate`.
struct TradeUpdate {
  std::string event;  // "new"|"fill"|"partial_fill"|"canceled"|... (TradeUpdateEvent, kept raw).
  Order order;
  std::string timestamp;
  std::optional<std::string> position_qty;
  std::optional<std::string> price;
  std::optional<std::string> qty;
};

//! One account activity from GET /v2/account/activities -- covers both
//! trade activities (`FILL`) and non-trade activities: cash deposits and
//! withdrawals (`CSD`/`CSW`), dividends (`DIV*`), fees (`FEE`), interest
//! (`INT*`), journals (`JNLC`/`JNLS`), splits, mergers, and so on. Trade
//! fills populate the trade-side optionals; non-trade activities populate
//! `net_amount`/`description`. Amounts are decimal strings, as upstream.
struct AccountActivity {
  std::string id;
  std::string activity_type;  // "FILL"|"CSD"|"CSW"|"DIV"|"FEE"|... (kept raw).
  // Non-trade activities.
  std::optional<std::string> date;        // YYYY-MM-DD.
  std::optional<std::string> net_amount;  // signed decimal string.
  std::optional<std::string> description;
  std::optional<std::string> status;  // "executed"|"correct"|"canceled".
  // Trade activities (FILL / partial_fill).
  std::optional<std::string> transaction_time;  // RFC3339.
  std::optional<std::string> type;              // "fill"|"partial_fill".
  std::optional<std::string> symbol;
  std::optional<std::string> side;
  std::optional<std::string> qty;
  std::optional<std::string> price;
  std::optional<std::string> leaves_qty;
  std::optional<std::string> cum_qty;
  std::optional<std::string> order_id;
};

//! Query parameters for `RestClient::GetAccountActivities`.
struct ActivityParams {
  std::optional<std::string> activity_types;  // comma-separated, e.g. "CSD,CSW,FEE".
  std::optional<std::string> date;            // exact date (YYYY-MM-DD); exclusive with after/until.
  std::optional<std::string> after;           // RFC3339 timestamp.
  std::optional<std::string> until;           // RFC3339 timestamp.
  std::optional<SortDirection> direction;
  std::optional<std::uint32_t> page_size;
  std::optional<std::string> page_token;

  ActivityParams& SetActivityTypes(std::string value) {
    activity_types = std::move(value);
    return *this;
  }
  ActivityParams& SetDate(std::string value) {
    date = std::move(value);
    return *this;
  }
  ActivityParams& SetAfter(std::string value) {
    after = std::move(value);
    return *this;
  }
  ActivityParams& SetUntil(std::string value) {
    until = std::move(value);
    return *this;
  }
  ActivityParams& SetDirection(SortDirection value) {
    direction = value;
    return *this;
  }
  ActivityParams& SetPageSize(std::uint32_t value) {
    page_size = value;
    return *this;
  }
  ActivityParams& SetPageToken(std::string value) {
    page_token = std::move(value);
    return *this;
  }
};

// ── Request builders ────────────────────────────────────────────────────

//! Query parameters for `RestClient::ListOrders`.
struct OrderParams {
  std::optional<OrderQueryStatus> status;
  std::optional<std::uint32_t> limit;
  std::optional<std::string> after;  // RFC3339 timestamp.
  std::optional<std::string> until;  // RFC3339 timestamp.
  std::optional<SortDirection> direction;
  std::optional<bool> nested;
  std::optional<std::string> symbols;  // comma-separated.
  std::optional<OrderSide> side;

  OrderParams& SetStatus(OrderQueryStatus value) {
    status = value;
    return *this;
  }
  OrderParams& SetLimit(std::uint32_t value) {
    limit = value;
    return *this;
  }
  OrderParams& SetAfter(std::string value) {
    after = std::move(value);
    return *this;
  }
  OrderParams& SetUntil(std::string value) {
    until = std::move(value);
    return *this;
  }
  OrderParams& SetDirection(SortDirection value) {
    direction = value;
    return *this;
  }
  OrderParams& SetNested(bool value) {
    nested = value;
    return *this;
  }
  OrderParams& SetSymbols(std::string value) {
    symbols = std::move(value);
    return *this;
  }
  OrderParams& SetSide(OrderSide value) {
    side = value;
    return *this;
  }
};

//! Query parameters for `RestClient::ListAssets`.
struct AssetParams {
  std::optional<std::string> status;       // "active" | "inactive"
  std::optional<std::string> asset_class;  // "us_equity" | "crypto"
  std::optional<std::string> exchange;
};

//! Request body for `RestClient::CreateOrder`. Prefer the static
//! factories (`Market`/`Limit`/`Stop`/`StopLimit`/`TrailingStopPrice`/
//! `TrailingStopPercent`/`Bracket`/`oco`/`oto`) over building one field
//! by field -- mirrors `alpaca-rs`'s `CreateOrderRequest`.
struct CreateOrderRequest {
  std::string symbol;
  std::optional<std::string> qty;       // mutually exclusive with notional.
  std::optional<std::string> notional;  // mutually exclusive with qty.
  OrderSide side = OrderSide::Buy;
  OrderType order_type = OrderType::Market;
  TimeInForce time_in_force = TimeInForce::Day;
  std::optional<std::string> limit_price;
  std::optional<std::string> stop_price;
  std::optional<std::string> trail_price;
  std::optional<std::string> trail_percent;
  std::optional<bool> extended_hours;
  std::optional<std::string> client_order_id;
  std::optional<OrderClass> order_class;
  std::optional<TakeProfit> take_profit;
  std::optional<StopLoss> stop_loss;

  static CreateOrderRequest Market(std::string symbol, OrderSide side, std::string qty);
  static CreateOrderRequest Limit(std::string symbol, OrderSide side, std::string qty, std::string limit_price);
  static CreateOrderRequest Stop(std::string symbol, OrderSide side, std::string qty, std::string stop_price);
  static CreateOrderRequest StopLimit(
      std::string symbol, OrderSide side, std::string qty, std::string stop_price, std::string limit_price);
  static CreateOrderRequest TrailingStopPrice(std::string symbol,
                                              OrderSide side,
                                              std::string qty,
                                              std::string trail_price);
  static CreateOrderRequest TrailingStopPercent(std::string symbol,
                                                OrderSide side,
                                                std::string qty,
                                                std::string trail_percent);
  //! A Bracket order: a primary order plus take-profit/Stop-loss legs
  //! triggered once it fills.
  static CreateOrderRequest Bracket(std::string symbol,
                                    OrderSide side,
                                    std::string qty,
                                    OrderType order_type,
                                    TakeProfit take_profit,
                                    StopLoss stop_loss);

  CreateOrderRequest& SetTimeInForce(TimeInForce value) {
    time_in_force = value;
    return *this;
  }
  CreateOrderRequest& SetExtendedHours(bool value) {
    extended_hours = value;
    return *this;
  }
  CreateOrderRequest& SetClientOrderId(std::string value) {
    client_order_id = std::move(value);
    return *this;
  }
};

//! Request body for `RestClient::ReplaceOrder`.
struct ReplaceOrderRequest {
  std::optional<std::string> qty;
  std::optional<TimeInForce> time_in_force;
  std::optional<std::string> limit_price;
  std::optional<std::string> stop_price;
  std::optional<std::string> trail;
  std::optional<std::string> client_order_id;
};

//! Request body for `RestClient::ClosePosition`. Default-constructed
//! closes the entire position.
struct ClosePositionRequest {
  std::optional<std::string> qty;
  std::optional<std::string> percentage;
};

//! Result entry from `RestClient::CancelAllOrders`.
struct CancelOrderResult {
  std::string id;
  int status = 0;
};

//! Result entry from `RestClient::CloseAllPositions`.
struct ClosePositionResult {
  std::string symbol;
  int status = 0;
};

//! Query parameters shared by `GetBars`/`GetQuotes`/`GetTrades`.
struct MarketDataParams {
  std::optional<std::string> start;      // RFC3339 timestamp.
  std::optional<std::string> end;        // RFC3339 timestamp.
  std::optional<std::string> timeframe;  // bars only, e.g. "1Min", "1Day".
  std::optional<std::string> page_token;
  std::optional<std::uint32_t> limit;
  std::optional<std::string> feed;  // "iex" | "sip" | "otc"
  std::optional<std::string> sort;  // "asc" | "desc"
};

//! One page of `RestClient::GetBars`.
struct BarsPage {
  std::vector<Bar> bars;
  std::string symbol;
  std::optional<std::string> next_page_token;
};

//! One page of `RestClient::GetQuotes`.
struct QuotesPage {
  std::vector<Quote> quotes;
  std::string symbol;
  std::optional<std::string> next_page_token;
};

//! One page of `RestClient::GetTrades`.
struct TradesPage {
  std::vector<Trade> trades;
  std::string symbol;
  std::optional<std::string> next_page_token;
};

//! One image variant attached to a `NewsArticle` (Alpaca returns up to
//! three sizes per article: "thumb", "small", "large").
struct NewsImage {
  std::string size;
  std::string url;
};

//! One article from Alpaca's news API (`GET /v1beta1/news`).
struct NewsArticle {
  std::uint64_t id = 0;
  std::string headline;
  std::string author;
  std::string created_at;  // RFC3339 timestamp.
  std::string updated_at;  // RFC3339 timestamp.
  std::string summary;
  //! Full article body/HTML -- only populated when
  //! `NewsParams::include_content` is `true`.
  std::string content;
  std::string url;
  std::vector<NewsImage> images;
  std::vector<std::string> symbols;  // tickers the article is related to.
  std::string source;                // e.g. "benzinga".
};

//! Query parameters for `RestClient::GetNews`.
struct NewsParams {
  //! Comma-separated tickers to filter by (e.g. "AAPL,MSFT"). Empty
  //! means "all symbols".
  std::optional<std::string> symbols;
  std::optional<std::string> start;    // RFC3339 timestamp.
  std::optional<std::string> end;      // RFC3339 timestamp.
  std::optional<std::uint32_t> limit;  // max 50 per Alpaca's API, defaults to 10.
  std::optional<std::string> sort;     // "asc" | "desc" (default "desc" -- newest first).
  std::optional<std::string> page_token;
  //! Whether to include each article's full `content` body. Defaults to
  //! `false` (summary-only) if unset, matching Alpaca's own default.
  std::optional<bool> include_content;
  //! Exclude articles that end up with no content at all after
  //! `include_content` filtering. Defaults to `false` if unset.
  std::optional<bool> exclude_contentless;
};

//! One page of `RestClient::GetNews`.
struct NewsPage {
  std::vector<NewsArticle> news;
  std::optional<std::string> next_page_token;
};

}  // namespace alpaca
