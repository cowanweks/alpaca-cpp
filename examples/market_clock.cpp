// Fetches the current Market clock (is the Market open right now, and
// when does it next open/close) plus the trading calendar for a date
// range -- useful for gating strategies/examples on Market hours (see
// the "why am I not seeing bid/ask" class of question this answers).
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./market_clock [start] [end]
//
//   ./market_clock 2024-01-01 2024-01-07

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  const std::string start = argc > 1 ? argv[1] : "";
  const std::string end = argc > 2 ? argv[2] : "";

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    auto clock = client->GetClock();
    std::cout << "clock: timestamp=" << clock.timestamp << " is_open=" << std::boolalpha << clock.is_open
              << " next_open=" << clock.next_open << " next_close=" << clock.next_close << std::endl;

    auto calendar = client->GetCalendar(start, end);
    std::cout << calendar.size() << " calendar day(s):" << std::endl;
    for (const auto& day : calendar) {
      std::cout << "  date=" << day.date << " open=" << day.open << " close=" << day.close << std::endl;
    }
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
