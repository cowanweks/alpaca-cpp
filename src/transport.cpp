#include "transport.hpp"

#include <condition_variable>
#include <mutex>
#include <websocketpp/common/connection_hdl.hpp>

#include "alpaca/exceptions.hpp"
#include "alpaca/log.hpp"

namespace alpaca::detail {

namespace {

std::shared_ptr<asio::ssl::context> on_tls_init() {
  auto ctx = std::make_shared<asio::ssl::context>(asio::ssl::context::tlsv12_client);
  try {
    ctx->set_options(asio::ssl::context::default_workarounds | asio::ssl::context::no_sslv2 |
                     asio::ssl::context::no_sslv3 | asio::ssl::context::single_dh_use);
    ctx->set_verify_mode(asio::ssl::verify_peer);
    ctx->set_default_verify_paths();
  } catch (const std::exception&) {
    // Fall through with whatever was configured; Connect() will surface a
    // handshake failure if the context is genuinely unusable.
  }
  return ctx;
}

}  // namespace

Transport::Transport(ILogReceiver* log_receiver)
    : log_receiver_(log_receiver != nullptr ? log_receiver : ILogReceiver::Default()) {
  endpoint_.clear_access_channels(websocketpp::log::alevel::all);
  endpoint_.clear_error_channels(websocketpp::log::elevel::all);
  endpoint_.init_asio();
  endpoint_.start_perpetual();

  // Configure ASIO for aggressive connection SetTimeout handling: use SO_KEEPALIVE
  // and TCP_NODELAY to reduce latency and detect dropped connections faster.
  // This prevents long hangs during TCP/TLS negotiation phases.
  endpoint_.set_socket_init_handler(
      [](websocketpp::connection_hdl, asio::ssl::stream<asio::basic_stream_socket<asio::ip::tcp>>& s) {
        websocketpp::lib::error_code ec;
        auto& lowest = s.lowest_layer();
        auto _ = lowest.set_option(asio::socket_base::keep_alive(true), ec);
        auto _2 = lowest.set_option(asio::ip::tcp::no_delay(true), ec);
      });

  endpoint_.set_tls_init_handler([](websocketpp::connection_hdl) { return on_tls_init(); });
}

Transport::~Transport() { close(); }

void Transport::Connect(const std::string& url, std::chrono::milliseconds timeout) {
  detail::Log(log_receiver_, LogLevel::Debug, "transport: connecting to {}", url);
  websocketpp::lib::error_code ec;
  auto con = endpoint_.get_connection(url, ec);
  if (ec) {
    detail::Log(
        log_receiver_, LogLevel::Error, "transport: failed to create WS connection to {}: {}", url, ec.message());
    throw InvalidArgumentError("failed to create WS connection: " + ec.message());
  }

  con->append_header("User-Agent", "alpaca-cpp/0.1 (websocketpp; +https://github.com/zaphoyd/websocketpp)");

  // websocketpp enforces its own internal open-handshake timer (defaults to
  // 5000ms) independent of the outer condition_variable wait below. Align it
  // with the caller-supplied SetTimeout so a single knob controls the whole
  // connection attempt.
  con->set_open_handshake_timeout(static_cast<long>(timeout.count()));

  // Set socket-level connection parameters to reduce TCP/TLS setup latency.
  // Keep-alive helps detect dead connections faster; TCP_NODELAY reduces
  // latency in the handshake phase.
  con->set_socket_init_handler(
      [](websocketpp::connection_hdl, asio::ssl::stream<asio::basic_stream_socket<asio::ip::tcp>>& s) {
        websocketpp::lib::error_code ec;
        auto& lowest = s.lowest_layer();
        auto _ = lowest.set_option(asio::socket_base::keep_alive(true), ec);
        auto _2 = lowest.set_option(asio::ip::tcp::no_delay(true), ec);
      });

  std::mutex handshake_mutex;
  std::condition_variable handshake_cv;
  bool handshake_done = false;
  bool handshake_ok = false;
  std::string handshake_error;

  con->set_open_handler([&](WsppConnectionHdl hdl) {
    handle_ = hdl;
    open_.store(true, std::memory_order_release);
    {
      std::lock_guard<std::mutex> lock(handshake_mutex);
      handshake_done = true;
      handshake_ok = true;
    }
    handshake_cv.notify_all();
  });

  con->set_fail_handler([&](WsppConnectionHdl hdl) {
    auto failed_con = endpoint_.get_con_from_hdl(hdl);
    {
      std::lock_guard<std::mutex> lock(handshake_mutex);
      handshake_done = true;
      handshake_ok = false;
      handshake_error = failed_con ? failed_con->get_ec().message() : "connection failed";
    }
    handshake_cv.notify_all();
  });

  con->set_message_handler([this](WsppConnectionHdl, WsppClient::message_ptr msg) {
    if (message_handler_) { message_handler_(msg->get_payload()); }
  });

  con->set_close_handler([this](WsppConnectionHdl) {
    open_.store(false, std::memory_order_release);
    detail::Log(log_receiver_, LogLevel::Debug, "transport: connection closed");
    if (close_handler_) close_handler_();
  });

  endpoint_.connect(con);

  io_thread_ = std::thread([this] { endpoint_.run(); });

  {
    std::unique_lock<std::mutex> lock(handshake_mutex);
    const bool signaled = handshake_cv.wait_for(lock, timeout, [&] { return handshake_done; });
    if (!signaled) {
      lock.unlock();
      close();
      detail::Log(log_receiver_, LogLevel::Error, "transport: handshake timed out connecting to {}", url);
      throw TimeoutError("WebSocket handshake to " + url);
    }
    if (!handshake_ok) {
      lock.unlock();
      close();
      detail::Log(
          log_receiver_, LogLevel::Error, "transport: handshake failed connecting to {}: {}", url, handshake_error);
      throw InvalidArgumentError("WebSocket handshake failed: " + handshake_error);
    }
  }
  detail::Log(log_receiver_, LogLevel::Debug, "transport: handshake complete for {}", url);
}

void Transport::send_text(const std::string& payload) {
  std::lock_guard<std::mutex> lock(send_mutex_);
  websocketpp::lib::error_code ec;
  endpoint_.send(handle_, payload, websocketpp::frame::opcode::text, ec);
  if (ec) {
    detail::Log(log_receiver_, LogLevel::Error, "transport: send failed: {}", ec.message());
    throw DisconnectedError();
  }
}

void Transport::close() {
  if (open_.exchange(false, std::memory_order_acq_rel)) {
    websocketpp::lib::error_code ec;
    endpoint_.close(handle_, websocketpp::close::status::normal, "client closing", ec);
  }
  endpoint_.stop_perpetual();
  if (io_thread_.joinable()) { io_thread_.join(); }
}

}  // namespace alpaca::detail
