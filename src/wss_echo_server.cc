#include <cstdlib>
#include <iostream>
#include <string>
#include "asio_stub.hpp"
#include "cxxopts.hpp"
#include "websocketpp/config/asio.hpp"
#include "websocketpp/server.hpp"

typedef websocketpp::server<websocketpp::config::asio_tls> server;
typedef websocketpp::config::asio::message_type::ptr message_ptr;
typedef websocketpp::lib::shared_ptr<websocketpp::lib::asio::ssl::context>
    context_ptr;

void on_message(server* s, websocketpp::connection_hdl hdl, message_ptr msg) {
  websocketpp::lib::error_code ec;
  s->send(hdl, msg->get_payload(), msg->get_opcode(), ec);
}

static std::string g_cert_path;
static std::string g_key_path;

context_ptr on_tls_init(websocketpp::connection_hdl) {
  namespace asio = websocketpp::lib::asio;
  context_ptr ctx = websocketpp::lib::make_shared<asio::ssl::context>(
      asio::ssl::context::sslv23);
  asio::error_code ec;
  ctx->set_options(
      asio::ssl::context::default_workarounds | asio::ssl::context::no_sslv2 |
          asio::ssl::context::no_sslv3 | asio::ssl::context::single_dh_use,
      ec);
  ctx->use_certificate_chain_file(g_cert_path, ec);
  ctx->use_private_key_file(g_key_path, asio::ssl::context::pem, ec);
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
  websocketpp::lib::error_code init_ec;
  srv.init_asio(init_ec);
  srv.set_message_handler(websocketpp::lib::bind(
      &on_message, &srv, websocketpp::lib::placeholders::_1,
      websocketpp::lib::placeholders::_2));
  srv.set_tls_init_handler(
      websocketpp::lib::bind(&on_tls_init, websocketpp::lib::placeholders::_1));
  srv.listen(port, init_ec);
  if (init_ec) {
    std::cout << "Listen failed: " << init_ec.message() << std::endl;
    return 1;
  }
  srv.start_accept(init_ec);
  if (init_ec) {
    std::cout << "Start accept failed: " << init_ec.message() << std::endl;
    return 1;
  }
  srv.run();
}
