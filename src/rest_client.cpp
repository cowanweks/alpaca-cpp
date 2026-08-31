#include "alpaca/rest_client.hpp"

#include <httplib.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <iomanip>
#include <memory>
#include <nlohmann/json.hpp>
#include <random>
#include <sstream>
#include <thread>

#include "alpaca/exceptions.hpp"
#include "alpaca/log.hpp"

namespace alpaca {

namespace {

using json = nlohmann::json;

//!
//!
std::string url_encode(const std::string& value) {
  std::ostringstream out;
  out.fill('0');
  out << std::hex;
  for (unsigned char c : value) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out << c;
    } else {
      out << '%' << std::uppercase << std::setw(2) << static_cast<int>(c) << std::nouppercase;
    }
  }
  return out.str();
}

//! Appends `key=value` (URL-encoded) to `query`, prefixing with `?`/`&` as
//! appropriate.
void append_param(std::string& query, const std::string& key, const std::string& value) {
  query += (query.empty() ? '?' : '&');
  query += key;
  query += '=';
  query += url_encode(value);
}

//!
//!
template <typename T>
void append_optional(std::string& query, const std::string& key, const std::optional<T>& value) {
  if (value) {
    std::ostringstream oss;
    oss << *value;
    append_param(query, key, oss.str());
  }
}

//!
//!
void append_optional(std::string& query, const std::string& key, const std::optional<std::string>& value) {
  if (value) append_param(query, key, *value);
}

//!
//!
void append_optional(std::string& query, const std::string& key, const std::optional<bool>& value) {
  if (value) append_param(query, key, *value ? "true" : "false");
}

//! Extracts an Alpaca API error message/code from a JSON error body
//! (`{"code": 40010001, "message": "..."}`), falling back to the raw body
//! text if it isn't in that shape.
[[noreturn]] void throw_api_error(int status, const std::string& body, const std::string& path) {
  try {
    json j = json::parse(body);
    std::string message = j.value("message", body);
    std::optional<int> code;
    if (j.contains("code") && j["code"].is_number_integer()) { code = j["code"].get<int>(); }
    throw HttpResponseError(status, std::move(message), path, code);
  } catch (const json::parse_error&) { throw HttpResponseError(status, body, path); }
}

//! Whether an HTTP status is worth retrying: 429 (rate limited) and any
//! 5xx (transient server-side failure). 4xx other than 429 is a client
//! error that won't succeed on retry.
bool is_retryable_status(int status) { return status == 429 || status >= 500; }

//! Exponential backoff off of `base_delay` (doubling per attempt, capped
//! at 30s), with +/-20% jitter to avoid a thundering herd of retrying
//! callers all firing in lockstep -- same formula as
//! `websocket_client.cpp`'s WS-reconnect `backoff_delay()`.
std::chrono::milliseconds retry_backoff_delay(std::chrono::milliseconds base_delay, std::uint32_t attempt) {
  const std::int64_t base_ms = base_delay.count() > 0 ? base_delay.count() : 500;
  const std::uint32_t exponent = std::min(attempt, 10u);
  const std::int64_t delay_ms = std::min<std::int64_t>(base_ms << exponent, 30000);

  static thread_local std::mt19937 rng{std::random_device{}()};
  std::uniform_real_distribution<double> jitter(0.8, 1.2);
  return std::chrono::milliseconds(static_cast<std::int64_t>(static_cast<double>(delay_ms) * jitter(rng)));
}

