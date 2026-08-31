#pragma once

// Databento-style logging hooks for alpaca_cpp. Clients may provide an
// `ILogReceiver` via their Builder; the default forwards to a named
// spdlog logger ("alpaca", stderr, color-coded levels) whose level honors
// ALPACA_LOG_LEVEL.

#include <spdlog/spdlog.h>

#include <cstdint>
#include <iosfwd>
#include <memory>
#include <ostream>
#include <sstream>
#include <string>

namespace alpaca {

enum class LogLevel : std::uint8_t { Debug, Info, Warning, Error };

const char* ToString(LogLevel level);
std::ostream& operator<<(std::ostream& stream, LogLevel level);

class ILogReceiver {
 public:
  static ILogReceiver* Default();
  virtual ~ILogReceiver() = default;

  virtual void Receive(LogLevel level, const std::string& msg) = 0;
  virtual bool ShouldLog(LogLevel level) const { return true; }
};

class NullLogReceiver : public ILogReceiver {
 public:
  void Receive(LogLevel, const std::string&) override {}
  bool ShouldLog(LogLevel) const override { return false; }
};

class ConsoleLogReceiver : public ILogReceiver {
 public:
  explicit ConsoleLogReceiver(std::ostream& stream, LogLevel min_level = LogLevel::Info);

  void Receive(LogLevel level, const std::string& msg) override;
  bool ShouldLog(LogLevel level) const override;

 private:
  std::ostream* stream_;
  LogLevel min_level_;
};

//! Forwards library logs to spdlog — the default receiver. With no
//! logger argument it lazily creates (or reuses) a color stderr logger
//! named "alpaca" whose level is read from the `ALPACA_LOG_LEVEL`
//! environment variable (`debug`/`info`/`warn`/`error`/`off`, default
//! `info`); pass your own spdlog logger to integrate with the embedding
//! application's sinks instead.
class SpdlogLogReceiver : public ILogReceiver {
 public:
  SpdlogLogReceiver();
  explicit SpdlogLogReceiver(std::shared_ptr<spdlog::logger> logger);

  void Receive(LogLevel level, const std::string& msg) override;
  bool ShouldLog(LogLevel level) const override;

 private:
  std::shared_ptr<spdlog::logger> logger_;
};

namespace detail {

template <typename T>
std::string LogArgToString(const T& value) {
  std::ostringstream oss;
  oss << value;
  return oss.str();
}

inline void ReplaceOne(std::string& format, const std::string& value) {
  const std::size_t pos = format.find("{}");
  if (pos == std::string::npos) {
    format += " ";
    format += value;
    return;
  }
  format.replace(pos, 2, value);
}

template <typename... Args>
std::string FormatLogMessage(std::string format, const Args&... args) {
  (ReplaceOne(format, LogArgToString(args)), ...);
  return format;
}

template <typename... Args>
void Log(ILogReceiver* receiver, LogLevel level, std::string format, const Args&... args) {
  if (receiver == nullptr || !receiver->ShouldLog(level)) return;
  receiver->Receive(level, FormatLogMessage(std::move(format), args...));
}

}  // namespace detail

}  // namespace alpaca
