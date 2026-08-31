#include "alpaca/config.hpp"

#include <ostream>

#include "alpaca/exceptions.hpp"

namespace alpaca {

const char* ToString(Environment environment) {
  switch (environment) {
    case Environment::Paper: return "paper";
    case Environment::Live: return "live";
  }
  throw InvalidArgumentError("unknown Environment");
}

std::ostream& operator<<(std::ostream& stream, Environment environment) { return stream << ToString(environment); }

const char* ToString(DataFeed feed) {
  switch (feed) {
    case DataFeed::Iex: return "iex";
    case DataFeed::Sip: return "sip";
    case DataFeed::Crypto: return "crypto";
  }
  throw InvalidArgumentError("unknown DataFeed");
}

std::ostream& operator<<(std::ostream& stream, DataFeed feed) { return stream << ToString(feed); }

//
std::string TradingBaseUrl(Environment environment) {
  switch (environment) {
    case Environment::Paper: return "https://paper-api.alpaca.markets";
    case Environment::Live: return "https://api.alpaca.markets";
  }
  throw InvalidArgumentError("unknown Environment");
}

//
std::string MarketDataBaseUrl() { return "https://data.alpaca.markets"; }

//
std::string TradingStreamUrl(Environment environment) {
  switch (environment) {
    case Environment::Paper: return "wss://paper-api.alpaca.markets/stream";
    case Environment::Live: return "wss://api.alpaca.markets/stream";
  }
  throw InvalidArgumentError("unknown Environment");
}

//
std::string MarketDataStreamUrl(DataFeed feed) {
  switch (feed) {
    case DataFeed::Iex: return "wss://stream.data.alpaca.markets/v2/iex";
    case DataFeed::Sip: return "wss://stream.data.alpaca.markets/v2/sip";
    case DataFeed::Crypto: return "wss://stream.data.alpaca.markets/v1beta3/crypto/us";
  }
  throw InvalidArgumentError("unknown DataFeed");
}

}  // namespace alpaca