//! Runs `perform()` (one `httplib::Client` call), retrying up to
//! `SetMaxRetries` times with exponential backoff on a network-level
//! failure or a retryable HTTP status (429/5xx). Returns the last
//! attempt's `httplib::Result` regardless of outcome -- the caller
//! decides how to turn a still-failing result into an `Exception`.
httplib::Result execute_with_retry(const std::function<httplib::Result()>& perform,
                                   std::uint32_t max_retries,
                                   std::chrono::milliseconds base_delay,
                                   const std::string& description,
                                   ILogReceiver* log_receiver) {
  httplib::Result res;
  for (std::uint32_t attempt = 0;; ++attempt) {
    res = perform();
    const bool network_failure = !res;
    const bool retryable = network_failure || is_retryable_status(res->status);
    if (!retryable || attempt >= max_retries) return res;

    const auto delay = retry_backoff_delay(base_delay, attempt);
    if (log_receiver != nullptr && log_receiver->ShouldLog(LogLevel::Warning)) {
      std::ostringstream oss;
      oss << "RestClient: " << description << " failed ("
          << (network_failure ? httplib::to_string(res.error()) : ("HTTP " + std::to_string(res->status)))
          << "); retrying in " << delay.count() << "ms (attempt " << (attempt + 1) << "/" << max_retries << ")";
      log_receiver->Receive(LogLevel::Warning, oss.str());
    }
    std::this_thread::sleep_for(delay);
  }
}

std::unique_ptr<httplib::Client> make_client(const std::string& base_url, std::chrono::seconds timeout) {
  auto client = std::make_unique<httplib::Client>(base_url);

  client->set_connection_timeout(timeout.count(), 0);
  client->set_read_timeout(timeout.count(), 0);
  client->set_write_timeout(timeout.count(), 0);
  client->set_follow_location(true);
  return client;
}

// ── JSON (de)serialization for alpaca/types.hpp ─────────────────────────
// Kept private to this translation unit (and websocket_client.cpp, which
// defines its own copies of the message-parsing helpers it needs) so the
// public headers stay free of a hard `nlohmann::json` dependency, matching
// `http_client.hpp`/`.cpp`'s convention elsewhere in this codebase.

template <typename T>
std::optional<T> opt(const json& j, const char* key) {
  if (!j.contains(key) || j.at(key).is_null()) return std::nullopt;
  return j.at(key).get<T>();
}

Account parse_account(const json& j) {
  Account a;
  a.id = j.value("id", "");
  a.account_number = j.value("account_number", "");
  a.status = j.value("status", "");
  a.currency = j.value("currency", "");
  a.buying_power = j.value("buying_power", "");
  a.regt_buying_power = j.value("regt_buying_power", "");
  a.cash = j.value("cash", "");
  a.portfolio_value = j.value("portfolio_value", "");
  a.equity = j.value("equity", "");
  a.last_equity = j.value("last_equity", "");
  a.long_market_value = j.value("long_market_value", "");
  a.short_market_value = j.value("short_market_value", "");
  a.initial_margin = j.value("initial_margin", "");
  a.maintenance_margin = j.value("maintenance_margin", "");
  a.multiplier = j.value("multiplier", "");
  a.trading_blocked = j.value("trading_blocked", false);
  a.transfers_blocked = j.value("transfers_blocked", false);
  a.account_blocked = j.value("account_blocked", false);
  a.shorting_enabled = j.value("shorting_enabled", false);
  a.pattern_day_trader = opt<bool>(j, "pattern_day_trader");
  a.daytrade_count = opt<int>(j, "daytrade_count");
  a.created_at = j.value("created_at", "");
  return a;
}

AccountActivity parse_account_activity(const json& j) {
  AccountActivity a;
  a.id = j.value("id", "");
  a.activity_type = j.value("activity_type", "");
  a.date = opt<std::string>(j, "date");
  a.net_amount = opt<std::string>(j, "net_amount");
  a.description = opt<std::string>(j, "description");
  a.status = opt<std::string>(j, "status");
  a.transaction_time = opt<std::string>(j, "transaction_time");
  a.type = opt<std::string>(j, "type");
  a.symbol = opt<std::string>(j, "symbol");
  a.side = opt<std::string>(j, "side");
  a.qty = opt<std::string>(j, "qty");
  a.price = opt<std::string>(j, "price");
  a.leaves_qty = opt<std::string>(j, "leaves_qty");
  a.cum_qty = opt<std::string>(j, "cum_qty");
  a.order_id = opt<std::string>(j, "order_id");
  return a;
}

