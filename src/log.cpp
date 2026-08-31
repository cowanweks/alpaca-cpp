#include "alpaca/log.hpp"

#include <spdlog/sinks/stdout_color_sinks.h>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <string>

namespace alpaca {

namespace {

int Rank(LogLevel level) { return static_cast<int>(level); }

LogLevel LevelFromEnv() {
  const char* raw = std::getenv("ALPACA_LOG_LEVEL");
  if (raw == nullptr) return LogLevel::Info;

  std::string value(raw);
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return std::tolower(c); });

  if (value == "debug" || value == "trace") return LogLevel::Debug;
  if (value == "info") return LogLevel::Info;
  if (value == "warn" || value == "warning") return LogLevel::Warning;
  if (value == "error" || value == "err") return LogLevel::Error;
  if (value == "off") return static_cast<LogLevel>(255);
  return LogLevel::Info;
}

std::mutex& LogMutex() {
  static std::mutex mutex;
  return mutex;
}

}  // namespace

const char* ToString(LogLevel level) {
  switch (level) {
    case LogLevel::Debug: return "debug";
    case LogLevel::Info: return "info";
    case LogLevel::Warning: return "warning";
    case LogLevel::Error: return "error";
  }
  return "off";
}

std::ostream& operator<<(std::ostream& stream, LogLevel level) { return stream << ToString(level); }

ILogReceiver* ILogReceiver::Default() {
  static SpdlogLogReceiver receiver;
  return &receiver;
}

namespace {

spdlog::level::level_enum SpdlogLevel(LogLevel level) {
  switch (level) {
    case LogLevel::Debug: return spdlog::level::debug;
    case LogLevel::Info: return spdlog::level::info;
    case LogLevel::Warning: return spdlog::level::warn;
    case LogLevel::Error: return spdlog::level::err;
  }
  return spdlog::level::off;
}

spdlog::level::level_enum SpdlogLevelFromEnv() {
  const LogLevel level = LevelFromEnv();
  return static_cast<std::uint8_t>(level) > static_cast<std::uint8_t>(LogLevel::Error) ? spdlog::level::off
                                                                                       : SpdlogLevel(level);
}

std::shared_ptr<spdlog::logger> DefaultSpdlogLogger() {
  auto logger = spdlog::get("alpaca");
  if (!logger) {
    logger = spdlog::stderr_color_mt("alpaca");
    logger->set_level(SpdlogLevelFromEnv());
  }
  return logger;
}

}  // namespace

SpdlogLogReceiver::SpdlogLogReceiver() : logger_(DefaultSpdlogLogger()) {}

SpdlogLogReceiver::SpdlogLogReceiver(std::shared_ptr<spdlog::logger> logger) : logger_(std::move(logger)) {}

void SpdlogLogReceiver::Receive(LogLevel level, const std::string& msg) { logger_->log(SpdlogLevel(level), msg); }

bool SpdlogLogReceiver::ShouldLog(LogLevel level) const { return logger_->should_log(SpdlogLevel(level)); }

ConsoleLogReceiver::ConsoleLogReceiver(std::ostream& stream, LogLevel min_level)
    : stream_(&stream), min_level_(min_level) {}

void ConsoleLogReceiver::Receive(LogLevel level, const std::string& msg) {
  if (!ShouldLog(level)) return;
  std::lock_guard<std::mutex> lock(LogMutex());
  *stream_ << "[alpaca] [" << ToString(level) << "] " << msg << '\n';
}

bool ConsoleLogReceiver::ShouldLog(LogLevel level) const { return Rank(level) >= Rank(min_level_); }

}  // namespace alpaca
