#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>

#include "cxxopts.hpp"
#include "juice/juice.h"
#include "lsquic.h"
#include "openssl/evp.h"
#include "openssl/rsa.h"
#include "openssl/ssl.h"
#include "openssl/x509.h"
#include "ryml.hpp"
#include "ryml_std.hpp"
#include "uv.h"

namespace {

constexpr uint16_t kQuicUdpPayloadSize = 1200;
constexpr uint64_t kClientEndpointId = 1;
constexpr uint64_t kServerEndpointId = 2;

constexpr auto kEngineTickInterval = std::chrono::milliseconds{10};
constexpr auto kFirstMessageDelay = std::chrono::milliseconds{1000};
constexpr auto kMessageInterval = std::chrono::milliseconds{3000};

constexpr bool kUseEarliestAdvanceTick = false;

enum class EndpointRole {
  kClient,
  kServer,
};

constexpr bool is_client(EndpointRole role) {
  return role == EndpointRole::kClient;
}

constexpr int engine_flags(EndpointRole role) {
  return is_client(role) ? 0 : LSENG_SERVER;
}

void print_timestamped(const char* format, ...) {
  std::array<char, 1024> message{};
  va_list args;
  va_start(args, format);
  vsnprintf(message.data(), message.size(), format, args);
  va_end(args);
  const auto now = std::chrono::system_clock::now();
  const auto tt = std::chrono::system_clock::to_time_t(now);
  const auto ms_since_epoch =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          now.time_since_epoch())
          .count();
  const auto ms = static_cast<int>(ms_since_epoch % 1000);
  std::tm tm{};
  localtime_r(&tt, &tm);
  std::array<char, 32> time_buffer{};
  strftime(time_buffer.data(), time_buffer.size(), "%Y-%m-%d %H:%M:%S", &tm);
  fprintf(stdout, "[%s.%03d] %s", time_buffer.data(), ms, message.data());
  fflush(stdout);
}

const char* version_name(lsquic_version version) {
  switch (version) {
    case LSQVER_043:
      return "Q043";
    case LSQVER_046:
      return "Q046";
    case LSQVER_050:
      return "Q050";
    case LSQVER_ID27:
      return "IETF-Draft-27";
    case LSQVER_ID29:
      return "IETF-Draft-29";
    case LSQVER_I001:
      return "IETF-v1";
    case LSQVER_I002:
      return "IETF-v2";
    case LSQVER_RESVED:
      return "Reserved";
    default:
      return "Unknown";
  }
}

void juice_log_callback(juice_log_level_t level, const char* message) {
  static constexpr std::array<const char*, 6> kLogLevelNames{
      "VERBOSE", "DEBUG", "INFO", "WARN", "ERROR", "FATAL"};
  const auto index = static_cast<size_t>(level);
  const char* level_name =
      index < kLogLevelNames.size() ? kLogLevelNames[index] : "UNKNOWN";
  print_timestamped("[libjuice] [%s] %s\n", level_name, message);
}

int lsquic_log_callback(void*, const char* buffer, size_t length) {
  const auto printable_length = static_cast<int>(
      std::min(length, static_cast<size_t>(std::numeric_limits<int>::max())));
  print_timestamped("[lsquic] %.*s\n", printable_length, buffer);
  return 0;
}

sockaddr_in6 make_virtual_address(uint64_t endpoint_id) {
  sockaddr_in6 address{};
  address.sin6_family = AF_INET6;
  address.sin6_port = htons(static_cast<uint16_t>(10000U + endpoint_id));
  address.sin6_addr.s6_addr[0] = 0xfd;
  for (size_t byte_index = 0; byte_index < sizeof(endpoint_id); ++byte_index) {
    address.sin6_addr.s6_addr[15 - byte_index] =
        static_cast<uint8_t>(endpoint_id >> (byte_index * 8));
  }
  return address;
}

std::string format_address(const sockaddr* address) {
  if (!address) {
    return "<null>";
  }

  char host_address[INET6_ADDRSTRLEN] = {};
  uint16_t port = 0;
  if (address->sa_family == AF_INET6) {
    const auto* ipv6_address = reinterpret_cast<const sockaddr_in6*>(address);
    if (!inet_ntop(AF_INET6, &ipv6_address->sin6_addr, host_address,
                   sizeof(host_address))) {
      return "<invalid IPv6>";
    }
    port = ntohs(ipv6_address->sin6_port);
    return "[" + std::string(host_address) + "]:" + std::to_string(port);
  }
  if (address->sa_family == AF_INET) {
    const auto* ipv4_address = reinterpret_cast<const sockaddr_in*>(address);
    if (!inet_ntop(AF_INET, &ipv4_address->sin_addr, host_address,
                   sizeof(host_address))) {
      return "<invalid IPv4>";
    }
    port = ntohs(ipv4_address->sin_port);
    return std::string(host_address) + ":" + std::to_string(port);
  }
  return "<unknown address family>";
}