Asset parse_asset(const json& j) {
  Asset a;
  a.id = j.value("id", "");
  a.asset_class = j.value("class", "");
  a.exchange = j.value("exchange", "");
  a.symbol = j.value("symbol", "");
  a.name = j.value("name", "");
  a.status = j.value("status", "");
  a.tradable = j.value("tradable", false);
  a.marginable = j.value("marginable", false);
  a.shortable = j.value("shortable", false);
  a.easy_to_borrow = j.value("easy_to_borrow", false);
  a.fractionable = j.value("fractionable", false);
  return a;
}

Order parse_order(const json& j) {
  Order o;
  o.id = j.value("id", "");
  o.client_order_id = j.value("client_order_id", "");
  o.created_at = j.value("created_at", "");
  o.updated_at = j.value("updated_at", "");
  o.submitted_at = opt<std::string>(j, "submitted_at");
  o.filled_at = opt<std::string>(j, "filled_at");
  o.expired_at = opt<std::string>(j, "expired_at");
  o.canceled_at = opt<std::string>(j, "canceled_at");
  o.failed_at = opt<std::string>(j, "failed_at");
  o.replaced_at = opt<std::string>(j, "replaced_at");
  o.replaced_by = opt<std::string>(j, "replaced_by");
  o.replaces = opt<std::string>(j, "replaces");
  o.asset_id = j.value("asset_id", "");
  o.symbol = j.value("symbol", "");
  o.asset_class = j.value("asset_class", "");
  o.notional = opt<std::string>(j, "notional");
  o.qty = opt<std::string>(j, "qty");
  o.filled_qty = j.value("filled_qty", "");
  o.filled_avg_price = opt<std::string>(j, "filled_avg_price");
  o.order_class = j.value("order_class", "");
  o.order_type = j.value("order_type", j.value("type", ""));
  o.side = j.value("side", "");
  o.time_in_force = j.value("time_in_force", "");
  o.limit_price = opt<std::string>(j, "limit_price");
  o.stop_price = opt<std::string>(j, "stop_price");
  o.status = j.value("status", "");
  o.extended_hours = j.value("extended_hours", false);
  o.trail_percent = opt<std::string>(j, "trail_percent");
  o.trail_price = opt<std::string>(j, "trail_price");
  o.hwm = opt<std::string>(j, "hwm");
  return o;
}

Position parse_position(const json& j) {
  Position p;
  p.asset_id = j.value("asset_id", "");
  p.symbol = j.value("symbol", "");
  p.exchange = j.value("exchange", "");
  p.asset_class = j.value("asset_class", "");
  p.avg_entry_price = j.value("avg_entry_price", "");
  p.qty = j.value("qty", "");
  p.side = j.value("side", "");
  p.market_value = j.value("market_value", "");
  p.cost_basis = j.value("cost_basis", "");
  p.unrealized_pl = j.value("unrealized_pl", "");
  p.unrealized_plpc = j.value("unrealized_plpc", "");
  p.unrealized_intraday_pl = j.value("unrealized_intraday_pl", "");
  p.unrealized_intraday_plpc = j.value("unrealized_intraday_plpc", "");
  p.current_price = j.value("current_price", "");
  p.lastday_price = j.value("lastday_price", "");
  p.change_today = j.value("change_today", "");
  return p;
}

Bar parse_bar(const json& j) {
  Bar b;
  b.timestamp = j.value("t", "");
  b.open = j.value("o", 0.0);
  b.high = j.value("h", 0.0);
  b.low = j.value("l", 0.0);
  b.close = j.value("c", 0.0);
  b.volume = j.value("v", static_cast<std::uint64_t>(0));
  b.trade_count = opt<std::uint64_t>(j, "n");
  b.vwap = opt<double>(j, "vw");
  return b;
}

