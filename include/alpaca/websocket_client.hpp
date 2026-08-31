#pragma once

// Real-time WebSocket streams for Alpaca's Trading API + Market Data API --
// a C++ port of the (relevant subset of) `alpaca-rs`'s
// `alpaca-websocket::client`/`streams`/`messages` modules. Two separate
// client classes are exposed rather than one unified type, since the two
// streams have different auth handshakes, message shapes, and lifecycles
// (see the "Alpaca WebSocket wire protocol" notes below) -- this mirrors
// how `alpaca-rs` itself models them as `MarketDataStream`/`TradingStream`.
//
// Unlike `alpaca-rs` (whose public `send_subscription()`/
// `send_unsubscription()` are unimplemented stubs -- only the one-shot
// Connect-time Subscribe actually works upstream), `MarketDataStream` here
// supports live (re)subscription after Connect, matching the precedent set
// by `ctrader::Client::subscribe_spots()`/`unsubscribe_spots()`.
//
// Wire protocol (confirmed against `alpaca-rs`'s actual client.rs, not just
// its type definitions):
//   Market data: Connect -> receive server-hello frame -> send
//     {"action":"auth","key":...,"secret":...} -> receive ok frame -> send
//     {"action":"Subscribe","trades":[...],"quotes":[...],"bars":[...]} ->
//     receive ok frame -> thereafter, incoming frames are JSON arrays of
//     objects tagged by "T" ("t"=trade, "q"=quote, "b"=bar).
//   Trading updates: Connect -> send auth directly (no server-hello) ->
//     receive ok frame (either the unified `{"T":"success",...}` shape or
//     the legacy `{"stream":"authorization","data":{"status":"authorized"}}`
//     shape) -> done, no Subscribe frame. Incoming order-update frames may
//     be either `{"T":"trade_updates",...}` or
//     `{"stream":"trade_updates","data":{...}}` -- both handled.
//
// Every method may throw `alpaca::Exception` (network failure, timeout,
// or a `{"T":"error",...}` frame from the server).

// Reconnect behavior (both `MarketDataStream` and `TradingStream`): if the
// underlying WebSocket connection drops for any reason other than an
// explicit `Disconnect()`, a background thread automatically retries the
// full Connect+auth(+Subscribe) handshake with exponential backoff
// (`Builder::SetReconnectTime()` as the base delay, doubling per attempt up
// to a 300s cap, +/-20% jitter -- the same formula `ctrader_cpp`'s
// `Client` uses), up to `Builder::SetMaxReconnectAttempts()` tries (0 =
// unlimited) before giving up. `MarketDataStream` additionally restores
// its prior trade/quote/bar subscriptions once reconnected. `IsConnected()`
// reports `false` for the whole outage/backoff/retry window, mirroring
// `ctrader::Client::IsConnected()` -- callers polling it (see
// `market_feed`'s `CTraderPlugin::is_healthy()` usage) should expect brief
// `false` windows during a transient blip, not just a permanent failure.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "alpaca/config.hpp"
#include "alpaca/log.hpp"
#include "alpaca/types.hpp"

namespace alpaca::detail {
class Transport;
}  // namespace alpaca::detail

namespace alpaca {

class RestClient;  // forward-declared: only used (lazily) by
                   // `MarketDataStream`'s idle/Market-status watchdog --
                   // see `OnMarketStatus()`'s docs.

/// A small thread-safe multi-subscriber callback registry. Every
/// registered callback is invoked, in registration order, on whichever
/// thread calls `dispatch()` (in this library, always the WebSocket I/O
/// thread) -- callbacks must not block or call back into the stream
/// client synchronously.
template <typename T>
class CallbackList {
 public:
  using Callback = std::function<void(const T&)>;
  using Id = std::uint64_t;

  Id Subscribe(Callback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    const Id id = next_id_++;
    callbacks_.emplace_back(id, std::move(callback));
    return id;
  }

  void Unsubscribe(Id id) {
    std::lock_guard<std::mutex> lock(mutex_);
    callbacks_.erase(
        std::remove_if(callbacks_.begin(), callbacks_.end(), [id](const auto& entry) { return entry.first == id; }),
        callbacks_.end());
  }