std::optional<std::pair<std::string, uint16_t>> get_stun_server() {
#ifndef CONFIG_ROOT
  std::string config_file = "";
#else
  std::string config_file = std::string(CONFIG_ROOT) + "/config.yaml";
#endif

  if (!std::filesystem::exists(config_file)) {
    print_timestamped("[ERROR] Config file '%s' does not exist\n",
                      config_file.c_str());
    return std::nullopt;
  }

  std::ifstream config_stream(config_file);
  if (!config_stream.is_open()) {
    print_timestamped("[ERROR] Failed to open config file '%s'\n",
                      config_file.c_str());
    return std::nullopt;
  }

  std::string stun_host;
  uint16_t stun_port = 0;

  std::string content((std::istreambuf_iterator<char>(config_stream)),
                      std::istreambuf_iterator<char>());
  ryml::Tree tree = ryml::parse_in_arena(ryml::to_csubstr(content));
  if (tree.rootref().has_child("stun_server")) {
    auto stun = tree["stun_server"];
    if (stun.has_child("host")) {
      stun["host"] >> stun_host;
    }
    if (stun.has_child("port")) {
      stun["port"] >> stun_port;
    }
  }

  if (stun_host.empty()) {
    print_timestamped("[ERROR] stun host is empty\n");
    return std::nullopt;
  }
  if (stun_port == 0) {
    print_timestamped("[ERROR] stun port is 0\n");
    return std::nullopt;
  }

  return std::make_pair(stun_host, stun_port);
}

}  // namespace

struct SignalingMailbox {
  std::mutex mutex;
  std::condition_variable condition;
  std::deque<std::string> candidates;
  bool remote_gathering_done = false;
  bool has_remote_sdp = false;
  std::array<char, JUICE_MAX_SDP_STRING_LEN> remote_sdp = {};
  bool server_ready = false;
};

class Endpoint;

struct JuiceAgentDeleter {
  void operator()(juice_agent_t* agent) const {
    if (agent) {
      juice_destroy(agent);
    }
  }
};

struct LsquicEngineDeleter {
  void operator()(lsquic_engine_t* engine) const {
    if (engine) {
      lsquic_engine_destroy(engine);
    }
  }
};

struct SslContextDeleter {
  void operator()(SSL_CTX* context) const {
    if (context) {
      SSL_CTX_free(context);
    }
  }
};

class LsquicRuntime {
 public:
  explicit LsquicRuntime(int flags)
      : initialized_(lsquic_global_init(flags) == 0) {}

  ~LsquicRuntime() {
    if (initialized_) {
      lsquic_global_cleanup();
    }
  }

  LsquicRuntime(const LsquicRuntime&) = delete;
  LsquicRuntime& operator=(const LsquicRuntime&) = delete;

  explicit operator bool() const { return initialized_; }

 private:
  bool initialized_;
};

class Endpoint {
 public:
  Endpoint(std::string name,
           uint16_t port,
           std::shared_ptr<SignalingMailbox> inbox,
           std::shared_ptr<SignalingMailbox> outbox,
           EndpointRole role,
           std::string stun_host,
           uint16_t stun_port)
      : name_(std::move(name)),
        role_(role),
        port_(port),
        stun_host_(std::move(stun_host)),
        stun_port_(stun_port),
        inbox_(std::move(inbox)),
        outbox_(std::move(outbox)),
        local_address_(make_virtual_address(
            is_client(role) ? kClientEndpointId : kServerEndpointId)),
        peer_address_(make_virtual_address(
            is_client(role) ? kServerEndpointId : kClientEndpointId)) {}

  ~Endpoint() {
    engine_.reset();
    agent_.reset();

    if (!loop_) {
      return;
    }

    uv_walk(loop_, close_handle, nullptr);
    uv_run(loop_, UV_RUN_DEFAULT);
    uv_loop_delete(loop_);
    loop_ = nullptr;
  }

  Endpoint(const Endpoint&) = delete;
  Endpoint& operator=(const Endpoint&) = delete;
  Endpoint(Endpoint&&) = delete;
  Endpoint& operator=(Endpoint&&) = delete;

