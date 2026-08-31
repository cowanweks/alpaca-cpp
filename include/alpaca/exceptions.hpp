#pragma once

// Exception types for `alpaca::RestClient`/`alpaca::MarketDataStream`/
// `alpaca::TradingStream`, following the databento-cpp convention of a
// small hierarchy rooted at `alpaca::Exception`.

#include <cstdint>
#include <exception>
#include <optional>
#include <sstream>
#include <string>

namespace alpaca {

class Exception : public std::exception {
 public:
  explicit Exception(std::string message) : message_(std::move(message)) {}

  const char* what() const noexcept override { return message_.c_str(); }
  const std::string& Message() const { return message_; }

 private:
  std::string message_;
};

class HttpRequestError : public Exception {
 public:
  HttpRequestError(std::string message, std::string request_path = {})
      : Exception("HTTP request error" + FormatPath(request_path) + ": " + message),
        request_path_(std::move(request_path)) {}

  const std::string& RequestPath() const { return request_path_; }

 private:
  static std::string FormatPath(const std::string& request_path) {
    return request_path.empty() ? "" : " [" + request_path + "]";
  }
  std::string request_path_;
};

class HttpResponseError : public Exception {
 public:
  HttpResponseError(int status_code,
                    std::string server_message,
                    std::string request_path = {},
                    std::optional<int> code = std::nullopt)
      : Exception(FormatMessage(status_code, server_message, request_path, code)),
        status_code_(status_code),
        request_path_(std::move(request_path)),
        server_message_(std::move(server_message)),
        code_(code) {}

  int StatusCode() const { return status_code_; }
  const std::string& RequestPath() const { return request_path_; }
  const std::string& ServerMessage() const { return server_message_; }
  std::optional<int> Code() const { return code_; }

 private:
  static std::string FormatMessage(int status_code,
                                   const std::string& server_message,
                                   const std::string& request_path,
                                   std::optional<int> code) {
    std::ostringstream oss;
    oss << "Alpaca API error [" << status_code << "]";
    if (code) oss << " (code " << *code << ")";
    if (!request_path.empty()) oss << " [" << request_path << "]";
    oss << ": " << server_message;
    return oss.str();
  }

  int status_code_ = 0;
  std::string request_path_;
  std::string server_message_;
  std::optional<int> code_;
};

class JsonResponseError : public Exception {
 public:
  explicit JsonResponseError(std::string message) : Exception("JSON response error: " + message) {}

  static JsonResponseError ParseError(std::string details) { return JsonResponseError("parse error: " + details); }
  static JsonResponseError MissingKey(std::string key) { return JsonResponseError("missing key: " + key); }
  static JsonResponseError TypeMismatch(std::string key, std::string expected) {
    return JsonResponseError("type mismatch for " + key + ": expected " + expected);
  }
};

class AuthError : public Exception {
 public:
  explicit AuthError(std::string message) : Exception("authentication error: " + message) {}
};

class TimeoutError : public Exception {
 public:
  explicit TimeoutError(std::string message) : Exception("timed out: " + message) {}
};

class DisconnectedError : public Exception {
 public:
  DisconnectedError() : Exception("not connected") {}
  explicit DisconnectedError(std::string message) : Exception("disconnected: " + message) {}
};

class InvalidArgumentError : public Exception {
 public:
  InvalidArgumentError(std::string method_name, std::string param_name, std::string details)
      : Exception("invalid argument in " + method_name + "(" + param_name + "): " + details),
        method_name_(std::move(method_name)),
        param_name_(std::move(param_name)),
        details_(std::move(details)) {}

  explicit InvalidArgumentError(std::string details)
      : Exception("invalid argument: " + details), details_(std::move(details)) {}

  const std::string& MethodName() const { return method_name_; }
  const std::string& ParamName() const { return param_name_; }
  const std::string& Details() const { return details_; }

 private:
  std::string method_name_;
  std::string param_name_;
  std::string details_;
};

}  // namespace alpaca
