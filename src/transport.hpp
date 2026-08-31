#pragma once

// Internal WebSocket transport: a thin wrapper around `websocketpp`'s TLS
// client (`websocketpp::config::asio_tls_client`) that owns the ASIO
// `io_context` and its background thread, and exposes a small
// send/receive/close surface to `WebSocketClient`. Not part of the public
// API -- see `alpaca/websocket_client.hpp` for the library's actual entry
// point.
//
// Adapted from `ctrader_cpp`'s `src/transport.hpp`/`.cpp`, but sends/
// receives **text** WS frames rather than binary ones -- Alpaca's stream
// protocol is JSON-over-text-WS (each frame is a JSON object or array),
// unlike cTrader's protobuf-over-binary-WS.

// ASIO_STANDALONE is defined by CMakeLists.txt (target_compile_definitions)
// so it's consistent across every translation unit that includes ASIO
// headers, not just this one.
#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <websocketpp/client.hpp>
#include <websocketpp/config/asio_client.hpp>

#include "alpaca/log.hpp"

namespace alpaca::detail {

using WsppClient = websocketpp::client<websocketpp::config::asio_tls_client>;
using WsppConnectionHdl = websocketpp::connection_hdl;

/// Owns one WebSocket connection's lifetime: the ASIO `io_context`, its
/// background thread, and the underlying TLS socket. Constructed fresh for
/// every (re)connection attempt by `WebSocketClient`.
class Transport {
 public:
  using MessageHandler = std::function<void(const std::string&)>;
  using CloseHandler = std::function<void()>;

  explicit Transport(ILogReceiver* log_receiver = ILogReceiver::Default());
  ~Transport();

  Transport(const Transport&) = delete;
  Transport& operator=(const Transport&) = delete;

  /// Connects to `url` (`ws://`/`wss://`), blocking until the handshake
  /// completes or `timeout` elapses. Throws `alpaca::Exception` on
  /// failure. Starts the background I/O thread on success.
  void Connect(const std::string& url, std::chrono::milliseconds timeout);

  /// Sends `payload` as one text WS frame. Thread-safe; may be called
  /// concurrently with the I/O thread's read loop.
  void send_text(const std::string& payload);

  /// Closes the connection and stops the I/O thread. Safe to call multiple
  /// times / on an already-closed transport.
  void close();

  bool is_open() const { return open_.load(std::memory_order_acquire); }

  /// Registers the callback invoked (on the I/O thread) for every inbound
  /// text message. Must be set before `Connect()`.
  void on_message(MessageHandler handler) { message_handler_ = std::move(handler); }

  /// Registers the callback invoked (on the I/O thread) when the connection
  /// closes for any reason (server close, network error, ...). Must be set
  /// before `Connect()`.
  void on_close(CloseHandler handler) { close_handler_ = std::move(handler); }

 private:
  WsppClient endpoint_;
  WsppConnectionHdl handle_;
  std::thread io_thread_;
  std::atomic<bool> open_{false};
  std::mutex send_mutex_;
  ILogReceiver* log_receiver_;

  MessageHandler message_handler_;
  CloseHandler close_handler_;
};

}  // namespace alpaca::detail
