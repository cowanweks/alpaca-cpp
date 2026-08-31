// Fetches and prints a single tradable asset by symbol or asset ID.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./GetAsset AAPL

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  const std::string symbol_or_id = argc > 1 ? argv[1] : "AAPL";

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();
    auto asset = client->GetAsset(symbol_or_id);

    std::cout << "id=" << asset.id << " symbol=" << asset.symbol << " name=" << asset.name
              << " exchange=" << asset.exchange << " asset_class=" << asset.asset_class << " status=" << asset.status
              << " tradable=" << (asset.tradable ? "true" : "false")
              << " marginable=" << (asset.marginable ? "true" : "false")
              << " shortable=" << (asset.shortable ? "true" : "false")
              << " easy_to_borrow=" << (asset.easy_to_borrow ? "true" : "false")
              << " fractionable=" << (asset.fractionable ? "true" : "false") << std::endl;
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
