// Closes one open position, optionally by a specific quantity or
// percentage rather than the whole thing.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./ClosePosition AAPL [qty] [percentage]
//
//   ./ClosePosition AAPL          # closes the entire position
//   ./ClosePosition AAPL 1        # closes 1 share
//   ./ClosePosition AAPL "" 50    # closes 50% of the position

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  if (argc < 2) {
    std::cerr << "Usage: " << argv[0] << " <symbol> [qty] [percentage]" << std::endl;
    return 1;
  }

  const std::string symbol = argv[1];

  alpaca::ClosePositionRequest request;
  if (argc > 2 && std::string(argv[2]).empty() == false) request.qty = argv[2];
  if (argc > 3 && std::string(argv[3]).empty() == false) request.percentage = argv[3];

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    auto position = client->ClosePosition(symbol, request);
    std::cout << "Closing " << symbol << " (was qty=" << position.qty << " " << position.side << ")" << std::endl;
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
