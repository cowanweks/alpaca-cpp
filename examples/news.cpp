// Fetches recent news articles from Alpaca's news API
// (`GET /v1beta1/news`), optionally filtered by symbol.
//
// Usage:
//   APCA_API_KEY_ID=... APCA_API_SECRET_KEY=... APCA_API_ENVIRONMENT=paper \
//     ./news [symbols] [Limit]
//
//   ./news AAPL,MSFT 5
//   ./news              # all symbols, default Limit (10)

#include <dotenv.h>

#include <iostream>

#include "alpaca/exceptions.hpp"
#include "alpaca/rest_client.hpp"

int main(int argc, char** argv) {
  dotenv::init();

  alpaca::NewsParams params;
  if (argc > 1) params.symbols = argv[1];
  if (argc > 2) params.limit = static_cast<std::uint32_t>(std::stoul(argv[2]));

  try {
    auto client = alpaca::RestClient::Builder().SetKeyFromEnv().Build();

    auto page = client->GetNews(params);
    std::cout << page.news.size() << " article(s):" << std::endl;
    for (const auto& article : page.news) {
      std::cout << "- [" << article.created_at << "] " << article.headline << " (source=" << article.source << ")"
                << std::endl;
      std::cout << "  url=" << article.url << std::endl;
      if (!article.symbols.empty()) {
        std::cout << "  symbols=";
        for (std::size_t i = 0; i < article.symbols.size(); ++i) {
          if (i > 0) std::cout << ",";
          std::cout << article.symbols[i];
        }
        std::cout << std::endl;
      }
      if (!article.summary.empty()) std::cout << "  summary=" << article.summary << std::endl;
    }
    if (page.next_page_token) { std::cout << "next_page_token=" << *page.next_page_token << std::endl; }
  } catch (const alpaca::Exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