Quote parse_quote(const json& j) {
  Quote q;
  q.timestamp = j.value("t", "");
  q.bid_price = j.value("bp", 0.0);
  q.bid_size = j.value("bs", static_cast<std::uint32_t>(0));
  q.ask_price = j.value("ap", 0.0);
  q.ask_size = j.value("as", static_cast<std::uint32_t>(0));
  q.bid_exchange = j.value("bx", "");
  q.ask_exchange = j.value("ax", "");
  return q;
}

Trade parse_trade(const json& j) {
  Trade t;
  t.timestamp = j.value("t", "");
  t.price = j.value("p", 0.0);
  t.size = j.value("s", static_cast<std::uint32_t>(0));
  t.exchange = j.value("x", "");
  if (j.contains("c") && j.at("c").is_array()) { t.conditions = j.at("c").get<std::vector<std::string>>(); }
  t.id = j.value("i", static_cast<std::uint64_t>(0));
  return t;
}

Clock parse_clock(const json& j) {
  Clock c;
  c.timestamp = j.value("timestamp", "");
  c.is_open = j.value("is_open", false);
  c.next_open = j.value("next_open", "");
  c.next_close = j.value("next_close", "");
  return c;
}

Calendar parse_calendar(const json& j) {
  Calendar c;
  c.date = j.value("date", "");
  c.open = j.value("open", "");
  c.close = j.value("close", "");
  return c;
}

NewsArticle parse_news_article(const json& j) {
  NewsArticle n;
  n.id = j.value("id", static_cast<std::uint64_t>(0));
  n.headline = j.value("headline", "");
  n.author = j.value("author", "");
  n.created_at = j.value("created_at", "");
  n.updated_at = j.value("updated_at", "");
  n.summary = j.value("summary", "");
  n.content = j.value("content", "");
  n.url = j.value("url", "");
  n.source = j.value("source", "");
  if (j.contains("symbols") && j.at("symbols").is_array()) {
    n.symbols = j.at("symbols").get<std::vector<std::string>>();
  }
  if (j.contains("images") && j.at("images").is_array()) {
    for (const auto& image : j.at("images")) {
      n.images.push_back(NewsImage{image.value("size", ""), image.value("url", "")});
    }
  }
  return n;
}

json order_request_to_json(const CreateOrderRequest& req) {
  json j;
  j["symbol"] = req.symbol;
  if (req.qty) j["qty"] = *req.qty;
  if (req.notional) j["notional"] = *req.notional;
  j["side"] = ToString(req.side);
  j["type"] = ToString(req.order_type);
  j["time_in_force"] = ToString(req.time_in_force);
  if (req.limit_price) j["limit_price"] = *req.limit_price;
  if (req.stop_price) j["stop_price"] = *req.stop_price;
  if (req.trail_price) j["trail_price"] = *req.trail_price;
  if (req.trail_percent) j["trail_percent"] = *req.trail_percent;
  if (req.extended_hours) j["extended_hours"] = *req.extended_hours;
  if (req.client_order_id) j["client_order_id"] = *req.client_order_id;
  if (req.order_class) j["order_class"] = ToString(*req.order_class);
  if (req.take_profit) j["take_profit"] = json{{"limit_price", req.take_profit->limit_price}};
  if (req.stop_loss) {
    json sl{{"stop_price", req.stop_loss->stop_price}};
    if (req.stop_loss->limit_price) sl["limit_price"] = *req.stop_loss->limit_price;
    j["stop_loss"] = sl;
  }
  return j;
}

}  // namespace

//
// RestClient::Builder
//

RestClient::Builder& RestClient::Builder::SetApiKeyId(std::string value) {
  config_.api_key_id = std::move(value);
  return *this;
}

RestClient::Builder& RestClient::Builder::SetApiSecretKey(std::string value) {
  config_.api_secret_key = std::move(value);
  return *this;
}

RestClient::Builder& RestClient::Builder::SetEnvironment(Environment value) {
  config_.environment = value;
  return *this;
}

RestClient::Builder& RestClient::Builder::SetTimeout(std::chrono::seconds value) {
  config_.timeout = value;
  return *this;
}

RestClient::Builder& RestClient::Builder::SetMaxRetries(std::uint32_t value) {
  config_.max_retries = value;
  return *this;
}