  void run() {
    print_timestamped("[JUICE %s] thread start port=%d client=%d\n",
                      name_.c_str(), port_, is_client(role_));
    loop_ = uv_loop_new();
    if (!loop_) {
      print_timestamped("[JUICE %s] failed to create event loop\n",
                        name_.c_str());
      return;
    }
    should_send_ = false;
    stream_ = nullptr;
    connection_ = nullptr;
    if (uv_async_init(loop_, &packet_notifier_, on_packets_ready) != 0) {
      print_timestamped("[JUICE %s] failed to initialize packet notifier\n",
                        name_.c_str());
      return;
    }
    packet_notifier_.data = this;

    juice_config_t config{};
    config.stun_server_host = stun_host_.c_str();
    config.stun_server_port = stun_port_;
    config.concurrency_mode = JUICE_CONCURRENCY_MODE_THREAD;
    config.local_port_range_begin = port_;
    config.local_port_range_end = port_;
    config.cb_state_changed = on_state_changed;
    config.cb_candidate = on_candidate;
    config.cb_gathering_done = on_gathering_done;
    config.cb_recv = on_receive;
    config.user_ptr = this;
    agent_.reset(juice_create(&config));
    if (!agent_) {
      print_timestamped("[JUICE %s] failed to create agent\n", name_.c_str());
      return;
    }

    std::array<char, JUICE_MAX_SDP_STRING_LEN> local_sdp{};
    if (juice_get_local_description(agent_.get(), local_sdp.data(),
                                    local_sdp.size()) != 0) {
      print_timestamped("[JUICE %s] failed to get local SDP\n", name_.c_str());
      return;
    }
    {
      std::scoped_lock lock(outbox_->mutex);
      std::copy_n(local_sdp.begin(), outbox_->remote_sdp.size(),
                  outbox_->remote_sdp.begin());
      outbox_->remote_sdp.back() = '\0';
      outbox_->has_remote_sdp = true;
    }
    outbox_->condition.notify_all();

    {
      std::unique_lock lock(inbox_->mutex);
      inbox_->condition.wait(lock, [&] { return inbox_->has_remote_sdp; });
    }

    {
      std::scoped_lock lock(inbox_->mutex);
      juice_set_remote_description(agent_.get(), inbox_->remote_sdp.data());
    }

    juice_gather_candidates(agent_.get());
    print_timestamped("[JUICE %s] start gathering\n", name_.c_str());

    bool remote_gathering_set = false;
    while (!completed_.load()) {
      bool performed = false;

      for (;;) {
        std::string candidate;
        {
          std::scoped_lock lock(inbox_->mutex);
          if (inbox_->candidates.empty()) {
            break;
          }
          candidate = std::move(inbox_->candidates.front());
          inbox_->candidates.pop_front();
        }
        print_timestamped("[JUICE %s] add remote %s\n", name_.c_str(),
                          candidate.c_str());
        juice_add_remote_candidate(agent_.get(), candidate.c_str());
        performed = true;
      }

      bool should_set_remote_done = false;
      {
        std::scoped_lock lock(inbox_->mutex);
        if (inbox_->remote_gathering_done && inbox_->candidates.empty() &&
            !remote_gathering_set) {
          should_set_remote_done = true;
        }
      }
      if (should_set_remote_done) {
        print_timestamped("[JUICE %s] set remote gathering done\n",
                          name_.c_str());
        juice_set_remote_gathering_done(agent_.get());
        remote_gathering_set = true;
        performed = true;
      }

      if (!performed) {
        std::unique_lock lock(inbox_->mutex);
        inbox_->condition.wait(lock, [&] {
          return completed_.load() || !inbox_->candidates.empty() ||
                 (inbox_->remote_gathering_done && inbox_->candidates.empty() &&
                  !remote_gathering_set);
        });
      }
    }

    const std::string local_address_text =
        format_address(reinterpret_cast<const sockaddr*>(&local_address_));
    const std::string peer_address_text =
        format_address(reinterpret_cast<const sockaddr*>(&peer_address_));
    print_timestamped("[LSQUIC %s] virtual path local=%s peer=%s\n",
                      name_.c_str(), local_address_text.c_str(),
                      peer_address_text.c_str());

    lsquic_engine_settings settings{};
    lsquic_engine_init_settings(&settings, engine_flags(role_));
    settings.es_versions = LSQUIC_SUPPORTED_VERSIONS;
    settings.es_rw_once = 1;
    settings.es_base_plpmtu = kQuicUdpPayloadSize;
    settings.es_max_plpmtu = kQuicUdpPayloadSize;
    settings.es_max_udp_payload_size_rx = kQuicUdpPayloadSize;
    settings.es_dplpmtud = 0;

    lsquic_engine_api engine_api{};
    engine_api.ea_settings = &settings;
    engine_api.ea_stream_if = &kStreamInterface;
    engine_api.ea_packets_out = packets_out;
    engine_api.ea_packets_out_ctx = this;
    engine_api.ea_get_ssl_ctx =
        is_client(role_) ? get_client_ssl_context : get_server_ssl_context;
    engine_api.ea_stream_if_ctx = this;
    engine_.reset(lsquic_engine_new(engine_flags(role_), &engine_api));
    print_timestamped("[LSQUIC %s] new engine=%p\n", name_.c_str(),
                      static_cast<void*>(engine_.get()));
    if (!engine_) {
      print_timestamped("[LSQUIC %s] failed to create engine\n", name_.c_str());
      return;
    }

    uv_timer_init(loop_, &engine_timer_);
    engine_timer_.data = this;

    if constexpr (kUseEarliestAdvanceTick) {
      uv_timer_start(&engine_timer_, on_engine_timer, 1, 0);
    } else {
      const auto interval = static_cast<uint64_t>(kEngineTickInterval.count());
      uv_timer_start(&engine_timer_, on_engine_timer, interval, interval);
    }

    if (!is_client(role_)) {
      bool changed = false;
      {
        std::scoped_lock lock(outbox_->mutex);
        if (!outbox_->server_ready) {
          print_timestamped("[LSQUIC %s] server_ready set\n", name_.c_str());
          outbox_->server_ready = true;
          changed = true;
        }
      }
      if (changed) {
        outbox_->condition.notify_all();
      }
    } else {
      {
        std::unique_lock lock(inbox_->mutex);
        inbox_->condition.wait(lock, [&] { return inbox_->server_ready; });
      }
      connection_ = lsquic_engine_connect(
          engine_.get(), N_LSQVER,
          reinterpret_cast<const sockaddr*>(&local_address_),
          reinterpret_cast<const sockaddr*>(&peer_address_), agent_.get(),
          nullptr, nullptr, 0, nullptr, 0, nullptr, 0);
      print_timestamped("[LSQUIC %s] connect conn=%p local=%s peer=%s\n",
                        name_.c_str(), static_cast<void*>(connection_),
                        local_address_text.c_str(), peer_address_text.c_str());

      uv_timer_init(loop_, &hello_timer_);
      hello_timer_.data = this;
      uv_timer_start(&hello_timer_, on_hello_timer,
                     static_cast<uint64_t>(kFirstMessageDelay.count()),
                     static_cast<uint64_t>(kMessageInterval.count()));
    }
    uv_run(loop_, UV_RUN_DEFAULT);
  }

