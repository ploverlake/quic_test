#include <csignal>
#include <iostream>
#include <map>
#include "asio_stub.hpp"
#include "cxxopts.hpp"
#include "websocketpp/config/asio_no_tls.hpp"
#include "websocketpp/server.hpp"

using ws_server_t = websocketpp::server<websocketpp::config::asio>;
using remote_map_t = std::map<websocketpp::connection_hdl,
                              std::string,
                              std::owner_less<websocketpp::connection_hdl>>;

void on_message(ws_server_t* s,
                websocketpp::connection_hdl hdl,
                ws_server_t::message_ptr msg) {
  std::cout << "RECV: " << msg->get_payload() << std::endl;
  websocketpp::lib::error_code ec;
  s->send(hdl, msg->get_payload(), msg->get_opcode(), ec);
}

void on_open(ws_server_t* s, websocketpp::connection_hdl hdl, remote_map_t* r) {
  websocketpp::lib::error_code ec;
  auto con = s->get_con_from_hdl(hdl, ec);
  if (!ec && con) {
    (*r)[hdl] = con->get_remote_endpoint();
  }
}

void on_close(ws_server_t* s,
              websocketpp::connection_hdl hdl,
              remote_map_t* r) {
  websocketpp::lib::error_code ec;
  auto con = s->get_con_from_hdl(hdl, ec);
  if (!ec && con) {
    auto it = r->find(hdl);
    if (it != r->end()) {
      std::cout << "CLOSE: " << it->second
                << " code: " << con->get_remote_close_code()
                << " reason: " << con->get_remote_close_reason() << std::endl;
      r->erase(it);
    } else {
      std::cout << "CLOSE code: " << con->get_remote_close_code()
                << " reason: " << con->get_remote_close_reason() << std::endl;
    }
  } else {
    std::cout << "CLOSE" << std::endl;
  }
}

int run_ws_server_with_port(int port) {
  if (port <= 0) {
    std::cout << "Invalid port: " << port << std::endl;
    return 1;
  }

  ws_server_t srv;
  srv.clear_access_channels(websocketpp::log::alevel::all);
  websocketpp::lib::error_code init_ec;
  srv.init_asio(init_ec);
  remote_map_t remotes;
  srv.set_message_handler(websocketpp::lib::bind(
      &on_message, &srv, websocketpp::lib::placeholders::_1,
      websocketpp::lib::placeholders::_2));
  srv.set_open_handler(websocketpp::lib::bind(
      &on_open, &srv, websocketpp::lib::placeholders::_1, &remotes));
  srv.set_close_handler(websocketpp::lib::bind(
      &on_close, &srv, websocketpp::lib::placeholders::_1, &remotes));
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
  return 0;
}

int run_ws_server(const cxxopts::ParseResult& result) {
  if (!result.count("port")) {
    return 1;
  }
  int port = result["port"].as<int>();
  return run_ws_server_with_port(port);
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
  return run_ws_server(result);
}