RestClient::Builder& RestClient::Builder::SetRetryBaseDelay(std::chrono::milliseconds value) {
  config_.retry_base_delay = value;
  return *this;
}

RestClient::Builder& RestClient::Builder::SetKeyFromEnv() {
  if (const char* key = std::getenv("APCA_API_KEY_ID")) config_.api_key_id = key;
  if (const char* secret = std::getenv("APCA_API_SECRET_KEY")) config_.api_secret_key = secret;
  if (const char* env = std::getenv("APCA_API_ENVIRONMENT")) {
    std::string value(env);
    config_.environment = (value == "live" || value == "LIVE") ? Environment::Live : Environment::Paper;
  }
  return *this;
}

RestClient::Builder& RestClient::Builder::SetLogReceiver(ILogReceiver* value) {
  log_receiver_ = value != nullptr ? value : ILogReceiver::Default();
  return *this;
}

std::unique_ptr<RestClient> RestClient::Builder::Build() {
  if (config_.api_key_id.empty() || config_.api_secret_key.empty()) {
    throw InvalidArgumentError("RestClient requires SetApiKeyId and SetApiSecretKey");
  }
  return std::make_unique<RestClient>(std::move(config_), log_receiver_);
}

//
// RestClient
//

RestClient::RestClient(Config config) : RestClient(std::move(config), ILogReceiver::Default()) {}

RestClient::RestClient(Config config, ILogReceiver* log_receiver)
    : config_(std::move(config)), log_receiver_(log_receiver != nullptr ? log_receiver : ILogReceiver::Default()) {
  const std::string base_url = config_.base_url_override.value_or(TradingBaseUrl(config_.environment));
  const std::string data_url = config_.data_url_override.value_or(MarketDataBaseUrl());
  trading_client_ = make_client(base_url, config_.timeout);
  data_client_ = make_client(data_url, config_.timeout);
  if (log_receiver_->ShouldLog(LogLevel::Debug)) {
    log_receiver_->Receive(LogLevel::Debug,
                           "RestClient: trading=" + base_url + ", data=" + data_url +
                               ", environment=" + (config_.environment == Environment::Live ? "live" : "paper"));
  }
}

RestClient::~RestClient() = default;

std::string RestClient::get(httplib::Client& client, const std::string& path, const std::string& query) {
  httplib::Headers headers{
      {"APCA-API-KEY-ID", config_.api_key_id},
      {"APCA-API-SECRET-KEY", config_.api_secret_key},
  };
  auto res = execute_with_retry([&] { return client.Get(path + query, headers); },
                                config_.max_retries,
                                config_.retry_base_delay,
                                "GET " + path,
                                log_receiver_);
  if (!res) {
    throw HttpRequestError("no response for GET " + path + " (" + httplib::to_string(res.error()) + ")", path);
  }
  if (res->status < 200 || res->status >= 300) throw_api_error(res->status, res->body, path);
  return res->body;
}

std::string RestClient::post(httplib::Client& client, const std::string& path, const std::string& json_body) {
  httplib::Headers headers{
      {"APCA-API-KEY-ID", config_.api_key_id},
      {"APCA-API-SECRET-KEY", config_.api_secret_key},
  };
  auto res = execute_with_retry([&] { return client.Post(path, headers, json_body, "application/json"); },
                                config_.max_retries,
                                config_.retry_base_delay,
                                "POST " + path,
                                log_receiver_);
  if (!res) {
    throw HttpRequestError("no response for POST " + path + " (" + httplib::to_string(res.error()) + ")", path);
  }
  if (res->status < 200 || res->status >= 300) throw_api_error(res->status, res->body, path);
  return res->body;
}

