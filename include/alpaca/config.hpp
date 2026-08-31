#pragma once

// Connection/auth configuration shared by `alpaca::RestClient` and
// `alpaca::WebSocketClient` -- a port of `alpaca-rs`'s
// `alpaca-base::types::Environment` plus `alpaca-base::auth::Credentials`.

#include <chrono>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>

namespace alpaca {

//! The two Alpaca trading environments. Determines which REST/WebSocket
//! hosts requests are sent to; each API key is only valid against its own
//! environment.
enum class Environment { Paper, Live };
const char* ToString(Environment environment);
std::ostream& operator<<(std::ostream& stream, Environment environment);

//! REST base URL (account/orders/positions/assets/clock/calendar).
std::string TradingBaseUrl(Environment environment);

//! REST base URL for historical market data (bars/quotes/trades).
//! Identical for both environments -- Alpaca serves market data from one
//! host regardless of paper/live.
std::string MarketDataBaseUrl();

//! WebSocket URL for the trading-updates stream (order fills, etc.).
std::string TradingStreamUrl(Environment environment);

//! Which upstream market-data feed to Subscribe to over the market-data
//! WebSocket stream. IEX is available on both a free and paid Alpaca plan;
//! SIP (full consolidated tape) requires a paid subscription. Crypto is
//! the US crypto stream (v1beta3) -- symbols use the pair form "BTC/USD".
enum class DataFeed { Iex, Sip, Crypto };
const char* ToString(DataFeed feed);
std::ostream& operator<<(std::ostream& stream, DataFeed feed);

//! WebSocket URL for the real-time market-data stream
//! (`wss://stream.data.alpaca.markets/v2/<feed>`, or
//! `/v1beta3/crypto/us` for `DataFeed::Crypto`).
std::string MarketDataStreamUrl(DataFeed feed);

//! Connection/auth settings for `RestClient`/`WebSocketClient`.
struct Config {
  //! `APCA-API-KEY-ID` / the WebSocket auth frame's `"key"`.
  std::string api_key_id;
  //! `APCA-API-SECRET-KEY` / the WebSocket auth frame's `"secret"`.
  std::string api_secret_key;

  Environment environment = Environment::Paper;

  //! Per-request timeout for `RestClient`, and the connect+auth(+
  //! subscribe) handshake timeout for `WebSocketClient`.
  std::chrono::seconds timeout{30};

  //! Number of retry attempts `RestClient` makes for a request that
  //! fails with a network-level error or an HTTP 5xx/429 response,
  //! before giving up and throwing. `0` disables retries entirely. Each
  //! retry waits with exponential backoff (see `retry_base_delay`).
  std::uint32_t max_retries = 3;

  //! Base delay before the first retry; doubles for each subsequent
  //! attempt (capped at 30s), with jitter -- mirrors
  //! `alpaca_cpp`'s WebSocket reconnect backoff formula (see
  //! `websocket_client.cpp`'s `backoff_delay()`).
  std::chrono::milliseconds retry_base_delay{500};

  //! Overrides `TradingBaseUrl(environment)` -- for testing against a
  //! mock server, mainly.
  std::optional<std::string> base_url_override;
  //! Overrides `MarketDataBaseUrl()`.
  std::optional<std::string> data_url_override;
};

}  // namespace alpaca
