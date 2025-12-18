#include <atomic>
#include <chrono>
#include <csignal>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include "asio_stub.hpp"
#include "cxxopts.hpp"
#include "websocketpp/client.hpp"
#include "websocketpp/config/asio_no_tls_client.hpp"

using ws_client_t = websocketpp::client<websocketpp::config::asio_client>;

void on_open(ws_client_t* c,
             websocketpp::connection_hdl hdl,
             std::shared_ptr<websocketpp::connection_hdl> phdl,
             std::atomic<bool>* connected) {
  *phdl = hdl;
  connected->store(true);
}

void on_message(ws_client_t* c,
                websocketpp::connection_hdl hdl,
                ws_client_t::message_ptr msg) {
  std::cout << "RECV: " << msg->get_payload() << std::endl;
}

void on_close(ws_client_t* c,
              websocketpp::connection_hdl hdl,
              std::atomic<bool>* connected,
              std::atomic<bool>* stop) {
  connected->store(false);
  stop->store(true);
  websocketpp::lib::error_code ec;
  auto con = c->get_con_from_hdl(hdl, ec);
  if (!ec && con) {
    std::cout << "CLOSE code: " << con->get_remote_close_code()
              << " reason: " << con->get_remote_close_reason() << std::endl;
    auto tec = con->get_transport_ec();
    if (tec) {
      std::cout << "Transport error: " << tec.value() << " " << tec.message()
                << std::endl;
    }
    auto lec = con->get_ec();
    if (lec) {
      std::cout << "Error: " << lec.value() << " " << lec.message()
                << std::endl;
    }
  }
  c->stop_perpetual();
}

void on_fail(ws_client_t* c,
             websocketpp::connection_hdl hdl,
             std::atomic<bool>* connected,
             std::atomic<bool>* stop) {
  connected->store(false);
  stop->store(true);
  websocketpp::lib::error_code ec;
  auto con = c->get_con_from_hdl(hdl, ec);
  if (!ec && con) {
    std::cout << "FAIL: " << con->get_ec() << " " << con->get_ec().message()
              << std::endl;
    auto tec = con->get_transport_ec();
    if (tec) {
      std::cout << "Transport error: " << tec.value() << " " << tec.message()
                << std::endl;
    }
  }
  c->stop_perpetual();
}

int run_ws_client_with_uri(const std::string& uri) {
  ws_client_t c;
  c.clear_access_channels(websocketpp::log::alevel::all);
  websocketpp::lib::error_code init_ec;
  c.init_asio(init_ec);
  c.start_perpetual();
  auto hdl_ptr = std::make_shared<websocketpp::connection_hdl>();
  std::atomic<bool> connected(false);
  std::atomic<bool> stop(false);
  c.set_open_handler(websocketpp::lib::bind(
      &on_open, &c, websocketpp::lib::placeholders::_1, hdl_ptr, &connected));
  c.set_message_handler(websocketpp::lib::bind(
      &on_message, &c, websocketpp::lib::placeholders::_1,
      websocketpp::lib::placeholders::_2));
  c.set_close_handler(websocketpp::lib::bind(
      &on_close, &c, websocketpp::lib::placeholders::_1, &connected, &stop));
  c.set_fail_handler(websocketpp::lib::bind(
      &on_fail, &c, websocketpp::lib::placeholders::_1, &connected, &stop));
  websocketpp::lib::error_code ec;
  ws_client_t::connection_ptr con = c.get_connection(uri, ec);
  if (ec) {
    std::cout << "Failed to connect: " << ec.message() << std::endl;
    return 1;
  }
  c.connect(con);

  std::thread ws_thread([&c]() { c.run(); });
  std::thread input_thread([&c, hdl_ptr, &connected, &stop]() {
    while (!connected.load() && !stop.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (stop.load()) {
      return;
    }
    std::string line;
    while (std::getline(std::cin, line)) {
      if (line == ":q" || line == "quit" || line == "exit") {
        break;
      }
      std::cout << "SEND: " << line << std::endl;
      websocketpp::lib::error_code ec;
      c.send(*hdl_ptr, line, websocketpp::frame::opcode::text, ec);
    }
    if (connected.load()) {
      std::cout << "Close connection" << std::endl;
      stop.store(true);
      websocketpp::lib::error_code ec;
      c.close(*hdl_ptr, websocketpp::close::status::normal, "BYE", ec);
    }
  });
  input_thread.join();
  ws_thread.join();
  return 0;
}

int run_ws_client(const cxxopts::ParseResult& result) {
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

  return run_ws_client_with_uri(uri);
}

int main(int argc, char* argv[]) {
  cxxopts::Options opts("ws_echo_client", "WebSocket echo client");
  opts.add_options()("u,uri", "WS URI", cxxopts::value<std::string>())(
      "h,host", "Host",
      cxxopts::value<std::string>()->default_value("localhost"))(
      "p,port", "Port", cxxopts::value<int>())("help", "Help");
  auto result = opts.parse(argc, argv);
  if (result.count("help") || (!result.count("uri") && !result.count("port"))) {
    std::cout << opts.help() << std::endl;
    return 1;
  }

  return run_ws_client(result);
}