  void Dispatch(const T& value) const {
    std::vector<Callback> snapshot;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      snapshot.reserve(callbacks_.size());
      for (const auto& [id, cb] : callbacks_) snapshot.push_back(cb);
    }
    for (const auto& cb : snapshot) cb(value);
  }

 private:
  mutable std::mutex mutex_;
  std::vector<std::pair<Id, Callback>> callbacks_;
  Id next_id_ = 0;
};

//! Real-time trades/quotes/bars for stock symbols
//! (`wss://stream.data.alpaca.markets/v2/<SetFeed>`).
class MarketDataStream {
 public:
  class Builder {
   public:
    Builder& SetApiKeyId(std::string value);
    Builder& SetApiSecretKey(std::string value);
    Builder& SetFeed(DataFeed value);
    Builder& SetTimeout(std::chrono::seconds value);
    //! Base backoff delay before the first auto-reconnect
    //! attempt after an unexpected Disconnect; doubles per
    //! subsequent attempt (capped, jittered). Defaults to 5s.
    Builder& SetReconnectTime(std::chrono::seconds value);
    //! Maximum number of auto-reconnect attempts before
    //! giving up (`Disconnect()`s permanently). `0` means
    //! unlimited. Defaults to 100.
    Builder& SetMaxReconnectAttempts(std::uint32_t value);
    //! How long to wait, after connecting or after the most
    //! recently received trade/quote/bar, without receiving
    //! *any* further data before checking (via Alpaca's REST
    //! `/v2/clock` endpoint) whether the Market is simply
    //! closed -- rather than leaving the caller staring at
    //! silence wondering if the stream is broken. Only takes
    //! effect once at least one symbol is subscribed. Set to
    //! `std::chrono::seconds::zero()` to disable this check
    //! entirely. Defaults to 30s. See `OnMarketStatus()`.
    Builder& SetIdleTimeout(std::chrono::seconds value);
    //! Which Alpaca environment's REST API to query for the
    //! idle/Market-status check above (paper vs. live use the
    //! same `/v2/clock` data, so this rarely matters, but
    //! must match an account that `SetApiKeyId`/
    //! `SetApiSecretKey` are valid for). Defaults to `Paper`.
    Builder& SetStatusEnvironment(Environment value);
    //! Optional cooperative-cancellation flag: if non-null,
    //! `Connect()` (and any of its automatic initial-Connect
    //! retries -- see `ConnectWithRetry()`) polls it every
    //! ~100ms and aborts promptly (throwing `alpaca::Exception`,
    //! kind `General`) once it becomes `true`, instead of
    //! blocking through a potentially long backoff delay. Point
    //! it at the same shutdown flag your `SIGINT`/`SIGTERM`
    //! handler sets so Ctrl-C during a stalled/retrying
    //! Connect exits promptly. Not stored beyond `Connect()`
    //! returning; must outlive that call.
    Builder& SetAbortFlag(const std::atomic<bool>* flag);
    //! Reads `APCA_API_KEY_ID`/`APCA_API_SECRET_KEY` env vars.
    Builder& SetKeyFromEnv();
    Builder& SetLogReceiver(ILogReceiver* value);

    //! Connects and completes the auth handshake, blocking
    //! until ready or `timeout` elapses. Throws
    //! `alpaca::Exception` on failure.
    std::unique_ptr<MarketDataStream> Build();

   private:
    std::string api_key_id_;
    std::string api_secret_key_;
    DataFeed feed_ = DataFeed::Iex;
    std::chrono::seconds timeout_{15};
    std::chrono::seconds reconnect_time_{20};
    std::uint32_t max_reconnect_attempts_ = 100;
    std::chrono::seconds idle_timeout_{30};
    Environment status_environment_ = Environment::Paper;
    const std::atomic<bool>* abort_flag_ = nullptr;
    ILogReceiver* log_receiver_ = ILogReceiver::Default();
  };  // class Builder

  ~MarketDataStream();

  MarketDataStream(const MarketDataStream&) = delete;
  MarketDataStream& operator=(const MarketDataStream&) = delete;

  bool IsConnected() const;
  //! Gracefully closes the connection and stops the background I/O
  //! thread. Safe to call multiple times.
  void Disconnect();