 private:
  static void close_handle(uv_handle_t* handle, void*) {
    if (!uv_is_closing(handle)) {
      uv_close(handle, nullptr);
    }
  }

  // Juice callbacks
  static void on_state_changed(juice_agent_t*,
                               juice_state_t state,
                               void* user_ptr) {
    auto* self = static_cast<Endpoint*>(user_ptr);
    print_timestamped("[JUICE %s] state=%s\n", self->name_.c_str(),
                      juice_state_to_string(state));
    if (state == JUICE_STATE_COMPLETED) {
      self->completed_ = true;
      self->inbox_->condition.notify_all();
      self->outbox_->condition.notify_all();
    }
  }

  static void on_candidate(juice_agent_t*, const char* sdp, void* user_ptr) {
    auto* self = static_cast<Endpoint*>(user_ptr);
    print_timestamped("[JUICE %s] got local candidate %s\n",
                      self->name_.c_str(), sdp);

    {
      std::scoped_lock lock(self->outbox_->mutex);
      self->outbox_->candidates.emplace_back(sdp);
    }
    self->outbox_->condition.notify_one();
  }

  static void on_gathering_done(juice_agent_t*, void* user_ptr) {
    auto* self = static_cast<Endpoint*>(user_ptr);
    print_timestamped("[JUICE %s] local gathering done\n", self->name_.c_str());

    {
      std::scoped_lock lock(self->outbox_->mutex);
      self->outbox_->remote_gathering_done = true;
    }
    self->outbox_->condition.notify_all();
  }

  static void on_receive(juice_agent_t*,
                         const char* data,
                         size_t size,
                         void* user_ptr) {
    auto* self = static_cast<Endpoint*>(user_ptr);
    std::vector<uint8_t> packet(size);
    std::copy_n(reinterpret_cast<const uint8_t*>(data), size, packet.begin());
    {
      std::scoped_lock lock(self->packet_mutex_);
      self->packet_queue_.emplace_back(std::move(packet));
    }
    uv_async_send(&self->packet_notifier_);
  }

  static std::unique_ptr<SSL_CTX, SslContextDeleter>
  create_server_ssl_context() {
    std::unique_ptr<SSL_CTX, SslContextDeleter> ssl_context(
        SSL_CTX_new(TLS_method()));
    if (!ssl_context) {
      return {};
    }

    // Set the minimum and maximum protocol versions to TLS 1.3
    SSL_CTX_set_min_proto_version(ssl_context.get(), TLS1_3_VERSION);
    SSL_CTX_set_max_proto_version(ssl_context.get(), TLS1_3_VERSION);
    SSL_CTX_set_default_verify_paths(ssl_context.get());

    // Generate a self-signed certificate
    auto certificate =
        std::unique_ptr<X509, decltype(&X509_free)>(X509_new(), X509_free);
    if (!certificate) {
      return {};
    }
    if (X509_set_version(certificate.get(), 2) != 1) {
      return {};
    }

    ASN1_INTEGER_set(X509_get_serialNumber(certificate.get()), 1);
    X509_gmtime_adj(X509_getm_notBefore(certificate.get()), 0);
    X509_gmtime_adj(X509_getm_notAfter(certificate.get()), 31536000L);

    // Set the subject name in the certificate
    auto subject_name = std::unique_ptr<X509_NAME, decltype(&X509_NAME_free)>(
        X509_NAME_new(), X509_NAME_free);
    if (!subject_name) {
      return {};
    }
    X509_NAME_add_entry_by_txt(
        subject_name.get(), "CN", MBSTRING_ASC,
        reinterpret_cast<const unsigned char*>(kCertCn.data()),
        static_cast<int>(kCertCn.size()), -1, 0);
    X509_set_subject_name(certificate.get(), subject_name.get());
    X509_set_issuer_name(certificate.get(), subject_name.get());

    // Generate a RSA key pair
    auto private_key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>(
        EVP_PKEY_new(), EVP_PKEY_free);
    auto rsa_key =
        std::unique_ptr<RSA, decltype(&RSA_free)>(RSA_new(), RSA_free);
    auto exponent =
        std::unique_ptr<BIGNUM, decltype(&BN_free)>(BN_new(), BN_free);
    if (!private_key || !rsa_key || !exponent) {
      return {};
    }
    BN_set_word(exponent.get(), RSA_F4);
    RSA_generate_key_ex(rsa_key.get(), 2048, exponent.get(), nullptr);
    EVP_PKEY_assign_RSA(private_key.get(), rsa_key.release());

    // Set the public key in the certificate
    X509_set_pubkey(certificate.get(), private_key.get());

    auto subject_alt_names =
        std::unique_ptr<GENERAL_NAMES, decltype(&GENERAL_NAMES_free)>(
            GENERAL_NAMES_new(), GENERAL_NAMES_free);
    if (!subject_alt_names) {
      return {};
    }

    auto dns_general_name =
        std::unique_ptr<GENERAL_NAME, decltype(&GENERAL_NAME_free)>(
            GENERAL_NAME_new(), GENERAL_NAME_free);
    if (!dns_general_name) {
      return {};
    }
    auto dns_name =
        std::unique_ptr<ASN1_IA5STRING, decltype(&ASN1_IA5STRING_free)>(
            ASN1_IA5STRING_new(), ASN1_IA5STRING_free);
    if (!dns_name) {
      return {};
    }
    if (ASN1_STRING_set(dns_name.get(), kCertHost.data(),
                        static_cast<int>(kCertHost.size())) != 1) {
      return {};
    }
    GENERAL_NAME_set0_value(dns_general_name.get(), GEN_DNS,
                            dns_name.release());
    if (sk_GENERAL_NAME_push(subject_alt_names.get(), dns_general_name.get()) !=
        1) {
      return {};
    }
    dns_general_name.release();

    const int extension_result = X509_add1_ext_i2d(
        certificate.get(), NID_subject_alt_name, subject_alt_names.get(), 0, 0);
    if (extension_result <= 0) {
      return {};
    }

    X509_sign(certificate.get(), private_key.get(), EVP_sha256());

    // Set the certificate in the SSL context
    if (SSL_CTX_use_certificate(ssl_context.get(), certificate.get()) != 1) {
      return {};
    }
    if (SSL_CTX_use_PrivateKey(ssl_context.get(), private_key.get()) != 1) {
      return {};
    }
    if (SSL_CTX_check_private_key(ssl_context.get()) != 1) {
      return {};
    }

    // Do not verify the client certificate
    SSL_CTX_set_verify(ssl_context.get(), SSL_VERIFY_NONE, nullptr);
    SSL_CTX_set_alpn_select_cb(ssl_context.get(), select_alpn, nullptr);

    return ssl_context;
  }