std::string RestClient::patch(httplib::Client& client, const std::string& path, const std::string& json_body) {
  httplib::Headers headers{
      {"APCA-API-KEY-ID", config_.api_key_id},
      {"APCA-API-SECRET-KEY", config_.api_secret_key},
  };
  auto res = execute_with_retry([&] { return client.Patch(path, headers, json_body, "application/json"); },
                                config_.max_retries,
                                config_.retry_base_delay,
                                "PATCH " + path,
                                log_receiver_);
  if (!res) {
    throw HttpRequestError("no response for PATCH " + path + " (" + httplib::to_string(res.error()) + ")", path);
  }
  if (res->status < 200 || res->status >= 300) throw_api_error(res->status, res->body, path);
  return res->body;
}

std::string RestClient::del(httplib::Client& client, const std::string& path, const std::string& query) {
  httplib::Headers headers{
      {"APCA-API-KEY-ID", config_.api_key_id},
      {"APCA-API-SECRET-KEY", config_.api_secret_key},
  };
  auto res = execute_with_retry([&] { return client.Delete(path + query, headers); },
                                config_.max_retries,
                                config_.retry_base_delay,
                                "DELETE " + path,
                                log_receiver_);
  if (!res) {
    throw HttpRequestError("no response for DELETE " + path + " (" + httplib::to_string(res.error()) + ")", path);
  }
  if (res->status < 200 || res->status >= 300) throw_api_error(res->status, res->body, path);
  return res->body;
}

// ── Account ──────────────────────────────────────────────────────────

Account RestClient::GetAccount() { return parse_account(json::parse(get(*trading_client_, "/v2/account"))); }

std::vector<AccountActivity> RestClient::GetAccountActivities(const ActivityParams& params) {
  std::string query;
  append_optional(query, "activity_types", params.activity_types);
  append_optional(query, "date", params.date);
  append_optional(query, "after", params.after);
  append_optional(query, "until", params.until);
  if (params.direction) append_param(query, "direction", ToString(*params.direction));
  append_optional(query, "page_size", params.page_size);
  append_optional(query, "page_token", params.page_token);
  json j = json::parse(get(*trading_client_, "/v2/account/activities", query));
  std::vector<AccountActivity> out;
  for (const auto& item : j) out.push_back(parse_account_activity(item));
  return out;
}

// ── Assets ───────────────────────────────────────────────────────────

std::vector<Asset> RestClient::ListAssets(const AssetParams& params) {
  std::string query;
  append_optional(query, "status", params.status);
  append_optional(query, "asset_class", params.asset_class);
  append_optional(query, "exchange", params.exchange);
  json j = json::parse(get(*trading_client_, "/v2/assets", query));
  std::vector<Asset> out;
  for (const auto& item : j) out.push_back(parse_asset(item));
  return out;
}

Asset RestClient::GetAsset(const std::string& asset_id_or_symbol) {
  return parse_asset(json::parse(get(*trading_client_, "/v2/assets/" + asset_id_or_symbol)));
}

// ── Orders ───────────────────────────────────────────────────────────

std::vector<Order> RestClient::ListOrders(const OrderParams& params) {
  std::string query;
  if (params.status) append_param(query, "status", ToString(*params.status));
  append_optional(query, "limit", params.limit);
  append_optional(query, "after", params.after);
  append_optional(query, "until", params.until);
  if (params.direction) append_param(query, "direction", ToString(*params.direction));
  append_optional(query, "nested", params.nested);
  append_optional(query, "symbols", params.symbols);
  if (params.side) append_param(query, "side", ToString(*params.side));
  json j = json::parse(get(*trading_client_, "/v2/orders", query));
  std::vector<Order> out;
  for (const auto& item : j) out.push_back(parse_order(item));
  return out;
}

Order RestClient::CreateOrder(const CreateOrderRequest& request) {
  return parse_order(json::parse(post(*trading_client_, "/v2/orders", order_request_to_json(request).dump())));
}

Order RestClient::GetOrder(const std::string& order_id) {
  return parse_order(json::parse(get(*trading_client_, "/v2/orders/" + order_id)));
}

Order RestClient::GetOrderByClientId(const std::string& client_order_id) {
  std::string query;
  append_param(query, "client_order_id", client_order_id);
  return parse_order(json::parse(get(*trading_client_, "/v2/orders:by_client_order_id", query)));
}

