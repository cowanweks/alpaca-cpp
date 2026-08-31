// Fetches and prints the account for the configured Alpaca API key.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./GetAccount

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main() {
  dotenv::init();  // Loads variables from a .env file in the working
                   // directory (if present); a no-op if there isn't one.

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();
    auto assets = client->ListAssets();

    for (const auto& asset : assets) {
      std::cout << "id=" << asset.id << " status=" << asset.status << " currency=" << asset.asset_class
                << " exchange=" << asset.exchange << " symbol=" << asset.symbol << " name=" << asset.name
                << " tradable=" << (asset.tradable ? "true" : "false")
                << " marginable=" << (asset.marginable ? "true" : "false")
                << " shortable=" << (asset.shortable ? "true" : "false")
                << " easy_to_borrow=" << (asset.easy_to_borrow ? "true" : "false")
                << " fractionable=" << (asset.fractionable ? "true" : "false") << std::endl;
    }
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