  static std::unique_ptr<SSL_CTX, SslContextDeleter>
  create_client_ssl_context() {
    std::unique_ptr<SSL_CTX, SslContextDeleter> ssl_context(
        SSL_CTX_new(TLS_method()));
    if (!ssl_context) {
      return {};
    }

    // Set the minimum and maximum protocol versions to TLS 1.3
    SSL_CTX_set_min_proto_version(ssl_context.get(), TLS1_3_VERSION);
    SSL_CTX_set_max_proto_version(ssl_context.get(), TLS1_3_VERSION);
    SSL_CTX_set_default_verify_paths(ssl_context.get());

    X509_VERIFY_PARAM* verify_parameters =
        SSL_CTX_get0_param(ssl_context.get());
    if (!verify_parameters) {
      return {};
    }

    X509_VERIFY_PARAM_set_hostflags(verify_parameters,
                                    X509_CHECK_FLAG_NEVER_CHECK_SUBJECT);
    int result = X509_VERIFY_PARAM_set1_host(
        verify_parameters, kCertHost.data(), kCertHost.size());
    if (result != 1) {
      return {};
    }

    result = SSL_CTX_set_alpn_protos(
        ssl_context.get(), reinterpret_cast<const uint8_t*>(kAlpn.data()),
        static_cast<unsigned>(kAlpn.size()));
    if (result != 0) {
      return {};
    }

    // Set the verify mode in the SSL context
    SSL_CTX_set_verify(ssl_context.get(), SSL_VERIFY_PEER, verify_certificate);

    return ssl_context;
  }

  static ssl_ctx_st* get_server_ssl_context(void*, const sockaddr*) {
    static const std::unique_ptr<SSL_CTX, SslContextDeleter> context =
        create_server_ssl_context();
    return context.get();
  }

  static ssl_ctx_st* get_client_ssl_context(void*, const sockaddr*) {
    static const std::unique_ptr<SSL_CTX, SslContextDeleter> context =
        create_client_ssl_context();
    return context.get();
  }

  // TLS/ALPN
  static int select_alpn(SSL*,
                         const unsigned char** output,
                         unsigned char* output_length,
                         const unsigned char* input,
                         unsigned int input_length,
                         void*) {
    uint8_t* selected = nullptr;
    uint8_t selected_len = 0;
    const int result =
        SSL_select_next_proto(&selected, &selected_len, input, input_length,
                              reinterpret_cast<const uint8_t*>(kAlpn.data()),
                              static_cast<unsigned>(kAlpn.size()));
    if (result != OPENSSL_NPN_NEGOTIATED) {
      print_timestamped("[TLS] ALPN no match, ret=%d, peer_offered_len=%u\n",
                        result, input_length);
      return SSL_TLSEXT_ERR_NOACK;
    }

    *output = selected;
    *output_length = selected_len;
    return SSL_TLSEXT_ERR_OK;
  }

