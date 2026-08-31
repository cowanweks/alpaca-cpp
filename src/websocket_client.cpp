#include "alpaca/websocket_client.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <nlohmann/json.hpp>
#include <random>
#include <thread>

#include "alpaca/exceptions.hpp"
#include "alpaca/log.hpp"
#include "alpaca/rest_client.hpp"
#include "transport.hpp"

namespace alpaca {

namespace {

using json = nlohmann::json;

template <typename T>
std::optional<T> opt(const json& j, const char* key) {
  if (!j.contains(key) || j.at(key).is_null()) return std::nullopt;
  return j.at(key).get<T>();
}

Order parse_order_message(const json& j) {
  // Mirrors `parse_order()` in rest_client.cpp (kept private/duplicated
  // there and here rather than sharing a header-exposed helper, so
  // `alpaca/types.hpp` stays free of a hard `nlohmann::json` dependency).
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

Trade parse_trade_message(const json& j) {
  Trade t;
  t.symbol = j.value("S", "");
  t.timestamp = j.value("t", "");
  t.price = j.value("p", 0.0);
  t.size = j.value("s", static_cast<std::uint32_t>(0));
  t.exchange = j.value("x", "");
  if (j.contains("c") && j.at("c").is_array()) t.conditions = j.at("c").get<std::vector<std::string>>();
  t.id = j.value("i", static_cast<std::uint64_t>(0));
  return t;
}

Quote parse_quote_message(const json& j) {
  Quote q;
  q.symbol = j.value("S", "");
  q.timestamp = j.value("t", "");
  q.bid_price = j.value("bp", 0.0);
  q.bid_size = j.value("bs", static_cast<std::uint32_t>(0));
  q.ask_price = j.value("ap", 0.0);
  q.ask_size = j.value("as", static_cast<std::uint32_t>(0));
  q.bid_exchange = j.value("bx", "");
  q.ask_exchange = j.value("ax", "");
  return q;
}

Bar parse_bar_message(const json& j) {
  Bar b;
  b.symbol = j.value("S", "");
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

json subscription_frame(const char* action,
                        const std::vector<std::string>& trades,
                        const std::vector<std::string>& quotes,
                        const std::vector<std::string>& bars) {
  return json{
      {"action", action},
      {"trades", trades},
      {"quotes", quotes},
      {"bars", bars},
  };
}

//! Exponential backoff off of `base_delay` (doubling per attempt, capped
//! at 2^10x / 300s), with +/-20% jitter to avoid a thundering herd of
//! reconnecting clients all retrying in lockstep. Identical formula to
//! `ctrader_cpp`'s `src/client.cpp::backoff_delay()`.
std::chrono::milliseconds backoff_delay(std::chrono::seconds base_delay, std::uint32_t attempt) {
  const std::uint64_t base_secs = base_delay.count() > 0 ? static_cast<std::uint64_t>(base_delay.count()) : 5;
  const std::uint32_t exponent = std::min(attempt, 10u);
  const std::uint64_t delay_secs = std::min<std::uint64_t>(base_secs << exponent, 300);

  static thread_local std::mt19937 rng{std::random_device{}()};
  std::uniform_real_distribution<double> jitter(0.8, 1.2);
  const double delay_with_jitter = static_cast<double>(delay_secs) * jitter(rng);
  return std::chrono::milliseconds(static_cast<std::int64_t>(delay_with_jitter * 1000.0));
}

//! RAII helper for `connecting_`: marks it true for the lifetime of a
//! `DoConnect()` call, false again on return (success or exception) --
//! guards `OnTransportClosed()` against reacting to a close event that
//! is really just the current, still in-flight Connect attempt failing
//! (which that attempt's own caller will already observe via a thrown
//! `Exception`), rather than an established connection dropping.
class ConnectingGuard {
 public:
  explicit ConnectingGuard(std::atomic<bool>& flag) : m_flag(flag) { m_flag.store(true); }
  ~ConnectingGuard() { m_flag.store(false); }
  ConnectingGuard(const ConnectingGuard&) = delete;
  ConnectingGuard& operator=(const ConnectingGuard&) = delete;

 private:
  std::atomic<bool>& m_flag;
};

//! Sleeps for `duration` in 100ms increments, checking `SetAbortFlag` (if
//! non-null) between each one so a caller-supplied shutdown signal (e.g.
//! Ctrl-C) can interrupt a long backoff delay promptly instead of
//! blocking through the whole thing. Returns `true` if interrupted
//! (`duration` was not fully waited out), `false` if it elapsed normally.
bool interruptible_sleep(std::chrono::milliseconds duration, const std::atomic<bool>* SetAbortFlag) {
  const auto deadline = std::chrono::steady_clock::now() + duration;
  while (std::chrono::steady_clock::now() < deadline) {
    if (SetAbortFlag && SetAbortFlag->load(std::memory_order_acquire)) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  return SetAbortFlag && SetAbortFlag->load(std::memory_order_acquire);
}

}  // namespace

//
// MarketDataStream::Builder
//

MarketDataStream::Builder& MarketDataStream::Builder::SetApiKeyId(std::string value) {
  api_key_id_ = std::move(value);
  return *this;
}

MarketDataStream::Builder& MarketDataStream::Builder::SetApiSecretKey(std::string value) {
  api_secret_key_ = std::move(value);
  return *this;
}

MarketDataStream::Builder& MarketDataStream::Builder::SetFeed(DataFeed value) {
  feed_ = value;
  return *this;
}

MarketDataStream::Builder& MarketDataStream::Builder::SetTimeout(std::chrono::seconds value) {
  timeout_ = value;
  return *this;
}

MarketDataStream::Builder& MarketDataStream::Builder::SetReconnectTime(std::chrono::seconds value) {
  reconnect_time_ = value;
  return *this;
}

MarketDataStream::Builder& MarketDataStream::Builder::SetMaxReconnectAttempts(std::uint32_t value) {
  max_reconnect_attempts_ = value;
  return *this;
}

MarketDataStream::Builder& MarketDataStream::Builder::SetIdleTimeout(std::chrono::seconds value) {
  idle_timeout_ = value;
  return *this;
}

MarketDataStream::Builder& MarketDataStream::Builder::SetStatusEnvironment(Environment value) {
  status_environment_ = value;
  return *this;
}

MarketDataStream::Builder& MarketDataStream::Builder::SetAbortFlag(const std::atomic<bool>* flag) {
  abort_flag_ = flag;
  return *this;
}

MarketDataStream::Builder& MarketDataStream::Builder::SetKeyFromEnv() {
  if (const char* key = std::getenv("APCA_API_KEY_ID")) api_key_id_ = key;
  if (const char* secret = std::getenv("APCA_API_SECRET_KEY")) api_secret_key_ = secret;
  return *this;
}

MarketDataStream::Builder& MarketDataStream::Builder::SetLogReceiver(ILogReceiver* value) {
  log_receiver_ = value != nullptr ? value : ILogReceiver::Default();
  return *this;
}

std::unique_ptr<MarketDataStream> MarketDataStream::Builder::Build() {
  if (api_key_id_.empty() || api_secret_key_.empty()) {
    throw InvalidArgumentError("MarketDataStream requires SetApiKeyId and SetApiSecretKey");
  }
  auto stream = std::make_unique<MarketDataStream>(Private{},
                                                   api_key_id_,
                                                   api_secret_key_,
                                                   feed_,
                                                   timeout_,
                                                   reconnect_time_,
                                                   max_reconnect_attempts_,
                                                   idle_timeout_,
                                                   status_environment_,
                                                   abort_flag_,
                                                   log_receiver_);
  stream->ConnectWithRetry();
  return stream;
}

//
// MarketDataStream
//

MarketDataStream::MarketDataStream(Private,
                                   std::string SetApiKeyId,
                                   std::string SetApiSecretKey,
                                   DataFeed SetFeed,
                                   std::chrono::seconds timeout,
                                   std::chrono::seconds SetReconnectTime,
                                   std::uint32_t SetMaxReconnectAttempts,
                                   std::chrono::seconds SetIdleTimeout,
                                   Environment SetStatusEnvironment,
                                   const std::atomic<bool>* SetAbortFlag,
                                   ILogReceiver* log_receiver)
    : api_key_id_(std::move(SetApiKeyId)),
      api_secret_key_(std::move(SetApiSecretKey)),
      feed_(SetFeed),
      timeout_(timeout),
      reconnect_time_(SetReconnectTime),
      max_reconnect_attempts_(SetMaxReconnectAttempts),
      abort_flag_(SetAbortFlag),
      idle_timeout_(SetIdleTimeout),
      status_environment_(SetStatusEnvironment),
      log_receiver_(log_receiver != nullptr ? log_receiver : ILogReceiver::Default()) {
  last_message_ns_.store(std::chrono::steady_clock::now().time_since_epoch().count());
  if (idle_timeout_ > std::chrono::seconds::zero()) {
    std::thread([this] { MarketStatusWatchdog(); }).detach();
  }
}

MarketDataStream::~MarketDataStream() { Disconnect(); }

bool MarketDataStream::IsConnected() const { return transport_ && transport_->is_open(); }

void MarketDataStream::Disconnect() {
  if (shutting_down_.exchange(true)) return;  // already disconnected/disconnecting.
  if (transport_) transport_->close();
}

void MarketDataStream::DoConnect() {
  ConnectingGuard connecting_guard(connecting_);

  enum class Phase { AwaitingHello, AwaitingAuthOk, Ready, Failed };
  auto phase = std::make_shared<std::atomic<Phase>>(Phase::AwaitingHello);
  auto mutex = std::make_shared<std::mutex>();
  auto cv = std::make_shared<std::condition_variable>();
  auto error_message = std::make_shared<std::string>();
  auto connect_started_at = std::chrono::steady_clock::now();
  auto hello_received_at = std::make_shared<std::optional<std::chrono::steady_clock::time_point>>();
  auto auth_success_at = std::make_shared<std::optional<std::chrono::steady_clock::time_point>>();

  transport_ = std::make_unique<detail::Transport>(log_receiver_);
  transport_->on_message(
      [this, phase, mutex, cv, error_message, hello_received_at, auth_success_at](const std::string& payload) {
        if (phase->load() == Phase::Ready) {
          HandleMessage(payload);
          return;
        }
        // Log every pre-ready frame raw so a handshake that stalls or gets
        // rejected is fully visible (enable with ALPACA_LOG_LEVEL=debug).
        detail::Log(log_receiver_,
                    LogLevel::Debug,
                    "MarketDataStream: handshake frame: {}",
                    payload.size() > 2048 ? payload.substr(0, 2048) + "..." : payload);
        try {
          json j = json::parse(payload);
          // Handshake/control frames are JSON objects, sometimes wrapped in
          // an array (possibly alongside other frames) -- inspect them all.
          std::vector<json> frames;
          if (j.is_array()) {
            for (auto& item : j) frames.push_back(std::move(item));
          } else {
            frames.push_back(std::move(j));
          }

          for (const json& frame : frames) {
            const std::string t = frame.value("T", "");
            std::string msg = frame.value("msg", "");
            std::transform(msg.begin(), msg.end(), msg.begin(), [](unsigned char c) {
              return static_cast<char>(std::tolower(c));
            });

            if (t == "error") {
              std::lock_guard<std::mutex> lock(*mutex);
              *error_message = msg.empty() ? "unknown error" : msg;
              if (frame.contains("code")) { *error_message += " (code " + frame.at("code").dump() + ")"; }
              phase->store(Phase::Failed);
              cv->notify_all();
              return;
            }

            std::lock_guard<std::mutex> lock(*mutex);
            if (phase->load() == Phase::AwaitingHello) {
              // Any success frame counts as the server hello; real-world
              // frames carry msg="connected" but be tolerant of variants.
              if (t == "success" || msg.find("connected") != std::string::npos) {
                *hello_received_at = std::chrono::steady_clock::now();
                phase->store(Phase::AwaitingAuthOk);
                cv->notify_all();
              }
            } else if (phase->load() == Phase::AwaitingAuthOk) {
              // Auth ack: msg="authenticated" in practice; accept any
              // auth*/authorized variant, or a bare success frame.
              if (t == "success" && (msg.empty() || msg == "success" || msg.find("auth") != std::string::npos)) {
                *auth_success_at = std::chrono::steady_clock::now();
                phase->store(Phase::Ready);
                cv->notify_all();
              }
            }
          }
        } catch (const json::parse_error&) {
          // Ignore malformed frames during handshake; a genuine failure
          // will surface as a timeout.
        }
      });
  transport_->on_close([this, phase, mutex, cv, error_message] {
    // Fail the in-flight handshake immediately (instead of letting the
    // hello/auth waits run out their full timeout) if the server closes
    // on us mid-handshake -- e.g. Alpaca's "one connection per account"
    // Limit kicking a second connection without an error frame.
    if (phase->load() != Phase::Ready) {
      {
        std::lock_guard<std::mutex> lock(*mutex);
        if (error_message->empty()) *error_message = "connection closed by server during handshake";
        phase->store(Phase::Failed);
      }
      cv->notify_all();
    }
    OnTransportClosed();
  });

  transport_->Connect(MarketDataStreamUrl(feed_), std::chrono::duration_cast<std::chrono::milliseconds>(timeout_));

  // Send auth as soon as the explicit server-hello frame arrives.
  {
    std::unique_lock<std::mutex> lock(*mutex);
    const bool got_hello = cv->wait_for(
        lock, timeout_, [&] { return phase->load() == Phase::AwaitingAuthOk || phase->load() == Phase::Failed; });
    if (!got_hello) throw TimeoutError("MarketDataStream server-hello");
    if (phase->load() == Phase::Failed) throw AuthError(*error_message);
  }

  if (!transport_->is_open()) {
    throw AuthError(error_message->empty() ? "connection closed before auth could be sent" : *error_message);
  }

  json auth_frame{{"action", "auth"}, {"key", api_key_id_}, {"secret", api_secret_key_}};
  transport_->send_text(auth_frame.dump());

  {
    std::unique_lock<std::mutex> lock(*mutex);
    const bool authed =
        cv->wait_for(lock, timeout_, [&] { return phase->load() == Phase::Ready || phase->load() == Phase::Failed; });
    if (!authed) throw TimeoutError("MarketDataStream auth");
    if (phase->load() == Phase::Failed) throw AuthError(*error_message);
  }

  const auto connected_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - connect_started_at);
  const auto hello_ms =
      hello_received_at->has_value()
          ? std::chrono::duration_cast<std::chrono::milliseconds>(hello_received_at->value() - connect_started_at)
          : std::chrono::milliseconds(-1);
  const auto auth_ms =
      auth_success_at->has_value()
          ? std::chrono::duration_cast<std::chrono::milliseconds>(auth_success_at->value() - connect_started_at)
          : std::chrono::milliseconds(-1);

  detail::Log(log_receiver_,
              LogLevel::Info,
              "MarketDataStream: connected and authenticated (hello={}ms, auth={}ms, total={}ms)",
              hello_ms.count(),
              auth_ms.count(),
              connected_ms.count());
}

void MarketDataStream::ConnectWithRetry() {
  std::uint32_t attempt = 0;
  for (;;) {
    if (abort_flag_ && abort_flag_->load(std::memory_order_acquire)) {
      throw Exception("MarketDataStream: Connect aborted");
    }
    try {
      DoConnect();
      return;
    } catch (const std::exception& e) {
      ++attempt;
      if (max_reconnect_attempts_ > 0 && attempt >= max_reconnect_attempts_) {
        detail::Log(log_receiver_,
                    LogLevel::Error,
                    "MarketDataStream: initial Connect failed after {} attempt(s); giving up: {}",
                    attempt,
                    e.what());
        throw;
      }
      const auto delay = backoff_delay(reconnect_time_, attempt - 1);
      detail::Log(log_receiver_,
                  LogLevel::Warning,
                  "MarketDataStream: initial Connect attempt {} failed ({}); retrying in {}ms",
                  attempt,
                  e.what(),
                  delay.count());
      if (interruptible_sleep(delay, abort_flag_)) { throw Exception("MarketDataStream: Connect aborted"); }
    }
  }
}

void MarketDataStream::OnTransportClosed() {
  if (shutting_down_.load(std::memory_order_acquire)) return;
  if (connecting_.load(std::memory_order_acquire)) return;  // an in-flight DoConnect() will handle this itself.

  detail::Log(
      log_receiver_, LogLevel::Warning, "MarketDataStream: connection closed unexpectedly; will attempt to reconnect");

  // Reconnect on a detached thread so the transport's own close callback
  // (invoked from the I/O thread being torn down) never blocks waiting on
  // itself. `shutting_down_` lets `Disconnect()` Stop retries promptly.
  std::thread([this] { ReconnectLoop(); }).detach();
}

void MarketDataStream::ReconnectLoop() {
  while (!shutting_down_.load(std::memory_order_acquire)) {
    const std::uint32_t attempt = reconnect_attempts_.fetch_add(1, std::memory_order_acq_rel) + 1;

    if (max_reconnect_attempts_ > 0 && attempt > max_reconnect_attempts_) {
      detail::Log(log_receiver_,
                  LogLevel::Error,
                  "MarketDataStream: maximum reconnection attempts ({}) reached; giving up",
                  max_reconnect_attempts_);
      Disconnect();
      return;
    }

    // Sleep in 100ms increments (rather than one long sleep) so
    // `Disconnect()` setting `shutting_down_` interrupts the wait
    // promptly instead of blocking for the full backoff delay.
    const auto delay = backoff_delay(reconnect_time_, attempt - 1);
    const auto deadline = std::chrono::steady_clock::now() + delay;
    while (std::chrono::steady_clock::now() < deadline && !shutting_down_.load(std::memory_order_acquire)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (shutting_down_.load(std::memory_order_acquire)) return;

    detail::Log(log_receiver_,
                LogLevel::Warning,
                "MarketDataStream: reconnecting (attempt {}/{}) after {}ms backoff",
                attempt,
                max_reconnect_attempts_ > 0 ? std::to_string(max_reconnect_attempts_) : "\u221e",
                delay.count());
    try {
      DoConnect();
      ResubscribeAll();
      detail::Log(
          log_receiver_, LogLevel::Info, "MarketDataStream: reconnected successfully after {} attempt(s)", attempt);
      ScheduleStabilityReset();
      return;
    } catch (const std::exception& e) {
      detail::Log(
          log_receiver_, LogLevel::Error, "MarketDataStream: reconnect attempt {} failed: {}", attempt, e.what());
      // Keep retrying with exponential backoff until shutdown,
      // success, or `max_reconnect_attempts_` is exhausted.
    }
  }
}

void MarketDataStream::ResubscribeAll() {
  std::vector<std::string> trades, quotes, bars;
  {
    std::lock_guard<std::mutex> lock(subscription_mutex_);
    trades = trades_;
    quotes = quotes_;
    bars = bars_;
  }
  if (trades.empty() && quotes.empty() && bars.empty()) return;
  try {
    SendJson(subscription_frame("subscribe", trades, quotes, bars).dump());
    detail::Log(log_receiver_,
                LogLevel::Info,
                "MarketDataStream: restored {} trade(s)/{} quote(s)/{} bar(s) subscription(s)",
                trades.size(),
                quotes.size(),
                bars.size());
  } catch (const std::exception& e) {
    // Best-effort: leave desired-subscription tracking as-is so the
    // next reconnect attempt tries again.
    detail::Log(log_receiver_,
                LogLevel::Warning,
                "MarketDataStream: failed to restore subscriptions after reconnect: {}",
                e.what());
  }
}

void MarketDataStream::ScheduleStabilityReset() {
  std::thread([this] {
    std::this_thread::sleep_for(std::chrono::seconds(10));
    if (shutting_down_.load(std::memory_order_acquire)) return;
    if (!IsConnected()) return;
    if (reconnect_attempts_.exchange(0, std::memory_order_acq_rel) != 0) {
      detail::Log(log_receiver_,
                  LogLevel::Debug,
                  "MarketDataStream: connection stable for 10s; reconnect attempt counter reset");
    }
  }).detach();
}

void MarketDataStream::SendJson(const std::string& json_text) {
  if (!transport_ || !transport_->is_open()) throw DisconnectedError();
  transport_->send_text(json_text);
}

void MarketDataStream::Subscribe(const std::vector<std::string>& trades,
                                 const std::vector<std::string>& quotes,
                                 const std::vector<std::string>& bars) {
  {
    std::lock_guard<std::mutex> lock(subscription_mutex_);
    trades_.insert(trades_.end(), trades.begin(), trades.end());
    quotes_.insert(quotes_.end(), quotes.begin(), quotes.end());
    bars_.insert(bars_.end(), bars.begin(), bars.end());
  }
  SendJson(subscription_frame("subscribe", trades, quotes, bars).dump());
  TouchLastMessage();  // restart the idle-timeout clock from "just subscribed", not "connected".
}

void MarketDataStream::Unsubscribe(const std::vector<std::string>& trades,
                                   const std::vector<std::string>& quotes,
                                   const std::vector<std::string>& bars) {
  const auto remove_all = [](std::vector<std::string>& from, const std::vector<std::string>& values) {
    for (const auto& value : values) { from.erase(std::remove(from.begin(), from.end(), value), from.end()); }
  };
  {
    std::lock_guard<std::mutex> lock(subscription_mutex_);
    remove_all(trades_, trades);
    remove_all(quotes_, quotes);
    remove_all(bars_, bars);
  }
  SendJson(subscription_frame("unsubscribe", trades, quotes, bars).dump());
}

void MarketDataStream::HandleMessage(const std::string& payload) {
  try {
    json j = json::parse(payload);
    if (!j.is_array()) return;  // Steady-state data frames are always arrays.
    for (const auto& frame : j) {
      const std::string t = frame.value("T", "");
      if (t == "t") {
        TouchLastMessage();
        trade_callbacks_.Dispatch(parse_trade_message(frame));
      } else if (t == "q") {
        TouchLastMessage();
        quote_callbacks_.Dispatch(parse_quote_message(frame));
      } else if (t == "b") {
        TouchLastMessage();
        bar_callbacks_.Dispatch(parse_bar_message(frame));
      } else if (t == "error") {
        detail::Log(log_receiver_, LogLevel::Warning, "MarketDataStream: server error: {}", frame.value("msg", ""));
      }
      // Subscription-ack ("subscription") and other control frames are
      // silently ignored -- callers only care about data frames.
    }
  } catch (const json::parse_error& e) {
    detail::Log(log_receiver_, LogLevel::Warning, "MarketDataStream: failed to parse frame: {}", e.what());
  }
}

void MarketDataStream::TouchLastMessage() {
  last_message_ns_.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
  if (reported_idle_.exchange(false, std::memory_order_acq_rel)) {
    detail::Log(log_receiver_, LogLevel::Info, "MarketDataStream: data resumed");
  }
}

void MarketDataStream::MarketStatusWatchdog() {
  while (!shutting_down_.load(std::memory_order_acquire)) {
    // Poll every 5s (in short interruptible increments, so
    // `Disconnect()`/destruction is noticed within ~100ms rather than
    // blocking a whole 5s) rather than sleeping for the full
    // `SetIdleTimeout`, so a change in subscription state is also
    // picked up quickly.
    if (interruptible_sleep(std::chrono::seconds(5), &shutting_down_)) return;
    if (!IsConnected()) continue;  // ReconnectLoop() already logs this state.

    bool has_subscription = false;
    {
      std::lock_guard<std::mutex> lock(subscription_mutex_);
      has_subscription = !trades_.empty() || !quotes_.empty() || !bars_.empty();
    }
    if (!has_subscription) continue;

    const auto last_message = std::chrono::steady_clock::time_point(
        std::chrono::steady_clock::duration(last_message_ns_.load(std::memory_order_relaxed)));
    const auto idle_for = std::chrono::steady_clock::now() - last_message;
    if (idle_for < idle_timeout_) continue;
    if (reported_idle_.load(std::memory_order_acquire)) continue;  // already reported this stretch.

    try {
      if (!status_client_) {
        status_client_ = RestClient::Builder()
                             .SetApiKeyId(api_key_id_)
                             .SetApiSecretKey(api_secret_key_)
                             .SetEnvironment(status_environment_)
                             .SetLogReceiver(log_receiver_)
                             .Build();
      }
      const Clock clock = status_client_->GetClock();
      reported_idle_.store(true, std::memory_order_release);
      if (clock.is_open) {
        detail::Log(log_receiver_,
                    LogLevel::Info,
                    "MarketDataStream: no data received in {}s though the Market is open (subscribed symbol(s) "
                    "may simply be quiet, or unsupported by SetFeed \"{}\")",
                    std::chrono::duration_cast<std::chrono::seconds>(idle_for).count(),
                    feed_ == DataFeed::Iex ? "iex" : (feed_ == DataFeed::Sip ? "sip" : "crypto"));
      } else {
        detail::Log(log_receiver_,
                    LogLevel::Warning,
                    "MarketDataStream: no data received in {}s -- Market is closed (next open: {})",
                    std::chrono::duration_cast<std::chrono::seconds>(idle_for).count(),
                    clock.next_open);
      }
      market_status_callbacks_.Dispatch(clock);
    } catch (const std::exception& e) {
      // Best-effort: don't let a failed status check spam retries
      // every poll interval, but do allow trying again next time
      // data resumes and then goes idle again.
      reported_idle_.store(true, std::memory_order_release);
      detail::Log(
          log_receiver_, LogLevel::Debug, "MarketDataStream: idle-timeout Market-status check failed: {}", e.what());
    }
  }
}

CallbackList<Trade>::Id MarketDataStream::OnTrade(std::function<void(const Trade&)> callback) {
  return trade_callbacks_.Subscribe(std::move(callback));
}

CallbackList<Quote>::Id MarketDataStream::OnQuote(std::function<void(const Quote&)> callback) {
  return quote_callbacks_.Subscribe(std::move(callback));
}

CallbackList<Bar>::Id MarketDataStream::OnBar(std::function<void(const Bar&)> callback) {
  return bar_callbacks_.Subscribe(std::move(callback));
}

CallbackList<Clock>::Id MarketDataStream::OnMarketStatus(std::function<void(const Clock&)> callback) {
  return market_status_callbacks_.Subscribe(std::move(callback));
}

void MarketDataStream::RemoveTradeCallback(CallbackList<Trade>::Id id) { trade_callbacks_.Unsubscribe(id); }
void MarketDataStream::RemoveQuoteCallback(CallbackList<Quote>::Id id) { quote_callbacks_.Unsubscribe(id); }
void MarketDataStream::RemoveBarCallback(CallbackList<Bar>::Id id) { bar_callbacks_.Unsubscribe(id); }
void MarketDataStream::RemoveMarketStatusCallback(CallbackList<Clock>::Id id) {
  market_status_callbacks_.Unsubscribe(id);
}

//
// TradingStream::Builder
//

TradingStream::Builder& TradingStream::Builder::SetApiKeyId(std::string value) {
  api_key_id_ = std::move(value);
  return *this;
}

TradingStream::Builder& TradingStream::Builder::SetApiSecretKey(std::string value) {
  api_secret_key_ = std::move(value);
  return *this;
}

TradingStream::Builder& TradingStream::Builder::SetEnvironment(Environment value) {
  environment_ = value;
  return *this;
}

TradingStream::Builder& TradingStream::Builder::SetTimeout(std::chrono::seconds value) {
  timeout_ = value;
  return *this;
}

TradingStream::Builder& TradingStream::Builder::SetReconnectTime(std::chrono::seconds value) {
  reconnect_time_ = value;
  return *this;
}

TradingStream::Builder& TradingStream::Builder::SetMaxReconnectAttempts(std::uint32_t value) {
  max_reconnect_attempts_ = value;
  return *this;
}

TradingStream::Builder& TradingStream::Builder::SetAbortFlag(const std::atomic<bool>* flag) {
  abort_flag_ = flag;
  return *this;
}

TradingStream::Builder& TradingStream::Builder::SetKeyFromEnv() {
  if (const char* key = std::getenv("APCA_API_KEY_ID")) api_key_id_ = key;
  if (const char* secret = std::getenv("APCA_API_SECRET_KEY")) api_secret_key_ = secret;
  if (const char* env = std::getenv("APCA_API_ENVIRONMENT")) {
    std::string value(env);
    environment_ = (value == "live" || value == "LIVE") ? Environment::Live : Environment::Paper;
  }
  return *this;
}

TradingStream::Builder& TradingStream::Builder::SetLogReceiver(ILogReceiver* value) {
  log_receiver_ = value != nullptr ? value : ILogReceiver::Default();
  return *this;
}

std::unique_ptr<TradingStream> TradingStream::Builder::Build() {
  if (api_key_id_.empty() || api_secret_key_.empty()) {
    throw InvalidArgumentError("TradingStream requires SetApiKeyId and SetApiSecretKey");
  }
  auto stream = std::make_unique<TradingStream>(Private{},
                                                api_key_id_,
                                                api_secret_key_,
                                                environment_,
                                                timeout_,
                                                reconnect_time_,
                                                max_reconnect_attempts_,
                                                abort_flag_,
                                                log_receiver_);
  stream->ConnectWithRetry();
  return stream;
}

//
// TradingStream
//

TradingStream::TradingStream(Private,
                             std::string SetApiKeyId,
                             std::string SetApiSecretKey,
                             Environment environment,
                             std::chrono::seconds timeout,
                             std::chrono::seconds SetReconnectTime,
                             std::uint32_t SetMaxReconnectAttempts,
                             const std::atomic<bool>* SetAbortFlag,
                             ILogReceiver* log_receiver)
    : api_key_id_(std::move(SetApiKeyId)),
      api_secret_key_(std::move(SetApiSecretKey)),
      environment_(environment),
      timeout_(timeout),
      reconnect_time_(SetReconnectTime),
      max_reconnect_attempts_(SetMaxReconnectAttempts),
      abort_flag_(SetAbortFlag),
      log_receiver_(log_receiver != nullptr ? log_receiver : ILogReceiver::Default()) {}

TradingStream::~TradingStream() { Disconnect(); }

bool TradingStream::IsConnected() const { return transport_ && transport_->is_open(); }

void TradingStream::Disconnect() {
  if (shutting_down_.exchange(true)) return;  // already disconnected/disconnecting.
  if (transport_) transport_->close();
}

void TradingStream::DoConnect() {
  ConnectingGuard connecting_guard(connecting_);

  enum class Phase { AwaitingAuthOk, Ready, Failed };
  auto phase = std::make_shared<std::atomic<Phase>>(Phase::AwaitingAuthOk);
  auto mutex = std::make_shared<std::mutex>();
  auto cv = std::make_shared<std::condition_variable>();
  auto error_message = std::make_shared<std::string>();

  transport_ = std::make_unique<detail::Transport>(log_receiver_);
  transport_->on_message([this, phase, mutex, cv, error_message](const std::string& payload) {
    if (phase->load() == Phase::Ready) {
      HandleMessage(payload);
      return;
    }
    try {
      json j = json::parse(payload);
      const json& frame = (j.is_array() && !j.empty()) ? j.front() : j;

      // Unified shape: {"T":"success","msg":"authenticated"} or
      // {"T":"error","msg":"..."}.
      if (frame.contains("T")) {
        const std::string t = frame.value("T", "");
        std::lock_guard<std::mutex> lock(*mutex);
        if (t == "error") {
          *error_message = frame.value("msg", "unknown error");
          phase->store(Phase::Failed);
        } else {
          phase->store(Phase::Ready);
        }
        cv->notify_all();
        return;
      }
      // Legacy shape: {"stream":"authorization","data":{"status":"authorized"}}.
      if (frame.contains("stream") && frame.value("stream", "") == "authorization") {
        const std::string status = frame.value("data", json::object()).value("status", "");
        std::lock_guard<std::mutex> lock(*mutex);
        if (status == "authorized") {
          phase->store(Phase::Ready);
        } else {
          *error_message = "authorization status: " + status;
          phase->store(Phase::Failed);
        }
        cv->notify_all();
      }
    } catch (const json::parse_error&) {
      // Ignore malformed frames during handshake; a genuine failure
      // will surface as a timeout.
    }
  });
  transport_->on_close([this] { OnTransportClosed(); });

  transport_->Connect(TradingStreamUrl(environment_), std::chrono::duration_cast<std::chrono::milliseconds>(timeout_));

  json auth_frame{{"action", "auth"}, {"key", api_key_id_}, {"secret", api_secret_key_}};
  transport_->send_text(auth_frame.dump());

  {
    std::unique_lock<std::mutex> lock(*mutex);
    const bool authed =
        cv->wait_for(lock, timeout_, [&] { return phase->load() == Phase::Ready || phase->load() == Phase::Failed; });
    if (!authed) throw TimeoutError("TradingStream auth");
    if (phase->load() == Phase::Failed) throw AuthError(*error_message);
  }

  // The trading stream delivers nothing until the client subscribes --
  // and closes connections with no active listen after ~60s of idle.
  // The ack ({"stream":"listening",...}) is informational and ignored
  // by HandleMessage.
  json listen_frame{{"action", "listen"}, {"data", {{"streams", json::array({"trade_updates"})}}}};
  transport_->send_text(listen_frame.dump());

  detail::Log(log_receiver_, LogLevel::Info, "TradingStream: connected and authenticated");
}

void TradingStream::ConnectWithRetry() {
  std::uint32_t attempt = 0;
  for (;;) {
    if (abort_flag_ && abort_flag_->load(std::memory_order_acquire)) {
      throw Exception("TradingStream: Connect aborted");
    }
    try {
      DoConnect();
      return;
    } catch (const std::exception& e) {
      ++attempt;
      if (max_reconnect_attempts_ > 0 && attempt >= max_reconnect_attempts_) {
        detail::Log(log_receiver_,
                    LogLevel::Error,
                    "TradingStream: initial Connect failed after {} attempt(s); giving up: {}",
                    attempt,
                    e.what());
        throw;
      }
      const auto delay = backoff_delay(reconnect_time_, attempt - 1);
      detail::Log(log_receiver_,
                  LogLevel::Warning,
                  "TradingStream: initial Connect attempt {} failed ({}); retrying in {}ms",
                  attempt,
                  e.what(),
                  delay.count());
      if (interruptible_sleep(delay, abort_flag_)) { throw Exception("TradingStream: Connect aborted"); }
    }
  }
}

void TradingStream::OnTransportClosed() {
  if (shutting_down_.load(std::memory_order_acquire)) return;
  if (connecting_.load(std::memory_order_acquire)) return;  // an in-flight DoConnect() will handle this itself.

  detail::Log(
      log_receiver_, LogLevel::Warning, "TradingStream: connection closed unexpectedly; will attempt to reconnect");
  std::thread([this] { ReconnectLoop(); }).detach();
}

void TradingStream::ReconnectLoop() {
  while (!shutting_down_.load(std::memory_order_acquire)) {
    const std::uint32_t attempt = reconnect_attempts_.fetch_add(1, std::memory_order_acq_rel) + 1;

    if (max_reconnect_attempts_ > 0 && attempt > max_reconnect_attempts_) {
      detail::Log(log_receiver_,
                  LogLevel::Error,
                  "TradingStream: maximum reconnection attempts ({}) reached; giving up",
                  max_reconnect_attempts_);
      Disconnect();
      return;
    }

    const auto delay = backoff_delay(reconnect_time_, attempt - 1);
    const auto deadline = std::chrono::steady_clock::now() + delay;
    while (std::chrono::steady_clock::now() < deadline && !shutting_down_.load(std::memory_order_acquire)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (shutting_down_.load(std::memory_order_acquire)) return;

    detail::Log(log_receiver_,
                LogLevel::Warning,
                "TradingStream: reconnecting (attempt {}/{}) after {}ms backoff",
                attempt,
                max_reconnect_attempts_ > 0 ? std::to_string(max_reconnect_attempts_) : "\u221e",
                delay.count());
    try {
      DoConnect();
      // DoConnect() re-sends the trade_updates listen frame, so
      // there is no separate subscription set to restore (unlike
      // the Market-data stream's per-symbol subscriptions).
      detail::Log(
          log_receiver_, LogLevel::Info, "TradingStream: reconnected successfully after {} attempt(s)", attempt);
      ScheduleStabilityReset();
      return;
    } catch (const std::exception& e) {
      detail::Log(log_receiver_, LogLevel::Error, "TradingStream: reconnect attempt {} failed: {}", attempt, e.what());
    }
  }
}

void TradingStream::ScheduleStabilityReset() {
  std::thread([this] {
    std::this_thread::sleep_for(std::chrono::seconds(10));
    if (shutting_down_.load(std::memory_order_acquire)) return;
    if (!IsConnected()) return;
    if (reconnect_attempts_.exchange(0, std::memory_order_acq_rel) != 0) {
      detail::Log(
          log_receiver_, LogLevel::Debug, "TradingStream: connection stable for 10s; reconnect attempt counter reset");
    }
  }).detach();
}

void TradingStream::HandleMessage(const std::string& payload) {
  try {
    json j = json::parse(payload);
    // Unified shape.
    if (j.contains("T") && j.value("T", "") == "trade_updates") {
      TradeUpdate update;
      update.event = j.value("event", "");
      update.timestamp = j.value("timestamp", j.value("created_at", ""));
      update.position_qty = opt<std::string>(j, "position_qty");
      update.price = opt<std::string>(j, "price");
      update.qty = opt<std::string>(j, "qty");
      if (j.contains("order")) update.order = parse_order_message(j.at("order"));
      trade_update_callbacks_.Dispatch(update);
      return;
    }
    // Legacy shape: {"stream":"trade_updates","data":{...}}.
    if (j.contains("stream") && j.value("stream", "") == "trade_updates" && j.contains("data")) {
      const json& data = j.at("data");
      TradeUpdate update;
      update.event = data.value("event", "");
      update.timestamp = data.value("timestamp", data.value("created_at", ""));
      update.position_qty = opt<std::string>(data, "position_qty");
      update.price = opt<std::string>(data, "price");
      update.qty = opt<std::string>(data, "qty");
      if (data.contains("order")) update.order = parse_order_message(data.at("order"));
      trade_update_callbacks_.Dispatch(update);
    }
  } catch (const json::parse_error& e) {
    detail::Log(log_receiver_, LogLevel::Warning, "TradingStream: failed to parse frame: {}", e.what());
  }
}

CallbackList<TradeUpdate>::Id TradingStream::OnTradeUpdate(std::function<void(const TradeUpdate&)> callback) {
  return trade_update_callbacks_.Subscribe(std::move(callback));
}

void TradingStream::RemoveTradeUpdateCallback(CallbackList<TradeUpdate>::Id id) {
  trade_update_callbacks_.Unsubscribe(id);
}

}  // namespace alpaca
