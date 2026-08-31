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
    auto account = client->GetAccount();

    std::cout << "id=" << account.id << " status=" << account.status << " currency=" << account.currency << std::endl;
    std::cout << "cash=" << account.cash << " buying_power=" << account.buying_power
              << " portfolio_value=" << account.portfolio_value << std::endl;
    std::cout << "pattern_day_trader=" << (account.pattern_day_trader.value_or(false) ? "true" : "false") << std::endl;
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