  //! (Re)subscribes to the given symbols for the requested channels.
  //! Any of the three vectors may be empty. Additive: calling this
  //! again adds to, rather than replaces, the current subscription
  //! set for each channel.
  void Subscribe(const std::vector<std::string>& trades,
                 const std::vector<std::string>& quotes,
                 const std::vector<std::string>& bars);
  void Unsubscribe(const std::vector<std::string>& trades,
                   const std::vector<std::string>& quotes,
                   const std::vector<std::string>& bars);

  // ── Event callbacks ──────────────────────────────────────────
  // Invoked on the internal WebSocket I/O thread; must not block.
  // Each returns a subscription id usable with the matching
  // `remove_*_callback`.

  CallbackList<Trade>::Id OnTrade(std::function<void(const Trade&)> callback);
  CallbackList<Quote>::Id OnQuote(std::function<void(const Quote&)> callback);
  CallbackList<Bar>::Id OnBar(std::function<void(const Bar&)> callback);
  //! Invoked (on a background watchdog thread, not the WebSocket
  //! I/O thread) whenever the idle-timeout check (see
  //! `Builder::SetIdleTimeout()`) fires -- i.e. no trade/quote/bar has
  //! arrived for `SetIdleTimeout` despite an active subscription.
  //! Called at most once per closed/idle period (not repeatedly
  //! while still idle) with the `Clock` fetched at that moment;
  //! `Clock::is_open` tells you whether the silence is because the
  //! Market is actually closed (`next_open` gives the resume time)
  //! or because it's open but genuinely quiet for the subscribed
  //! symbol(s). A matching info/warn line is always logged via
  //! `ILogReceiver` regardless of whether a callback is
  //! registered, so silence is never purely invisible even if you
  //! don't use this callback.
  CallbackList<Clock>::Id OnMarketStatus(std::function<void(const Clock&)> callback);

  void RemoveTradeCallback(CallbackList<Trade>::Id id);
  void RemoveQuoteCallback(CallbackList<Quote>::Id id);
  void RemoveBarCallback(CallbackList<Bar>::Id id);
  void RemoveMarketStatusCallback(CallbackList<Clock>::Id id);

  // Not part of the public API surface -- used internally by
  // `Builder::Build()`. `struct Private` prevents external
  // construction while still allowing `std::make_unique`.
  struct Private {};
  MarketDataStream(Private,
                   std::string SetApiKeyId,
                   std::string SetApiSecretKey,
                   DataFeed SetFeed,
                   std::chrono::seconds timeout,
                   std::chrono::seconds SetReconnectTime,
                   std::uint32_t SetMaxReconnectAttempts,
                   std::chrono::seconds SetIdleTimeout,
                   Environment SetStatusEnvironment,
                   const std::atomic<bool>* SetAbortFlag,
                   ILogReceiver* log_receiver);

