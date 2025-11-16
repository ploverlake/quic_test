#include <iostream>
#include <string>
#include "cxxopts.hpp"
#include "websocketpp/client.hpp"
#include "websocketpp/config/asio_no_tls_client.hpp"

typedef websocketpp::client<websocketpp::config::asio_client> client;

using websocketpp::lib::bind;
using websocketpp::lib::placeholders::_1;
using websocketpp::lib::placeholders::_2;

void on_open(client* c,
             websocketpp::connection_hdl hdl,
             const std::string& msg) {
  c->send(hdl, msg, websocketpp::frame::opcode::text);
}

void on_message(client* c,
                websocketpp::connection_hdl hdl,
                client::message_ptr msg) {
  std::cout << msg->get_payload() << std::endl;
  c->close(hdl, websocketpp::close::status::normal, "");
}

int main(int argc, char* argv[]) {
  cxxopts::Options opts("ws_echo_client", "WebSocket echo client");
  opts.add_options()("u,uri", "WS URI", cxxopts::value<std::string>())(
      "h,host", "Host",
      cxxopts::value<std::string>()->default_value("localhost"))(
      "p,port", "Port", cxxopts::value<int>())(
      "m,message", "Message payload",
      cxxopts::value<std::string>()->default_value("hello"))("help", "Help");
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
    uri = std::string("ws://") + host + ":" + std::to_string(port);
  }

  std::string msg = result["message"].as<std::string>();
  client c;
  c.clear_access_channels(websocketpp::log::alevel::all);
  c.init_asio();
  c.set_open_handler(bind(&on_open, &c, _1, msg));
  c.set_message_handler(bind(&on_message, &c, _1, _2));
  websocketpp::lib::error_code ec;
  client::connection_ptr con = c.get_connection(uri, ec);
  if (ec) {
    return 1;
  }
  c.connect(con);
  c.run();
}
