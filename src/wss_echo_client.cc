#include <iostream>
#include <string>
#include "asio_stub.hpp"
#include "cxxopts.hpp"
#include "websocketpp/client.hpp"
#include "websocketpp/config/asio_client.hpp"

typedef websocketpp::client<websocketpp::config::asio_tls_client> client;

typedef websocketpp::lib::shared_ptr<websocketpp::lib::asio::ssl::context>
    context_ptr;

void on_open(client* c,
             websocketpp::connection_hdl hdl,
             const std::string& msg) {
  websocketpp::lib::error_code ec;
  c->send(hdl, msg, websocketpp::frame::opcode::text, ec);
}

void on_message(client* c,
                websocketpp::connection_hdl hdl,
                client::message_ptr msg) {
  std::cout << msg->get_payload() << std::endl;
  websocketpp::lib::error_code ec;
  c->close(hdl, websocketpp::close::status::normal, "", ec);
}

context_ptr on_tls_init() {
  namespace asio = websocketpp::lib::asio;
  context_ptr ctx = websocketpp::lib::make_shared<asio::ssl::context>(
      asio::ssl::context::sslv23);
  asio::error_code ec;
  ctx->set_verify_mode(asio::ssl::verify_none, ec);
  return ctx;
}

int main(int argc, char* argv[]) {
  cxxopts::Options opts("wss_echo_client", "WebSocket TLS echo client");
  opts.add_options()("u,uri", "WSS URI", cxxopts::value<std::string>())(
      "h,host", "Host",
      cxxopts::value<std::string>()->default_value("localhost"))(
      "p,port", "Port", cxxopts::value<int>())(
      "m,message", "Message payload",
      cxxopts::value<std::string>()->default_value("hello tls"))("help",
                                                                 "Help");
  auto result = opts.parse(argc, argv);
  if (result.count("help") || (!result.count("uri") && !result.count("port"))) {
    std::cout << opts.help() << std::endl;
    return 1;
  }

  std::string uri;
  if (result.count("uri")) {
    uri = result["uri"].as<std::string>();
  } else {
    std::string host = result["host"].as<std::string>();
    int port = result["port"].as<int>();
    if (port <= 0) {
      return 1;
    }
    uri = std::string("wss://") + host + ":" + std::to_string(port);
  }

  std::string msg = result["message"].as<std::string>();
  client c;
  c.clear_access_channels(websocketpp::log::alevel::all);
  websocketpp::lib::error_code init_ec;
  c.init_asio(init_ec);
  c.set_tls_init_handler(websocketpp::lib::bind(&on_tls_init));
  c.set_open_handler(websocketpp::lib::bind(
      &on_open, &c, websocketpp::lib::placeholders::_1, msg));
  c.set_message_handler(websocketpp::lib::bind(
      &on_message, &c, websocketpp::lib::placeholders::_1,
      websocketpp::lib::placeholders::_2));
  websocketpp::lib::error_code ec;
  client::connection_ptr con = c.get_connection(uri, ec);
  if (ec) {
    return 1;
  }
  c.connect(con);
  c.run();
}