 private:
  //! Runs the Connect+auth handshake against a fresh `Transport`,
  //! replacing `transport_`. Shared by `Builder::Build()` (first
  //! Connect) and `ReconnectLoop()` (every retry) so both go
  //! through identical logic. Throws `alpaca::Exception` on
  //! failure; leaves `transport_` in whatever state the failed
  //! attempt produced (the caller is expected to retry or give up).
  void DoConnect();
  //! Calls `DoConnect()`, retrying with the same exponential
  //! backoff as `ReconnectLoop()` if it throws, up to
  //! `max_reconnect_attempts_` tries (0 = unlimited). Used by
  //! `Builder::Build()` so a transient failure during the very
  //! first Connect attempt (e.g. a slow/lossy network causing the
  //! handshake to miss Alpaca's own auth-timeout window) doesn't
  //! require the caller to manually retry -- only re-throws (the
  //! last attempt's exception) once retries are exhausted.
  void ConnectWithRetry();
  //! Invoked (on the transport's I/O thread) when the connection
  //! closes for any reason. A no-op while `connecting_` is true
  //! (i.e. some `DoConnect()` call -- initial or from
  //! `ReconnectLoop()` -- is still mid-handshake): that call will
  //! itself throw/time out and its caller decides what to do, so a
  //! second, concurrent `ReconnectLoop()` must not also start
  //! against the same object. Otherwise starts `ReconnectLoop()`
  //! on a detached thread unless `Disconnect()` was called
  //! explicitly.
  void OnTransportClosed();
  //! Retries `DoConnect()` + resubscription with exponential
  //! backoff until it succeeds, `Disconnect()` is called, or
  //! `max_reconnect_attempts_` is exhausted (in which case this
  //! gives up permanently, same as an explicit `Disconnect()`).
  void ReconnectLoop();
  //! Resends the current desired trade/quote/bar subscription set
  //! (see `trades_`/`quotes_`/`bars_`) after a successful
  //! reconnect -- the Market-data-stream analogue of
  //! `ctrader::Client::restore_subscriptions()`.
  void ResubscribeAll();
  //! Resets `reconnect_attempts_` to 0 after the connection has
  //! stayed open for 10s, so a transient blip doesn't permanently
  //! escalate future backoff delays. Runs on a detached thread.
  void ScheduleStabilityReset();
  void HandleMessage(const std::string& payload);
  void SendJson(const std::string& json_text);
  //! Records that a trade/quote/bar was just received, resetting
  //! the idle-timeout clock (see `Builder::SetIdleTimeout()`) and, if
  //! the Market had been reported closed/idle, logs that data has
  //! resumed.
  void TouchLastMessage();
  //! Runs for the lifetime of the stream on a detached background
  //! thread (same "detached + `shutting_down_` guard" convention
  //! as `ReconnectLoop()`/`ScheduleStabilityReset()`): every few
  //! seconds, if connected with an active subscription and no
  //! trade/quote/bar has arrived for `idle_timeout_`, fetches
  //! `RestClient::GetClock()` (building `status_client_` lazily
  //! on first use) and reports the result via `ILogReceiver` and
  //! `market_status_callbacks_` -- see `OnMarketStatus()`'s docs.
  void MarketStatusWatchdog();

  std::string api_key_id_;
  std::string api_secret_key_;
  DataFeed feed_;
  std::chrono::seconds timeout_;
  std::unique_ptr<detail::Transport> transport_;

  std::chrono::seconds reconnect_time_;
  std::uint32_t max_reconnect_attempts_;
  std::atomic<bool> shutting_down_{false};
  std::atomic<std::uint32_t> reconnect_attempts_{0};
  //! True for the entire duration of any `DoConnect()` call (set
  //! at entry, cleared on return -- success or exception). Guards
  //! against `OnTransportClosed()` racing with an in-flight
  //! `DoConnect()` and spawning a second, concurrent
  //! `ReconnectLoop()` against the same stream.
  std::atomic<bool> connecting_{false};
  //! See `Builder::SetAbortFlag()`'s docs. May be null.
  const std::atomic<bool>* abort_flag_;

  std::chrono::seconds idle_timeout_;
  Environment status_environment_;
  //! Lazily constructed on first use by `MarketStatusWatchdog()`
  //! (a separate REST connection from the WebSocket transport
  //! above); `unique_ptr` to an incomplete type is fine since it's
  //! only destroyed/constructed from this translation unit, which
  //! includes `alpaca/rest_client.hpp`.
  std::unique_ptr<RestClient> status_client_;
  ILogReceiver* log_receiver_;
  //! Nanosecond `steady_clock` timestamps, stored as raw `rep` so
  //! they're usable with `std::atomic` directly (`time_point` isn't
  //! trivially atomic-compatible on all platforms). Updated by
  //! `TouchLastMessage()` / read by `MarketStatusWatchdog()`.
  std::atomic<std::chrono::steady_clock::rep> last_message_ns_{0};
  //! `true` once `MarketStatusWatchdog()` has reported the
  //! Market closed/idle for the *current* idle stretch, so it logs
  //! only once per stretch rather than every poll interval; reset
  //! by `TouchLastMessage()` once data resumes.
  std::atomic<bool> reported_idle_{false};

  std::mutex subscription_mutex_;
  std::vector<std::string> trades_;
  std::vector<std::string> quotes_;
  std::vector<std::string> bars_;

  CallbackList<Trade> trade_callbacks_;
  CallbackList<Quote> quote_callbacks_;
  CallbackList<Bar> bar_callbacks_;
  CallbackList<Clock> market_status_callbacks_;

};  // class MarketDataStream

