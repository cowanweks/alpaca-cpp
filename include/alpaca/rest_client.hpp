#pragma once

// REST client for Alpaca's Trading API + Market Data API -- a C++ port of
// `alpaca-rs`'s `alpaca-http::client::AlpacaHttpClient` +
// `alpaca-http::endpoints`, scoped to the subset this port covers (see
// `alpaca/types.hpp`'s file header). Construct via `RestClient::Builder()`,
// following the same "construct once, share" builder-pattern convention as
// every plugin in `hft-engine/core`.
//
// Auth is the simple header-based scheme Alpaca's REST API actually uses
// (`APCA-API-KEY-ID`/`APCA-API-SECRET-KEY` headers) -- despite
// `alpaca-base::auth::Credentials` also defining an HMAC `sign_request()`
// method, `alpaca-rs`'s own `build_headers()` never calls it, so it's not
// ported here either.
//
// Every method throws `alpaca::Exception` on failure (network error,
// non-2xx response, or JSON parse failure) rather than returning a
// `Result`/`std::expected`, matching `ctrader_cpp`'s convention.

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "alpaca/config.hpp"
#include "alpaca/log.hpp"
#include "alpaca/types.hpp"

namespace httplib {
class Client;
}  // namespace httplib

namespace alpaca {

class RestClient {
 public:
  class Builder {
   public:
    Builder& SetApiKeyId(std::string value);
    Builder& SetApiSecretKey(std::string value);
    Builder& SetEnvironment(Environment value);
    Builder& SetTimeout(std::chrono::seconds value);
    //! Number of retries for a request that fails with a
    //! network-level error or an HTTP 5xx/429 response. `0`
    //! disables retries. Defaults to `Config::SetMaxRetries`
    //! (3).
    Builder& SetMaxRetries(std::uint32_t value);
    //! Base backoff delay before the first retry; doubles
    //! per subsequent attempt (capped, jittered). Defaults to
    //! `Config::SetRetryBaseDelay` (500ms).
    Builder& SetRetryBaseDelay(std::chrono::milliseconds value);
    //! Reads `APCA_API_KEY_ID`/`APCA_API_SECRET_KEY` env vars,
    //! and `APCA_API_ENVIRONMENT` (`"paper"`|`"live"`,
    //! defaulting to paper if unset/unrecognized).
    Builder& SetKeyFromEnv();
    Builder& SetLogReceiver(ILogReceiver* value);

    std::unique_ptr<RestClient> Build();

   private:
    Config config_;
    ILogReceiver* log_receiver_ = ILogReceiver::Default();
  };

  explicit RestClient(Config config);
  RestClient(Config config, ILogReceiver* log_receiver);
  ~RestClient();

  RestClient(const RestClient&) = delete;
  RestClient& operator=(const RestClient&) = delete;

  // ── Account ──────────────────────────────────────────────────
  Account GetAccount();
  //! `GET /v2/account/activities`. Trade fills plus every non-trade
  //! account event (deposits, withdrawals, dividends, fees, interest,
  //! journals, ...) -- see `AccountActivity`. Paginated via
  //! `ActivityParams::page_token` (pass the last returned `id`).
  std::vector<AccountActivity> GetAccountActivities(const ActivityParams& params = {});

  // ── Assets ───────────────────────────────────────────────────
  std::vector<Asset> ListAssets(const AssetParams& params = {});
  Asset GetAsset(const std::string& asset_id_or_symbol);

  // ── Orders ───────────────────────────────────────────────────
  std::vector<Order> ListOrders(const OrderParams& params = {});
  Order CreateOrder(const CreateOrderRequest& request);
  Order GetOrder(const std::string& order_id);
  Order GetOrderByClientId(const std::string& client_order_id);
  Order ReplaceOrder(const std::string& order_id, const ReplaceOrderRequest& request);
  void CancelOrder(const std::string& order_id);
  std::vector<CancelOrderResult> CancelAllOrders();

  // ── Positions ────────────────────────────────────────────────
  std::vector<Position> ListPositions();
  Position GetPosition(const std::string& symbol_or_asset_id);
  Position ClosePosition(const std::string& symbol_or_asset_id, const ClosePositionRequest& request = {});
  std::vector<ClosePositionResult> CloseAllPositions(bool cancel_orders = false);

  // ── Market data ──────────────────────────────────────────────
  BarsPage GetBars(const std::string& symbol, const MarketDataParams& params = {});
  //! `GET /v1beta3/crypto/us/bars`. Crypto historical bars; `symbol` is
  //! the pair form ("BTC/USD"). Paginated like `GetBars`.
  BarsPage GetCryptoBars(const std::string& symbol, const MarketDataParams& params = {});
  QuotesPage GetQuotes(const std::string& symbol, const MarketDataParams& params = {});
  TradesPage GetTrades(const std::string& symbol, const MarketDataParams& params = {});
  Bar GetLatestBar(const std::string& symbol, const std::string& feed = "");
  Quote GetLatestQuote(const std::string& symbol, const std::string& feed = "");
  Trade GetLatestTrade(const std::string& symbol, const std::string& feed = "");

  // ── Clock / calendar ─────────────────────────────────────────
  Clock GetClock();
  std::vector<Calendar> GetCalendar(const std::string& start = "", const std::string& end = "");

  // ── News ─────────────────────────────────────────────────────
  //! `GET /v1beta1/news`. Historical + recent news articles,
  //! optionally filtered by `NewsParams::symbols`. Paginated like
  //! `GetBars`/`GetQuotes`/`GetTrades` -- pass the returned
  //! `NewsPage::next_page_token` back in as `NewsParams::page_token`
  //! to fetch the next page.
  NewsPage GetNews(const NewsParams& params = {});

 private:
  std::string get(httplib::Client& client, const std::string& path, const std::string& query = "");
  std::string post(httplib::Client& client, const std::string& path, const std::string& json_body);
  std::string patch(httplib::Client& client, const std::string& path, const std::string& json_body);
  std::string del(httplib::Client& client, const std::string& path, const std::string& query = "");

  Config config_;
  ILogReceiver* log_receiver_;
  std::unique_ptr<httplib::Client> trading_client_;
  std::unique_ptr<httplib::Client> data_client_;

};  // class RestClient

}  // namespace alpaca