  static int verify_certificate(int verified, X509_STORE_CTX* store_context) {
    const int error = X509_STORE_CTX_get_error(store_context);
    const char* error_message = X509_verify_cert_error_string(error);
    const int depth = X509_STORE_CTX_get_error_depth(store_context);

    X509* certificate = X509_STORE_CTX_get_current_cert(store_context);
    X509_NAME* subject_name =
        certificate ? X509_get_subject_name(certificate) : nullptr;
    const char* common_name_log = "N/A";
    char common_name[256];
    const int common_name_length =
        subject_name
            ? X509_NAME_get_text_by_NID(subject_name, NID_commonName,
                                        common_name, sizeof(common_name))
            : -1;
    if (common_name_length > 0 &&
        common_name_length < static_cast<int>(sizeof(common_name))) {
      common_name[common_name_length] = '\0';
      common_name_log = common_name;
    } else if (common_name_length >= static_cast<int>(sizeof(common_name))) {
      common_name_log = "<CN too long>";
    }
    print_timestamped(
        "[TLS] verify callback: ok=%d err=%d (%s) depth=%d cn=%s\n", verified,
        error, error_message, depth, common_name_log);

    const auto reject = [&](const char* format, ...) -> int {
      char reason[256];
      va_list args;
      va_start(args, format);
      vsnprintf(reason, sizeof(reason), format, args);
      va_end(args);
      print_timestamped(
          "[TLS] verify reject: %s (err=%d <%s> depth=%d cn=%s)\n", reason,
          error, error_message, depth, common_name_log);
      return 0;
    };

    if (verified) {
      return 1;
    }

    if (depth != 0) {
      return reject("depth != 0");
    }

    switch (error) {
      case X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT:
      case X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN:
      case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY:
      case X509_V_ERR_UNABLE_TO_VERIFY_LEAF_SIGNATURE:
        break;
      default:
        return reject("unexpected verify error");
    }

    if (!certificate) {
      return reject("no current cert");
    }

    if (!subject_name) {
      return reject("no subject name");
    }

    if (common_name_length <= 0) {
      return reject("CN missing");
    } else if (common_name_length >= static_cast<int>(sizeof(common_name))) {
      return reject("CN too long");
    }

    const std::string_view common_name_view(
        common_name, static_cast<size_t>(common_name_length));
    if (common_name_view != kCertCn) {
      return reject("CN mismatch, got=%s expected=%.*s", common_name,
                    static_cast<int>(kCertCn.size()), kCertCn.data());
    }

    const ASN1_TIME* not_before = X509_get0_notBefore(certificate);
    const ASN1_TIME* not_after = X509_get0_notAfter(certificate);
    if (!not_before || !not_after) {
      return reject("missing notBefore/notAfter");
    }

    const int not_before_result = X509_cmp_current_time(not_before);
    const int not_after_result = X509_cmp_current_time(not_after);
    if (not_before_result == 0 || not_after_result == 0 ||
        not_before_result > 0 || not_after_result < 0) {
      return reject("invalid time window, nb=%d na=%d", not_before_result,
                    not_after_result);
    }

    auto public_key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>(
        X509_get_pubkey(certificate), EVP_PKEY_free);
    if (!public_key) {
      return reject("no public key");
    }

    const int key_type = EVP_PKEY_id(public_key.get());
    const int key_bits = EVP_PKEY_bits(public_key.get());
    if (key_type == EVP_PKEY_RSA) {
      if (key_bits < 2048) {
        return reject("weak RSA key, bits=%d", key_bits);
      }
    } else if (key_type == EVP_PKEY_EC) {
      if (key_bits < 256) {
        return reject("weak EC key, bits=%d", key_bits);
      }
    } else {
      return reject("unsupported key type=%d bits=%d", key_type, key_bits);
    }

    if (X509_verify(certificate, public_key.get()) != 1) {
      return reject("certificate signature verify failed");
    }

    return 1;
  }

  // LSQUIC callbacks
  static int packets_out(void* context,
                         const lsquic_out_spec* packets,
                         unsigned packet_count) {
    auto* self = static_cast<Endpoint*>(context);
    unsigned sent_count = 0;
    for (unsigned packet_index = 0; packet_index < packet_count;
         ++packet_index) {
      const auto& output_packet = packets[packet_index];
      const size_t total_size = std::accumulate(
          output_packet.iov, output_packet.iov + output_packet.iovlen,
          size_t{0},
          [](size_t size, const iovec& chunk) { return size + chunk.iov_len; });

      std::vector<uint8_t> packet(total_size);
      auto* destination = packet.data();
      for (size_t chunk_index = 0; chunk_index < output_packet.iovlen;
           ++chunk_index) {
        memcpy(destination, output_packet.iov[chunk_index].iov_base,
               output_packet.iov[chunk_index].iov_len);
        destination += output_packet.iov[chunk_index].iov_len;
      }

      auto* agent = static_cast<juice_agent_t*>(
          output_packet.peer_ctx ? output_packet.peer_ctx : self->agent_.get());
      if (juice_send(agent, reinterpret_cast<const char*>(packet.data()),
                     packet.size()) != 0) {
        break;
      }
      ++sent_count;
    }
    return sent_count == 0 ? -1 : static_cast<int>(sent_count);
  }

  static void on_handshake_done(lsquic_conn_t* connection,
                                lsquic_hsk_status status) {
    auto* self = from_connection_context(lsquic_conn_get_ctx(connection));
    const char* name = self ? self->name_.c_str() : "?";
    if (status == LSQ_HSK_OK) {
      const auto version = lsquic_conn_quic_version(connection);
      print_timestamped(
          "[LSQUIC %s] Handshake done, negotiated version is %s (%s, %d)\n",
          name, version_name(version), lsquic_ver2str[version], version);
      lsquic_conn_make_stream(connection);
    } else {
      print_timestamped("[LSQUIC %s] Handshake failed!\n", name);
    }
  }