//! Order-lifecycle updates (new/fill/partial_fill/canceled/...) delivered
//! over Alpaca's trading-updates stream
//! (`wss://<paper-api|api>.alpaca.markets/stream`).
class TradingStream {
 public:
  class Builder {
   public:
    Builder& SetApiKeyId(std::string value);
    Builder& SetApiSecretKey(std::string value);
    Builder& SetEnvironment(Environment value);
    Builder& SetTimeout(std::chrono::seconds value);
    //! Base backoff delay before the first auto-reconnect
    //! attempt after an unexpected Disconnect; doubles per
    //! subsequent attempt (capped, jittered). Defaults to 5s.
    Builder& SetReconnectTime(std::chrono::seconds value);
    //! Maximum number of auto-reconnect attempts before
    //! giving up (`Disconnect()`s permanently). `0` means
    //! unlimited. Defaults to 100.
    Builder& SetMaxReconnectAttempts(std::uint32_t value);
    //! See `MarketDataStream::Builder::SetAbortFlag()`'s docs.
    Builder& SetAbortFlag(const std::atomic<bool>* flag);
    //! Reads `APCA_API_KEY_ID`/`APCA_API_SECRET_KEY`/
    //! `APCA_API_ENVIRONMENT` env vars.
    Builder& SetKeyFromEnv();
    Builder& SetLogReceiver(ILogReceiver* value);

    //! Connects and completes the auth handshake, blocking
    //! until ready or `timeout` elapses. Throws
    //! `alpaca::Exception` on failure.
    std::unique_ptr<TradingStream> Build();

   private:
    std::string api_key_id_;
    std::string api_secret_key_;
    Environment environment_ = Environment::Paper;
    std::chrono::seconds timeout_{15};
    std::chrono::seconds reconnect_time_{5};
    std::uint32_t max_reconnect_attempts_ = 100;
    const std::atomic<bool>* abort_flag_ = nullptr;
    ILogReceiver* log_receiver_ = ILogReceiver::Default();

  };  // class Builder

  ~TradingStream();

  TradingStream(const TradingStream&) = delete;
  TradingStream& operator=(const TradingStream&) = delete;

  bool IsConnected() const;
  void Disconnect();

  CallbackList<TradeUpdate>::Id OnTradeUpdate(std::function<void(const TradeUpdate&)> callback);
  void RemoveTradeUpdateCallback(CallbackList<TradeUpdate>::Id id);

  struct Private {};
  TradingStream(Private,
                std::string SetApiKeyId,
                std::string SetApiSecretKey,
                Environment environment,
                std::chrono::seconds timeout,
                std::chrono::seconds SetReconnectTime,
                std::uint32_t SetMaxReconnectAttempts,
                const std::atomic<bool>* SetAbortFlag,
                ILogReceiver* log_receiver);

 private:
  //! See `MarketDataStream::DoConnect()`'s docs -- identical role.
  void DoConnect();
  //! See `MarketDataStream::ConnectWithRetry()`'s docs --
  //! identical role.
  void ConnectWithRetry();
  //! See `MarketDataStream::OnTransportClosed()`'s docs --
  //! identical `connecting_` guard against a concurrent
  //! `ReconnectLoop()`.
  void OnTransportClosed();
  void ReconnectLoop();
  void ScheduleStabilityReset();
  void HandleMessage(const std::string& payload);

  std::string api_key_id_;
  std::string api_secret_key_;
  Environment environment_;
  std::chrono::seconds timeout_;
  std::unique_ptr<detail::Transport> transport_;
  ILogReceiver* log_receiver_;

  std::chrono::seconds reconnect_time_;
  std::uint32_t max_reconnect_attempts_;
  std::atomic<bool> shutting_down_{false};
  std::atomic<std::uint32_t> reconnect_attempts_{0};
  //! See `MarketDataStream::connecting_`'s docs.
  std::atomic<bool> connecting_{false};
  //! See `MarketDataStream::abort_flag_`'s docs.
  const std::atomic<bool>* abort_flag_;

  CallbackList<TradeUpdate> trade_update_callbacks_;

};  // class TradingStream

}  // namespace alpaca
