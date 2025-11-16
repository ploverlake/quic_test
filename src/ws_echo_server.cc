#include <iostream>
#include "cxxopts.hpp"
#include "websocketpp/config/asio_no_tls.hpp"
#include "websocketpp/server.hpp"

typedef websocketpp::server<websocketpp::config::asio> server;

using websocketpp::lib::bind;
using websocketpp::lib::placeholders::_1;
using websocketpp::lib::placeholders::_2;

typedef server::message_ptr message_ptr;

void on_message(server* s, websocketpp::connection_hdl hdl, message_ptr msg) {
  try {
    s->send(hdl, msg->get_payload(), msg->get_opcode());
  } catch (websocketpp::exception const&) {
  }
}

int main(int argc, char* argv[]) {
  cxxopts::Options opts("ws_echo_server", "WebSocket echo server");
  opts.add_options()("p,port", "Listen port", cxxopts::value<int>())("h,help",
                                                                     "Help");
  auto result = opts.parse(argc, argv);
  if (result.count("help") || !result.count("port")) {
    std::cout << opts.help() << std::endl;
    return 1;
  }

  int port = result["port"].as<int>();
  if (port <= 0) {
    return 1;
  }

  server srv;
  srv.clear_access_channels(websocketpp::log::alevel::all);
  srv.init_asio();
  srv.set_message_handler(bind(&on_message, &srv, _1, _2));
  srv.listen(port);
  srv.start_accept();
  srv.run();
}