  static lsquic_conn_ctx_t* on_new_connection(void* stream_interface_context,
                                              lsquic_conn_t* connection) {
    auto* self = static_cast<Endpoint*>(stream_interface_context);
    self->connection_ = connection;

    const sockaddr* local = nullptr;
    const sockaddr* peer = nullptr;
    if (lsquic_conn_get_sockaddr(connection, &local, &peer) == 0) {
      const std::string local_address_text = format_address(local);
      const std::string peer_address_text = format_address(peer);
      print_timestamped("[LSQUIC %s] New connection! local=%s peer=%s\n",
                        self->name_.c_str(), local_address_text.c_str(),
                        peer_address_text.c_str());
    }
    return to_connection_context(self);
  }

  static lsquic_stream_ctx_t* on_new_stream(void* stream_interface_context,
                                            lsquic_stream_t* stream) {
    auto* self = static_cast<Endpoint*>(stream_interface_context);
    self->stream_ = stream;
    if (is_client(self->role_)) {
      lsquic_stream_wantwrite(stream, 1);
    }
    lsquic_stream_wantread(stream, 1);
    print_timestamped("[LSQUIC %s] new stream=%p\n", self->name_.c_str(),
                      static_cast<void*>(stream));
    return to_stream_context(self);
  }

  static void on_read(lsquic_stream_t* stream, lsquic_stream_ctx_t* context) {
    auto* self = from_stream_context(context);
    std::array<char, 4096> buffer{};
    const auto bytes_read =
        lsquic_stream_read(stream, buffer.data(), buffer.size());
    if (bytes_read > 0) {
      print_timestamped("[LSQUIC %s] received: %.*s\n", self->name_.c_str(),
                        static_cast<int>(bytes_read), buffer.data());
      if (!is_client(self->role_)) {
        lsquic_stream_write(stream, kReplyMessage.data(), kReplyMessage.size());
        lsquic_stream_flush(stream);
        lsquic_stream_wantwrite(stream, 0);
      }
    }
  }

  static void on_write(lsquic_stream_t* stream, lsquic_stream_ctx_t* context) {
    auto* self = from_stream_context(context);
    if (!is_client(self->role_)) {
      lsquic_stream_wantwrite(stream, 0);
      return;
    }
    if (self->stream_ != stream) {
      lsquic_stream_wantwrite(stream, 0);
      return;
    }
    if (!self->should_send_.load()) {
      lsquic_stream_wantwrite(stream, 0);
      return;
    }
    const auto bytes_written =
        lsquic_stream_write(stream, kHelloMessage.data(), kHelloMessage.size());
    if (bytes_written > 0) {
      lsquic_stream_flush(stream);
      self->should_send_ = false;
      lsquic_stream_wantwrite(stream, 0);
    } else if (bytes_written == 0) {
      lsquic_stream_wantwrite(stream, 1);
      print_timestamped("[LSQUIC %s] write would block\n", self->name_.c_str());
    }
  }

  static void on_close(lsquic_stream_t* stream, lsquic_stream_ctx_t* context) {
    auto* self = from_stream_context(context);
    if (self && self->stream_ == stream) {
      self->stream_ = nullptr;
    }
  }

  static void on_connection_closed(lsquic_conn_t* connection) {
    auto* self = from_connection_context(lsquic_conn_get_ctx(connection));
    if (self) {
      print_timestamped("[LSQUIC %s] conn closed\n", self->name_.c_str());
      if (self->connection_ == connection) {
        self->connection_ = nullptr;
      }
    }
  }

  // UV callbacks
  static void on_packets_ready(uv_async_t* handle) {
    auto* self = static_cast<Endpoint*>(handle->data);
    if (!self->engine_) {
      return;
    }

    std::deque<std::vector<uint8_t>> pending_packets;
    {
      std::scoped_lock lock(self->packet_mutex_);
      pending_packets.swap(self->packet_queue_);
    }

    for (const auto& packet : pending_packets) {
      lsquic_engine_packet_in(
          self->engine_.get(), packet.data(), packet.size(),
          reinterpret_cast<const sockaddr*>(&self->local_address_),
          reinterpret_cast<const sockaddr*>(&self->peer_address_),
          self->agent_.get(), 0);
    }
    self->process_connections();
  }

  static void on_engine_timer(uv_timer_t* handle) {
    auto* self = static_cast<Endpoint*>(handle->data);
    if (!self->engine_) {
      return;
    }
    self->process_connections();

    if constexpr (kUseEarliestAdvanceTick) {
      int delay_microseconds = 0;
      uint64_t next_delay_milliseconds = kEngineTickInterval.count();
      if (lsquic_engine_earliest_adv_tick(self->engine_.get(),
                                          &delay_microseconds)) {
        next_delay_milliseconds =
            delay_microseconds <= 0
                ? 0
                : static_cast<uint64_t>((delay_microseconds + 999) / 1000);
      }
      uv_timer_start(&self->engine_timer_, on_engine_timer,
                     next_delay_milliseconds, 0);
    }
  }