Order RestClient::ReplaceOrder(const std::string& order_id, const ReplaceOrderRequest& request) {
  json j;
  if (request.qty) j["qty"] = *request.qty;
  if (request.time_in_force) j["time_in_force"] = ToString(*request.time_in_force);
  if (request.limit_price) j["limit_price"] = *request.limit_price;
  if (request.stop_price) j["stop_price"] = *request.stop_price;
  if (request.trail) j["trail"] = *request.trail;
  if (request.client_order_id) j["client_order_id"] = *request.client_order_id;
  return parse_order(json::parse(patch(*trading_client_, "/v2/orders/" + order_id, j.dump())));
}

void RestClient::CancelOrder(const std::string& order_id) { del(*trading_client_, "/v2/orders/" + order_id); }

std::vector<CancelOrderResult> RestClient::CancelAllOrders() {
  json j = json::parse(del(*trading_client_, "/v2/orders"));
  std::vector<CancelOrderResult> out;
  for (const auto& item : j) {
    CancelOrderResult r;
    r.id = item.value("id", "");
    r.status = item.value("status", 0);
    out.push_back(r);
  }
  return out;
}

// ── Positions ────────────────────────────────────────────────────────

std::vector<Position> RestClient::ListPositions() {
  json j = json::parse(get(*trading_client_, "/v2/positions"));
  std::vector<Position> out;
  for (const auto& item : j) out.push_back(parse_position(item));
  return out;
}

Position RestClient::GetPosition(const std::string& symbol_or_asset_id) {
  return parse_position(json::parse(get(*trading_client_, "/v2/positions/" + symbol_or_asset_id)));
}

Position RestClient::ClosePosition(const std::string& symbol_or_asset_id, const ClosePositionRequest& request) {
  std::string query;
  append_optional(query, "qty", request.qty);
  append_optional(query, "percentage", request.percentage);
  return parse_position(json::parse(del(*trading_client_, "/v2/positions/" + symbol_or_asset_id, query)));
}

std::vector<ClosePositionResult> RestClient::CloseAllPositions(bool cancel_orders) {
  std::string query;
  append_param(query, "cancel_orders", cancel_orders ? "true" : "false");
  json j = json::parse(del(*trading_client_, "/v2/positions", query));
  std::vector<ClosePositionResult> out;
  for (const auto& item : j) {
    ClosePositionResult r;
    r.symbol = item.value("symbol", "");
    r.status = item.value("status", 0);
    out.push_back(r);
  }
  return out;
}

// ── Market data ──────────────────────────────────────────────────────

namespace {

std::string market_data_query(const MarketDataParams& params) {
  std::string query;
  append_optional(query, "start", params.start);
  append_optional(query, "end", params.end);
  append_optional(query, "timeframe", params.timeframe);
  append_optional(query, "page_token", params.page_token);
  append_optional(query, "limit", params.limit);
  append_optional(query, "feed", params.feed);
  append_optional(query, "sort", params.sort);
  return query;
}

}  // namespace

BarsPage RestClient::GetBars(const std::string& symbol, const MarketDataParams& params) {
  json j = json::parse(get(*data_client_, "/v2/stocks/" + symbol + "/bars", market_data_query(params)));
  BarsPage page;
  page.symbol = j.value("symbol", symbol);
  if (j.contains("bars")) {
    for (const auto& item : j.at("bars")) page.bars.push_back(parse_bar(item));
  }
  page.next_page_token = opt<std::string>(j, "next_page_token");
  return page;
}

BarsPage RestClient::GetCryptoBars(const std::string& symbol, const MarketDataParams& params) {
  // Crypto bars live on a different endpoint family (v1beta3) than stocks,
  // with pair symbols ("BTC/USD") passed as a query param, and bars keyed
  // by symbol in the response.
  std::string query = market_data_query(params);
  append_param(query, "symbols", symbol);
  json j = json::parse(get(*data_client_, "/v1beta3/crypto/us/bars", query));
  BarsPage page;
  page.symbol = symbol;
  if (j.contains("bars") && j.at("bars").contains(symbol)) {
    for (const auto& item : j.at("bars").at(symbol)) page.bars.push_back(parse_bar(item));
  }
  page.next_page_token = opt<std::string>(j, "next_page_token");
  return page;
}

