#include <cstdlib>
#include <iostream>
#include <string>
#include "cxxopts.hpp"
#include "websocketpp/config/asio.hpp"
#include "websocketpp/server.hpp"

typedef websocketpp::server<websocketpp::config::asio_tls> server;
typedef websocketpp::config::asio::message_type::ptr message_ptr;
typedef websocketpp::lib::shared_ptr<websocketpp::lib::asio::ssl::context>
    context_ptr;

using websocketpp::lib::bind;
using websocketpp::lib::placeholders::_1;
using websocketpp::lib::placeholders::_2;

void on_message(server* s, websocketpp::connection_hdl hdl, message_ptr msg) {
  try {
    s->send(hdl, msg->get_payload(), msg->get_opcode());
  } catch (websocketpp::exception const&) {
  }
}

static std::string g_cert_path;
static std::string g_key_path;

context_ptr on_tls_init(websocketpp::connection_hdl) {
  namespace asio = websocketpp::lib::asio;
  context_ptr ctx = websocketpp::lib::make_shared<asio::ssl::context>(
      asio::ssl::context::sslv23);
  try {
    ctx->set_options(
        asio::ssl::context::default_workarounds | asio::ssl::context::no_sslv2 |
        asio::ssl::context::no_sslv3 | asio::ssl::context::single_dh_use);
    ctx->use_certificate_chain_file(g_cert_path);
    ctx->use_private_key_file(g_key_path, asio::ssl::context::pem);
  } catch (std::exception&) {
  }
  return ctx;
}

int main(int argc, char* argv[]) {
  cxxopts::Options opts("wss_echo_server", "WebSocket TLS echo server");
  opts.add_options()("c,cert", "Certificate chain",
                     cxxopts::value<std::string>())(
      "k,key", "Private key", cxxopts::value<std::string>())(
      "p,port", "Listen port", cxxopts::value<int>())("h,help", "Help");
  auto result = opts.parse(argc, argv);
  if (result.count("help") || !result.count("cert") || !result.count("key") ||
      !result.count("port")) {
    std::cout << opts.help() << std::endl;
    return 1;
  }

  g_cert_path = result["cert"].as<std::string>();
  g_key_path = result["key"].as<std::string>();
  int port = result["port"].as<int>();
  if (port <= 0) {
    return 1;
  }

  server srv;
  srv.clear_access_channels(websocketpp::log::alevel::all);
  srv.init_asio();
  srv.set_message_handler(bind(&on_message, &srv, _1, _2));
  srv.set_tls_init_handler(bind(&on_tls_init, _1));
  srv.listen(port);
  srv.start_accept();
  srv.run();
}