  static void on_hello_timer(uv_timer_t* handle) {
    auto* self = static_cast<Endpoint*>(handle->data);
    if (is_client(self->role_) && self->stream_) {
      self->should_send_ = true;
      lsquic_stream_wantwrite(self->stream_, 1);
      print_timestamped("[LSQUIC %s] schedule send Hello World\n",
                        self->name_.c_str());
    }
  }

 private:
  static lsquic_conn_ctx_t* to_connection_context(Endpoint* endpoint) {
    return reinterpret_cast<lsquic_conn_ctx_t*>(endpoint);
  }

  static Endpoint* from_connection_context(lsquic_conn_ctx_t* context) {
    return reinterpret_cast<Endpoint*>(context);
  }

  static lsquic_stream_ctx_t* to_stream_context(Endpoint* endpoint) {
    return reinterpret_cast<lsquic_stream_ctx_t*>(endpoint);
  }

  static Endpoint* from_stream_context(lsquic_stream_ctx_t* context) {
    return reinterpret_cast<Endpoint*>(context);
  }

  void process_connections() {
    lsquic_engine_process_conns(engine_.get());
    if (lsquic_engine_has_unsent_packets(engine_.get())) {
      lsquic_engine_send_unsent_packets(engine_.get());
    }
  }

  inline static const lsquic_stream_if kStreamInterface = [] {
    lsquic_stream_if callbacks{};
    callbacks.on_new_conn = on_new_connection;
    callbacks.on_conn_closed = on_connection_closed;
    callbacks.on_new_stream = on_new_stream;
    callbacks.on_read = on_read;
    callbacks.on_write = on_write;
    callbacks.on_close = on_close;
    callbacks.on_hsk_done = on_handshake_done;
    return callbacks;
  }();

  static constexpr std::string_view kAlpn = "\x09quic_test";
  static constexpr std::string_view kCertCn = "CN_quic_test";
  static constexpr std::string_view kCertHost = "HOST_quic_test";
  static constexpr std::string_view kHelloMessage = "Hello World";
  static constexpr std::string_view kReplyMessage = "Received Hello World";

  // Configuration
  std::string name_;
  EndpointRole role_;
  uint16_t port_;
  std::string stun_host_;
  uint16_t stun_port_;

  // Synchronization & State
  std::atomic<bool> completed_{false};
  std::atomic<bool> should_send_{false};
  std::shared_ptr<SignalingMailbox> inbox_;
  std::shared_ptr<SignalingMailbox> outbox_;

  // Network / Juice
  std::unique_ptr<juice_agent_t, JuiceAgentDeleter> agent_;
  sockaddr_in6 local_address_{};
  sockaddr_in6 peer_address_{};

  // Libuv Loop & Handles
  uv_loop_t* loop_{nullptr};
  uv_timer_t engine_timer_{};
  uv_timer_t hello_timer_{};
  uv_async_t packet_notifier_{};

  // Packet Queue
  std::mutex packet_mutex_;
  std::deque<std::vector<uint8_t>> packet_queue_;

  // LSQUIC Engine & Objects
  std::unique_ptr<lsquic_engine_t, LsquicEngineDeleter> engine_;
  lsquic_conn_t* connection_{nullptr};  // Owned by engine_.
  lsquic_stream_t* stream_{nullptr};    // Owned by connection_.
};

int main(int argc, char** argv) {
  cxxopts::Options options("juice_lsquic_test", "lsquic + libjuice test");
  options.add_options()("v,verbose", "Enable verbose logs",
                        cxxopts::value<bool>()->default_value("false"))(
      "h,help", "Show help");
  auto result = options.parse(argc, argv);
  if (result.count("help")) {
    std::cout << options.help() << std::endl;
    return 0;
  }

  bool verbose = result["verbose"].as<bool>();

  auto stun_server = get_stun_server();
  if (!stun_server) {
    print_timestamped("[ERROR] Failed to get stun server\n");
    return -1;
  }
  auto [stun_host, stun_port] = *stun_server;

  print_timestamped("[INFO] stun_host=%s, stun_port=%d\n", stun_host.c_str(),
                    stun_port);

  juice_set_log_level(verbose ? JUICE_LOG_LEVEL_DEBUG : JUICE_LOG_LEVEL_NONE);
  juice_set_log_handler(juice_log_callback);

  lsquic_set_log_level("debug");
  lsquic_logger_if logger_interface{};
  logger_interface.log_buf = lsquic_log_callback;
  if (verbose) {
    lsquic_logger_init(&logger_interface, nullptr, LLTS_NONE);
  }

  LsquicRuntime lsquic_runtime(LSQUIC_GLOBAL_CLIENT | LSQUIC_GLOBAL_SERVER);
  if (!lsquic_runtime) {
    print_timestamped("[ERROR] Failed to initialize lsquic\n");
    return -1;
  }

  auto client_to_server = std::make_shared<SignalingMailbox>();
  auto server_to_client = std::make_shared<SignalingMailbox>();
  Endpoint client("Client", 50001, client_to_server, server_to_client,
                  EndpointRole::kClient, stun_host, stun_port);
  Endpoint server("Server", 60001, server_to_client, client_to_server,
                  EndpointRole::kServer, stun_host, stun_port);

  std::thread client_thread(&Endpoint::run, &client);
  std::thread server_thread(&Endpoint::run, &server);

  client_thread.join();
  server_thread.join();

  return 0;
}