QuotesPage RestClient::GetQuotes(const std::string& symbol, const MarketDataParams& params) {
  json j = json::parse(get(*data_client_, "/v2/stocks/" + symbol + "/quotes", market_data_query(params)));
  QuotesPage page;
  page.symbol = j.value("symbol", symbol);
  if (j.contains("quotes")) {
    for (const auto& item : j.at("quotes")) page.quotes.push_back(parse_quote(item));
  }
  page.next_page_token = opt<std::string>(j, "next_page_token");
  return page;
}

TradesPage RestClient::GetTrades(const std::string& symbol, const MarketDataParams& params) {
  json j = json::parse(get(*data_client_, "/v2/stocks/" + symbol + "/trades", market_data_query(params)));
  TradesPage page;
  page.symbol = j.value("symbol", symbol);
  if (j.contains("trades")) {
    for (const auto& item : j.at("trades")) page.trades.push_back(parse_trade(item));
  }
  page.next_page_token = opt<std::string>(j, "next_page_token");
  return page;
}

Bar RestClient::GetLatestBar(const std::string& symbol, const std::string& feed) {
  std::string query;
  if (!feed.empty()) append_param(query, "feed", feed);
  json j = json::parse(get(*data_client_, "/v2/stocks/" + symbol + "/bars/latest", query));
  return parse_bar(j.at("bar"));
}

Quote RestClient::GetLatestQuote(const std::string& symbol, const std::string& feed) {
  std::string query;
  if (!feed.empty()) append_param(query, "feed", feed);
  json j = json::parse(get(*data_client_, "/v2/stocks/" + symbol + "/quotes/latest", query));
  return parse_quote(j.at("quote"));
}

Trade RestClient::GetLatestTrade(const std::string& symbol, const std::string& feed) {
  std::string query;
  if (!feed.empty()) append_param(query, "feed", feed);
  json j = json::parse(get(*data_client_, "/v2/stocks/" + symbol + "/trades/latest", query));
  return parse_trade(j.at("trade"));
}

// ── Clock / calendar ─────────────────────────────────────────────────

Clock RestClient::GetClock() { return parse_clock(json::parse(get(*trading_client_, "/v2/clock"))); }

std::vector<Calendar> RestClient::GetCalendar(const std::string& start, const std::string& end) {
  std::string query;
  if (!start.empty()) append_param(query, "start", start);
  if (!end.empty()) append_param(query, "end", end);
  json j = json::parse(get(*trading_client_, "/v2/calendar", query));
  std::vector<Calendar> out;
  for (const auto& item : j) out.push_back(parse_calendar(item));
  return out;
}

// ── News ─────────────────────────────────────────────────────────────

NewsPage RestClient::GetNews(const NewsParams& params) {
  std::string query;
  append_optional(query, "symbols", params.symbols);
  append_optional(query, "start", params.start);
  append_optional(query, "end", params.end);
  append_optional(query, "limit", params.limit);
  append_optional(query, "sort", params.sort);
  append_optional(query, "page_token", params.page_token);
  append_optional(query, "include_content", params.include_content);
  append_optional(query, "exclude_contentless", params.exclude_contentless);

  // News is served from the Market-data host (`data.alpaca.markets`),
  // same as bars/quotes/trades, but under the `/v1beta1` API version
  // rather than `/v2`.
  json j = json::parse(get(*data_client_, "/v1beta1/news", query));
  NewsPage page;
  if (j.contains("news")) {
    for (const auto& item : j.at("news")) page.news.push_back(parse_news_article(item));
  }
  page.next_page_token = opt<std::string>(j, "next_page_token");
  return page;
}

}  // namespace alpaca
